# SPDX-License-Identifier: GPL-3.0-only
"""The USB MIDI host (firmware/src/usb_host.c, FR_USB_HOST): its descriptor parser and input filter
(firmware/src/usb_host_desc.h) on class-compliant USB-MIDI configurations, malformed and cut-short ones and random bytes
under the sanitizers (tests/c/usb_host_desc_test.c); and the firmware's rules for it: register access only through
hal/fm1_usb.h, SysEx never reaches the ring from a hosted device, off in every build unless asked for, never in the
update loader."""
import re
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
SRC = ROOT / "firmware" / "src"


def test_usb_host_desc(tmp_path):
    exe = tmp_path / "usb_host_desc_test"
    cmd = ["cc", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
           "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
           "-o", str(exe), "tests/c/usb_host_desc_test.c"]
    subprocess.run(cmd, cwd=ROOT, check=True)
    r = subprocess.run([str(exe)], cwd=ROOT, capture_output=True, text=True, timeout=300)
    assert r.returncode == 0 and "usb host desc: all ok" in r.stdout, r.stdout[-2000:] + r.stderr[-2000:]


def test_usb_host_rules():
    host = (SRC / "usb_host.c").read_text()
    # no register, no volatile cast, no asm: hal/fm1_usb.h does that (tools/build.py mmio_check enforces it too)
    assert not re.search(r"\bFM1_(USB|CLK)_[A-Z0-9_]+\b", host)                # (the HAL's register macros)
    assert "volatile *" not in host and "__asm__" not in host
    # the hosted device's events go through uhd_in only (SysEx never reaches usb.c's update / UBOOT parser)
    assert "midi_in_event" not in host and "sysex_byte" not in host
    assert host.count("uh_push(p)") == 1 and "p = uhd_in(" in host
    fr = (SRC / "frodhes.c").read_text()
    assert re.search(r"#ifndef FR_USB_HOST\n#define FR_USB_HOST 0", fr)        # off unless the build asks
    loader = "\n".join(p.read_text() for p in (ROOT / "firmware" / "loader").glob("*.c"))
    assert "usb_host" not in loader and "uh_poll" not in loader
