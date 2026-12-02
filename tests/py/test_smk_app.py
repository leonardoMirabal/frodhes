# SPDX-License-Identifier: GPL-3.0-only
"""The SMK-37 build's app layer on the host (firmware/src/frodhes_smk.h; no SMK-37 to try it on). The scripted parts
are tests/smk/*.txt (make test-smk: the knobs, the wheels, the faders' soft takeover, the pads, the pedal, the keys,
the SMK's own buttons and lights); here what needs numbers: the touch curve (keyvel.c's, at every TOUCH) against its formula, the notes'
velocities and pitches on USB-MIDI out, a bend half way up, the hidden cards, and the FM-1 build without any of it."""
import os
import re

from hostrun import ROOT, build, run
from test_smk_host import smk_build

SMK_H = os.path.join(ROOT, "firmware", "src", "frodhes_smk.h")
UMID = 15073


GAMMA = (115, 179, 282)         # keyvel.c KV_GAMMA, Q8: LIGHT MEDIUM HEAVY


def vel_map(u, kvel):           # keyvel.c kv_vmap
    if u <= UMID:
        v = 1 + ((kvel - 1) * u + UMID // 2) // UMID
    else:
        v = kvel + ((127 - kvel) * (u - UMID) + (32768 - UMID) // 2) // (32768 - UMID)
    return max(1, min(127, v))


def smk_vel(v, touch, kvel=96):  # frodhes_smk.h smk_vel in floating point: s = (v - 1) / 126, u = s ^ gamma
    if touch == 3:
        return kvel
    u = round(32768 * ((v - 1) / 126) ** (GAMMA[touch] / 256))
    return vel_map(u, kvel)


def sweep(lines, t, vels):
    for v in vels:
        lines += [f"{t} vel {v}", f"{t + 10} keys 0x80", f"{t + 40} keys 0"]
        t += 60
    return t


def test_touch_curve_is_keyvel_c():
    """the SMK's keybed velocity through keyvel.c's curve (kv_upow, kv_vmap) at every TOUCH (the velocity page's
    K2, the last VOICE page, as on the FM-1): within 1 of the formula, rising, the ends 1 and 127, FIXED = KEY VEL"""
    b = smk_build()
    lines = [f"{100 + 10 * i} turn 0 1" for i in range(4)]   # SELECT x4: FRODHES, VOICE 1/3 .. 3/3 (K2 = TOUCH)
    t, vels, want = 300, list(range(1, 128)), []
    for touch, d in ((1, 0), (0, -1), (2, 2), (3, 1)):   # MEDIUM (the default), LIGHT, HEAVY, FIXED
        for i in range(abs(d)):                    # one step a turn (ui.c S_TOUCH), 20 ms apart
            lines.append(f"{t + 20 * i} turn 3 {1 if d > 0 else -1}")
        lines.append(f"{t + 50} dump")
        t = sweep(lines, t + 100, vels)
        want.append(touch)
    r = run("smk-touch", lines, t + 200, binary=b)
    ons = [vel for _, st, n, vel in r.midi_out if st == 0x90 and n == 60]
    assert len(ons) == 4 * len(vels), len(ons)
    names = [r.state(ts)["card1"] for ts in sorted(r.dumps)]   # the velocity page's K2, the TOUCH card
    assert all(r.state(ts)["vpage"] == "3/3" and r.state(ts)["label1"] == "TOUCH" for ts in r.dumps)
    for i, touch in enumerate(want):
        got = ons[i * len(vels):(i + 1) * len(vels)]
        ref = [smk_vel(v, touch) for v in vels]
        assert all(abs(g - w) <= 1 for g, w in zip(got, ref)), (touch, got, ref)
        assert all(x <= y for x, y in zip(got, got[1:])), (touch, got)
        if touch < 3:
            assert got[0] == 1 and got[-1] == 127, (touch, got)
        else:
            assert set(got) == {96}, got
    assert ons[42] == 96                           # MEDIUM: a medium press (43) plays KEY VEL
    assert ons[127 + 42] > 96 > ons[254 + 42]      # the same press: LIGHT louder, HEAVY softer
    assert names == ["MEDIUM", "LIGHT", "HEAVY", "FIXED"], names


def test_key_velocity_on_usb_midi_out():
    """every key at its own velocity: 1 -> 1, a medium press (43) -> KEY VEL (96), 127 -> 127; KEY VEL 60 moves the
    middle (the curve's anchor) and leaves the ends"""
    b = smk_build()
    lines = []
    t = 200
    for v in (1, 20, 43, 80, 127):
        lines += [f"{t} vel {v}", f"{t + 10} keys 0x80", f"{t + 100} keys 0"]
        t += 300
    lines += [f"{t + 2 * i} turn 0 1" for i in range(4)]   # SELECT x4: the velocity page, K3 = KEY VEL (FM-1 ids: 4)
    for i in range(36):                          # 96 -> 60 one detent at a time
        lines.append(f"{t + 10 + 5 * i} turn 4 -1")
    t += 400
    for v in (1, 43, 127):
        lines += [f"{t} vel {v}", f"{t + 10} keys 0x80", f"{t + 100} keys 0"]
        t += 300
    r = run("smk-vel", lines, t + 200, binary=b)
    ons = [vel for _, st, n, vel in r.midi_out if st == 0x90 and n == 60]
    want = [smk_vel(v, 1, 96) for v in (1, 20, 43, 80, 127)] + [smk_vel(v, 1, 60) for v in (1, 43, 127)]
    assert all(abs(g - w) <= 1 for g, w in zip(ons, want)) and len(ons) == len(want), (ons, want)
    assert ons[:5][0] == 1 and ons[2] == 96 and ons[4] == 127 and ons[5:] == [1, 60, 127], ons


def test_external_midi_even_keybed_its_own():
    """0.9.17: an external MIDI note plays the even map (frodhes.c fr_ext_vel, ext_vel.h: equal loudness steps), at
    MEDIUM and LIGHT alike; the keybed keeps its own curve (smk_vel, TOUCH and KEY VEL); the keys' MIDI out is the
    strength, so it comes back as the keybed played it (or a velocity or two above, where the map skips one)"""
    import test_vel_layers
    b = smk_build()
    env = {"FRODHES_EXTCURVE": "1"}
    vels = list(range(1, 128, 7)) + [127]
    for touch, d in ((1, 0), (0, -1)):
        lines = [f"{100 + 10 * i} turn 0 1" for i in range(4)] + [f"{300 + 20 * i} turn 3 -1" for i in range(abs(d))]
        t, marks = 500, []
        for v in vels:
            lines += [f"{t} vel {v}", f"{t + 10} keys 0x80", f"{t + 40} dump", f"{t + 50} keys 0",
                      f"{t + 100} midi 0x90 60 {v}", f"{t + 130} dump", f"{t + 140} midi 0x80 60 0"]
            marks.append((t + 40, t + 130))
            t += 200
        r = run(f"smk-ext-{touch}", lines, t + 100, binary=b, env=env)
        key = [int(r.state(a)["engvel"]) for a, _ in marks]
        ext = [int(r.state(c)["engvel"]) for _, c in marks]
        assert all(abs(g - smk_vel(v, touch)) <= 1 for g, v in zip(key, vels)), (touch, key)
        assert ext == [test_vel_layers.ext_vel(v) for v in vels], (touch, ext)
        outs = [vel for _, st, n, vel in r.midi_out if st == 0x90 and n == 60]
        assert len(outs) == len(vels) and all(0 <= test_vel_layers.ext_vel(o) - k <= 2 for o, k in zip(outs, key)), \
            (touch, outs, key)


def test_trs_out_sends_the_notes():
    """0.9.17 (GitHub #65): what the SMK sends on USB-MIDI goes to the TRS MIDI OUT jack too (midi_out.h mo_send,
    hal/smk_midi_tx.h; on the host the "TRS out" lines, as the jack's bytes leave, a millisecond or two later): the
    notes and a knob's CC (tests/py/test_midi_out.py has the rest), never the developer replies (CC 4's 4 / 5 / 6);
    the MIDI page's TRS OUT card (GLOBE x3, K6) turned down stops them, and USB-MIDI goes on"""
    b = smk_build()
    lines = ["200 keys 0x80", "260 keys 0", "300 midi 0xB0 4 0", "350 turn 5 2",
             "400 btn 7", "500 btn 7", "600 btn 7", "700 dump", "800 turn 3 -1", "900 dump",
             "1000 keys 0x80", "1060 keys 0"]
    r = run("smk-trs-out", lines, 1200, binary=b)
    trs = [(int(t), int(st, 16), int(n), int(v)) for t, st, n, v in
           re.findall(r"^\s*(\d+) ms  TRS out ([0-9A-F]+) (\d+) (\d+)$", r.out, re.M)]
    usb = [(t, st, n, v) for t, st, n, v in r.midi_out if st & 0xE0 == 0x80 or (st == 0xB0 and n == 91)]
    assert r.state(700)["page"] == "MIDI" and r.state(700)["label1"] == "TRS OUT" and r.state(700)["card1"] == "ON"
    assert r.state(900)["card1"] == "OFF"
    before = [m for m in usb if m[0] < 800]
    assert len(before) == 3 and [m[1:] for m in trs] == [m[1:] for m in before], (trs, usb)   # the same bytes
    assert all(0 <= j[0] - u[0] <= 2 for j, u in zip(trs, before)), (trs, before)   # (at 31250 baud)
    assert not [m for m in trs if m[1] == 0xB0 and m[2] in (4, 5, 6)]   # no developer replies on the jack
    assert {m[2] for m in r.midi_out if m[1] == 0xB0 and 300 <= m[0] < 350} == {4, 5, 6}   # (USB has them)
    assert len([m for m in usb if m[0] > 900]) == 2         # after TRS OUT OFF: USB only


def test_outer_keys_pitches():
    """the outer ten keys: C3..E3 (keybed 0..4) and G#5..C6 (32..36) at OCTAVE 0, on USB-MIDI out as the keys are;
    OCTAVE + moves them too"""
    b = smk_build()
    lines, t = [], 200
    for k in (0, 4, 32, 36):
        lines += [f"{t} xkey {k} 90", f"{t + 50} xkey {k} 0"]
        t += 100
    lines += [f"{t} btn 1"]                      # OCT+ (FM-1 id 1)
    lines += [f"{t + 100} xkey 0 90", f"{t + 150} xkey 0 0"]
    r = run("smk-outer", lines, t + 300, binary=b)
    ons = [n for _, st, n, _ in r.midi_out if st == 0x90]
    assert ons == [48, 52, 80, 84, 60], ons


def test_bend_half_way():
    """the pitch wheel half way up: about a semitone (+-10 %), back at rest: exactly 0"""
    b = smk_build()
    r = run("smk-bend", ["400 wheel 0 1000", "600 wheel 0 535", "800 wheel 0 770", "1000 dump", "1100 wheel 0 535",
                         "1300 dump"], 1400, binary=b)
    bend = int(r.state(1000)["bend"])
    assert 3700 <= bend <= 4500, bend
    assert r.state(1300)["bend"] == "0"


def test_hidden_cards_and_words():
    """the SMK: MIDI K2 is TRS OUT in place of TRS IN (0.9.17, #65); DISPLAY K3 is PAD GLOW in place of LEDS (issue
    #59); the hints in its printed names; the FM-1: as ever"""
    b = smk_build()
    s = run("smk-cards", ["300 dump"], 400, binary=b).state(300)
    assert s["label.18.1"] == "TRS OUT" and s["card.18.1"] == "ON"
    assert s["label.21.2"] == "PAD GLOW" and s["card.21.2"] == "ON"
    f = run("fm1-cards", ["300 dump"], 400, binary=build()).state(300)
    assert f["label.18.1"] == "TRS IN" and f["label.21.2"] == "LEDS" and f["card.18.1"] == "ON"


def test_smk_texts_no_longer_than_the_fm1s():
    """ui.c UI_SMK_TEXT: each SMK text fits where the FM-1's did (FONT_S, 240 px: at most 29 characters)"""
    src = open(os.path.join(ROOT, "firmware", "src", "ui.c")).read()
    tab = re.search(r"UI_SMK_TEXT\[\]\[2\] = \{(.*?)\n\};", src, re.S).group(1)
    pairs = re.findall(r'\{"([^"]*)", "([^"]*)"\}', tab)
    assert len(pairs) >= 12
    for fm1, smk in pairs:
        assert len(smk) <= max(len(fm1), 29), (fm1, smk)
        assert fm1 in src.replace(tab, ""), fm1  # (the FM-1 text is one the UI really shows)


def test_chord_and_para_buttons():
    """GitHub #17: the printed CHORD button (matrix 0x45) is the FM-1's EDIT (id 13: the CHORD page), PARA (0x55) its
    ENV (id 9); each button's LED goes with it (CHORD 0x08, PARA 0x19), and the hints name them so. From 0.9.17
    (GitHub #66) PARA opens the EQ page and pad 13 switches the PHASER: its hint names the pad"""
    h = open(os.path.join(ROOT, "firmware", "hal", "smk_input.h")).read()

    def table(name):
        body = re.search(name + r"\[[A-Z0-9_]+\] = \{([^}]*)\}", h).group(1)
        return [int(v, 16) for v in re.findall(r"0x[0-9a-fA-F]+", body)]
    btn, led = table("SMK_BTNC"), table("SMK_LEDC")
    assert len(btn) == 18 and len(led) == 19
    assert btn[13] == 0x45 and btn[9] == 0x55, "CHORD (0x45) must be id 13 (EDIT), PARA (0x55) id 9 (ENV)"
    assert led[13] == 0x08 and led[9] == 0x19
    assert len(set(btn)) == 18 and len(set(led)) == 19
    src = open(os.path.join(ROOT, "firmware", "src", "ui.c")).read()
    tab = dict(re.findall(r'\{"([^"]*)", "([^"]*)"\}', re.search(r"UI_SMK_TEXT\[\]\[2\] = \{(.*?)\n\};", src, re.S).group(1)))
    assert tab["EDIT: CHORDS ON / OFF"].startswith("CHORD:") and tab["ENV BUTTON: ON / OFF"].startswith("PAD 13:")
