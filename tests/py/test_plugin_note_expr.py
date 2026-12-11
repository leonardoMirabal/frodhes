# SPDX-License-Identifier: GPL-3.0-only
"""Pitch bend and pressure through the Audio Unit. clap-wrapper's Audio Unit (the plugin prefers the CLAP note dialect)
hands MIDI pitch bend to the plugin as a channel-wide TUNING note expression and pressure as PRESSURE expressions; the
plugin turns them back into that MIDI (plugin/src/frodhes_clap.c note_expr), so a bend sounds in an AU host as in a
CLAP or VST3 one.
  - headless: the same script through the CLAP with bend / pressure as MIDI and as those note expressions
    (plugin/tests/clap_render.c --dialect expr) renders the same bytes, and the bend is heard (without it the render
    differs);
  - Apple's AU host (AVAudioEngine, tools/plugin_au_render.swift, the build's Frodhes.component registered for the
    process only): the script's MIDI renders sample for sample as the CLAP render (after the AU's pre-roll).
macOS with a built plugin (make plugin; FRP_BUILD names another build); skipped elsewhere."""
import math
import os
import shutil
import subprocess
import sys
import wave

import numpy as np
import pytest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
BUILD = os.path.join(ROOT, os.environ.get("FRP_BUILD", "build/plugin"))
RENDER = os.path.join(BUILD, "frp_clap_render")
CLAP = os.path.join(BUILD, "bundles", "Frodhes.clap")
AU = os.path.join(BUILD, "bundles", "Frodhes.component")
HAVE = sys.platform == "darwin" and os.path.exists(RENDER) and os.path.exists(CLAP)


def script(path, bend=True):
    """a chord held, a bend sweep down and up (both ends, the centre), channel and poly pressure over it"""
    ev = [(50, 0x90, k, 100) for k in (48, 60, 64, 67)]
    if bend:
        t = 300
        for v in list(range(8192, -1, -512)) + [0] + list(range(0, 16384, 512)) + [16383, 8192]:
            v = min(v, 16383)
            ev.append((t, 0xE0, v & 127, v >> 7))
            t += 20
    for i, p in enumerate((0, 40, 90, 127, 64, 0)):
        ev.append((2000 + 40 * i, 0xD0, p, 0))
        ev.append((2010 + 40 * i, 0xA0, 60, p))
    ev += [(2600, 0x80, k, 0) for k in (48, 60, 64, 67)]
    with open(path, "w") as f:
        f.write("# pitch bend and pressure over a held chord\n")
        for t, s, a, b in sorted(ev, key=lambda e: e[0]):
            f.write(f"{t} midi 0x{s:02X} {a} {b}\n")
        f.write("3500 end\n")
    return ev


def clap_render(scr, wav, *opts):
    r = subprocess.run([RENDER, CLAP, scr, wav, *opts], capture_output=True, text=True)
    assert r.returncode == 0, r.stdout[-2000:] + r.stderr[-2000:]
    with wave.open(wav) as w:
        return w.readframes(w.getnframes())


@pytest.mark.skipif(not HAVE, reason="macOS with a built plugin (make plugin)")
def test_note_expressions_play_as_midi(tmp_path):
    scr, flat = str(tmp_path / "bend.txt"), str(tmp_path / "flat.txt")
    script(scr)
    script(flat, bend=False)
    midi = clap_render(scr, str(tmp_path / "midi.wav"), "--dialect", "midi")
    expr = clap_render(scr, str(tmp_path / "expr.wav"), "--dialect", "expr")
    none = clap_render(flat, str(tmp_path / "flat.wav"), "--dialect", "expr")
    assert midi == expr, "bend / pressure as note expressions render differently from the same MIDI"
    assert midi != none, "the bend is not heard (the render equals the one without it)"


@pytest.mark.skipif(not (HAVE and os.path.exists(AU) and shutil.which("swiftc")),
                    reason="macOS with a built plugin (make plugin) and swiftc")
@pytest.mark.xdist_group("plugin_au")
def test_au_bend_equals_clap(tmp_path):
    rate = 44100
    scr = str(tmp_path / "bend.txt")
    ev = script(scr)
    wav = str(tmp_path / "clap.wav")
    clap_render(scr, wav, "--rate", str(rate))
    with wave.open(wav) as w:
        ref = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").astype(np.float64).reshape(-1, 2).T / 32768.0
    exe = os.path.join(ROOT, "build", "plugin-note-expr", "plugin_au_render")
    src = os.path.join(ROOT, "tools", "plugin_au_render.swift")
    os.makedirs(os.path.dirname(exe), exist_ok=True)
    if not os.path.exists(exe) or os.path.getmtime(exe) < os.path.getmtime(src):
        subprocess.run(["swiftc", "-O", "-o", exe, src], check=True, capture_output=True)
    evf = str(tmp_path / "au_events.txt")
    with open(evf, "w") as f:
        for t, s, a, b in sorted(ev, key=lambda e: e[0]):
            f.write(f"{math.ceil(t * rate / 1000.0 - 1e-9)} {s} {a} {b}\n")
    raw = str(tmp_path / "au.f32")
    n = ref.shape[1]
    r = subprocess.run([exe, str(rate), str(n + 1000), evf, raw, "-1", AU], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr[-2000:]
    x = np.fromfile(raw, dtype=np.float32).astype(np.float64).reshape(-1, 2).T
    x16 = np.clip(np.round(x * 32768.0), -32767, 32767) / 32768.0
    lag = next((L for L in range(1000) if x16.shape[1] - L >= n and np.array_equal(x16[:, L:L + n], ref)), None)
    assert lag is not None, "the AU render of the bend / pressure script differs from the CLAP render"
