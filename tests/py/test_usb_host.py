# SPDX-License-Identifier: GPL-3.0-only
"""The USB MIDI host (firmware/src/usb_host.c, FR_USB_HOST): its descriptor parser and input filter
(firmware/src/usb_host_desc.h) on class-compliant USB-MIDI configurations, malformed and cut-short ones and random bytes
under the sanitizers (tests/c/usb_host_desc_test.c); and the firmware's rules for it: register access only through
hal/fm1_usb.h, SysEx never reaches the ring from a hosted device, on in the FM-1's two-core build only (tools/build.py)
and off in every other build (the host build, plugins, MPC, Move, SMK-37), never in the update loader."""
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
    # never on the computer, in the plugins' own-code build or on the SMK-37 (the FM-1's own USB port only)
    assert re.search(r"#if FR_USB_HOST && \(defined\(DINGHY_HOST\) \|\| FR_OWN_HAL \|\| BOARD_SMK37\)\n#undef FR_USB_HOST\n"
                     r"#define FR_USB_HOST 0", fr)
    loader = "\n".join(p.read_text() for p in (ROOT / "firmware" / "loader").glob("*.c"))
    assert "usb_host" not in loader and "uh_poll" not in loader


def test_usb_host_on_in_the_fm1_two_core_build_only(monkeypatch):
    """tools/build.py main(): -DFR_USB_HOST=1 joins the app's defines for --c1 on the FM-1 (the shipped package), not
    for the one-core FM-1 image or the SMK-37 (one- or two-core); FR_USB_HOST=0 leaves it out."""
    import sys
    sys.path.insert(0, str(ROOT / "tools"))
    import build as b

    def defs(argv, env=None):
        monkeypatch.setattr(b, "BOARD_APP_DEFS", {"fm1": [], "smk37": ["-DFR_VOICES=10u"]})
        monkeypatch.setattr(b, "C1", False)
        monkeypatch.setattr(b, "BOARD", "fm1")
        for k in ("PRODUCT", "VERSION", "APP_SLOT", "RAM2", "BOARD_DEFS"):
            monkeypatch.setattr(b, k, getattr(b, k))
        for k in ("FR_USB_HOST", "APP_DEFS", "BOARD", "MODEL"):
            monkeypatch.delenv(k, raising=False)
        for k, v in (env or {}).items():
            monkeypatch.setenv(k, v)
        monkeypatch.setattr(sys, "argv", ["build.py", *argv])
        seen = {}

        class Stop(Exception):
            pass

        def stop(*a, **k):
            seen["defs"] = list(b.BOARD_APP_DEFS[b.BOARD])
            raise Stop

        monkeypatch.setattr(b, "docker_lock", lambda: None)
        monkeypatch.setattr(b.fm1pkg_make, "sdk_file", stop)
        try:
            b.main()
        except Stop:
            pass
        finally:
            b.fm1pkg_make.set_board("fm1")
        return seen["defs"]

    assert "-DFR_USB_HOST=1" in defs(["--c1"])
    assert "-DFR_USB_HOST=1" in defs(["--c1", "--release", "9.9.9"])
    assert "-DFR_USB_HOST=1" not in defs([])
    assert "-DFR_USB_HOST=1" not in defs(["--c1"], {"FR_USB_HOST": "0"})
    assert not any("FR_USB_HOST" in d for d in defs(["--board", "smk37", "--c1"]))
    assert not any("FR_USB_HOST" in d for d in defs(["--board", "smk37"]))


def _body(src, head):
    """the body of the C function that starts with head (to its closing brace at column 0)"""
    i = src.index(head + "\n{")
    return src[i:src.index("\n}\n", i)]


def test_usb_host_waits_take_the_keys_and_midi():
    """an enumeration waits on the bus for up to seconds (uh_wait, uh_csr0): it takes the keys and the incoming MIDI
    meanwhile (frodhes.c uh_idle, the main loop's own midi_pass), so the 64-event ring never drops a note-off and no
    key goes unheard (the 0.9.19 review: a stuck note was possible)"""
    host = (SRC / "usb_host.c").read_text()
    assert "uh_idle();" in _body(host, "static void uh_wait(uint32_t ms)")
    assert "uh_idle();" in _body(host, "static int uh_csr0(uint32_t set, uint32_t clr)")
    fr = (SRC / "frodhes.c").read_text()
    idle = _body(fr, "static void uh_idle(void)")
    for call in ("keys_pass();", "midi_pass(lat_mid());", "src_poll();", "eng_pump();", "seq_poll();", "mo_poll();"):
        assert call in idle, call
    assert "if (in || fm1_ms == t) return;" in idle                # never inside itself, a pass a millisecond
    main = _body(fr, "FR_COLD static void app_main(void)")
    assert main.count("midi_pass(lat_mid());") == 1 and "midi_get_h(" not in main   # the same code as the main loop


def test_usb_host_rx_size_and_bend():
    """the IN endpoint takes no packet longer than the device's endpoint (8-byte units; uh_rx holds 64 + 4), and the
    pitch bend resets when the device is lost or the port goes back to the computer"""
    host = (SRC / "usb_host.c").read_text()
    start = _body(host, "static void uh_start(const uhd_midi_t *m)")
    assert "sie_wr(S_RXMAXP, (m->in_mps + 7u) >> 3);" in start and "S_RXMAXP, 0xFF" not in start
    assert "uh_rx[64 + 4]" in host
    task = _body(host, "static void uh_task(uint32_t now)")
    lost = task[task.index("if (uh.lost) {"):]
    assert "eng_bend_reset();" in lost[:lost.index("return;")]
    off = task[task.index("if (!uh.want && uh.state != UH_OFF) {"):]
    assert "eng_bend_reset();" in off[:off.index("return;")]
