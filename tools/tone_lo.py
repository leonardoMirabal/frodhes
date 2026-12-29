#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""TONE's lower half per TYPE and key (params.json tone.lo_points -> gen_rhodes RH_TONE_LO_T, rhodes.c rh_note_on).

TONE below 64 moves the pickup away from the pole axis, by up to 0.5 gap at TONE 0. On the swung keys (the low and
middle registers, voicing.swing_db_points) the rest offset sits near the 2nd harmonic's null at the swing: the way
out passes the null and H2 rises again, so TONE 0 played about as bright as TONE 127 (C4 v100, STAGE 77: H2 re H1 -8.1
at 0, -18.7 at 64, -9.5 at 127). Here, per TYPE and key, the host engine without the table (-DRH_NO_TONE_LO), a v100
note, H2 re H1 over 0.25 .. 1.0 s at TONE 0, 4 .. 64 (tests/py/test_every_control.py's TONE measure): where H2 has its
least inside the lower half (STAGE 77, SUITCASE, BELL DYNO, keys 33..89), the half is scaled so TONE 0 lands there
(the key's roundest; at least 1/32 of it). Where H2 falls all the way to TONE 0 or to 64 the key keeps the whole
half. Physics on the host only: nothing reads recordings.

  tools/tone_lo.py              measure and print (build/tone_lo/tone_lo.json)
  tools/tone_lo.py --write      ... and write tone.lo_points (then tools/gen_rhodes.py)
"""
import json
import os
import subprocess
import sys
from multiprocessing import get_context

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(ROOT, "tests", "py"))
import hostrun  # noqa: E402

OUT = os.path.join(ROOT, "build", "tone_lo")
BIN = os.path.join(OUT, "frodhes_nolo")
TONES = tuple(range(0, 65, 4))
KEYS = tuple(range(33, 90, 2))                   # the swung keys from the -0.75 family up (keys 21-32, the 1/16" family
TYPES = (0, 1, 3)                                # at -0.9 gap since 2026-12-28, inside the null, keep the whole half: H2
                                                 # falls all the way to TONE 0, STAGE 77 key 29 +3.2 dB at 64, -10.3 at
                                                 # 0; at -2.0 their nulls sat at the middle itself,
                                                 # DYNO's from just under to just over it key to key); EARLY FELT keeps
                                                 # it too: its null lies over the middle from key 55 up (TONE 127's H2
                                                 # side), so its range reads between TONE 0 and 127 as it is
FLOOR = 1 / 32                                   # (1/8 held SUITCASE key 65 past its null at TONE 62: H2 4 dB
                                                 # over TONE 64's at 0)
CLEAN = ["20 midi 0xB0 81 0", "21 midi 0xB0 91 0", "21 midi 0xB0 70 0", "22 midi 0xB0 106 0", "22 midi 0xB0 107 0",
         "22 midi 0xB0 113 0", "22 midi 0xB0 112 56", "22 midi 0xB0 108 40", "22 midi 0xB0 109 50",
         "22 midi 0xB0 28 64", "22 midi 0xB0 29 64", "22 midi 0xB0 30 64", "22 midi 0xB0 31 64",
         "22 midi 0xB0 102 64", "22 midi 0xB0 103 64", "22 midi 0xB0 104 48", "22 midi 0xB0 105 0",
         "22 midi 0xB0 110 52"]                         # test_every_control's CLEAN: effects off, voicing at default


def build():
    os.makedirs(OUT, exist_ok=True)
    subprocess.run(["cc", "-O2", "-w", "-DDINGHY_HOST", '-DAPP_VER="dev"', "-DRH_NO_TONE_LO",
                    "-I" + os.path.join(ROOT, "firmware", "src"), "-I" + os.path.join(ROOT, "firmware", "gen"),
                    "-o", BIN, os.path.join(ROOT, "firmware", "src", "frodhes.c"), "-lm"], check=True)


def h2(job):
    ty, key, tone = job
    hostrun._built[BIN] = True
    ev = CLEAN + [f"25 midi 0xB0 80 {ty * 32}", f"30 midi 0xB0 28 {tone}", f"200 midi 0x90 {key} 100",
                  f"1500 midi 0x80 {key} 0"]
    r = hostrun.run(f"tlo-{ty}-{key}-{tone}", ev, 1100, binary=BIN)
    x = r.L[int(0.25 * hostrun.FS):int(1.0 * hostrun.FS)]
    X = np.abs(np.fft.rfft(x * np.hanning(len(x)))) ** 2
    f = np.fft.rfftfreq(len(x), 1 / hostrun.FS)
    f0 = 440 * 2 ** ((key - 69) / 12)
    h = [10 * np.log10(X[(f > f0 * k * 0.97) & (f < f0 * k * 1.03)].max() + 1e-9) for k in (1, 2)]
    return job, h[1] - h[0]


def share(row):
    """the lower half's share for one key: H2 (dB) at TONES"""
    i = int(np.argmin(row))
    if i == 0 or i == len(TONES) - 1:
        return 1.0
    a = 10 ** (np.asarray(row) / 20)                   # the null in linear amplitude (a V): the side the
    t = TONES[i] + (TONES[1] - TONES[0]) * 0.5 * (a[i - 1] - a[i + 1]) / max(a[i - 1], a[i + 1])   # neighbours lean
    return float(max(FLOOR, min(1.0, (64 - t) / 64)))


def main():
    build()
    jobs = [(ty, k, t) for ty in TYPES for k in KEYS for t in TONES]
    with get_context("fork").Pool(2) as p:
        R = dict(p.map(h2, jobs))
    res = {}
    for ty in TYPES:
        rows = {k: [R[(ty, k, t)] for t in TONES] for k in KEYS}
        sh = [share(rows[k]) for k in KEYS]
        res[str(ty)] = {"keys": KEYS, "share": sh, "h2": rows}
        print(f"TYPE {ty}: " + " ".join(f"{k}:{s:.2f}" for k, s in zip(KEYS, sh)))
    json.dump(res, open(os.path.join(OUT, "tone_lo.json"), "w"), indent=1)
    if "--write" in sys.argv[1:]:
        pj = os.path.join(ROOT, "docs", "model", "data", "params.json")
        s = open(pj).read()                            # (the file's own layout: one line, in the tone block)
        lo = json.dumps({t: [[21, 1.0], [KEYS[0] - 1, 1.0]] + [[k, round(v, 3)] for k, v in zip(KEYS, res[t]["share"])]
                         for t in res})
        i = s.index('\n "tone": {')
        j = s.index("\n }", i)
        blk = s[i:j]
        if '\n  "lo_points": ' in blk:
            blk = blk[:blk.index(',\n  "lo_points": ')]
        s = s[:i] + blk + ',\n  "lo_points": ' + lo + s[j:]
        json.loads(s)
        open(pj, "w").write(s)
        print("wrote tone.lo_points")


if __name__ == "__main__":
    main()
