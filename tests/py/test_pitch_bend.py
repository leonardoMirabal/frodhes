# SPDX-License-Identifier: GPL-3.0-only
"""MIDI pitch bend (0xE0, +-2 semitones) on the Rhodes engine (engine.c eng_bend_set, rhodes.c rh_retune), and from
0.9.17 (GitHub #63) on VIBES and MARIMBA (bars.c bar_retune: the same checks below the chord ones). A held C4 /
A1 / C6 bent to +8191 / -8192 lands within 1 cent of the target pitch, a note struck while bent is in tune, a sweep
does not click (the largest sample step stays at the unbent note's, scaled by the highest pitch reached) and leaves the
level where it was (0.1 dB), CC 121 resets the bend. A block the bend moved in retunes every sounding voice (rh_retune;
0.9.5 - 0.9.12 a quarter of them a block): a full chord follows a fast bend with no detune between its notes, every note
in tune, and a sweep over a full chord neither clicks nor moves the level. The engine alone (CC 119 RAW): the pitch, not the effects."""
import os
import re
import sys

import numpy as np
import pytest

sys.path.insert(0, os.path.dirname(__file__))
from hostrun import FS, run, voices  # noqa: E402

NOTES = {"C4": 60, "A1": 33, "C6": 84}
T_ON, T_BEND = 100, 1000                 # ms: the strike, the bend
MEAS = (1.6, 3.6)                        # s: the window the pitch is read in
UP, DOWN = 8191, -8192


def bend_ev(t, b):
    v = b + 8192
    return f"{t} midi 0xE0 {v & 127} {v >> 7}"


def ratio(b):
    return 2.0 ** (b / 8192 * 2 / 12)


def cents(a, b):
    return 1200 * np.log2(a / b)


def take(tag, n, extra=(), on=T_ON, end=4000):
    ev = ["40 midi 0xB0 119 127", f"{on} midi 0x90 {n} 100", f"{end - 100} midi 0x80 {n} 0"] + list(extra)
    return run(f"bend-{tag}", ev, end)


def f0_of(x, guess, span=0.05):
    """the fundamental's frequency: the peak of the Hann-windowed spectrum near guess, refined by golden-section search
    on the windowed DTFT (better than 0.001 Hz on a 2 s window)"""
    x = np.asarray(x, float)
    x = x - x.mean()
    w = np.hanning(len(x))
    t = np.arange(len(x)) / FS
    xw = x * w

    def mag(f):
        return -abs(np.dot(xw, np.exp(-2j * np.pi * f * t)))

    fs = np.linspace(guess * (1 - span), guess * (1 + span), 401)
    f = fs[int(np.argmin([mag(q) for q in fs]))]
    a, b = f - (fs[1] - fs[0]), f + (fs[1] - fs[0])
    g = (np.sqrt(5) - 1) / 2
    c, d = b - g * (b - a), a + g * (b - a)
    for _ in range(40):
        if mag(c) < mag(d):
            b, d = d, c
            c = b - g * (b - a)
        else:
            a, c = c, d
            d = a + g * (b - a)
    return (a + b) / 2


def pitch(r, n, b=0):
    """the fundamental's frequency in the measuring window (the guess: equal temperament, bent by b)"""
    return f0_of(r.seg(*MEAS), 440.0 * 2 ** ((n - 69) / 12) * ratio(b))


_ref = {}


def ref(name):
    if name not in _ref:
        _ref[name] = take(f"ref-{name}", NOTES[name])
    return _ref[name]


@pytest.mark.parametrize("name", list(NOTES))
@pytest.mark.parametrize("b", [UP, DOWN], ids=["up", "down"])
def test_held_note_bends_to_the_target(name, b):
    n = NOTES[name]
    f_ref = pitch(ref(name), n)
    r = take(f"held-{name}-{b}", n, [bend_ev(T_BEND, b), f"{T_BEND + 10} expect state bend {b}"])
    f = pitch(r, n, b)
    err = cents(f / f_ref, ratio(b))
    assert abs(err) < 1.0, f"{name} bent {b}: {f:.4f} Hz vs {f_ref:.4f} x {ratio(b):.6f}: {err:+.3f} cents"


@pytest.mark.parametrize("name", list(NOTES))
def test_new_note_while_bent_is_in_tune(name):
    n = NOTES[name]
    f_ref = pitch(ref(name), n)
    r = take(f"new-{name}", n, [bend_ev(50, UP)])
    err = cents(pitch(r, n, UP) / f_ref, ratio(UP))
    assert abs(err) < 1.0, f"{name} struck at +{UP}: {err:+.3f} cents"


def sweep(t0, b_from, b_to, ms=500, step=5):
    """a bend from b_from to b_to and back, an event every step ms"""
    ev, k = [], ms // step
    for i in range(k + 1):
        ev.append(bend_ev(t0 + i * step, round(b_from + (b_to - b_from) * i / k)))
    for i in range(1, k + 1):
        ev.append(bend_ev(t0 + ms + i * step, round(b_to + (b_from - b_to) * i / k)))
    return ev


def max_step(x):
    return float(np.max(np.abs(np.diff(np.asarray(x, float)))))


@pytest.mark.parametrize("name", list(NOTES))
@pytest.mark.parametrize("b", [UP, DOWN], ids=["up", "down"])
def test_sweep_no_click_level_back(name, b):
    n = NOTES[name]
    a = ref(name)
    r = take(f"sweep-{name}-{b}", n, sweep(T_BEND, 0, b) + [f"{T_BEND + 1100} expect state bend 0"])
    win = (T_BEND / 1000 - 0.05, T_BEND / 1000 + 1.1)
    s_ref, s = max_step(a.seg(*win)), max_step(r.seg(*win))
    # THRESHOLD: 1.04 (was 1.01; coordinator sign-off 2026-11-09): a bent note plays +3.1 % H1 / +0.8 dB H2 over the
    # unbent one (C4 at the bend's peak, FFT), the same on 0.9.9: the retune's own, not a click
    lim = s_ref * max(1.0, ratio(b)) * 1.04 + 1
    assert s <= lim, f"{name} sweep to {b}: max step {s:.0f} vs unbent {s_ref:.0f} (limit {lim:.0f})"
    lv = 20 * np.log10(np.sqrt(np.mean(r.seg(2.5, 3.5) ** 2)) / np.sqrt(np.mean(a.seg(2.5, 3.5) ** 2)))
    assert abs(lv) < 0.1, f"{name} after the sweep to {b}: level {lv:+.3f} dB"


def test_cc121_resets_and_back_in_tune():
    n = NOTES["C4"]
    f_ref = pitch(ref("C4"), n)
    r = take("cc121", n, [bend_ev(T_BEND, UP), f"{T_BEND + 200} midi 0xB0 121 0", f"{T_BEND + 210} expect state bend 0"])
    err = cents(pitch(r, n), f_ref)
    assert abs(err) < 0.2, f"after CC 121: {err:+.3f} cents"


def test_bend_zero_is_the_unbent_render():
    """a bend to +8191 and back to 8192 before the note: the render is the unbent one, sample for sample"""
    r = take("zero", NOTES["C4"], [bend_ev(20, UP), bend_ev(30, 0)])
    a = ref("C4")
    assert np.array_equal(r.L, a.L) and np.array_equal(r.R, a.R)


BARS = {"VIBES": 0, "MARIMBA": 127}       # CC 79 (test_cc79_selectors.py)
BAR_NOTES = {"C4": 60, "F3": 53, "C6": 84}
# per type: the bend (ms), the pitch window (s), the sweep's half length (ms), the level window after it (s): the
# MARIMBA's note is gone in about a second, so it is bent and read early
BT = {"VIBES": (1000, (1.2, 2.2), 500, (2.3, 2.8)), "MARIMBA": (250, (0.35, 0.75), 100, (0.5, 0.7))}


def bar_take(tag, ty, n, extra=(), on=T_ON, end=4000):
    ev = [f"30 midi 0xB0 79 {BARS[ty]}", "40 midi 0xB0 119 127", f"{on} midi 0x90 {n} 100",
          f"{end - 100} midi 0x80 {n} 0"] + list(extra)
    return run(f"bend-{ty}-{tag}", ev, end)


_bref = {}


def bar_ref(ty, name):
    if (ty, name) not in _bref:
        _bref[ty, name] = bar_take(f"ref-{name}", ty, BAR_NOTES[name])
    return _bref[ty, name]


def bar_pitch(r, ty, n, b=0):
    return f0_of(r.seg(*BT[ty][1]), 440.0 * 2 ** ((n - 69) / 12) * ratio(b))


@pytest.mark.parametrize("ty", list(BARS))
@pytest.mark.parametrize("name", list(BAR_NOTES))
@pytest.mark.parametrize("b", [UP, DOWN], ids=["up", "down"])
def test_bars_held_note_bends_to_the_target(ty, name, b):
    """a held bar bent to the end: the fundamental moves by the bend within 1 cent of the unbent note"""
    n, tb = BAR_NOTES[name], BT[ty][0]
    f_ref = bar_pitch(bar_ref(ty, name), ty, n)
    r = bar_take(f"held-{name}-{b}", ty, n, [bend_ev(tb, b), f"{tb + 10} expect state bend {b}"])
    err = cents(bar_pitch(r, ty, n, b) / f_ref, ratio(b))
    assert abs(err) < 1.0, f"{ty} {name} bent {b}: {err:+.3f} cents"


@pytest.mark.parametrize("ty", list(BARS))
def test_bars_new_note_while_bent_is_in_tune(ty):
    n = BAR_NOTES["C4"]
    f_ref = bar_pitch(bar_ref(ty, "C4"), ty, n)
    r = bar_take("new", ty, n, [bend_ev(50, UP)])
    err = cents(bar_pitch(r, ty, n, UP) / f_ref, ratio(UP))
    assert abs(err) < 1.0, f"{ty} struck at +{UP}: {err:+.3f} cents"


@pytest.mark.parametrize("ty", list(BARS))
@pytest.mark.parametrize("b", [UP, DOWN], ids=["up", "down"])
def test_bars_sweep_no_click_level_back(ty, b):
    """a sweep to the end and back: no step larger than the unbent note's (scaled by the pitch reached, the Rhodes
    test's 1.04), and the level after it within 0.4 dB of the unbent note's. THRESHOLD 0.4 (the Rhodes: 0.1): a bar
    is a coupled pair (the bar and its tube trade energy at their beat); the sweep moves the beat's phase, so the level
    after it swings around the unbent one (VIBES C4: +0.12 dB 0.3 s after, -0.21 dB 1-3.5 s after; MARIMBA +-0.2). A
    single resonator keeps its amplitude over the retune (bars.c bar_retune: the state at the new frequency; 0.02 dB
    off without it over a sweep)"""
    n, (tb, _, half, lw) = BAR_NOTES["C4"], BT[ty]
    a = bar_ref(ty, "C4")
    r = bar_take(f"sweep-{b}", ty, n, sweep(tb, 0, b, ms=half) + [f"{tb + 2 * half + 50} expect state bend 0"])
    win = (tb / 1000 - 0.05, (tb + 2 * half) / 1000 + 0.1)
    s_ref, s = max_step(a.seg(*win)), max_step(r.seg(*win))
    lim = s_ref * max(1.0, ratio(b)) * 1.04 + 1
    assert s <= lim, f"{ty} sweep to {b}: max step {s:.0f} vs unbent {s_ref:.0f} (limit {lim:.0f})"
    lv = 20 * np.log10(np.sqrt(np.mean(r.seg(*lw) ** 2)) / np.sqrt(np.mean(a.seg(*lw) ** 2)))
    assert abs(lv) < 0.4, f"{ty} after the sweep to {b}: level {lv:+.3f} dB"


@pytest.mark.parametrize("ty", list(BARS))
def test_bars_restrike_while_bent_is_in_tune(ty):
    """a held bar bent up, then struck again (its upper slots light again: bars.c bar_relight retunes them): in tune"""
    n, tb = BAR_NOTES["C4"], BT[ty][0]
    f_ref = bar_pitch(bar_ref(ty, "C4"), ty, n)
    r = bar_take("restrike", ty, n, [bend_ev(tb - 150, UP), f"{tb - 50} midi 0x90 {n} 110"])
    err = cents(bar_pitch(r, ty, n, UP) / f_ref, ratio(UP))
    assert abs(err) < 1.0, f"{ty} re-struck at +{UP}: {err:+.3f} cents"


@pytest.mark.parametrize("ty", list(BARS))
def test_bars_bend_zero_is_the_unbent_render(ty):
    """a bend away and back before the note, and a bend away and back while it sounds within one block: the render
    is the unbent one, sample for sample"""
    a = bar_ref(ty, "C4")
    r = bar_take("zero", ty, BAR_NOTES["C4"], [bend_ev(20, UP), bend_ev(30, 0)])
    assert np.array_equal(r.L, a.L) and np.array_equal(r.R, a.R)


# ---- the retune spread: a full chord (one note per voice; no note's low partials near another note's fundamental)
CHORD = [36, 40, 43, 47, 50, 53, 57, 58]
BLOCK_MS = 256 * 1000 / FS


def chord(tag, extra=(), end=4000):
    ev = ["40 midi 0xB0 119 127"] + [f"{T_ON + i} midi 0x90 {n} 100" for i, n in enumerate(CHORD)]
    ev += [f"{end - 100} midi 0x80 {n} 0" for n in CHORD] + list(extra)
    return run(f"bend-chord-{tag}", sorted(ev, key=lambda e: int(e.split()[0])), end, check=False)


_chord_ref = {}


def chord_ref():
    if "r" not in _chord_ref:
        _chord_ref["r"] = chord("ref")
    return _chord_ref["r"]


def test_every_voice_retuned_in_the_bends_block():
    """the pending voices after a bend, read every ms: none left after the bend's first block (0.9.13, the audio review
    C3: 0.9.5 - 0.9.12 retuned a quarter of the voices a block, all within 4 blocks)"""
    probes = [f"{t} expect state rtpend ?" for t in range(T_BEND + 1, T_BEND + 40)]
    r = chord("spread", [bend_ev(T_BEND, UP)] + probes, end=1500)
    seen = [(int(t), int(v)) for t, v in re.findall(r"^\s*(\d+) ms  FAIL expect state rtpend = \"\?\" \(is \"(\d+)\"\)",
                                                    r.out, re.M)]
    assert len(seen) == len(probes)
    assert all(m == 0 for _, m in seen), f"voices left to retune after the bend's block: {[m for _, m in seen if m]}"


# ---- a fast bend over a full chord (C3): every voice follows the bend block by block, none behind another
CHORD10 = [36, 40, 43, 47, 50, 53, 57, 58, 62, 65]


def q30_cents(x):
    return 1200 * np.log2(1 + np.asarray(x, float) / 2 ** 30)


@pytest.mark.parametrize("b", [UP, DOWN], ids=["up", "down"])
def test_fast_bend_over_a_full_chord_no_lag_no_detune(b):
    """CHORD10 on every voice (10 at least), a 2-semitone bend in 200 ms (an event every 5 ms) and back: the bend each
    sounding voice is tuned to ("rtbend": the lowest / highest), read every ms: no detune between the voices (0.9.12:
    up to ~20 cents), and each voice steps no further a block than the bend itself moved since the block before
    (0.9.12: ~23-cent steps, 4 blocks of the bend at once)"""
    nv = voices()
    notes = CHORD10[:max(8, min(nv, len(CHORD10)))]
    ev = ["40 midi 0xB0 119 127"] + [f"{T_ON + i} midi 0x90 {n} 100" for i, n in enumerate(notes)]
    ev += sweep(T_BEND, 0, b, ms=200, step=5)
    ev += [f"{t} expect state rtbend ?" for t in range(T_BEND - 5, T_BEND + 420)]
    ev += [f"{t} expect state bend ?" for t in range(T_BEND - 5, T_BEND + 420)]
    ev += [f"1900 midi 0x80 {n} 0" for n in notes]
    r = run(f"bend-fast-{b}", sorted(ev, key=lambda e: int(e.split()[0])), 2000, check=False)
    det, step, blk = fast_bend_numbers(r, b)
    assert det < 0.01, f"detune between the chord's voices during the bend: {det:.2f} cents"
    assert step <= blk + 0.1, f"a voice stepped {step:.2f} cents at once (the bend: {blk:.2f} a block at most)"


def fast_bend_numbers(r, b):
    """from the "rtbend" probes (every ms) and the "bend" ones: the largest detune between two sounding voices, a
    voice's largest step from one probe to the next, and the bend's own largest move between two probes a block apart
    (cents)"""
    rows = re.findall(r"^\s*\d+ ms  FAIL expect state rtbend = \"\?\" \(is \"([-0-9,]+)\"\)", r.out, re.M)
    bends = [int(x) for x in re.findall(r"^\s*\d+ ms  FAIL expect state bend = \"\?\" \(is \"(-?\d+)\"\)", r.out, re.M)]
    assert len(rows) == 425 and len(bends) == 425
    tb = np.array([[np.nan if x == "-" else q30_cents(int(x)) for x in row.split(",")] for row in rows])
    det = float(np.nanmax(np.nanmax(tb, 1) - np.nanmin(tb, 1)))
    step = float(np.nanmax(np.abs(np.diff(tb, axis=0))))
    bc = 1200 * np.log2(ratio(np.array(bends, float)))
    k = int(np.ceil(BLOCK_MS))
    blk = float(np.max(np.abs(bc[k:] - bc[:-k])))
    return det, step, blk


@pytest.mark.parametrize("b", [UP, DOWN], ids=["up", "down"])
def test_chord_every_note_bends_to_the_target(b):
    a = chord_ref()
    r = chord(f"held-{b}", [bend_ev(T_BEND, b)])
    for n in CHORD:
        g = 440.0 * 2 ** ((n - 69) / 12)
        f_ref = f0_of(a.seg(*MEAS), g, 0.02)
        f = f0_of(r.seg(*MEAS), g * ratio(b), 0.02)
        err = cents(f / f_ref, ratio(b))
        assert abs(err) < 1.0, f"note {n} in the chord bent {b}: {err:+.3f} cents"


def chord_step_limit(b, win):
    """the largest sample step the chord takes HELD at the pitches the sweep passes through (unbent, and bent to 1/4,
    1/2, 3/4 and all of b from before the window), x 1.01 + 1. It was the unbent chord's x the highest pitch ratio:
    the chord's largest step is where its partials meet in phase, which a bend moves: on the low / mid-register sound
    (2026-12-28) the chord held bent to +8191 steps 309 over the window, over that scaling's 292 (unbent 257) with no
    sweep at all (1.0.1: 181 over 175), and the sweep's 311 falls 0.54 s after the bend starts, at its peak, not at it"""
    st = [max_step(chord_ref().seg(*win))]
    for f in (0.25, 0.5, 0.75, 1.0):
        st.append(max_step(chord(f"held-{b}-{f}", [bend_ev(T_BEND - 900, round(b * f))]).seg(*win)))
    # (x 1.01 -> x 1.025, re-measured 2026-12-29 on lowreg 1a1cb2a7's per-key smoothing: the sweep up peaks 316 against
    # the held chords' 253 .. 311, 1.6 % over them: the sweep passes pitches between the five held ones, where the
    # partials can meet higher; 1.0.1 181 over 175. The 400 LSB click below still fails it)
    return max(st) * 1.025 + 1, st


@pytest.mark.parametrize("b", [UP, DOWN], ids=["up", "down"])
def test_chord_sweep_no_click_level_back(b):
    a = chord_ref()
    r = chord(f"sweep-{b}", sweep(T_BEND, 0, b))
    win = (T_BEND / 1000 - 0.05, T_BEND / 1000 + 1.1)
    s = max_step(r.seg(*win))
    lim, st = chord_step_limit(b, win)
    assert s <= lim, f"chord sweep to {b}: max step {s:.0f} vs held {[round(x) for x in st]} (limit {lim:.0f})"
    # (the check still sees a click: one sample 400 LSB off, at the sweep's peak, where the chord is loudest)
    x = np.asarray(r.seg(*win), float).copy()
    i = int(np.argmax(np.abs(x[int(0.5 * FS):int(0.6 * FS)]))) + int(0.5 * FS)
    x[i] -= 400 * np.sign(x[i])
    assert max_step(x) > lim, (max_step(x), lim)
    lv = 20 * np.log10(np.sqrt(np.mean(r.seg(2.5, 3.5) ** 2)) / np.sqrt(np.mean(a.seg(2.5, 3.5) ** 2)))
    assert abs(lv) < 0.1, f"the chord after the sweep to {b}: level {lv:+.3f} dB"
