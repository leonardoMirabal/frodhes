# SPDX-License-Identifier: GPL-3.0-only
"""The two velocity layers (0.9.10; input for every source from 0.9.17, the user's decision).

1. Input: TOUCH (SETUP) and KEY VEL (FRODHES) turn a press into a velocity, for the FM-1's own keys and for a MIDI
   note (USB or TRS) alike: the same strength plays the same note from either (0.9.10 to 0.9.16 passed MIDI through
   raw, so an external keyboard sounded weaker). MIDI out sends the strength (the least MIDI velocity that plays the
   note), so a DAW recording played back in sounds the same. CC 41 10 (the tools, the host's default) keeps MIDI
   velocities raw, to measure the engine at given velocities: these tests run with FRODHES_EXTCURVE=1.
2. Sound: RESPONSE (FULL / LIGHT, CC 40) is how the electric piano answers a velocity, the same for every source. It
   is a gain inside the engine (rhodes.c rh_dyn) and never rewrites the velocity: the engine, the MIDI out, the
   sequencer's recording and the arpeggiator all keep the velocity played.

The host states (frodhes.c host_state): engvel = the velocity of the Rhodes's last strike (rhodes.c rh_strike, host
only); lastvel = the last FM-1 key's velocity (keyvel.c); sqvel = the sequencer's last recorded velocity; arpv = the
arpeggiator's step velocity. The MIDI out is the host's "MIDI out" lines (tests/host.c midi_send).
"""
import re

import pytest

import hostrun

CURVE = {"FRODHES_EXTCURVE": "1"}                # MIDI notes through TOUCH, as the unit plays them
GAMMA = (115, 179, 282)                          # keyvel.c KV_GAMMA, Q8
UMID, TOPQ, MIDMAX, TOPV = 15073, 24576, 107, 124   # keyvel.c KV_UMID, KV_TOPQ, KV_MIDMAX, KV_EXT_TOPV


def ext_vel(v, touch, kvel):
    """keyvel.c kv_ext in floating point: an external velocity as a key press of that strength"""
    if touch == "FIXED":
        return kvel
    lo = 1
    if kvel > MIDMAX:
        lo, kvel = 1 + kvel - MIDMAX, MIDMAX
    top = kvel + (((127 - kvel) * TOPQ + 16384) >> 15)
    if v > TOPV:
        return top + ((127 - top) * (v - TOPV) + 1) // (127 - TOPV)
    u = 32768 * ((v - 1) / (TOPV - 1)) ** (GAMMA[TOUCH.index(touch)] / 256)
    x = lo + (kvel - lo) * u / UMID if u <= UMID else kvel + (top - kvel) * (u - UMID) / (32768 - UMID)
    return max(1, min(127, round(x)))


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


@pytest.mark.parametrize("touch", TOUCH)
@pytest.mark.parametrize("key_vel", [1, 64, 96, 107, 127])
def test_midi_velocity_goes_through_touch(touch, key_vel):
    """every MIDI velocity 1..127 at every TOUCH and KEY VEL: the engine strikes at kv_exts curve (within 1),
    rising, 127 at 127; FIXED: KEY VEL"""
    ls, t = setup_lines(touch, key_vel)
    t0 = t
    for v in range(1, 128):
        ls += [f"{t} midi 0x90 60 {v}", f"{t + 15} midi 0x80 60 0", f"{t + 10} dump"]
        t += 30
    r = hostrun.run(f"vlay-midi-{touch}-{key_vel}", ls, end_ms=t + 50, env=CURVE)
    got = [int(r.state(t0 + 10 + 30 * i)["engvel"]) for i in range(127)]
    want = [ext_vel(v, touch, key_vel) for v in range(1, 128)]
    assert all(abs(g - w) <= 1 for g, w in zip(got, want)), (got, want)
    assert all(a <= b for a, b in zip(got, got[1:])), got
    if touch != "FIXED":
        assert got[-1] == 127, got


def test_midi_velocity_raw_with_cc41_10():
    """CC 41 10: MIDI velocities reach the engine as sent (the tools), CC 41 11 back to TOUCH"""
    ls, t = ["100 midi 0xB0 41 10"], 200
    for v in (1, 2, 20, 63, 64, 100, 126, 127):
        ls += [f"{t} midi 0x90 60 {v}", f"{t + 10} expect state engvel {v}", f"{t + 15} midi 0x80 60 0"]
        t += 30
    ls += [f"{t} midi 0xB0 41 11", f"{t + 50} midi 0x90 60 64", f"{t + 60} expect state engvel {ext_vel(64, 'MEDIUM', 96)}"]
    hostrun.run("vlay-raw", ls, end_ms=t + 100, env=CURVE)


def test_midi_velocity_on_the_trs_jack():
    """the same curve on the TRS jack (TRS IN on by default), at the extreme TOUCH and KEY VEL settings"""
    for touch, kv in (("FIXED", 1), ("LIGHT", 127), ("HEAVY", 1)):
        ls, t = setup_lines(touch, kv)
        for v in (1, 2, 20, 63, 64, 100, 126, 127):
            ls += [f"{t} trs 0x90 60 {v}", f"{t + 10} dump", f"{t + 15} trs 0x80 60 0"]
            t += 30
        r = hostrun.run(f"vlay-trs-{touch}", ls, end_ms=t + 50, env=CURVE)
        got = [int(r.state(ts)["engvel"]) for ts in sorted(r.dumps)[-8:]]
        want = [ext_vel(v, touch, kv) for v in (1, 2, 20, 63, 64, 100, 126, 127)]
        assert all(abs(g - w) <= 1 for g, w in zip(got, want)), (touch, got, want)


def test_key_and_midi_round_trip():
    """an FM-1 key press goes out as a strength; that strength sent back in strikes the engine as the key did, within
    1 (7-bit MIDI: where the curve rises faster than 1 a step, the next velocity up; the steepest is the soft end)"""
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
    assert all(0 <= b - e <= 1 for b, e in zip(back, eng)), (eng, sent, back)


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
    """the sequencer records a MIDI note's velocity after TOUCH (once) and the arpeggiator steps at it, under FULL
    and LIGHT; the arpeggiator's MIDI out is the strength (the velocity sent in)"""
    ls = [f"50 midi 0xB0 40 {resp}", "100 btn 11", "300 midi 0xB0 61 1", "400 btn 11", "950 btn 12"]
    t = 1000
    for v in (1, 33, 90, 127):
        ls += [f"{t} midi 0x90 64 {v}", f"{t + 100} midi 0x80 64 0",
               f"{t + 150} expect state sqvel {ext_vel(v, 'MEDIUM', 96)}"]   # (at key-up)
        t += 200
    ls += [f"{t} btn 12", f"{t + 50} btn 11"]
    t += 300
    ls += [f"{t} midi 0xB0 52 1"]                                   # ARP MODE up
    arp_t = t
    for v in (1, 47, 127):
        ls += [f"{t + 50} midi 0x90 67 {v}", f"{t + 150} expect state arpv {ext_vel(v, 'MEDIUM', 96)}",
               f"{t + 250} midi 0x80 67 0"]
        t += 300
    r = hostrun.run(f"vlay-seq-{resp}", ls, end_ms=t + 100, env=CURVE)
    outs = [(int(ms), int(v)) for ms, v in re.findall(r"^\s*(\d+) ms  MIDI out 90 67 (\d+)$", r.out, re.M)]
    for i, v in enumerate((1, 47, 127)):
        step = [o for ms, o in outs if arp_t + 50 + 300 * i <= ms < arp_t + 250 + 300 * i]
        assert step and all(o == v for o in step), (v, step)
