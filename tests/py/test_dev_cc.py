# SPDX-License-Identifier: GPL-3.0-only
"""The FM-1's developer / test CCs, one list in three places: plugin/src/slot_bridge.h SB_CC_DEV (the plugins and the
MPC drop them as they ship, SB_CC_DROP), move/move_bridge.h MB_CC_DEV (the Move drops them from MIDI) and
tools/hil_monkey.py DEV_CC. The macros are compiled as they are written (cc), every CC 0-127, so a list that drifts
fails here. The audible side: tests/py/test_plugin_raw_cc.py (the plugin), move/tests/test_bridge.c api (the Move)."""
import os
import re
import subprocess
import sys

import pytest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import hil_monkey  # noqa: E402

DEV = {2, 3, 4, 8, 9, 10, 11, 41, 42, 114, 116, 119}     # the user's list (2026-12-11)
INERT_PLUGIN = set(range(43, 47)) | set(range(52, 64))   # the sequencer's, the arpeggiator's and the chords'
INERT_MOVE = set(range(43, 47)) | set(range(56, 64))     # (the Move's arpeggiator plays)


def macro(path, name):
    """the #define of name in path, its continuation lines joined"""
    text = open(os.path.join(ROOT, path)).read()
    m = re.search(r"^#define %s\(cc\)(.*?)(?<!\\)$" % name, text, re.M | re.S)
    assert m, f"{name} in {path}"
    return "#define %s(cc)%s" % (name, m.group(1).replace("\\\n", " "))


def members(tmp_path, defines, expr):
    """{cc: expr(cc) != 0} with defines compiled by cc"""
    src = tmp_path / "m.c"
    src.write_text("#include <stdio.h>\nstatic struct { int raw; } sb;\n" + "\n".join(defines) +
                   "\nint main(int argc, char **argv) { unsigned cc; (void)argv; sb.raw = argc > 1;\n"
                   "  for (cc = 0; cc < 128; cc++) if (%s) printf(\"%%u\\n\", cc);\n  return 0;\n}\n" % expr)
    exe = tmp_path / "m"
    r = subprocess.run(["cc", "-Wall", "-Werror", "-o", str(exe), str(src)], capture_output=True, text=True)
    assert r.returncode == 0, r.stderr
    out = {}
    for raw in (0, 1):
        r = subprocess.run([str(exe)] + (["raw"] if raw else []), capture_output=True, text=True, check=True)
        out[raw] = {int(x) for x in r.stdout.split()}
    return out


def test_the_three_lists_are_one():
    assert hil_monkey.DEV_CC == DEV


def test_plugin_drops_them_unless_a_test_mode(tmp_path):
    d = [macro("plugin/src/slot_bridge.h", "SB_CC_DEV"), macro("plugin/src/slot_bridge.h", "SB_CC_DROP")]
    assert members(tmp_path, d, "SB_CC_DEV(cc)")[0] == DEV
    drop = members(tmp_path, d, "SB_CC_DROP(cc)")
    assert drop[0] == DEV | INERT_PLUGIN, "as the plugins ship"
    assert drop[1] == INERT_PLUGIN, "a test mode (sb.raw) passes the developer CCs on, and only them"


def test_move_list(tmp_path):
    d = [macro("move/move_bridge.h", "MB_CC_DEV"), macro("move/move_bridge.h", "MB_CC_DROP")]
    assert members(tmp_path, d, "MB_CC_DEV(cc)")[0] == DEV
    assert members(tmp_path, d, "MB_CC_DROP(cc)")[0] == INERT_MOVE


@pytest.mark.parametrize("path", ["plugin/src/slot_bridge.h", "move/move_bridge.h"])
def test_comments_point_at_each_other(path):
    text = open(os.path.join(ROOT, path)).read()
    assert "test_dev_cc.py" in text
