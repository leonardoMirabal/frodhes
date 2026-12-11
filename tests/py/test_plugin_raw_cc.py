# SPDX-License-Identifier: GPL-3.0-only
"""CC 119, the device's developer switch RAW (the effects and the limiter bypassed: the output can pass 0 dBFS), does
nothing in the plugin as it ships: a controller or a host that sends it changes no sample (plugin/src/slot_bridge.h
SB_CC_DROP). Only a test mode passes it on (FRODHES_PLUGIN_TEST, bridge.c), and there it is heard. macOS / Linux with a
built plugin (make plugin; FRP_BUILD names another build); skipped elsewhere."""
import os
import subprocess
import wave

import pytest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
BUILD = os.path.join(ROOT, os.environ.get("FRP_BUILD", "build/plugin"))
RENDER = os.path.join(BUILD, "frp_clap_render")
CLAP = os.path.join(BUILD, "bundles", "Frodhes.clap")
HAVE = os.path.exists(RENDER) and os.path.exists(CLAP)


def render(tmp_path, name, raw_cc, test=None):
    """a loud chord with the reverb and the delay up; raw_cc: CC 119 127 before it and 0 / 127 again while it rings"""
    lines = ["20 midi 0xB0 91 127", "25 midi 0xB0 89 127"]
    if raw_cc:
        lines += ["30 midi 0xB0 119 127", "600 midi 0xB2 119 0", "700 midi 0xB0 119 127"]
    lines += [f"50 midi 0x90 {k} 127" for k in (36, 48, 55, 60, 64, 67, 72, 76)]
    lines += [f"1500 midi 0x80 {k} 0" for k in (36, 48, 55, 60, 64, 67, 72, 76)] + ["2500 end"]
    scr = tmp_path / f"{name}.txt"
    scr.write_text("\n".join(sorted(lines, key=lambda l: int(l.split()[0]))) + "\n")
    out = tmp_path / f"{name}.wav"
    env = {k: v for k, v in os.environ.items() if k != "FRODHES_PLUGIN_TEST"}
    if test:
        env["FRODHES_PLUGIN_TEST"] = test
    r = subprocess.run([RENDER, CLAP, str(scr), str(out)], capture_output=True, text=True, env=env, timeout=300)
    assert r.returncode == 0, r.stdout[-1500:] + r.stderr[-1500:]
    with wave.open(str(out)) as w:
        return w.readframes(w.getnframes())


@pytest.mark.skipif(not HAVE, reason="a built plugin (make plugin)")
def test_cc119_changes_nothing(tmp_path):
    assert render(tmp_path, "with", True) == render(tmp_path, "without", False), \
        "CC 119 changed the plugin's output as it ships"


@pytest.mark.skipif(not HAVE, reason="a built plugin (make plugin)")
def test_cc119_heard_in_a_test_mode(tmp_path):
    assert render(tmp_path, "with_t", True, "raw") != render(tmp_path, "without_t", False, "raw"), \
        "CC 119 is not heard in the test mode: the test above would prove nothing"
