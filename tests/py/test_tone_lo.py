# SPDX-License-Identifier: GPL-3.0-only
"""TONE's lower half on the swung keys (rhodes.c RH_TONE_LO_T, tools/tone_lo.py, params.json tone.lo_points).

Below 64 TONE moves the pickup away from the pole axis. On the swung keys the rest offset sits near the 2nd harmonic's
null at the swing, and the whole half passed it: H2 rose again and TONE 0 played about as bright as TONE 127 (C4 v100,
STAGE 77: H2 re H1 -8.1 at 0, -18.7 at 64, -9.5 at 127). Each key now takes the share of the half that ends at its
null, so turning TONE down never brightens the note. Measured as tools/tone_lo.py and test_every_control's TONE
case do (v100, H2 re H1 over 0.25 .. 1.0 s, effects off, the voicing at its defaults): on STAGE 77, SUITCASE and BELL
DYNO, keys across the swung range, H2 at TONE 0 at most 1 dB over TONE 64's (before: up to +13 dB at C4)."""
import os
import sys

import numpy as np
import pytest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "tools"))
import tone_lo  # noqa: E402
from hostrun import FS, run  # noqa: E402

KEYS = (40, 53, 57, 60, 64, 72)
TOL = 1.0


def h2(ty, key, tone):
    ev = tone_lo.CLEAN + [f"25 midi 0xB0 80 {ty * 32}", f"30 midi 0xB0 28 {tone}", f"200 midi 0x90 {key} 100",
                          f"1500 midi 0x80 {key} 0"]
    r = run(f"tonelo-{ty}-{key}-{tone}", ev, 1100)
    x = r.L[int(0.25 * FS):int(1.0 * FS)]
    X = np.abs(np.fft.rfft(x * np.hanning(len(x)))) ** 2
    f = np.fft.rfftfreq(len(x), 1 / FS)
    f0 = 440 * 2 ** ((key - 69) / 12)
    h = [10 * np.log10(X[(f > f0 * k * 0.97) & (f < f0 * k * 1.03)].max() + 1e-9) for k in (1, 2)]
    return h[1] - h[0]


@pytest.mark.parametrize("ty", tone_lo.TYPES, ids=["ST77", "SUIT", "DYNO"])
def test_lower_half_never_brighter(ty):
    bad = []
    for k in KEYS:
        a, b = h2(ty, k, 0), h2(ty, k, 64)
        if a > b + TOL:
            bad.append(f"key {k}: H2 {a:+.1f} at TONE 0, {b:+.1f} at 64")
    assert not bad, "; ".join(bad)
