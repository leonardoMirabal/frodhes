# SPDX-License-Identifier: GPL-3.0-only
"""A build's own display names (firmware/src/fr_names.h): a build with -DFR_NAMES_H="<header>" shows that header's TYPE,
factory preset and wordmark texts, only the ones it lists; the default build shows the tables' own. The host app
(params.c, presets.c: the TYPE flash text and the header's preset name) and the plugin UI's copy (plugin/ui/frui_params.h
FRN_TYPE, the wordmark), with tests/c/names_example.h."""
import os
import subprocess

import hostrun
from hostrun import ROOT

EXAMPLE = os.path.join(ROOT, "tests", "c", "names_example.h")
NAMED = os.path.join(hostrun.HOST, "names", "frodhes")


def _check(binary, tag, types, headers):
    """TYPE: ALGORITHM from STAGE 77 (as tests/scripts/whurli.txt): one step = TYPE 1, three = TYPE 3, a fourth = TYPE 6
    (the scroll order: the four pianos, then TYPE 6); presets by program change: 3 = F04, 1 = F02, 35 = F20 (32 + k:
    F17 + k). Every expect must hold (hostrun.run raises on a failed one)"""
    t = [n.replace(" ", "_") for n in types]
    h = [n.replace(" ", "_") for n in headers]
    hostrun.run(tag, ["50 midi 0xB0 119 127", "100 expect state type " + t[0], "200 turn 1 1",
                      "300 expect state type " + t[1], "400 turn 1 1", "500 turn 1 1", "600 expect state type " + t[2],
                      "700 turn 1 1", "800 expect state type " + t[3], "900 midi 0xC0 3", "1100 expect state header " + h[0],
                      "1200 midi 0xC0 1", "1400 expect state header " + h[1], "1500 midi 0xC0 35",
                      "1700 expect state header " + h[2]], end_ms=1800, binary=binary)


def test_default_names():
    _check(hostrun.BIN, "names_default", ["STAGE 77", "SUITCASE", "BELL DYNO", "WHURLI"],
           ["F04 BELL DYNO", "F02 SUITCASE", "F20 WHURLI"])


def test_own_names():
    hostrun.build(NAMED, extra=['-DFR_NAMES_H="%s"' % EXAMPLE])
    _check(NAMED, "names_own", ["TYPE ONE", "SUITCASE", "TYPE FOUR", "TYPE SIX"],    # only the listed TYPEs ...
           ["F04 FOURTH", "F02 SUITCASE", "F20 TWENTIETH"])                         # ... and presets


def test_plugin_ui_names(tmp_path):
    src = tmp_path / "ui_names.c"
    src.write_text('#include <stdio.h>\n#include "frui_params.h"\nint main(void) {\n'
                   '    for (int t = 0; t < FRN_NTYPE; t++) printf("%s|", FRN_TYPE[t]);\n'
                   '    printf("%d|%s\\n", (int)(sizeof FRN_TYPE / sizeof FRN_TYPE[0]), FR_NAMES_MARK);\n    return 0;\n}\n')
    out = {}
    for tag, defs in (("default", []), ("own", ['-DFR_NAMES_H="%s"' % EXAMPLE])):
        exe = tmp_path / tag
        subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-Wno-unused-const-variable",
                        "-Wno-unused-function", *defs, "-I" + os.path.join(ROOT, "plugin", "ui"), "-o", str(exe),
                        str(src)], check=True)
        out[tag] = subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout.strip()
    assert out["default"] == "STAGE 77|SUITCASE|EARLY FELT|BELL DYNO|VIBES|MARIMBA|WHURLI|7|FRODHES"
    assert out["own"] == "TYPE ONE|SUITCASE|EARLY FELT|TYPE FOUR|VIBES|MARIMBA|TYPE SIX|7|EXAMPLE"
