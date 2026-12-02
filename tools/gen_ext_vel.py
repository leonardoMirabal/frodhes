#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""External MIDI velocity, even in loudness (0.9.17): firmware/src/ext_vel.h from the host's own levels.

    gen_ext_vel.py [--write]     measure each TYPE's level at velocity 1..127 (raw), print, --write the tables
    gen_ext_vel.py --check       measure the external response (through ext_vel.h): every TYPE's dB per step

Each TYPE's level (the first 200 ms's RMS of F3, C4 and C5, the VIBES motor off) is normalised to its own span (0 at
v1, 1 at v127) and averaged: one table a TYPE (ext_vel.h EXT_VEL[TYPE]), monotone, in Q16; frodhes.c fr_ext_vel plays
MIDI velocity v at the engine velocity whose level is nearest (v - 1) / 126 of the span: equal dB steps from v1 to
v127 on every TYPE. --check measures C4 raw and through the tables: it fails (exit 1) when a TYPE's level is further
than --tol dB from the straight line from its v1 to its v127 (the engine's strike-to-strike spread is ~0.3 dB)."""
import argparse, os, subprocess, sys, wave
import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HOST = os.path.join(ROOT, "build", "host", "frodhes")
OUT = os.path.join(ROOT, "build", "ext_vel")
TYPES = [("STAGE", 80, 10), ("SUITCASE", 80, 38), ("FELT", 80, 64), ("DYNO", 80, 90), ("VIBES", 79, 40),
         ("MARIMBA", 79, 110), ("WHURLI", 80, 115)]   # in TYPE order (params.c N_TYPE_LONG)
KEYS = (53, 60, 72)
STEP = 700


def levels(name, cc, val, key, curve):
    """the level (dB) of key at velocity 1..127 on TYPE (cc, val); curve: through ext_vel (FRODHES_EXTCURVE)"""
    t, lines, on = 300, [f"100 midi 0xB0 {cc} {val}", "150 midi 0xB0 47 0"], []
    for v in range(1, 128):
        lines += [f"{t} midi 0x90 {key} {v}", f"{t + 350} midi 0x80 {key} 0"]
        on.append(t)
        t += STEP
    lines.append(f"{t} end")
    base = os.path.join(OUT, f"{name}_{key}_{'c' if curve else 'r'}")
    open(base + ".txt", "w").write("\n".join(lines) + "\n")
    env = dict(os.environ)
    env.pop("FRODHES_EXTCURVE", None)
    if curve:
        env["FRODHES_EXTCURVE"] = "1"
    subprocess.run([HOST, base, base + ".txt"], capture_output=True, env=env, check=True)
    w = wave.open(base + ".wav")
    sr, ch = w.getframerate(), w.getnchannels()
    x = np.frombuffer(w.readframes(w.getnframes()), np.int16).reshape(-1, ch)[:, 0].astype(float) / 32768
    out = []
    for t0 in on:
        seg = x[int(t0 * sr / 1000):int(t0 * sr / 1000) + int(0.4 * sr)]
        i = int(np.argmax(np.abs(seg) > 1e-4))
        out.append(20 * np.log10(np.sqrt(np.mean(seg[i:i + int(0.2 * sr)] ** 2)) + 1e-12))
    return np.array(out)


def shape(curves):
    """the curves normalised to their spans, averaged, monotone, Q16"""
    s = np.mean([(c - c[0]) / (c[-1] - c[0]) for c in curves], axis=0)
    s = np.maximum.accumulate(np.clip(s, 0, 1))
    q = np.round(s * 65534).astype(int)                 # (only v127 at the top: it plays the loudest)
    q[0], q[-1] = 0, 65535
    return q


def write(tabs):
    p = os.path.join(ROOT, "firmware", "src", "ext_vel.h")
    with open(p, "w") as f:
        f.write("/* SPDX-License-Identifier: GPL-3.0-only\n * Copyright (C) 2026 Leo Mirabal */\n")
        f.write("/* External MIDI velocity, even in loudness (tools/gen_ext_vel.py --write; do not edit): each TYPE's level at\n"
                " * velocity 1..127 (the host's, raw, F3 / C4 / C5 averaged), normalised to its span, Q16 (0 at v1, 65535 at\n"
                " * v127), monotone. frodhes.c fr_ext_vel: MIDI velocity v plays the velocity whose level is nearest (v - 1) / 126 */\n")
        f.write("#pragma once\n#include <stdint.h>\n")
        f.write(f"static const uint16_t EXT_VEL[{len(tabs)}][127] = {{\n")
        for (name, _, _), q in zip(TYPES, tabs):
            f.write(f"    {{   /* {name} */\n")
            for i in range(0, 127, 12):
                f.write("        " + ", ".join(str(v) for v in q[i:i + 12]) + ",\n")
            f.write("    },\n")
        f.write("};\n")
    print("wrote", p)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--write", action="store_true")
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--tol", type=float, default=0.8)
    a = ap.parse_args()
    os.makedirs(OUT, exist_ok=True)
    if a.check:
        bad = 0
        for name, cc, val in TYPES:
            raw, ext = levels(name, cc, val, 60, False), levels(name, cc, val, 60, True)
            off = lambda c: np.abs(c - np.linspace(c[0], c[-1], 127)).max()
            bad += off(ext) > a.tol
            print(f"{name:9s} span {ext[-1] - ext[0]:5.1f} dB  off the straight line: raw {off(raw):5.2f} dB, "
                  f"MIDI in {off(ext):5.2f} dB", flush=True)
        print("PASS" if not bad else "FAIL")
        return 1 if bad else 0
    tabs = []
    for name, cc, val in TYPES:
        cs = [levels(name, cc, val, k, False) for k in KEYS]
        tabs.append(shape(cs))
        print(f"{name:9s} span {np.mean([c[-1] - c[0] for c in cs]):5.1f} dB  "
              + " ".join(f"{tabs[-1][i] / 65535:.2f}" for i in range(0, 127, 8)), flush=True)
    if a.write:
        write(tabs)
    return 0


if __name__ == "__main__":
    sys.exit(main())
