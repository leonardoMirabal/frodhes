# SPDX-License-Identifier: GPL-3.0-only
"""tools/c1_sets.py (the flash cache's set loads of the two-core build's hot code and tables): its self-test, which needs
no firmware build (a made-up disassembly: the symbols, the tables the hot code refers to, the set loads)."""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def test_c1_sets_selftest():
    r = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "c1_sets.py"), "--selftest"],
                       capture_output=True, text=True, cwd=ROOT)
    assert r.returncode == 0 and "selftest ok" in r.stdout, r.stdout + r.stderr
