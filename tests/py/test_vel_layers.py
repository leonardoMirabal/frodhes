# SPDX-License-Identifier: GPL-3.0-only
"""The two velocity layers (0.9.10; MIDI in even in loudness from 0.9.17, the user's decision).

1. Input: TOUCH (SETUP) and KEY VEL (FRODHES) turn an FM-1 key press into a velocity. A MIDI note (USB or TRS) plays
   even in loudness instead (frodhes.c fr_ext_vel, firmware/src/ext_vel.h): v1 the TYPE's softest, v127 its loudest,
   equal dB steps between, whatever TOUCH and KEY VEL (an external keyboard brings its own curve; 0.9.16 passed MIDI
   through raw, whose loudness steps were uneven). MIDI out sends the strength (the least MIDI velocity that plays
   the note), so a DAW recording played back in sounds the same. CC 41 10 (the tools, the host's default) keeps MIDI
   velocities raw, to measure the engine at given velocities: these tests run with FRODHES_EXTCURVE=1.
   tools/gen_ext_vel.py --check measures the loudness itself (every TYPE within 0.8 dB of the straight line).
2. Sound: RESPONSE (FULL / LIGHT, CC 40) is how the electric piano answers a velocity, the same for every source. It
   is a gain inside the engine (rhodes.c rh_dyn) and never rewrites the velocity: the engine, the MIDI out, the
   sequencer's recording and the arpeggiator all keep the velocity played.

The host states (frodhes.c host_state): engvel = the velocity of the Rhodes's last strike (rhodes.c rh_strike, host
only); lastvel = the last FM-1 key's velocity (keyvel.c); sqvel = the sequencer's last recorded velocity; arpv = the
arpeggiator's step velocity. The MIDI out is the host's "MIDI out" lines (tests/host.c midi_send).
"""
import os
import re

import pytest

import hostrun

CURVE = {"FRODHES_EXTCURVE": "1"}                # MIDI notes through the even map, as the unit plays them
ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def tables():
    """firmware/src/ext_vel.h: EXT_VEL[TYPE][127], Q16"""
    txt = open(os.path.join(ROOT, "firmware", "src", "ext_vel.h")).read()
    body = txt[txt.index("EXT_VEL["):]
    return [[int(x) for x in re.findall(r"\d+", re.sub(r"/\*.*?\*/", "", b))] for b in re.findall(r"\{([^{}]*)\}", body)]


EXT = tables()


def ext_vel(v, typ=0):
    """frodhes.c fr_ext_vel: the velocity whose level is nearest (v - 1) / 126 of the TYPE's span"""
    t, want = EXT[typ], ((v - 1) * 65535 + 63) // 126
    a = next(i for i, x in enumerate(t) if x >= want)
    if a and want - t[a - 1] < t[a] - want:
        a -= 1
    return a + 1


TOUCH = ["LIGHT", "MEDIUM", "HEAVY", "FIXED"]   # SETUP K4, from MEDIUM (the default): LIGHT is one step down


def setup_lines(touch, key_vel):
    """the velocity page (the last VOICE page: HOME, SELECT x3 on the Rhodes): K2 TOUCH (encoder 3, one step a turn),
    K3 KEY VEL (encoder 4; 96 by default), each checked on its card"""
    ls = ["100 btn 8", "150 expect state page FRODHES", "160 turn 0 1", "170 turn 0 1", "180 turn 0 1",
          "250 expect state vpage 3/3", "250 expect state touch MEDIUM"]
    d = TOUCH.index(touch) - 1
    for k in range(abs(d)):
        ls.append(f"{300 + 10 * k} turn 3 {1 if d > 0 else -1}")
    ls += [f"350 expect state touch {touch}", "400 turn 4 -200", "450 expect state card2 1"]   # (fast turns speed up)
    t = 500
    if key_vel == 127:
        ls.append(f"{t} turn 4 200")
    else:
        for k in range(key_vel - 1):                                # one detent at a time: no acceleration
            ls.append(f"{t + 40 * k} turn 4 1")
        t += 40 * key_vel
    ls.append(f"{t + 50} expect state card2 {key_vel}")
    return ls, t + 100


def test_tables():
    """one table a TYPE, 127 entries, rising from 0 (v1) to 65535 (v127): every velocity 1..127 maps, v1 to 1 and
    v127 to 127, never falling"""
    assert len(EXT) == 7 and all(len(t) == 127 and t[0] == 0 and t[-1] == 65535 for t in EXT), [len(t) for t in EXT]
    assert all(all(a <= b for a, b in zip(t, t[1:])) for t in EXT)
    for typ in range(7):
        got = [ext_vel(v, typ) for v in range(1, 128)]
        assert got[0] == 1 and got[-1] == 127 and all(a <= b for a, b in zip(got, got[1:])), (typ, got)


@pytest.mark.parametrize("touch", TOUCH)
@pytest.mark.parametrize("key_vel", [1, 127])
def test_midi_velocity_is_even_whatever_touch(touch, key_vel):
    """every MIDI velocity 1..127 at every TOUCH and KEY VEL strikes the engine at the even map (ext_vel.h): TOUCH
    and KEY VEL are the FM-1 keys' only"""
    ls, t = setup_lines(touch, key_vel)
    t0 = t
    for v in range(1, 128):
        ls += [f"{t} midi 0x90 60 {v}", f"{t + 15} midi 0x80 60 0", f"{t + 10} dump"]
        t += 30
    r = hostrun.run(f"vlay-midi-{touch}-{key_vel}", ls, end_ms=t + 50, env=CURVE)
    got = [int(r.state(t0 + 10 + 30 * i)["engvel"]) for i in range(127)]
    assert got == [ext_vel(v) for v in range(1, 128)], got


def test_midi_velocity_each_type_its_table():
    """WHURLI plays its own table (the TYPE at the note-on; engvel is the electric piano's: the bars' tables are
    measured by tools/gen_ext_vel.py --check)"""
    typ = 6
    ls, t = ["100 midi 0xB0 80 115", "150 expect state type WHURLI"], 300
    for v in range(1, 128, 3):
        ls += [f"{t} midi 0x90 60 {v}", f"{t + 10} dump", f"{t + 15} midi 0x80 60 0"]
        t += 30
    r = hostrun.run(f"vlay-type-{typ}", ls, end_ms=t + 50, env=CURVE)
    got = [int(r.state(ts)["engvel"]) for ts in sorted(r.dumps)[-43:]]
    assert got == [ext_vel(v, typ) for v in range(1, 128, 3)], got


def test_midi_velocity_raw_with_cc41_10():
    """CC 41 10: MIDI velocities reach the engine as sent (the tools), CC 41 11 back to TOUCH"""
    ls, t = ["100 midi 0xB0 41 10"], 200
    for v in (1, 2, 20, 63, 64, 100, 126, 127):
        ls += [f"{t} midi 0x90 60 {v}", f"{t + 10} expect state engvel {v}", f"{t + 15} midi 0x80 60 0"]
        t += 30
    ls += [f"{t} midi 0xB0 41 11", f"{t + 50} midi 0x90 60 64", f"{t + 60} expect state engvel {ext_vel(64)}"]
    hostrun.run("vlay-raw", ls, end_ms=t + 100, env=CURVE)


def test_midi_velocity_on_the_trs_jack():
    """the same map on the TRS jack (TRS IN on by default), at the extreme TOUCH and KEY VEL settings"""
    for touch, kv in (("FIXED", 1), ("LIGHT", 127), ("HEAVY", 1)):
        ls, t = setup_lines(touch, kv)
        for v in (1, 2, 20, 63, 64, 100, 126, 127):
            ls += [f"{t} trs 0x90 60 {v}", f"{t + 10} dump", f"{t + 15} trs 0x80 60 0"]
            t += 30
        r = hostrun.run(f"vlay-trs-{touch}", ls, end_ms=t + 50, env=CURVE)
        got = [int(r.state(ts)["engvel"]) for ts in sorted(r.dumps)[-8:]]
        want = [ext_vel(v) for v in (1, 2, 20, 63, 64, 100, 126, 127)]
        assert got == want, (touch, got, want)


def test_key_and_midi_round_trip():
    """an FM-1 key press goes out as a strength; that strength sent back in strikes the engine as the key did, or a
    velocity or two above (the even map skips a velocity where the engine's level rises slower than an even step)"""
    ls, t = [], 300
    for raw in (450, 600, 743, 850, 950):
        ls += [f"{t} vkey 7 {raw}", f"{t + 10} keys 0x80", f"{t + 200} keys 0", f"{t + 40} dump"]
        t += 300
    r = hostrun.run("vlay-rt1", ls, end_ms=t + 50, env=CURVE)
    eng = [int(r.state(ts)["engvel"]) for ts in sorted(r.dumps)]
    sent = [int(m.group(2)) for m in MIDI_OUT.finditer(r.out)]
    assert len(sent) == 5 and len(set(eng)) == 5, (sent, eng)
    ls, t = [], 300
    for v in sent:
        ls += [f"{t} midi 0x90 60 {v}", f"{t + 10} dump", f"{t + 15} midi 0x80 60 0"]
        t += 30
    r = hostrun.run("vlay-rt2", ls, end_ms=t + 50, env=CURVE)
    back = [int(r.state(ts)["engvel"]) for ts in sorted(r.dumps)]
    assert all(0 <= b - e <= 2 for b, e in zip(back, eng)), (eng, sent, back)


MIDI_OUT = re.compile(r"MIDI out 90 (\d+) (\d+)")


def keys_and_out(resp):
    """the FM-1's C4 at four presses (the driven readings: firm, medium, soft, the host's none = CONTEXT) and a MIDI
    note at v1..127 under RESPONSE resp (CC 40): what reached the engine, what went out over USB-MIDI"""
    ls = [f"100 midi 0xB0 40 {resp}", f"150 expect state vresp {resp >> 6}/{resp >> 6}"]
    t, keys = 300, []
    for raw in (500, 743, 900, 0):
        if raw:
            ls.append(f"{t} vkey 7 {raw}")
        ls += [f"{t + 10} keys 0x80", f"{t + 200} keys 0"]
        keys.append(t + 40)
        t += 300
    for v in range(1, 128):
        ls += [f"{t} midi 0x90 60 {v}", f"{t + 10} expect state engvel {v}", f"{t + 15} midi 0x80 60 0"]
        t += 30
    r = hostrun.run(f"vlay-keys-{resp}", ls, end_ms=t + 50)
    return [int(m.group(2)) for m in MIDI_OUT.finditer(r.out)]


def test_response_changes_the_sound_not_the_velocity():
    """FULL and LIGHT: the FM-1's keys send the same velocities out (the MIDI notes are not echoed), and each key's
    velocity is the one the engine struck with (checked against lastvel inside the run)"""
    full, light = keys_and_out(0), keys_and_out(100)
    assert len(full) == 4 and full == light, (full, light)
    assert full[0] > full[1] > full[2], full                      # firm > medium > soft: TOUCH's curve, untouched


@pytest.mark.parametrize("resp", [0, 100])
def test_key_velocity_reaches_the_engine_as_sent_out(resp):
    """raw mode (CC 41 10, the tools): each FM-1 key press goes out at the velocity the engine struck with, as before
    0.9.17, under both RESPONSEs (a first run reads the MIDI out, a second expects those velocities in the engine)"""
    def lines(want=None):
        ls, t = [f"100 midi 0xB0 40 {resp}"], 300
        for i, raw in enumerate((450, 600, 743, 850, 950)):
            ls += [f"{t} vkey 7 {raw}", f"{t + 10} keys 0x80", f"{t + 200} keys 0"]
            if want:
                ls.append(f"{t + 40} expect state engvel {want[i]}")
            t += 300
        return ls, t
    ls, t = lines()
    sent = [int(m.group(2)) for m in MIDI_OUT.finditer(hostrun.run(f"vlay-kv-{resp}", ls, end_ms=t + 50).out)]
    assert len(sent) == 5 and len(set(sent)) == 5, sent
    ls, t = lines(sent)
    hostrun.run(f"vlay-kv2-{resp}", ls, end_ms=t + 50)


@pytest.mark.parametrize("resp", [0, 100])
def test_sequencer_and_arpeggiator_keep_the_played_velocity(resp):
    """the sequencer records a MIDI note's velocity after the even map (once) and the arpeggiator steps at it, under FULL
    and LIGHT; the arpeggiator's MIDI out is the strength (the velocity sent in)"""
    ls = [f"50 midi 0xB0 40 {resp}", "100 btn 11", "300 midi 0xB0 61 1", "400 btn 11", "950 btn 12"]
    t = 1000
    for v in (1, 33, 90, 127):
        ls += [f"{t} midi 0x90 64 {v}", f"{t + 100} midi 0x80 64 0",
               f"{t + 150} expect state sqvel {ext_vel(v)}"]   # (at key-up)
        t += 200
    ls += [f"{t} btn 12", f"{t + 50} btn 11"]
    t += 300
    ls += [f"{t} midi 0xB0 52 1"]                                   # ARP MODE up
    arp_t = t
    for v in (1, 47, 127):
        ls += [f"{t + 50} midi 0x90 67 {v}", f"{t + 150} expect state arpv {ext_vel(v)}",
               f"{t + 250} midi 0x80 67 0"]
        t += 300
    r = hostrun.run(f"vlay-seq-{resp}", ls, end_ms=t + 100, env=CURVE)
    outs = [(int(ms), int(v)) for ms, v in re.findall(r"^\s*(\d+) ms  MIDI out 90 67 (\d+)$", r.out, re.M)]
    for i, v in enumerate((1, 47, 127)):
        step = [o for ms, o in outs if arp_t + 50 + 300 * i <= ms < arp_t + 250 + 300 * i]
        assert step and all(o == v for o in step), (v, step)
