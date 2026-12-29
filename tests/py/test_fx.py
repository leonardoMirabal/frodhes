# SPDX-License-Identifier: GPL-3.0-only
"""Effects chain sanity on the host build (IMPLEMENTATION-v3 §9): every effect is driven by its panel MIDI CC,
stays finite and below full scale, and does what it is for (echo at the delay time, a reverb tail that ends in
exact silence, the tremolo moving the image between left and right, ...)."""
import os
import subprocess
import wave

import numpy as np
import pytest

import hostrun  # noqa: E402  (tests/py: the per-worker render paths)

ROOT = os.path.join(os.path.dirname(__file__), "..", "..")
BIN = os.path.join(ROOT, "build", "host", "frodhes")
FS = 44100


@pytest.fixture(scope="module", autouse=True)
def host_build():
    subprocess.run(["make", "-C", ROOT, "build/host/frodhes"], check=True, capture_output=True)


def run(tag, ccs, notes, end_ms):
    out = hostrun.out(f"fx-{tag}")
    lines = [f"20 midi 0xB0 {cc} {v}" for cc, v in ccs]
    for t, n, v, dur in notes:
        lines += [f"{t} midi 0x90 {n} {v}", f"{t + dur} midi 0x80 {n} 0"]
    lines.sort(key=lambda l: int(l.split()[0]))         # the host runs the script in time order (chords: all on first)
    lines.append(f"{end_ms} end")
    open(out + ".txt", "w").write("\n".join(lines) + "\n")
    subprocess.run([BIN, out, out + ".txt"], check=True, capture_output=True)
    w = wave.open(out + ".wav")
    x = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").astype(float).reshape(-1, 2)
    return x[:, 0], x[:, 1]


def rms_db(x):
    return 20 * np.log10(np.sqrt(np.mean(x * x)) / 32767 + 1e-12)


def seg(x, t0, t1):
    return x[int(t0 * FS):int(t1 * FS)]


def mono(L, R):
    """(L + R) / 2: the mono sum, where the dry width's side cancels (fx.c fx_width, stage 2: L = M + S, R = M - S);
    the mono effects' laws are read there (they were read on L while L == R)"""
    return (np.asarray(L, float) + np.asarray(R, float)) / 2


def test_dry_chain_is_clean():
    L, R = run("dry", [(81, 0), (91, 0)], [(100, 60, 100, 400)], 3000)
    M, S = mono(L, R), (np.asarray(L, float) - np.asarray(R, float)) / 2
    assert np.max(np.abs(L)) < 32000 and np.max(np.abs(R)) < 32000
    assert 10 * np.log10(np.mean(S ** 2) / np.mean(M ** 2)) < -18   # (L == R until stage 2: the dry width's side only)
    assert rms_db(seg(L, 2.5, 3.0)) < -90 and rms_db(seg(R, 2.5, 3.0)) < -90   # the damped note ends


def test_delay_echoes():
    # TIME 64 -> 20 ms * 74^(64/127) ~ 175 ms; a short note, then echoes after it
    L, R = run("dly", [(88, 48), (89, 100), (90, 64)], [(100, 72, 110, 60)], 2500)
    assert rms_db(seg(L, 0.6, 1.2)) > -60          # echoes ring after the damped note
    L0, _ = run("dly0", [(81, 0), (91, 0)], [(100, 72, 110, 60)], 2500)
    assert rms_db(seg(L0, 0.6, 1.2)) < rms_db(seg(L, 0.6, 1.2)) - 20


def test_reverb_tail_and_silence():
    L, R = run("rev", [(91, 100)], [(100, 60, 110, 200)], 9000)
    assert rms_db(seg(L, 0.5, 1.0)) > -60          # a tail after the damper
    assert not np.array_equal(L, R)                # stereo
    assert np.max(np.abs(seg(L, 8.5, 9.0))) <= 2   # and it ends (near) silent


def test_tremolo_autopan_moves():
    L, R = run("trem", [(17, 64), (18, 127), (19, 80)], [(100, 64, 100, 2500)], 2700)
    l = np.sqrt(np.convolve(seg(L, 0.3, 2.3) ** 2, np.ones(2205) / 2205, "valid"))
    r = np.sqrt(np.convolve(seg(R, 0.3, 2.3) ** 2, np.ones(2205) / 2205, "valid"))
    pan = (l - r) / (l + r + 1e-9)                   # the image position, independent of the note's decay
    assert np.std(pan) > 0.3 and np.min(pan) < -0.3 < 0.3 < np.max(pan)


@pytest.mark.parametrize("name,ccs", [("chorus", [(85, 64), (86, 100), (87, 40)]),
                                      ("phaser", [(85, 127), (86, 120), (87, 60)]),
                                      ("drive", [(81, 110)]),
                                      ("wah", [(17, 127), (18, 100), (19, 80)]),
                                      ("tape", [(88, 80), (89, 90), (90, 70)]),
                                      ("all", [(81, 60), (17, 64), (18, 80), (85, 127), (86, 80), (88, 48),
                                               (89, 70), (91, 80)])])
def test_effect_finite_and_bounded(name, ccs):
    L, R = run(name, ccs, [(100, 48, 127, 800), (150, 64, 127, 800), (200, 71, 127, 800)], 2500)
    assert np.all(np.isfinite(L)) and np.max(np.abs(L)) < 32767 and np.max(np.abs(R)) < 32767
    assert rms_db(seg(L, 0.2, 0.8)) > -50


def test_noise_knock_at_key_up():
    """NOISE: the damper's knock and felt noise follow the key-up, and only then."""
    base = [(81, 0), (91, 0), (119, 127)]
    Lq, _ = run("noise0", base + [(104, 0)], [(100, 64, 100, 500)], 1200)
    Ln, _ = run("noise1", base + [(104, 127)], [(100, 64, 100, 500)], 1200)
    pre = slice(int(0.3 * FS), int(0.55 * FS))
    assert np.array_equal(Lq[pre], Ln[pre])                     # identical before the key-up
    post = slice(int(0.6 * FS), int(0.7 * FS))
    assert np.sum((Ln[post] - Lq[post]) ** 2) > 0               # something added after it


def test_compressor_narrows_dynamics():
    # soft (v 40) and hard (v 120) A3, dry vs COMP on at AMOUNT 127: the level gap must shrink by >= 4 dB
    notes = [(100, 57, 40, 700), (1000, 57, 120, 700)]
    base = [(81, 0), (91, 0)]
    def gap(ccs):
        L, _ = run("cmp" + str(len(ccs)), base + ccs, notes, 1900)
        return rms_db(seg(L, 1.02, 1.4)) - rms_db(seg(L, 0.12, 0.5))
    g_off, g_on = gap([]), gap([(106, 127), (107, 127), (108, 0), (109, 40)])
    assert g_off > 10 and g_on < g_off - 4, (g_off, g_on)


def test_phaser_and_chorus_together():
    # the split (0.4): both on at once, finite, stereo, and different from either alone
    both, _ = run("phcho", [(12, 127), (13, 100), (85, 64), (86, 100)], [(100, 60, 100, 1500)], 1800)
    pha, _ = run("phonly", [(12, 127), (13, 100)], [(100, 60, 100, 1500)], 1800)
    assert np.max(np.abs(both)) < 32767 and np.isfinite(both).all()
    assert rms_db(seg(both - pha, 0.2, 1.5)) > rms_db(seg(both, 0.2, 1.5)) - 20


def test_level_trim():
    # LEVEL (CC 110, 0.8): 64 = 0 dB, 0 = -12 dB, 0.1875 dB a step; it scales everything after the effects
    notes = [(100, 57, 100, 600)]
    ref, _ = run("lvl64", [(81, 0), (91, 0), (110, 64)], notes, 800)
    lo, _ = run("lvl0", [(81, 0), (91, 0), (110, 0)], notes, 800)
    d = rms_db(seg(lo, 0.12, 0.6)) - rms_db(seg(ref, 0.12, 0.6))
    assert abs(d + 12.0) < 0.5, d


def centroid(x):
    sp = np.abs(np.fft.rfft(x * np.hanning(len(x))))
    fr = np.fft.rfftfreq(len(x), 1 / FS)
    return float(np.sum(sp * fr) / np.sum(sp))


def band_db(x, f0, f1):
    sp = np.abs(np.fft.rfft(x * np.hanning(len(x)))) ** 2
    fr = np.fft.rfftfreq(len(x), 1 / FS)
    return 10 * np.log10(np.sum(sp[(fr >= f0) & (fr < f1)]) + 1e-12)


# the FILTER (0.9.3): CC 70 TYPE in 7 bands of 18.3 (OFF 0-18, LP12 19-36, LP18 37-54, HP12 55-73, HP18 74-91,
# BP 92-109, NOTCH 110-127), 74 cutoff,
# 71 resonance, 72 LFO amount; the LFO: 75 shape in 6 bands (square: 86-106), 76 rate
CHORD = [(100, n, 110, 1600) for n in (48, 55, 60, 64, 67, 72, 76)]


def test_filter_off_is_transparent():
    L0, _ = run("flt0", [(81, 0), (91, 0), (70, 0)], CHORD, 1900)
    L1, _ = run("flt1", [(81, 0), (91, 0), (70, 20), (74, 127), (72, 0), (71, 0)], CHORD, 1900)   # LP wide open: 16 kHz
    a, b = seg(L0, 0.3, 1.5), seg(L1, 0.3, 1.5)
    assert abs(rms_db(a) - rms_db(b)) < 0.5          # the open low-pass changes nothing audible
    assert np.max(np.abs(L1)) < 32000


def test_filter_types_do_their_job():
    dry, _ = run("fltd", [(81, 0), (91, 0), (70, 0), (72, 0)], CHORD, 1900)   # (OFF: settings persist between runs)
    lp, _ = run("fltlp", [(81, 0), (91, 0), (70, 20), (74, 40), (71, 0), (72, 0)], CHORD, 1900)   # LP ~200 Hz
    hp, _ = run("flthp", [(81, 0), (91, 0), (70, 64), (74, 90), (71, 0), (72, 0)], CHORD, 1900)   # HP ~2 kHz
    d, l, h = (seg(x, 0.3, 1.5) for x in (dry, lp, hp))
    assert band_db(l, 1000, 8000) < band_db(d, 1000, 8000) - 20      # the low-pass takes the highs away
    assert band_db(h, 50, 400) < band_db(d, 50, 400) - 20            # the high-pass the lows
    assert centroid(l) < centroid(d) < centroid(h)
    for x in (l, h):
        assert np.all(np.isfinite(x)) and np.max(np.abs(x)) < 32000


def test_filter_resonance_and_lfo():
    q0, _ = run("fltq0", [(81, 0), (91, 0), (106, 0), (70, 20), (74, 60), (71, 0), (72, 0)], CHORD, 1900)
    q1, _ = run("fltq1", [(81, 0), (91, 0), (106, 0), (70, 20), (74, 60), (71, 127), (72, 0)], CHORD, 1900)
    fc = 30 * (16000 / 30) ** (60 * 2 / 254)                         # the card's cutoff for 60
    a, b = seg(q0, 0.3, 1.5), seg(q1, 0.3, 1.5)
    assert band_db(b, fc / 1.3, fc * 1.3) > band_db(a, fc / 1.3, fc * 1.3) + 6   # resonance: a peak at the cutoff
    assert np.all(np.isfinite(b)) and np.max(np.abs(b)) < 32700
    # the LFO (square, ~2 Hz, full depth) moves the cutoff: the brightness changes over time
    m, _ = run("fltlfo", [(81, 0), (91, 0), (106, 0), (70, 20), (74, 70), (72, 127), (75, 96), (76, 88)], CHORD, 1900)
    cs = [centroid(seg(m, t, t + 0.1)) for t in np.arange(0.3, 1.4, 0.1)]
    assert max(cs) > 1.3 * min(cs)                   # (LP12: the centroid swings ~1.5x)


def lfo_rate_shown(v, half):
    """the rate the SPEED / RATE card shows (params.c F_HZ / F_HZH): 0.5 * 24^(v/127) Hz, halved for F_HZH"""
    hz = 0.5 * 24 ** (v / 127)
    return hz / 2 if half else hz



def band_share(x, lo, hi, n=441):
    """the share of energy in the lo..hi Hz band, in 10 ms frames, with the notes' decay removed"""
    fr = np.fft.rfftfreq(n, 1 / FS)
    m = (fr >= lo) & (fr < hi)
    sh = []
    for i in range(0, len(x) - n, n):
        s = np.abs(np.fft.rfft(x[i:i + n] * np.hanning(n))) ** 2
        sh.append(s[m].sum() / (s.sum() + 1e-9))
    sh = np.array(sh)
    t = np.arange(len(sh))
    return sh - np.polyval(np.polyfit(t, sh, 3), t)

def test_phaser_speed_card_matches_the_sound():
    """the PHASER SPEED card shows the rate the sweep really runs at: fx.c runs the phaser (and the chorus, the same
    code path: FX_LFO_INC >> 1) at half the LFO table's rate, so the card (F_HZH) shows half; one triangle sweep,
    up and down, per cycle moves the notches once.
    The probe (2026-12-28): C3..C5 v100 under the pedal, the band share with the phaser on less the same render with it
    off. The chord was C2..C5, read with the phaser on alone: the low register's swung bass (D2b) beats slowly on its
    own, and its band share alone (the phaser off) correlated at the table's period (v64: 0.44, so the card's 0.12
    against the table's 0.31 inverted the proof; 1.0.1's source alone 0.35 there too, its phaser on top of it 0.34 /
    0.06). The phaser's code is unchanged; the source's share is now taken out, and the bass, whose beats are what
    the share read, is out of the chord. On 1.0.1 the new probe reads 0.64 / -0.23 (v40), 0.69 / -0.27, 0.52 / -0.25;
    here 0.42 / -0.07, 0.68 / -0.11, 0.44 / -0.13. It still fails a phaser at the table's rate (>> 0: v40 0.41 /
    0.45, v90 0.37 / 0.27) and at a quarter of it (>> 2: v40 -0.07 / 0.19)"""
    for v in (40, 64, 90):
        chord = [(100, n, 100, 5800) for n in (48, 55, 60, 64, 67, 72)]
        cc = [(81, 0), (91, 0), (64, 127), (13, 127), (16, 0), (14, v)]
        on, _ = run(f"phrate{v}", cc + [(85, 127)], chord, 6000)
        off, _ = run(f"phrate{v}-off", cc + [(85, 0)], chord, 6000)
        sh, fps = band_share(seg(on, 0.5, 5.9), 300, 3000) - band_share(seg(off, 0.5, 5.9), 300, 3000), FS / 441
        corr = lambda hz: np.corrcoef(sh[:-int(round(fps / hz))], sh[int(round(fps / hz)):])[0, 1]
        shown, table = lfo_rate_shown(v, half=True), lfo_rate_shown(v, half=False)
        # the sweep repeats at the rate the card shows; at the table's rate (half its period) it is a time-reversed
        # half sweep, so it does not correlate
        assert corr(shown) > 0.15 and corr(shown) > corr(table) + 0.1, (v, corr(shown), corr(table))


def test_tremolo_shape_is_a_rounded_square():
    """TREM SHAPE bends the sine toward a square: the gain still swings once down and once up per cycle at every
    SHAPE (0.9.3: above SHAPE 18 the shaping overflowed 32 bits and the gain chattered, up to 20 swings a cycle;
    0.9.4's F12 AM TREMOLO had SHAPE 90); and more SHAPE spends more of the cycle near the ends (0.9.5: up to SHAPE 64;
    above it is the amp law, test_tremolo_amp_law)"""
    pre = [(81, 0), (91, 0), (64, 127)]
    chord = [(200, n, 100, 3800) for n in (48, 55, 60, 64, 67, 72)]
    ref = mono(*run("shape-ref", pre, chord, 4000))
    hz = lfo_rate_shown(40, half=False)
    flat = []
    for s in (0, 18, 30, 48, 64):
        L = mono(*run(f"shape{s}", pre + [(17, 64), (21, 80), (18, 127), (19, 40), (22, s)], chord, 4000))
        n = 32
        g = (np.sqrt(np.mean(seg(L, 0.5, 3.5)[:len(seg(L, 0.5, 3.5)) // n * n].reshape(-1, n) ** 2, axis=1))
             / (np.sqrt(np.mean(seg(ref, 0.5, 3.5)[:len(seg(ref, 0.5, 3.5)) // n * n].reshape(-1, n) ** 2, axis=1)) + 1e-9))
        h = (g > 0.5 * g.max()).astype(int)
        swings = np.sum(np.abs(np.diff(h))) / (3.0 * hz)
        assert abs(swings - 2) < 0.4, (s, swings)
        flat.append(np.mean((g > 0.9 * g.max()) | (g < 0.1 * g.max())))
    assert all(b >= a - 0.02 for a, b in zip(flat, flat[1:])) and flat[-1] > flat[0] + 0.2, flat


def _trem_gain_db(tag, shape, depth=127, rate=60, extra=()):
    """the AM tremolo's gain (dB, 64-sample frames, smoothed) on a held chord against the same chord dry. Per frame the
    least-squares gain from the dry to the tremolo's (sum L ref / sum ref^2), 2026-12-28. Until then the ratio of the
    frames' RMS: where the gain moves steeply within a frame (SHAPE 64's squared edges), that is the root of the mean
    square gain, weighted by where the chord's energy falls in the frame (a 64-sample frame is a fifth of C3's cycle):
    +1.8 dB (sd 0.9) over the least-squares gain at -45..-30 dB, where the edges are read. On the low / mid-register
    sound SHAPE 64's fall share moved with the frame size (0.478 / 0.500 / 0.489 at 64 / 128 / 256 samples). The
    least-squares gain is the energy-weighted mean gain: SHAPE 64 0.494, 65 0.495, 127 0.649, 0 0.500; a known warped
    gain on the dry chord (0.45 / 0.50 / 0.55) reads 0.451 / 0.500 / 0.549"""
    pre = [(81, 0), (91, 0)]
    chord = [(200, n, 100, 3800) for n in (48, 55, 60, 64, 67, 72)]
    ref = mono(*run("amp-ref", pre, chord, 4000))
    L = mono(*run(tag, pre + [(17, 64), (21, 127), (18, depth), (19, rate), (22, shape)] + list(extra), chord, 4000))
    n = 64
    fr = lambda x: x[:len(x) // n * n].reshape(-1, n)
    a, b = fr(seg(L, 0.6, 3.6)), fr(seg(ref, 0.6, 3.6))
    g = 20 * np.log10(np.abs((a * b).sum(axis=1)) / ((b * b).sum(axis=1) + 1e-9) + 1e-6)
    return np.convolve(g, np.ones(9) / 9, "valid"), L, ref


def _fall_share(g):
    """the share of the cycle from a top to the next dip"""
    x = g - g.mean()
    ac = np.correlate(x, x, "full")[len(x) - 1:]
    per = int(np.argmax(ac[40:]) + 40)
    h = per // 2
    mx = [i for i in range(h, len(g) - h) if g[i] == g[i - h:i + h].max()]
    mn = [i for i in range(h, len(g) - h) if g[i] == g[i - h:i + h].min()]
    fs = [(min(b for b in mn if b > a) - a) / per for a in mx if any(b > a for b in mn)]
    return float(np.mean(fs))


def _edge_share(g, f=0.2):
    """the fall's share of the cycle from the edges: the time the gain takes to fall from f of the span below the top to f
    above the floor, over that plus the rise back between the same two levels. The warp is linear within each half
    (fx.c tw_amp_sub), so this is the warp's share exactly, also on a squared, flat-topped shape (SHAPE 30..64), where
    _fall_share's arg-max lands anywhere on the plateau (0.34 at SHAPE 30 and 64, a symmetric shape)"""
    hi, lo = g.max() - f * (g.max() - g.min()), g.min() + f * (g.max() - g.min())
    st, t0, falls, rises = None, 0, [], []
    for i, v in enumerate(g):
        if st != "low" and v < lo:
            if st == "fall":
                falls.append(i - t0)
            st = "low"
        elif st == "low" and v > lo:
            st, t0 = "rise", i
        elif st != "high" and v > hi:
            if st == "rise":
                rises.append(i - t0)
            st = "high"
        elif st == "high" and v < hi:
            st, t0 = "fall", i
    assert len(falls) >= 4 and len(rises) >= 4, (falls, rises)
    return float(np.mean(falls) / (np.mean(falls) + np.mean(rises)))


def test_tremolo_amp_law():
    """TREM SHAPE 65..127 (0.9.5): the amp law. At 127 the dip is slower than the rise (the fall ~65 % of the cycle;
    the plain sine at SHAPE 0: half), the level is that of SHAPE 0 within 1 dB (FX_TREM_MK), the deepest setting
    still swings by 15 dB or more, and SHAPE 64 / 65 meet (no step in the knob). The fall's share at 64 / 65 is read off
    the edges (_edge_share): SHAPE 64 is squared flat at the top, where _fall_share is not defined"""
    g0, L0, ref = _trem_gain_db("amp0", 0)
    g127, L127, _ = _trem_gain_db("amp127", 127)
    assert abs(_fall_share(g0) - 0.5) < 0.05, _fall_share(g0)
    assert 0.6 < _fall_share(g127) < 0.72, _fall_share(g127)
    lv = lambda x: 10 * np.log10(np.mean(seg(x, 0.6, 3.6) ** 2))
    assert abs(lv(L127) - lv(L0)) < 1.0, (lv(L127), lv(L0))
    assert g127.max() - g127.min() > 15, (g127.max(), g127.min())
    g64, _, _ = _trem_gain_db("amp64", 64)
    g65, _, _ = _trem_gain_db("amp65", 65)
    g64, g65 = np.clip(g64, -40, None), np.clip(g65, -40, None)    # (SHAPE 64's dip is silence: below -40 dB alike)
    assert abs((g64.max() - g64.min()) - (g65.max() - g65.min())) < 1.0, (g64.min(), g65.min())
    # the fall's share meets at 64 / 65 (0.495 / 0.490 measured, 2026-10-24) and is the law's 0.5 + 0.15 a at 127 (0.649)
    assert abs(_edge_share(g64) - 0.5) < 0.02 and abs(_edge_share(g64) - _edge_share(g65)) < 0.04, (_edge_share(g64), _edge_share(g65))
    assert abs(_edge_share(g127) - 0.65) < 0.02, _edge_share(g127)


def test_tremolo_shape_sweep_does_not_click():
    """SHAPE swept through the whole range (and DEPTH moved) under a held chord: no click, AM and PAN"""
    from test_delay_tape import clicks
    for mode in (127, 0):
        moves = [(400 + 120 * k, 22, v) for k, v in enumerate(range(0, 128, 8))]
        moves += [(2500, 18, 40), (2800, 18, 127), (3100, 22, 64), (3300, 22, 127)]
        out = hostrun.out(f"fx-ampsweep{mode}")
        lines = [f"20 midi 0xB0 {c} {v}" for c, v in ((81, 0), (91, 0), (17, 64), (21, mode), (18, 127), (19, 70))]
        lines += [f"200 midi 0x90 {n} 110" for n in (41, 48, 55, 60, 64, 67)]
        lines += [f"{t} midi 0xB0 {c} {v}" for t, c, v in moves]
        lines += [f"3700 midi 0x80 {n} 0" for n in (41, 48, 55, 60, 64, 67)] + ["4200 end"]
        open(out + ".txt", "w").write("\n".join(lines) + "\n")
        subprocess.run([BIN, out, out + ".txt"], check=True, capture_output=True)
        w = wave.open(out + ".wav")
        x = np.frombuffer(w.readframes(w.getnframes()), dtype="<i2").astype(float).reshape(-1, 2)
        assert clicks(x[:, 0]) == 0 and clicks(x[:, 1]) == 0, mode
