#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""noise_keyup, NOISE on the FM-1 (#72, 0.9.18): turning NOISE up makes the key-up knock louder.

    tools/hil_noise_keyup.py [--rate 48000|44100] [--jack-dev M6] [--jack-ch 5] [--lock-wait S]
    tools/hil_noise_keyup.py --self-test     the analysis on synthetic audio (also tests/py/test_hil_noise_keyup.py)

The stimulus (USB-MIDI, every take from every parameter's default): STAGE 77, C4 v100 held 1.5 s, then the key-up, at
NOISE 0 (twice: the repeat shows how well two takes cancel), 16, 48 and 127 (CC 104). Recorded on USB (the exact
digital path) through hil_crackle.Device, under build/hil/DEVICE.lockdir.

The knock at each NOISE is measured two ways in the 70 ms from 5 ms before the key-up: the take minus the NOISE 0
take (aligned on the note's onset), and the take's level above 1.5 kHz (the knock is broadband, the C4 note 1.5 s on
has little there). The rule: on one of the two ways, the knock rises >= STEP_DB from each NOISE to the next (16, 48,
127). Until 0.9.17 NOISE 16..127 gave the same knock (the host test: tests/py/test_noise_keyoff.py)."""
import argparse
import json
import os
import sys
import time

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hil_crackle as HC  # noqa: E402
from hil_scan import type_cc  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "build", "hil", "noise_keyup")
NOISES = (0, 16, 48, 127)
STEP_DB = 3.0
LEAD, HOLD, TAIL = 0.3, 1.5, 0.8          # s
KEY, VEL = 60, 100
PRE, LEN = 0.005, 0.070                   # s: the knock's window, from PRE before the key-up
HP_HZ = 1500.0


def _db(v):
    return float(20 * np.log10(max(float(v), 1e-9) / 32768.0))


def highpass_rms(x, fs, hz=HP_HZ):
    s = np.fft.rfft(x * np.hanning(len(x)))
    s[np.fft.rfftfreq(len(x), 1 / fs) < hz] = 0
    return float(np.sqrt(np.mean(np.fft.irfft(s, len(x)) ** 2)))


def knock(x, x0, fs, on, on0, t_up):
    """(the take minus the NOISE 0 take, the take above HP_HZ) RMS in the window; on / on0: their note onsets (s)"""
    i, i0, n = int((on + t_up - PRE) * fs), int((on0 + t_up - PRE) * fs), int(LEN * fs)
    a, b = x[i:i + n], x0[i0:i0 + n]
    return float(np.sqrt(np.mean((a - b) ** 2))), highpass_rms(a, fs)


def judge(levels):
    """levels: {noise: (sub dB, hp dB)}: ok when one way rises >= STEP_DB at every step"""
    ns = [n for n in NOISES if n]
    ways = {}
    for k, way in enumerate(("sub", "hp")):
        steps = [levels[b][k] - levels[a][k] for a, b in zip(ns, ns[1:])]
        ways[way] = dict(steps=[round(s, 1) for s in steps], ok=all(s >= STEP_DB for s in steps))
    return ways, any(w["ok"] for w in ways.values())


def onset(x, fs):
    e = np.abs(x)
    return float(np.argmax(e > 0.05 * e.max()) / fs)


def synth(noise, fs=48000, seed=0):
    """a C4 tone, its key-up at LEAD + HOLD, and a knock that grows with NOISE (0: none)"""
    t = np.arange(int((LEAD + HOLD + TAIL) * fs)) / fs
    on = t >= LEAD
    x = np.where(on, 8000 * np.sin(2 * np.pi * 261.6 * (t - LEAD)) * np.exp(-(t - LEAD) * 0.8), 0.0)
    up = int((LEAD + HOLD) * fs)
    x[up:] *= np.exp(-np.arange(len(x) - up) / fs * 30)
    if noise:
        k = np.random.default_rng(seed).standard_normal(int(0.03 * fs)) * np.exp(-np.arange(int(0.03 * fs)) / fs * 100)
        x[up:up + len(k)] += k * 40 * 10 ** (noise / 127 * 30 / 20)
    return x


def analyse(takes, fs):
    """takes: {noise or "0b": mono LSB}: (levels, the repeat's residual dB, ways, ok)"""
    on0 = onset(takes[0], fs)
    lv = {}
    for n in NOISES[1:]:
        s, h = knock(takes[n], takes[0], fs, onset(takes[n], fs), on0, HOLD)
        lv[n] = (_db(s), _db(h))
    rep = _db(knock(takes["0b"], takes[0], fs, onset(takes["0b"], fs), on0, HOLD)[0]) if "0b" in takes else None
    ways, ok = judge(lv)
    return lv, rep, ways, ok


def self_test(log=print):
    fs = 48000
    t = {n: synth(n, fs) for n in NOISES}
    t["0b"] = synth(0, fs)
    lv, rep, ways, ok = analyse(t, fs)
    flat = {n: synth(16, fs) for n in NOISES[1:]}               # 0.9.17: the same knock at every NOISE
    flat[0], flat["0b"] = t[0], t["0b"]
    _, _, _, ok_flat = analyse(flat, fs)
    log(f"  rising knock: {ways} -> {'ok' if ok else 'FAIL'}; the flat one -> {'FAIL' if not ok_flat else 'ok'}")
    return ok and not ok_flat


def run(a, log=print):
    import lock
    os.makedirs(OUT, exist_ok=True)
    ev = [(LEAD, "on", KEY, VEL), (LEAD + HOLD, "off", KEY, 0)]
    takes, rig = {}, []
    with lock.Lock("DEVICE", who="hil_noise_keyup", why="noise_keyup", wait_s=a.lock_wait):
        dev = HC.Device(a.rate, False, a.jack_dev, a.jack_ch, poll=False)
        try:
            for name, nz in [(n, n) for n in NOISES] + [("0b", 0)]:
                u, _, _, r = dev.take(HC.engine_ccs("rhodes", dict(TYPE=type_cc(0), NOISE=nz)), ev, LEAD + HOLD + TAIL)
                rig += [f"NOISE {name}: {x}" for x in r]
                takes[name] = u.astype(float).mean(axis=1)
                np.save(os.path.join(OUT, f"noise-{name}.npy"), takes[name].astype(np.float32))
                log(f"  NOISE {name}: recorded")
        finally:
            dev.cap.close()
    lv, rep, ways, ok = analyse(takes, a.rate)
    return dict(levels={str(n): [round(s, 1), round(h, 1)] for n, (s, h) in lv.items()},
                repeat_residual_db=None if rep is None else round(rep, 1), ways=ways, rig=rig, ok=ok and not rig)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--rate", type=int, default=48000, choices=(44100, 48000))
    ap.add_argument("--jack-dev", default="M6")
    ap.add_argument("--jack-ch", type=int, default=int(os.environ.get("FM1_JACK_CH", "5")))
    ap.add_argument("--lock-wait", type=float, default=600.0)
    ap.add_argument("--self-test", action="store_true")
    a = ap.parse_args(argv)
    ok = self_test(log=(print if a.self_test else (lambda *_: None)))
    if a.self_test or not ok:
        print("self-test: " + ("PASS" if ok else "FAIL (the analysis is not proven: no device run)"))
        return 0 if ok else 1
    t0 = time.monotonic()
    rep = run(a)
    rep["seconds"] = round(time.monotonic() - t0, 1)
    print("NOISE  knock (take - NOISE 0)  knock > 1.5 kHz")
    for n, (s, h) in rep["levels"].items():
        print(f"{n:>5}  {s:8.1f} dBFS            {h:8.1f} dBFS")
    print(f"NOISE 0 repeat residual {rep['repeat_residual_db']} dBFS; steps {rep['ways']}; rig {rep['rig'] or 'ok'}")
    print("noise_keyup: " + ("PASS" if rep["ok"] else "FAIL"))
    json.dump(rep, open(os.path.join(OUT, "report.json"), "w"), indent=1)
    return 0 if rep["ok"] else 1


if __name__ == "__main__":
    sys.exit(main())
