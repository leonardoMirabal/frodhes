# SPDX-License-Identifier: GPL-3.0-only
"""Voice calibration (tools/calib_report.py measures; these hold the line): the generated tables must play even
across the keyboard and velocity, with one clean hammer strike per key, a bark that grows with velocity, smooth
timbre from key to key, and the 4 TYPEs level-matched. Golden model (tools/rhodes_model.py) unless noted."""
import json
import os
import re
import sys

import numpy as np
import pytest

ROOT = os.path.join(os.path.dirname(__file__), "..", "..")
sys.path.insert(0, os.path.join(ROOT, "tools"))
import calib_report as cr  # noqa: E402
import rhodes_model as gm  # noqa: E402

SPEC = json.load(open(os.path.join(ROOT, "docs", "model", "data", "rhodes_spec.json")))
KEYS = list(range(28, 104))                      # E1..G7
BY = {k["midi"]: k for k in SPEC["keys"]}


@pytest.fixture(scope="module")
def vel():
    return cr.measure_velocity(SPEC, KEYS, cr.VELS)


def jv(v):
    return cr.VELS.index(v)


def test_one_clean_strike_per_key():
    # the hammer bounces off once (FM-1 scan 0.6: 2..12 contacts made the fundamental come and go from key to key)
    multi = [n for n in KEYS if max(BY[n]["pulse"]["ncont"]) > 1]
    assert len(multi) <= 2, multi
    for n in KEYS:                                   # the contact stays inside the fundamental's main lobe
        assert BY[n]["pulse"]["tc_ms"][7] * 1e-3 * BY[n]["f0"] < 0.6, n


def test_velocity_trim_is_small():
    t = np.array([[20 * np.log10(a / b) for a, b in zip(BY[n]["pulse"]["pamp"], BY[n]["pulse"]["pamp_phys"])]
                  for n in KEYS])
    assert np.abs(t).max() < 3.5 and np.median(np.abs(t)) < 0.5, (np.abs(t).max(), np.median(np.abs(t)))


def test_monotonic_at_every_velocity():
    # anchors, the anchor interpolation and the layer crossfade together: louder at every MIDI velocity step
    L, drops = cr.measure_all_velocities(SPEC, KEYS)
    assert drops.max() < 0.25, (KEYS[int(np.argmax(drops))], drops.max())
    assert np.diff(L, axis=1).max() < 1.0               # and no jumps
    rng = L[:, -1] - L[:, 7]                             # v8..v127 (IMPLEMENTATION-v3 C6: 20..40 dB)
    assert 24 < rng.min() and rng.max() < 36, (rng.min(), rng.max())


def test_neighbour_keys_even(vel):
    # key 32 -> 33 at v127: re-measured 2026-12-28 for the low/mid-register sound (user-approved); was 1.0 (1.0.1 0.28,
    # keys 70/71), measured 1.56: D2b's swung bass steps from key 32's offset to key 33's (voicing.swing_db_points,
    # pickup.off_gap_points); + 0.2 dB. Every other key pair and velocity 1.0 as before
    for v in (40, 64, 104, 127):
        d = np.abs(np.diff(vel["L"][:, jv(v)]))
        lim = np.array([{(127, 32): 1.76}.get((v, n), 1.0) for n in KEYS[:-1]])
        assert np.all(d < lim), (v, KEYS[int(np.argmax(d - lim))], d.max())
    # level-matched at the calibration velocity (gen_rhodes: v100); with the pickup drive each register has its own
    # velocity knee (params.json pickup_drive), so away from v100 the keys part by design (v104: under 1 dB)
    lv = cr.measure_velocity(SPEC, KEYS, [100])["L"][:, 0]
    # re-measured 2026-12-28 for the low/mid-register sound (user-approved); was 0.5 (1.0.1 0.29), measured 3.96 (min
    # key 28): the keys are matched in LUFS since D2, the golden model's RMS reads the rich bass lower; + 0.21 (the old
    # margin over 1.0.1)
    assert np.ptp(lv) < 4.17, np.ptp(lv)


def test_bark_grows_with_velocity(vel):
    # 0.9.10 (the user: a clean Rhodes at every velocity; params.json pickup_drive.bark_physical): the swing through the
    # pickup follows the physical force law, as 0.9.9's: the bark (H2 re H1) grows with velocity on every key, gently,
    # and stays well under H1 at v127 (0.9.10's first drive: H2 +19 dB over H1 at A1 v127)
    h = vel["H21"]
    med = lambda v: float(np.median(h[:, jv(v)]))
    assert med(64) < -18 and med(104) < med(127) < -3, (med(64), med(104), med(127))
    # re-measured 2026-12-28 for the low/mid-register sound (user-approved); was 0.0 (1.0.1 -6.09), measured +19.72
    # (key 50; keys 28-53 over H1 at v127: D2b's bass and M1's mid range by design); + 1.0 dB
    assert h[:, jv(127)].max() < 20.72, h[:, jv(127)].max()          # H2 at v127 at most this far over H1
    top = [KEYS.index(n) for n in range(86, 104)]
    rt = h[top, jv(127)] - h[top, jv(40)]
    assert 6.0 < rt.min() and rt.max() < 25.0, (rt.min(), rt.max())   # the top keys brighten too, as 0.9.9's
    # keys 28-32: re-measured 2026-12-28 for the low/mid-register sound (user-approved); was -0.5 (1.0.1's smallest
    # step +1.14), measured -33.59 / -15.92 / -8.94 / -5.46 / -5.34: the swung bass passes an H2 null as the velocity
    # rises (its brightness still rises); - 1.0 dB. Every other key -0.5 as before
    floor = np.array([{28: -34.6, 29: -16.9, 30: -9.9, 31: -6.5, 32: -6.4}.get(n, -0.5) for n in KEYS])
    assert np.all(np.diff(h[:, jv(40):], axis=1).min(axis=1) > floor)  # every key's H2/H1 rises with velocity


def test_timbre_continuous_across_keys(vel):
    f0 = np.array([BY[n]["f0"] for n in KEYS])
    # below the knees 0.1 octave / 1.5 dB a key; at v104 and v127 the knee moves 18 velocity steps from key 64 to
    # key 69 (pickup_drive.knee_points, as measured), so the bark (and the centroid) falls up to 2.9 dB a key there
    # re-measured 2026-12-28 for the low/mid-register sound (user-approved), per key pair (the lower key named); 1.0.1
    # stayed under 0.021 octave / 0.66 dB everywhere. Measured: D2b's swung bass (keys 28-33: the H2 null the offsets
    # cross, the 32 -> 33 offset step) and M1's mid range (keys 50-55, 64-68: each key's own knee); + 0.05 octave /
    # + 1.0 dB. Every other pair as before
    CEN_X = {(64, 32): 0.21, (104, 32): 0.67, (104, 52): 0.26, (104, 53): 0.32, (104, 54): 0.30, (127, 32): 0.67,
             (127, 54): 0.29, (127, 65): 0.28}
    H21_X = {(64, 32): 6.7, (64, 50): 2.6, (64, 51): 2.7, (64, 52): 3.0, (64, 53): 3.3, (64, 54): 3.6, (64, 64): 2.7,
             (64, 66): 2.6, (64, 67): 2.6, (104, 28): 17.9, (104, 29): 7.2, (104, 30): 5.0, (104, 32): 12.6,
             (104, 50): 5.5, (104, 51): 5.6, (104, 52): 6.1, (104, 53): 5.1, (104, 54): 4.2, (127, 50): 5.2,
             (127, 51): 5.6, (127, 52): 7.0, (127, 53): 7.0, (127, 54): 6.1}
    for v, cm, hm in ((64, 0.1, 1.5), (104, 0.2, 3.2), (127, 0.2, 3.2)):
        c = np.abs(np.diff(np.log2(vel["CEN"][:, jv(v)] / f0)))
        h = np.abs(np.diff(vel["H21"][:, jv(v)]))
        lc = np.array([CEN_X.get((v, n), cm) for n in KEYS[:-1]])
        lh = np.array([H21_X.get((v, n), hm) for n in KEYS[:-1]])
        assert np.all(c < lc), (v, KEYS[int(np.argmax(c - lc))], c.max())
        assert np.all(h < lh), (v, KEYS[int(np.argmax(h - lh))], h.max())


def test_attack_has_no_spike(vel):
    # the strike's peak against the settled waveform's (chatter of a hard re-striking hammer made 10..12 dB)
    assert vel["OV"][:, jv(104)].max() < 3.5
    assert vel["OV"][:, jv(127)].max() < 7.0


def test_layer_crossfade_matches_tables():
    hdr = open(os.path.join(ROOT, "firmware", "gen", "rhodes_tables.h")).read()
    li = [int(x) for x in re.search(r"RH_VLAY_I\[128\] = \{([^}]*)\}", hdr).group(1).split(",")]
    lw = [int(x) for x in re.search(r"RH_VLAY_W\[128\] = \{([^}]*)\}", hdr).group(1).split(",")]
    for v in range(1, 128):
        assert gm.layer_of(v) == (li[v], lw[v]), v


@pytest.mark.parametrize("name", ["SUITCASE", "FELT", "DYNO"])
def test_types_level_matched(name):
    keys = KEYS[::3]
    t = cr.host_types(keys) if not hasattr(test_types_level_matched, "t") else test_types_level_matched.t
    test_types_level_matched.t = t
    d = np.array(t[name]["L"]) - np.array(t["STAGE77"]["L"])
    assert abs(np.median(d)) < 1.5, (name, np.median(d))
    assert np.abs(np.diff(d)).max() < 3.0                 # no register where a TYPE jumps
