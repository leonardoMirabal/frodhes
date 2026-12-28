#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""The flash cache's sets: what the two-core build's hot code and tables load on each of them (tools/build.py --c1
writes build/frodhes.dis; firmware/c1_hot.txt is the hot block's order). The FM-1 runs code and reads its tables from
flash through one 32 KB cache both cores share: 8 ways of 4 KB, 32-byte lines, so 128 sets; a line's set is
(address >> 5) & 127. A set holds 8 lines: when more than 8 lines that one block of audio touches map to the same
set, they evict each other on every pass (core 1 runs the effects chain 6 times a block), ~0.7 us a line missed.
Where a function lands decides that, and a function that grows moves every one after it (the "+N" paddings of
c1_hot.txt). This tool makes it a number instead of a guess:

    tools/c1_sets.py [--dis build/frodhes.dis] [--hot firmware/c1_hot.txt]
                     report: the sets' loads (the hot functions, the tables they read), the worst sets and who is
                     on them; exit 1 with --check N when a set carries more than N lines
    tools/c1_sets.py --func NAME [NAME ...]
                     the sets NAME spans and the load on them from everything else (its conflict partners)
    tools/c1_sets.py --room BYTES
                     the set ranges where BYTES of code would meet the least load (where to put a fade's function)
    tools/c1_sets.py --with GLOB [GLOB ...]   more live symbols (e.g. 'kh_*' 'fm1_timer5_irq'); --without GLOB drops
    tools/c1_sets.py --no-tables              the code alone (else the .rodata symbols the hot code refers to count)
    tools/c1_sets.py --scenario storm-khlon   row 277's KHLON third: kh_* in, the TYPEs that do not run out
    tools/c1_sets.py --selftest               no build needed

Symbols come from the disassembly: a line "name:" starts one, its first instruction's address is its start, the next
symbol's start its end (sections apart). Tables: the hot functions' bodies refer to them as "<NAME : addr >" (the
disassembler's note on an immediate); every .rodata symbol so referred to is live data. Calls between hot functions
need nothing: the hot list names what runs. The load is lines, not time: a set at 9 is a sure conflict in the storm, 7
or 8 a fragile one (the timer tick's and the main loop's lines come on top), 6 and under is room."""
import argparse
import fnmatch
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
# the storm (tools/hil_c1_soak.py row 277) in its drive thirds: the TYPEs that do not run, left out; the KHLON drive's
# passes (drv_khlon.c kh_*: inlined into fx_drive_types' callers, not in c1_hot.txt) brought in. INFINITE is the
# reverb most of the time (the heaviest); the delay ANA; the other TYPEs' code stays cold
SCENARIOS = {
    "storm-khlon": dict(extra=["kh_*"], drop=["ts_*", "dr_classic", "fx_drive_classic", "dr_general", "dr_os_curve",
                                              "drv_up2", "drv_dn2", "rev_plate_run", "pl_*", "rev_hqh_run", "rq_*",
                                              "rqh_*", "tp_*", "dly_loop_cd"]),
    "storm-tsh8": dict(extra=[], drop=["kh_*", "dr_classic", "fx_drive_classic", "dr_general", "dr_os_curve",
                                       "rev_plate_run", "pl_*", "rev_hqh_run", "rq_*", "rqh_*", "tp_*", "dly_loop_cd"]),
}
SETS, WAYS, LINE = 128, 8, 32
XIP_LO, XIP_HI = 0x02000000, 0x02100000


def parse_dis(text):
    """{name: (start, end, section)} from an objdump -d listing (pi32v2 toolchain's format)."""
    syms, order, sect = {}, [], None
    cur = None
    for line in text.splitlines():
        m = re.match(r"^Disassembly of section (\S+):", line)
        if m:
            sect = m.group(1)
            cur = None
            continue
        m = re.match(r"^([A-Za-z_.$][\w.$]*):$", line)
        if m:
            cur = m.group(1)
            continue
        m = re.match(r"^\s*([0-9a-f]+):", line)
        if m and cur is not None:
            a = int(m.group(1), 16)
            if cur not in syms:
                syms[cur] = [a, a, sect]
                order.append(cur)
            syms[cur][1] = a + 2                            # (at least the instruction's first bytes)
    # the end of each symbol: the next symbol's start in the same section
    for i, n in enumerate(order):
        if i + 1 < len(order) and syms[order[i + 1]][2] == syms[n][2]:
            syms[n][1] = syms[order[i + 1]][0]
    return {n: (s, e, sec) for n, (s, e, sec) in syms.items()}


def body_refs(text, names):
    """the .rodata symbols the bodies of `names` refer to: {name: {ref, ...}}"""
    refs, cur, want = {}, None, set(names)
    for line in text.splitlines():
        m = re.match(r"^([A-Za-z_.$][\w.$]*):$", line)
        if m:
            cur = m.group(1) if m.group(1) in want else None
            continue
        if cur is None or re.search(r"\b(call|goto)\b", line):   # (a data reference, not a branch)
            continue
        for r in re.finditer(r"<([A-Za-z_.$][\w.$]*)(?:\+0x[0-9A-Fa-f]+)? : [0-9a-f]+ >", line):
            refs.setdefault(cur, set()).add(r.group(1))
    return refs


def hot_names(path):
    """(core 0's names, core 1's): the list's "# core 0" / "# core 1" markers split it"""
    groups, g = {0: [], 1: []}, 0
    for l in Path(path).read_text().splitlines():
        m = re.match(r"^#\s*core\s+([01])\b", l)
        if m:
            g = int(m.group(1))
        n = l.split("#")[0].strip().lstrip(">").strip()   # ("> NAME": placed after the rest of .text, still hot)
        if n and not n.startswith(("+", ".rodata")):
            groups[g].append(n)
    return groups[0], groups[1]


def lines_of(start, end):
    return range(start >> 5, ((end - 1) >> 5) + 1) if end > start else range(0)


def loads(syms, live):
    """per set: [(name, lines)]"""
    per = [[] for _ in range(SETS)]
    for n in live:
        s, e, _ = syms[n]
        cnt = {}
        for ln in lines_of(s, e):
            cnt[ln & (SETS - 1)] = cnt.get(ln & (SETS - 1), 0) + 1
        for k, v in cnt.items():
            per[k].append((n, v))
    return per


def set_load(per, k):
    return sum(v for _, v in per[k])


def pick_live(syms, text, hot, extra, drop, tables, table_max=64, dense=()):
    """the live symbols of one group: its hot names, --with's, and the tables their bodies refer to (whole, up to
    table_max lines: a small table is read all over in a block; a big one, a key's row or a clipper's few entries,
    sparsely, so it is listed, not counted, unless named in dense). Returns (live, missing, big tables)"""
    live = [n for n in hot if n in syms]
    missing = [n for n in hot if n not in syms]
    for g in extra:
        live += [n for n in syms if fnmatch.fnmatchcase(n, g) and n not in live]
    big = []
    if tables:
        for refs in body_refs(text, live).values():
            for r in sorted(refs):                      # (app.ld: .rodata sits inside the .text output section)
                if r not in syms or not XIP_LO <= syms[r][0] < XIP_HI or r in live or r in big:
                    continue
                n = len(list(lines_of(*syms[r][:2])))
                if n <= table_max or any(fnmatch.fnmatchcase(r, g) for g in dense):
                    live.append(r)
                else:
                    big.append(r)
    for g in drop:
        live = [n for n in live if not fnmatch.fnmatchcase(n, g)]
    return live, missing, big


def summary(tag, syms, live):
    per = loads(syms, live)
    ld = [set_load(per, k) for k in range(SETS)]
    total = sum(len(list(lines_of(*syms[n][:2]))) for n in live)
    print(f"{tag}: {len(live)} symbols, {total} lines ({total * LINE / 1024:.1f} KB; {SETS * WAYS} fit): "
          f"mean {total / SETS:.1f} a set, max {max(ld)}, sets over {WAYS}: {sum(1 for x in ld if x > WAYS)}, "
          f"at {WAYS}: {sum(1 for x in ld if x == WAYS)}, under 6: {sum(1 for x in ld if x < 6)}")
    return per, ld


def report(syms, c1, c0, missing, big, check, top):
    """core 1's chain alone (the loads that decide its passes), then with core 0's voice code (the sets both load)"""
    per, ld = summary("core 1 (its code and small tables)", syms, c1)
    hist = {}
    for x in ld:
        hist[x] = hist.get(x, 0) + 1
    print("  load histogram (lines: sets): " + "  ".join(f"{k}: {v}" for k, v in sorted(hist.items())))
    worst = sorted(range(SETS), key=lambda k: -ld[k])[:top]
    for k in worst:
        who = sorted(per[k], key=lambda t: -t[1])
        print(f"  set {k:3d} load {ld[k]:2d}: " + ", ".join(f"{n} x{v}" if v > 1 else n for n, v in who))
    if c0:
        per2, ld2 = summary("core 1 + core 0's voice code", syms, c1 + [n for n in c0 if n not in c1])
        worst = sorted(range(SETS), key=lambda k: -ld2[k])[:max(3, top // 2)]
        for k in worst:
            who = sorted(per2[k], key=lambda t: -t[1])
            print(f"  set {k:3d} load {ld2[k]:2d}: " + ", ".join(f"{n} x{v}" if v > 1 else n for n, v in who[:12]))
    if big:
        print("big tables referred to, not counted (sparse reads; --dense NAME counts one whole): " +
              ", ".join(f"{n} ({len(list(lines_of(*syms[n][:2])))} lines)" for n in big))
    if missing:
        print(f"not in the disassembly ({len(missing)}): {' '.join(missing[:8])}{' ...' if len(missing) > 8 else ''}")
    if check is not None and max(ld) > check:
        print(f"FAIL: a core-1 set carries {max(ld)} lines, over {check}")
        return 1
    return 0


def func_report(syms, live, names):
    per = loads(syms, live)
    for n in names:
        if n not in syms:
            print(f"{n}: not in the disassembly")
            continue
        s, e, _ = syms[n]
        ks = sorted({ln & (SETS - 1) for ln in lines_of(s, e)})
        own = {k: sum(v for m, v in per[k] if m == n) for k in ks}
        other = {k: sum(v for m, v in per[k] if m != n) for k in ks}
        print(f"{n}: {s:#x}..{e:#x} ({e - s} B, {len(list(lines_of(s, e)))} lines), sets {ks[0]}..{ks[-1]}"
              f"{' (wrapping)' if ks[-1] - ks[0] + 1 != len(ks) else ''}: load with it max "
              f"{max(own[k] + other[k] for k in ks)}, others' max {max(other.values())}, mean {sum(other.values()) / len(ks):.1f}")
        partners = {}
        for k in ks:
            for m, v in per[k]:
                if m != n:
                    partners[m] = partners.get(m, 0) + v
        print("  shares sets with: " + ", ".join(f"{m} ({v})" for m, v in sorted(partners.items(), key=lambda t: -t[1])[:14]))
        hot = [k for k in ks if own[k] + other[k] > WAYS]
        if hot:
            print(f"  over {WAYS} with it on sets: {hot}")


def room_report(syms, live, size, top):
    per = loads(syms, live)
    ld = [set_load(per, k) for k in range(SETS)]
    n = (size + LINE - 1) // LINE
    if n > SETS:
        print(f"{size} B is {n} lines, more than one way ({SETS}): every set gets {n // SETS} and some {n // SETS + 1}")
        return
    cands = []
    for k0 in range(SETS):
        ks = [(k0 + i) & (SETS - 1) for i in range(n)]
        cands.append((max(ld[k] + 1 for k in ks), sum(ld[k] for k in ks) / n, k0))
    cands.sort()
    print(f"{size} B = {n} lines; the set ranges where they would meet the least load (max with it / mean before):")
    seen = set()
    for mx, mean, k0 in cands:
        if any(((k0 - d) & (SETS - 1)) in seen for d in range(-2, 3)):
            continue
        seen.add(k0)
        print(f"  sets {k0}..{(k0 + n - 1) & (SETS - 1)}: max {mx}, mean {mean:.1f}  "
              f"(an address with (addr >> 5) & 127 == {k0}, e.g. {0x02001400 + ((k0 - 32) & 127) * LINE:#x} + k x 4096)")
        if len(seen) >= top:
            break


def selftest():
    dis = ("Disassembly of section .text:\n"
           "a:\n 2001400:    00 00    nop\n 2001402:    00 00    nop\n"
           "b:\n 2001440:    c1 ff 00 00 00 00    r1 = 0 <T : 2037000 >\n"
           "c:\n 2002400:    00 00    nop\n"                           # one way after a: the same set as a
           "d:\n 2002480:    00 00    nop\n"
           "Disassembly of section .rodata:\n"
           "T:\n 2037000:\t 00 00 00 00\n 2037020:\t 00 00 00 00\n"
           "U:\n 2037040:\t 00 00 00 00\n")
    syms = parse_dis(dis)
    assert syms["a"] == (0x2001400, 0x2001440, ".text") and syms["b"] == (0x2001440, 0x2002400, ".text"), syms
    assert syms["T"] == (0x2037000, 0x2037040, ".rodata") and syms["U"][1] == 0x2037042, syms
    live, missing, big = pick_live(syms, dis, ["a", "c", "zz"], ["d"], [], True)
    assert live == ["a", "c", "d"] and missing == ["zz"] and not big, (live, missing)
    live, _, big = pick_live(syms, dis, ["b"], [], [], True)
    assert live == ["b", "T"] and not big, live          # (T referred to by b's body; U is not)
    live, _, big = pick_live(syms, dis, ["b"], [], [], True, table_max=1)
    assert live == ["b"] and big == ["T"], (live, big)   # (T is 2 lines: big at table_max 1)
    live, _, big = pick_live(syms, dis, ["b"], [], [], True, table_max=1, dense=["T*"])
    assert live == ["b", "T"] and not big, live
    per = loads(syms, ["a", "c"])
    assert set_load(per, (0x2001400 >> 5) & 127) == 2 and set_load(per, (0x2001440 >> 5) & 127) == 1, per
    assert list(lines_of(0x2001400, 0x2001441)) == [0x2001400 >> 5, 0x2001420 >> 5, 0x2001440 >> 5]
    print("selftest ok")


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--dis", default=str(ROOT / "build" / "frodhes.dis"))
    ap.add_argument("--hot", default=str(ROOT / "firmware" / "c1_hot.txt"))
    ap.add_argument("--with", dest="extra", nargs="*", default=[], help="more live symbols (globs)")
    ap.add_argument("--without", dest="drop", nargs="*", default=[], help="live symbols left out (globs)")
    ap.add_argument("--no-tables", action="store_true")
    ap.add_argument("--table-max", type=int, default=64, help="a table up to this many lines counts whole (2 KB)")
    ap.add_argument("--dense", nargs="*", default=[], help="big tables read all over a block (globs): counted whole")
    ap.add_argument("--c1-only", action="store_true", help="--func / --room: against core 1's chain alone")
    ap.add_argument("--func", nargs="*", default=None)
    ap.add_argument("--room", type=int, default=None, help="bytes of code to place")
    ap.add_argument("--check", type=int, default=None, help="exit 1 when a set carries more lines than this")
    ap.add_argument("--top", type=int, default=12)
    ap.add_argument("--scenario", choices=sorted(SCENARIOS), help="a storm third: its --with / --without preset")
    ap.add_argument("--selftest", action="store_true")
    a = ap.parse_args()
    if a.scenario:
        a.extra = SCENARIOS[a.scenario]["extra"] + a.extra
        a.drop = SCENARIOS[a.scenario]["drop"] + a.drop
    if a.selftest:
        selftest()
        return 0
    text = Path(a.dis).read_text()
    syms = parse_dis(text)
    h0, h1 = hot_names(a.hot)
    c1, m1, big = pick_live(syms, text, h1, a.extra, a.drop, not a.no_tables, a.table_max, a.dense)
    c0, m0, _ = pick_live(syms, text, h0, [], a.drop, not a.no_tables, a.table_max, a.dense)
    both = c1 + [n for n in c0 if n not in c1]
    if a.func is not None:
        func_report(syms, c1 if a.c1_only else both, a.func)
        return 0
    if a.room is not None:
        room_report(syms, c1 if a.c1_only else both, a.room, a.top)
        return 0
    return report(syms, c1, c0, m0 + m1, big, a.check, a.top)


if __name__ == "__main__":
    sys.exit(main())
