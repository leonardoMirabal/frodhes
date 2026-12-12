# SPDX-License-Identifier: GPL-3.0-only
"""NOISE sets the key-up noise (#72, 0.9.18). 0.9.5 capped the key-up thump under the note it ends (rhodes.c rh_thump,
bars.c bar_thump; test_release_never_louder.py) with min(the knob's force, 0.05 of the force left): the cap won from
NOISE 8 up, so every NOISE from 8 to 127 gave the same key-up noise (-66 dBFS for C4 v100 let go after 1.5 s) and the
knob did nothing. Now the force is KN_KEYUP[NOISE] / KN_KEYUP_B[NOISE] of the force left (tools/gen_fx_tables.py).
0.9.18's 127 (6 dB over 48) was still too soft to hear (#72 follow-up); from 0.9.19 the knock grows above 48 to a
level heard as part of the note's ending at 127: 25 dB over 48 on the Rhodes (0.9 of the force left), 36 dB on the
bars (1.26), 7 .. 9 dB under the note on the Rhodes, 5 on WHURLI, 4 on VIBES (C4 / C5 v100 let go after 1.5 s).

Each TYPE with a damper (MARIMBA has none: no key-up noise), engine alone (CC 119 RAW), C4 / C5 let go after 1.5 s:
the noise the key-up adds (the render at NOISE n minus the one at NOISE 0, 100 ms from the key-up) rises with NOISE,
at least STEP_DB from each NOISE to the next in NOISES; at 127 at least LOUD_DB over 48 (audible: 0.9.18 gave 6) and
at least UNDER_DB under the note (the RMS of the 50 ms before the key-up). (NOISE 48, the default, and below keep the
0.9.17 force: Gate R's renders at 48 are unchanged.)"""
import os
import sys

import numpy as np
import pytest

sys.path.insert(0, os.path.dirname(__file__))
from hostrun import FS, run  # noqa: E402

TYPES = [("STAGE77", "80", 0), ("SUITCASE", "80", 32), ("FELT", "80", 64), ("DYNO", "80", 96),
         ("WHURLI", "80", 115), ("VIBES", "79", 0)]
NOISES = (0, 16, 48, 96, 127)
STEP_DB = 3.0
LOUD_DB = 18.0                                  # 127 over 48 (measured: 25.0 .. 25.2 Rhodes and WHURLI, 35.7 VIBES)
UNDER_DB = 3.0                                  # 127 under the note (measured: 6.9 .. 8.8 Rhodes, 5.2 WHURLI, 4.1 VIBES)
T_ON, T_UP = 300, 1800


def keyup_noise(ty, noise):
    name, ccn, ccv = ty
    key = 72 if ccn == "79" else 60
    ev = ["40 midi 0xB0 119 127", f"42 midi 0xB0 {ccn} {ccv}", f"44 midi 0xB0 104 {noise}"]
    if ccn == "79":
        ev.append("46 midi 0xB0 47 0")          # VIBES's motor off
    ev += [f"{T_ON} midi 0x90 {key} 100", f"{T_UP} midi 0x80 {key} 64"]
    r = run(f"nk-{name}-{noise}", ev, T_UP + 600)
    return (r.L.astype(float) + r.R.astype(float)) / 2.0


@pytest.mark.parametrize("ty", TYPES, ids=[t[0] for t in TYPES])
def test_noise_sets_the_key_up_noise(ty):
    x = {n: keyup_noise(ty, n) for n in NOISES}
    i = int(T_UP * FS / 1000) - FS // 100          # (the key-up reaches the engine at its block's start)
    seg = slice(i, i + FS // 10)
    lvl = {n: 20 * np.log10(np.sqrt(np.mean((x[n][seg] - x[0][seg]) ** 2)) / 32768 + 1e-12) for n in NOISES[1:]}
    steps = [lvl[b] - lvl[a] for a, b in zip(NOISES[1:], NOISES[2:])]
    assert all(s >= STEP_DB for s in steps), f"{ty[0]}: key-up noise by NOISE {lvl} (steps {steps})"
    note = 20 * np.log10(np.sqrt(np.mean(x[0][i - FS // 20:i] ** 2)) / 32768 + 1e-12)
    assert lvl[127] - lvl[48] >= LOUD_DB, f"{ty[0]}: NOISE 127's key-up knock {lvl[127] - lvl[48]:.1f} dB over 48's"
    assert note - lvl[127] >= UNDER_DB, f"{ty[0]}: NOISE 127's key-up knock {note - lvl[127]:.1f} dB under the note"
