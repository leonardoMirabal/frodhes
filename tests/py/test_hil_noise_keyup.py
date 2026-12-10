# SPDX-License-Identifier: GPL-3.0-only
"""tools/hil_noise_keyup.py's analysis without a device: a knock rising with NOISE passes, the 0.9.17 flat one fails"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "..", "tools"))
import hil_noise_keyup as nk  # noqa: E402


def test_self_test():
    assert nk.self_test(log=lambda *_: None)
