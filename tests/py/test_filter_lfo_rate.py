# SPDX-License-Identifier: GPL-3.0-only
"""The FILTER LFO's RATE (CC 76, issue #68): 0.01 Hz at 0 (a 100 s period) to 12 Hz at 127, exponential
(fx_tables.h FX_FLFO_INC, tools/gen_fx_tables.py: 0.01 x 1200^(v / 127)). Until 0.9.16 it shared FX_LFO_INC
(0.5 .. 12 Hz) with the tremolo, the chorus, the phaser and the motor: those keep it, unchanged, and so does SYNC
(fx_lfo_sync_inc). Checked on the tables, on the card's text (tests/c/cards.c) and on the running LFO's phase
(the host's "lfoph": the phase the filter really reads), with a rate change mid-run that must not jump the phase."""
import os
import re
import subprocess

import pytest

from hostrun import FS, ROOT, cc, once, run

TABLES = os.path.join(ROOT, "firmware", "gen", "fx_tables.h")
FXC = os.path.join(ROOT, "firmware", "src", "fx.c")


def table(name):
    m = re.search(r"%s\[\d+\] = \{([^}]*)\}" % name, open(TABLES).read())
    return [int(v) for v in re.findall(r"-?\d+", m.group(1))]


def hz(inc):
    return inc * FS / 2 ** 32


def test_flfo_table_law():
    """0.01 Hz at 0 (period 100 s within 2 %), FX_LFO_INC's top (12 Hz) at 127, strictly rising, each step the same
    ratio (1200^(1/127), 5.7 %) within the Q32 rounding"""
    f, top = table("FX_FLFO_INC"), table("FX_LFO_INC")[127]
    assert len(f) == 128
    assert abs(2 ** 32 / f[0] / FS / 100.0 - 1) <= 0.02, 2 ** 32 / f[0] / FS
    assert f[127] == top and abs(hz(f[127]) - 12.0) < 1e-3
    assert all(b > a for a, b in zip(f, f[1:]))
    r = 1200 ** (1 / 127)
    assert all(abs(b / a / r - 1) < 1.2e-3 for a, b in zip(f, f[1:]))    # (974 -> 1030: 0.05 % rounding at most)


def test_shared_lfo_table_unchanged():
    """FX_LFO_INC (TREM / WAH, chorus, phaser, motor) is still 0.5 x 24^(v / 127) Hz, every entry; fx.c's other
    users still read it, and only the filter reads FX_FLFO_INC (free; SYNC: fx_lfo_sync_inc first)"""
    assert table("FX_LFO_INC") == [int(round(0.5 * 24 ** (v / 127) / FS * 2 ** 32)) for v in range(128)]
    src = open(FXC).read()
    flfo = re.findall(r".*FX_FLFO_INC.*", src)
    assert len(flfo) == 2 and all("fx_lfo_sync_inc ? fx_lfo_sync_inc : FX_FLFO_INC[fx_p[FXP_LFO_RATE]]" in l
                                  for l in flfo), flfo
    assert "FX_LFO_INC[fx_p[FXP_LFO_RATE]]" not in src
    for use in ("FX_LFO_INC[rate]", "FX_LFO_INC[fx_p[FXP_PH_SPEED]] >> 1", "FX_LFO_INC[fx_p[FXP_CP_SPEED]] >> 1"):
        assert use in src, use


@pytest.fixture(scope="module")
def cards():
    exe = once(os.path.join(ROOT, "build", "host", "cards"), lambda exe: subprocess.run(
        ["cc", "-O1", "-w", "-DDINGHY_HOST", "-DAPP_VER=\"dev\"", "-Dmain=host_main",
         "-I" + os.path.join(ROOT, "firmware", "src"), "-I" + os.path.join(ROOT, "firmware", "gen"),
         "-o", exe, os.path.join(ROOT, "tests", "c", "cards.c"), "-lm"], check=True))
    out = subprocess.run([exe], check=True, capture_output=True, text=True).stdout
    d = {}
    for name, v, text, raw in re.findall(r"^card (\S+) (\d+) (\S+) (-?\d+)$", out, re.M):
        d.setdefault(name, {})[int(v)] = (text, int(raw))
    return d


def test_flfo_card_text(cards):
    """the card: hundredths below 1 Hz ("0.01" at 0, "0.50" at 70), as before from 1 Hz on ("1.4" at the default 88,
    "12" at 127), never more than 4 characters; the tremolo's RATE (the same F_HZ format) unchanged: "0.5" at 0"""
    c = cards["LFO_RATE"]
    assert c[0] == ("0.01", 974) and c[70][0] == "0.50" and c[88][0] == "1.4" and c[127][0] == "12", (c[0], c[70], c[88], c[127])
    assert all(len(t) <= 4 for t, _ in c.values())
    assert cards["TW_RATE"][0][0] == "0.5" and cards["TW_RATE"][127][0] == "12"


LFO_ON = [cc(10, 70, 20), cc(11, 74, 64), cc(12, 72, 0), cc(13, 75, 0), cc(14, 78, 0)]   # LP12, the LFO free-running


def unwrapped(r, times):
    ph, acc, last = [], 0, None
    for t in times:
        p = int(r.state(t)["lfoph"])
        if last is not None:
            acc += (p - last) % 2 ** 32
        ph.append(acc)
        last = p
    return ph


def test_flfo_runs_at_the_table_rate():
    """the running LFO (lfoph, the phase fx_filter reads): RATE 0 turns 0.01 Hz (10 s = a tenth of its 100 s period,
    within 2 %), the default 88 1.36 Hz, 127 12 Hz (within 1 %); RATE 0 -> 127 mid-run moves the phase on by at most
    one block at the new rate (no jump)"""
    lines = LFO_ON + [cc(20, 76, 0)]
    t0, t1 = 1000, 11000
    lines += [f"{t} dump" for t in (t0, t1)]
    for v, a in ((88, 12000), (127, 15000)):                   # dense dumps: < a cycle between two at 12 Hz
        lines += [cc(a - 500, 76, v)] + [f"{a + 10 * k} dump" for k in range(201)]
    lines += [f"{19000 + 10 * k} dump" for k in range(3)] + [cc(19025, 76, 127), "19040 dump", "19050 dump"]
    r = run("flfo-rate", [cc(19005, 76, 0)] + lines, 19100)
    d = (int(r.state(t1)["lfoph"]) - int(r.state(t0)["lfoph"])) % 2 ** 32
    f0 = d / 2 ** 32 / ((t1 - t0) / 1000)
    assert abs(1 / f0 / 100.0 - 1) <= 0.02, f"RATE 0: period {1 / f0:.1f} s"
    for v, a in ((88, 12000), (127, 15000)):
        ph = unwrapped(r, [a + 10 * k for k in range(201)])
        f = ph[-1] / 2 ** 32 / 2.0
        assert abs(f / hz(table("FX_FLFO_INC")[v]) - 1) <= 0.01, (v, f)
    blk = 256 * table("FX_FLFO_INC")[127]                       # one 256-frame block at 12 Hz
    step = (int(r.state(19040)["lfoph"]) - int(r.state(19020)["lfoph"])) % 2 ** 32
    assert step <= 4 * blk, (step, blk)                        # 20 ms: < 4 blocks, mostly at 0.01 Hz
