# SPDX-License-Identifier: GPL-3.0-only
"""MIDI out beyond the notes (0.9.17, GitHub #65; firmware/src/midi_out.c): every control a player moves that has a CC
sends it, with the value that sets the same when it is sent back in; the SMK-37's wheels as pitch bend and CC 1; the
MIDI clock with CLOCK INT, Start / Stop with the sequencer; never an echo of what came in, never on a preset load;
the developer replies on USB only. On the SMK-37 the TRS MIDI OUT jack carries the same (hal/smk_midi_tx.h, run on the
host byte by byte at the jack's speed: the "TRS out" lines)."""
import re

from hostrun import build, run
from test_smk_host import smk_build

DEV_CCS = {4, 5, 6, 33, 34, 35, 36, 37, 38, 39, 40, 97, 98, 99, 100, 101, 102, 107, 108, 109, 110,
           112, 113, 115, 116, 117, 118}
P_TYPE, P_TONE, P_REV, P_PH_SW, P_CP_SW = 0, 20, 19, 28, 8
# the pages from FRODHES (one SELECT step) to SETUP (23 steps); ASSIGN (22) is left alone (it moves no parameter)
PAGES = [p for p in range(1, 24) if p != 22]


def trs(r):
    """the TRS jack's messages: (ms, status, d1, d2); realtime bytes as (ms, F8, 0, 0)"""
    return [(int(t), int(s, 16), int(a), int(b)) for t, s, a, b in
            re.findall(r"^\s*(\d+) ms  TRS out ([0-9A-F]+) (\d+) (\d+)$", r.out, re.M)]


def ccs(msgs, t0=0):
    return [(cc, v) for t, st, cc, v in msgs if st & 0xF0 == 0xB0 and t >= t0]


def walk(t=200, deltas=(3, -2, 5, 1)):
    """every page from FRODHES to SETUP, each card turned (K5..K8 = ids 2..5)"""
    lines = []
    for p in PAGES:
        steps = p - (PAGES[PAGES.index(p) - 1] if PAGES.index(p) else 0)
        for _ in range(steps):
            lines.append(f"{t} turn 0 1")
            t += 30
        for k in range(4):
            lines.append(f"{t} turn {2 + k} {deltas[(k + p) % 4]}")
            t += 30
    return lines, t


def params(st):
    return {k: v for k, v in st.items() if k.startswith("p.")}


def round_trip(binary, tag):
    lines, t = walk()
    r1 = run(f"{tag}-panel", lines + [f"{t + 100} dump"], t + 200, binary=binary)
    sent = ccs(r1.midi_out, 150)
    assert len({cc for cc, _ in sent}) >= 40, sent           # most of the CC map moved
    assert all(cc not in (4, 5, 6, 116) for cc, _ in sent)
    back, u = [], 200
    for cc, v in sent:                                        # the same CCs into a unit just switched on
        back.append(f"{u} midi 0xB0 {cc} {v}")
        u += 5
    r2 = run(f"{tag}-back", back + [f"{u + 100} dump"], u + 200, binary=binary)
    a, b = params(r1.state(t + 100)), params(r2.state(u + 100))
    diff = {k: (a[k], b.get(k)) for k in a if a[k] != b.get(k)}
    assert not diff, diff                                     # every parameter as the panel left it
    for k in ("vresp", "byp", "arp", "chord"):
        assert r1.state(t + 100)[k] == r2.state(u + 100)[k], k
    assert not ccs(r2.midi_out), ccs(r2.midi_out)[:8]         # and nothing that came in went back out
    return r1, sent


def test_panel_ccs_round_trip_fm1():
    """the FM-1: each card on every page from FRODHES to SETUP turned; the CCs sent, sent back into a fresh unit, set
    every parameter as the panel did (TYPE by CC 80 / 79, the drive TYPE's CC 84 band, CHORUS by CC 85 and so on)"""
    round_trip(build(), "mo-fm1")


def test_panel_ccs_round_trip_smk_and_trs():
    """the SMK-37: the same, and its TRS jack carries exactly what USB-MIDI carries (in order; the jack is slower)"""
    r1, sent = round_trip(smk_build(), "mo-smk")
    usb = [(st, a, b) for _, st, a, b in r1.midi_out]
    jack = [(st, a, b) for _, st, a, b in trs(r1)]
    assert jack == usb, (len(jack), len(usb))


def test_dev_replies_usb_only_and_trs_out_off():
    """the developer queries (CC 4 battery, CC 116 profiler) answer on USB only; the TRS OUT card off stops the jack
    (nothing more on it), USB goes on"""
    b = smk_build()
    lines = ["200 keys 0x80", "260 keys 0", "300 midi 0xB0 4 0", "320 midi 0xB0 116 0",
             "400 btn 7", "500 btn 7", "600 btn 7", "700 dump", "800 turn 3 -1", "900 dump",
             "1000 keys 0x80", "1060 keys 0", "1100 turn 0 -1", "1200 turn 3 2"]
    r = run("mo-dev", lines, 1400, binary=b)
    assert r.state(700)["label1"] == "TRS OUT" and r.state(900)["card1"] == "OFF"
    usb_dev = [m for m in r.midi_out if m[1] == 0xB0 and 300 <= m[0] < 400]
    assert {m[2] for m in usb_dev} >= {4, 5, 6, 116, 117, 118}, usb_dev
    jack = trs(r)
    assert [(st, a, b) for _, st, a, b in jack] == [(0x90, 60, 96), (0x80, 60, 0)], jack
    assert len([m for m in r.midi_out if m[0] > 900 and m[1] & 0xE0 == 0x80]) == 2
    assert [m for m in r.midi_out if m[0] >= 1200 and m[1] == 0xB0 and m[2] == 110]   # SETUP LEVEL after it: USB only


def test_no_echo_no_preset_ccs():
    """what comes in is never sent back: CCs, a program change (a preset load), a bend, clock and Start; a preset
    loaded on the panel (K4 PRESETS) or by NEXT sends no CCs either"""
    b = smk_build()
    lines = ["200 midi 0xB0 81 50", "210 midi 0xB0 80 30", "220 midi 0xB0 85 43", "230 midi 0xB0 60 127",
             "240 midi 0xB0 64 127", "250 midi 0xB0 64 0", "260 midi 0xB0 111 127", "270 midi 0xB0 111 0",
             "280 midi 0xB0 52 1", "290 midi 0xB0 52 0", "300 midi 0xB0 60 0", "310 midi 0xE0 0 80",
             "320 midi 0xC0 3 0", "800 turn 6 1", "1500 pad 7 100", "1550 pad 7 0",
             "2000 midi 0xF8 0 0", "2010 midi 0xFA 0 0", "2030 midi 0xF8 0 0", "2050 midi 0xFC 0 0", "2100 dump"]
    r = run("mo-noecho", lines, 2400, binary=b)
    assert r.state(2100)["preset"] != "0"
    assert not [m for m in r.midi_out if m[1] != 0xB0 or m[2] not in DEV_CCS], r.midi_out
    assert not trs(r), trs(r)


def test_wheels_bend_and_cc1():
    """the SMK's pitch wheel: pitch bend on a change, 14 bits, 8192 exactly back at rest; the mod wheel: CC 1, 0 at
    rest; nothing while they rest (the boot, the wheels still)"""
    b = smk_build()
    lines = ["400 wheel 0 1000", "700 wheel 0 535", "1000 wheel 0 100", "1300 wheel 0 535",
             "1600 wheel 1 300", "1900 wheel 1 620"]
    r = run("mo-wheels", lines, 2200, binary=b)
    for msgs in (r.midi_out, trs(r)):
        bend = [a | b << 7 for t, st, a, b in msgs if st == 0xE0]
        assert bend and max(bend) == 16383 and min(bend) == 0, bend
        assert bend[-1] == 8192, bend
        assert [a | b << 7 for t, st, a, b in msgs if st == 0xE0 and t < 400] == []
        idx0 = [i for i, v in enumerate(bend) if v == 8192]
        assert idx0, bend                                     # the rest in between, exactly
        mod = [v for t, st, cc, v in msgs if st == 0xB0 and cc == 1]
        assert mod and max(mod) == 127 and mod[-1] == 0, mod
    assert [m[1:] for m in r.midi_out if m[1] in (0xE0, 0xB0) and m[2] != 4] == \
           [m[1:] for m in trs(r) if m[1] in (0xE0, 0xB0)]


def test_fader_cc_round_trip():
    """an SMK fader (bank A: the VOICE page's TONE, CC 28) sends the value it set; sent back in, it sets the same"""
    b = smk_build()
    r = run("mo-fader", ["300 dump", "400 fader 0 0", "500 fader 0 127", "600 fader 0 90", "700 fader 0 101",
                         "900 dump"], 1000, binary=b)   # (soft takeover: it takes over on its way past the value)
    tone = [v for cc, v in ccs(r.midi_out) if cc == 28]
    assert tone and tone[-1] == int(r.state(900)[f"p.{P_TONE}"]), (tone, r.state(900)[f"p.{P_TONE}"])
    assert [v for cc, v in ccs(trs(r)) if cc == 28] == tone
    r2 = run("mo-fader-back", [f"200 midi 0xB0 28 {tone[-1]}", "300 dump"], 400, binary=b)
    assert r2.state(300)[f"p.{P_TONE}"] == r.state(900)[f"p.{P_TONE}"]


def test_clock_out_start_stop():
    """CLOCK INT (the MIDI page): F8 24 a beat at the tempo (120 BPM: every 20.8 ms), on USB and the jack; PLAY on the
    SEQUENCER page: FA, then the pulses from its beat; again: FC. CLOCK EXT (the default): no clock, no Start / Stop
    (and PLAY sends CC 60 alone)"""
    b = smk_build()
    base = ["100 tempo 1200", "200 btn 11", "300 btn 12", "500 btn 12"]   # EXT: SEQUENCER, PLAY, PLAY
    r = run("mo-clk-ext", base, 700, binary=b)
    assert not [m for m in r.midi_out if m[1] >= 0xF8], r.midi_out[:5]
    assert [m[1:] for m in r.midi_out if m[1] == 0xB0] == [(0xB0, 60, 127), (0xB0, 60, 0)]
    lines = ["100 tempo 1200", "200 btn 7", "300 btn 7", "400 btn 7", "500 dump", "600 turn 4 -1", "700 dump",
             "800 btn 11", "1000 btn 12", "3000 btn 12", "3500 dump"]
    r = run("mo-clk-int", lines, 4000, binary=b)
    assert r.state(500)["label2"] == "CLOCK" and r.state(700)["card2"] == "INT", r.state(700)["card2"]
    for msgs in (r.midi_out, trs(r)):
        rt = [(t, st) for t, st, _, _ in msgs if st >= 0xF8]
        assert not [x for x in rt if x[0] < 600]
        fa = [t for t, st in rt if st == 0xFA]
        fc = [t for t, st in rt if st == 0xFC]
        assert len(fa) == 1 and len(fc) == 1 and 1000 <= fa[0] < 1010 and 3000 <= fc[0] < 3010, rt[:4]
        pulses = [t for t, st in rt if st == 0xF8 and fa[0] <= t < fc[0]]
        assert pulses[0] - fa[0] <= 2                       # the first pulse right after Start
        n = len(pulses)
        assert 95 <= n <= 97, n                               # 2 s at 48 pulses a second
        gaps = [y - x for x, y in zip(pulses, pulses[1:])]
        assert min(gaps) >= 19 and max(gaps) <= 23, (min(gaps), max(gaps))
        assert [t for t, st in rt if st == 0xF8 and t > fc[0]]   # the clock runs on after Stop (CLOCK INT)


def test_sweep_never_drops_note_offs():
    """two knobs swept a detent a millisecond each for a second while notes play (twice what the jack can carry): on
    the TRS jack every note-on has its note-off, the controllers are thinned (the newest value waits for room) and
    each one's last value is the knob's"""
    b = smk_build()
    lines = []
    for i in range(1000):
        d = 1 if (i // 127) % 2 == 0 else -1
        lines += [f"{300 + i} turn 4 {d}", f"{300 + i} turn 5 {d}"]   # PERFORM K7 and K8 (REVERB) up and down
    for i in range(40):
        lines += [f"{300 + 25 * i} keys {1 << (i % 20)}", f"{312 + 25 * i} keys 0"]
    lines.append("1800 dump")
    r = run("mo-sweep", lines, 2000, binary=b)
    jack = trs(r)
    ons = [(a) for t, st, a, v in jack if st == 0x90 and v]
    offs = [(a) for t, st, a, v in jack if st == 0x80 or (st == 0x90 and not v)]
    usb_ons = [a for t, st, a, v in r.midi_out if st == 0x90 and v]
    assert len(ons) == len(usb_ons) == 40 and sorted(ons) == sorted(offs), (len(ons), len(offs))
    usb_cc, jack_cc = ccs(r.midi_out), ccs(jack)
    assert len(jack_cc) < 0.7 * len(usb_cc), (len(jack_cc), len(usb_cc))
    assert {cc for cc, _ in usb_cc} == {cc for cc, _ in jack_cc}, (usb_cc[:4], jack_cc[:4])
    for c in {cc for cc, _ in usb_cc}:
        assert [v for cc, v in jack_cc if cc == c][-1] == [v for cc, v in usb_cc if cc == c][-1], c
    assert [v for cc, v in jack_cc if cc == 91][-1] == int(r.state(1800)[f"p.{P_REV}"])


def test_sustain_and_seq_clear():
    """the FM-1's REC held: CC 64 127, let go: 0; the sequencer's CLEAR (SEQ held 1 s on its page): CC 43"""
    b = build()
    lines = ["200 press 13", "900 release 13", "1000 btn 11", "1100 press 11", "2300 release 11"]   # (a REC tap latches)
    r = run("mo-sus", lines, 2500, binary=b)
    got = ccs(r.midi_out)
    assert got[:2] == [(64, 127), (64, 0)], got
    assert (43, 127) in got, got


def test_clock_on_the_beat_grid():
    """the FM-1 at 128 BPM, CLOCK INT, the sequencer started: pulse k comes at Start + k beats / 24 on the FM-1's own
    beat (468 ms, the grid the sequencer and the arpeggiator play on), within a millisecond, for 8 s (no drift)"""
    b = build()
    lines = ["100 tempo 1280", "200 btn 7", "300 btn 7", "400 btn 7", "600 turn 4 -1", "800 btn 11", "1000 btn 12"]
    r = run("mo-clk-grid", lines, 9100, binary=b)
    fa = [t for t, st, _, _ in r.midi_out if st == 0xFA]
    pulses = [t for t, st, _, _ in r.midi_out if st == 0xF8 and t >= fa[0]]
    assert len(fa) == 1 and len(pulses) > 400, (fa, len(pulses))
    beat = 600000 // 1280
    assert all(abs(t - (fa[0] + k * beat / 24)) <= 1.0 for k, t in enumerate(pulses)), \
        [(k, t, fa[0] + k * beat / 24) for k, t in enumerate(pulses) if abs(t - (fa[0] + k * beat / 24)) > 1.0][:4]
