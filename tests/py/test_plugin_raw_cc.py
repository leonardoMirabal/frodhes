# SPDX-License-Identifier: GPL-3.0-only
"""The device's developer / test CCs (2-4, 8-11, 41, 42, 114, 116, 119: plugin/src/slot_bridge.h SB_CC_DEV; 119 is RAW,
the effects and the limiter bypassed, so the output can pass 0 dBFS; 10 resets every effect's state) do nothing in the
plugin as it ships: a controller or a host that sends them changes no sample (SB_CC_DROP). Only a test mode passes them
on (FRODHES_PLUGIN_TEST, bridge.c), and there RAW and the reset are heard. The list itself: tests/py/test_dev_cc.py.
macOS / Linux with a built plugin (make plugin; FRP_BUILD names another build); skipped elsewhere."""
import os
import subprocess
import wave

import pytest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
BUILD = os.path.join(ROOT, os.environ.get("FRP_BUILD", "build/plugin"))
RENDER = os.path.join(BUILD, "frp_clap_render")
CLAP = os.path.join(BUILD, "bundles", "Frodhes.clap")
HAVE = os.path.exists(RENDER) and os.path.exists(CLAP)
DEV = (2, 3, 4, 8, 9, 10, 11, 41, 42, 114, 116, 119)


def render(tmp_path, name, ccs, test=None):
    """a loud chord with the reverb and the delay up; ccs: [(t ms, status, cc, value)] mixed in"""
    lines = [(20, "20 midi 0xB0 91 127"), (25, "25 midi 0xB0 89 127")]
    lines += [(t, f"{t} midi 0x{st:02X} {cc} {v}") for t, st, cc, v in ccs]
    lines += [(50, f"50 midi 0x90 {k} 127") for k in (36, 48, 55, 60, 64, 67, 72, 76)]
    lines += [(1500, f"1500 midi 0x80 {k} 0") for k in (36, 48, 55, 60, 64, 67, 72, 76)] + [(2500, "2500 end")]
    scr = tmp_path / f"{name}.txt"
    scr.write_text("\n".join(l for _, l in sorted(lines, key=lambda x: x[0])) + "\n")
    out = tmp_path / f"{name}.wav"
    env = {k: v for k, v in os.environ.items() if k != "FRODHES_PLUGIN_TEST"}
    if test:
        env["FRODHES_PLUGIN_TEST"] = test
    r = subprocess.run([RENDER, CLAP, str(scr), str(out)], capture_output=True, text=True, env=env, timeout=300)
    assert r.returncode == 0, r.stdout[-1500:] + r.stderr[-1500:]
    with wave.open(str(out)) as w:
        return w.readframes(w.getnframes())


RAW = [(30, 0xB0, 119, 127), (600, 0xB2, 119, 0), (700, 0xB0, 119, 127)]
RESET = [(1700, 0xB0, 10, 127)]                 # (in the delay's and the reverb's tail: their lines cleared)


def every_dev():
    """each developer CC at 127, 0 and 64 on two channels, before the chord and while it rings"""
    ev = []
    for i, cc in enumerate(DEV):
        ev += [(30 + i, 0xB0, cc, 127), (400 + i, 0xB0, cc, 0), (800 + i, 0xB5, cc, 64), (1700 + i, 0xB0, cc, 127)]
    return ev


@pytest.mark.skipif(not HAVE, reason="a built plugin (make plugin)")
def test_dev_ccs_change_nothing(tmp_path):
    assert render(tmp_path, "with", every_dev()) == render(tmp_path, "without", []), \
        "a developer CC changed the plugin's output as it ships"


@pytest.mark.skipif(not HAVE, reason="a built plugin (make plugin)")
@pytest.mark.parametrize("what", ["raw", "reset"])
def test_dev_ccs_heard_in_a_test_mode(tmp_path, what):
    ev = RAW if what == "raw" else RESET
    assert render(tmp_path, f"with_{what}", ev, "raw") != render(tmp_path, f"without_{what}", [], "raw"), \
        f"CC {ev[0][2]} is not heard in the test mode: the test above would prove nothing"
