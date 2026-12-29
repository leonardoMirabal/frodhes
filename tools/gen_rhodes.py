#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Generate the Frodhes voice tables from the physics (IMPLEMENTATION-v3 §6).

    tools/gen_rhodes.py            -> firmware/gen/rhodes_tables.h  +  docs/model/data/rhodes_spec.json

Per key 21..108: FE tine + tuning spring (tine_fe), 2-DOF tine-bar normal modes (tinebar), overtone modes, strike
weights, coefficients for the MC3 kernel, pickup family and offset, gain and kill. Per hammer band: the coupled
contact simulation (hammer) gives the force-pulse shapes, the velocity -> amplitude and contact-rate laws. Pickup
tables per gap family from the closed-form flux (pickup). The float spec (rhodes_spec.json) feeds the golden model
(tools/rhodes_model.py); the header feeds the C engine. Output is deterministic (byte-identical every run).

Inputs: docs/model/data/params.json (priors until the reference fit), docs/model/data/tine_lengths.csv.
The tine FE results come from docs/model/data/rhodes_pins.json (tools/rhodes_pins.py: the same header on every
machine), the pickup drive's bisected excursions from docs/model/data/rhodes_drive_pins.json (pickup_drive);
--repin recomputes both here after a model change (--repin-drive: the drive's alone).
"""
import hashlib
import json
import math
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import hammer as hm        # noqa: E402
import pickup as pu        # noqa: E402
import rhodes_pins as rp   # noqa: E402
import tine_fe as fe       # noqa: E402
import tinebar as tbm      # noqa: E402

GEN_VERSION = 1
FS = 44100.0
KEY_LO, KEY_HI = 21, 108
NM = 4                      # V1 V2 O1 O2 (the spec's fifth, H1, is never live: no slot in the table)
NBAND, NLAYER, PLEN = 5, 8, 64
PU_N = 2048
S_MAX_GAP2 = 32.0
LAYER_V = [8, 24, 40, 56, 72, 88, 104, 120]
ROM_LO, ROM_HI = 0xFFC00000, 0xFFCFFFFF
PHI_BIAS = 1 << 28                                   # the pickup table's Phi~ bias (pickup_tables)
Q30, Q29, Q28, Q25, Q16, Q15, Q12 = 1 << 30, 1 << 29, 1 << 28, 1 << 25, 1 << 16, 32767, 1 << 12


def midi_hz(n):
    return 440.0 * 2 ** ((n - 69) / 12)


def load_params():
    return json.load(open(os.path.join(ROOT, "docs/model/data/params.json")))


# ---------------------------------------------------------------- per-key physics
def tine_lengths():
    L = fe.load_lengths(os.path.join(ROOT, "docs/model/data/tine_lengths.csv"))
    keys = sorted(L)
    out = {}
    for n in range(KEY_LO, KEY_HI + 1):
        if n in L:
            out[n] = L[n]
        else:                                         # log-log extrapolation over the nearest 12 keys (§6.1)
            near = keys[:12] if n < keys[0] else keys[-12:]
            x = np.log([midi_hz(k) for k in near]); y = np.log([L[k] for k in near])
            a, b = np.polyfit(x, y, 1)
            out[n] = float(np.exp(a * np.log(midi_hz(n)) + b))
    return out


def t60_v1(p, n, key="t60_v1"):
    c = p[key]
    pts = c["points"]
    if n <= pts[0][0]:
        return pts[0][1]
    if n >= pts[-1][0]:
        return max(pts[-1][1] * 2 ** (-(n - pts[-1][0]) / c["halve_keys"]), c["floor_s"])
    xs = [q[0] for q in pts]
    return float(np.exp(np.interp(n, xs, [math.log(q[1]) for q in pts])))


def bar_cents(p, n):
    pts = p["tinebar"]["bar_cents_points"]
    return float(np.interp(n, [q[0] for q in pts], [q[1] for q in pts]))


def release_t60(p, n):
    r = p["release_t60"]
    for k in sorted(int(x) for x in r if x.isdigit()):
        if n <= k:
            return float(r[str(k)])
    return 0.2


def band_of(p, n):
    fk = p["bands"]["first_key"]
    b = 0
    for i, k in enumerate(fk):
        if n >= k:
            b = i
    return b


def family_of(p, n):
    for lo, hi in p["pickup"]["family0_keys"]:
        if lo <= n <= hi:
            return 0
    return 1


def jit(p, n, what):
    """The per-key jitter (S2): a deterministic number in [-1, 1) from the key, the quantity and params.json
    jitter.seed (a hash, so adding a quantity never moves the others). 0 when params.json has no "jitter"."""
    j = p.get("jitter")
    if not j:
        return 0.0
    h = hashlib.sha256(("%s:%d:%s" % (j["seed"], n, what)).encode()).digest()
    return int.from_bytes(h[:8], "little") / 2.0 ** 63 - 1.0


def jit_pct(p, n, what):
    """1 + jitter[what + "_pct"] % x jit (the multiplicative jitter of one quantity)"""
    return 1.0 + p.get("jitter", {}).get(what + "_pct", 0.0) / 100.0 * jit(p, n, what)


def whirl(p, n, v1):
    """The beat partner in the V2 slot (S1, the "whirl" of a real tine: its two polarisations exchange energy, a
    slow wobble of the level and a double decay): a second mode beat_hz above or below V1 (the side and the beat
    seeded per key), weight w re V1 (tapered over taper_keys at both ends of the range), T60 t60_ratio x V1's
    (seeded in the range), the same release. V1's own pitch never moves. None outside params.json whirl.keys
    (the slot then keeps the tone-bar mode, or nothing on the v2_drop keys)."""
    w = p.get("whirl")
    if not w or not (w["keys"][0] <= n <= w["keys"][1]):
        return None
    pts = w["beat_hz_points"]
    beat = float(np.interp(n, [q[0] for q in pts], [q[1] for q in pts])) * jit_pct(p, n, "beat")
    side = 1.0 if jit(p, n, "side") >= 0 else -1.0
    lo, hi = w["keys"]
    t = w["taper_keys"]
    edge = min(1.0, (n - lo + 1) / (t + 1), (hi - n + 1) / (t + 1))
    ww = w["w"] * edge * jit_pct(p, n, "w")
    if w.get("pitch_cents_max"):                         # the sum's pitch swings by w / (1 - w) x beat at the trough
        beat = min(beat, (2 ** (w["pitch_cents_max"] / 1200) - 1) * v1["f"] * (1 - ww) / ww)
    r0, r1 = w["t60_ratio"]
    ratio = r0 + (r1 - r0) * 0.5 * (jit(p, n, "t60_ratio") + 1.0)
    return dict(name="V2", f=v1["f"] + side * beat, t60=v1["t60"] * ratio, t60_rel=v1["t60_rel"],
                amp=v1["amp"] * ww, beat_hz=side * beat, w_rel=ww)


def strike_m(p, n):
    s = p["strike"]
    return s["lo_m"] + (s["hi_m"] - s["lo_m"]) * (n - KEY_LO) / (KEY_HI - KEY_LO)


PINS = None                 # {midi: FE results} from docs/model/data/rhodes_pins.json (build(); rhodes_pins.py)
DRIVE_PINS_PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "docs", "model", "data",
                               "rhodes_drive_pins.json")
REPIN_DRIVE = False         # build(repin=True): pickup_drive writes this machine's bisection into DRIVE_PINS_PATH


def fe_key(p, n, L):
    """The tine FE results of key n on this machine: spring mass (None: the bare tine is already below f0), the 6
    partials (Hz), the mass-normalised mode shapes at the strike point and the tip. Their last bits depend on the
    LAPACK build, so the tables use the pinned copies (rhodes_pins.py)."""
    try:
        ms = fe.tune_spring(L, midi_hz(n), p["spring_pos"])
    except ValueError:
        ms = None
    tine = fe.Tine(L, p["spring_pos"], ms or 0.0)
    f, sh = tine.modes(6)
    xc = min(strike_m(p, n), 0.9 * L)
    return dict(L=L, ms=ms, f=[float(x) for x in f], psi_c=[sh(xc, m) for m in range(6)],
                psi_t=[sh(L, m) for m in range(6)])


def key_physics(p, n, L):
    """Float description of one key: modes (f, T60 hold, T60 release, amplitude per unit impulse at the tip)."""
    f0 = midi_hz(n)
    tb = p["tinebar"]
    # the tine's own target: the bar sits bar_cents above it; the 2-DOF retune then puts V1 exactly on f0
    fr = PINS[n] if PINS else fe_key(p, n, L)
    if PINS:
        assert abs(fr["L"] / L - 1) < 1e-12, "key %d: tine length %r is not the pinned %r" % (n, L, fr["L"])
    ms = fr["ms"] or 0.0
    f = np.array(fr["f"])
    psi_c, psi_t = fr["psi_c"], fr["psi_t"]
    T1 = t60_v1(p, n) * jit_pct(p, n, "t60")            # S2: each tine its own Q (V1, the overtones follow)
    Tot = t60_v1(p, n, "t60_overtones") * jit_pct(p, n, "t60") if "t60_overtones" in p else T1   # O1 / O2's scale
    sig_t = 6.907755 / (T1 * tb["tine_t60_frac"])
    sig_b = 6.907755 / (T1 * tb["bar_t60_mult"])
    sys_ = tbm.TineBar(f[0], f[0] * 2 ** (bar_cents(p, n) / 1200), tb["k_rel"], tb["mu"], sig_t, sig_b)
    sys_ = tbm.retune(sys_, f0, pick="tine")
    held = sys_.modes()
    iv1 = tbm.tine_mode(held, sys_.f_t)          # V1 = the tine mode (S3: not the bar mode on keys 104-108)
    order = [iv1, 1 - iv1]
    Trel = release_t60(p, n)
    sig_d = 6.907755 / Trel - sig_t
    rel = sys_.with_damper(max(sig_d, 0.0)).modes()
    # match release modes to sustain modes by eigenvalue continuity (§6.3): follow each eigenvalue as the felt
    # damping grows in small steps (matching by weight would swap them: with the felt on, the bar mode rings longest)
    track = [complex(-s, 2 * math.pi * fq) for fq, s, _ in held]
    idx = [0, 1]
    for frac in np.linspace(0.05, 1.0, 20):
        cur = sys_.with_damper(max(sig_d, 0.0) * frac).modes()
        lc = [complex(-s, 2 * math.pi * fq) for fq, s, _ in cur]
        for i in range(2):
            idx[i] = int(np.argmin([abs(track[i] - c) for c in lc]))
            track[i] = lc[idx[i]]
    rel_by_held = {i: rel[idx[i]] for i in range(2)}
    gtip = psi_c[0] * psi_t[0]
    modes = []
    for slot, i in enumerate(order):
        fq, s, r = held[i]
        fr, sr, _ = rel_by_held[i]
        modes.append(dict(name=["V1", "V2"][slot], f=fq, t60=6.907755 / s, t60_rel=6.907755 / sr,
                          amp=gtip * 2 * abs(r)))
    partner = whirl(p, n, modes[0])                     # S1: the V2 slot holds the beat partner on its keys
    if partner:
        modes[1] = partner
    elif any(lo <= n <= hi for lo, hi in p.get("v2_drop", {}).get("keys", [])):
        modes[1] = dict(name="V2", f=0.0, t60=1.0, t60_rel=1.0, amp=0.0)      # O1: the tone-bar mode left out
    ex = p["overtone_damping_exp"]
    for m, name in ((1, "O1"), (2, "O2")):
        fq = f0 * f[m] / f[0]
        t60 = Tot * tb["tine_t60_frac"] / (f[m] / f[0]) ** ex
        modes.append(dict(name=name, f=fq, t60=t60, t60_rel=min(t60, Trel),
                          amp=psi_c[m] * psi_t[m] / (2 * math.pi * f[m])))
    modes.append(dict(name="H1", f=0.0, t60=1.0, t60_rel=1.0, amp=0.0))      # Phase 3
    return dict(midi=n, f0=f0, L=L, spring_g=ms * 1e3, ratios=[float(f[1] / f[0]), float(f[2] / f[0])],
                band=band_of(p, n), fam=family_of(p, n), modes=modes,
                off=p["pickup"]["off_gap"] + p.get("jitter", {}).get("off_gap", 0.0) * jit(p, n, "off"),
                fe_modes=[(float(f0 * f[m] / f[0]), float(sig_t * (f[m] / f[0]) ** ex), float(psi_c[m]))
                          for m in range(6)])


# ---------------------------------------------------------------- hammer pulses
def hammer_speed(p, v):
    h = p["hammer"]
    return h["v_max"] * 2 ** (-h["range_db"] / 6.0206 * (1 - (v - 1) / 126))


def shore_E(S):
    """Young's modulus (Pa) of a rubber of Shore A hardness S (Gent 1958: E = 0.0981 (56 + 7.62336 S) /
    (0.137505 (254 - 2.54 S)) MPa)."""
    return 0.0981 * (56 + 7.62336 * S) / (0.137505 * (254 - 2.54 * S)) * 1e6


def band_K(p, b):
    """Hertz contact stiffness K (N/m^1.5) of the band's hammer tip on the tine: F = K e^1.5, K = 4/3 E* sqrt(Re),
    E* = E / (1 - nu^2) (rubber nu = 0.5; the steel's compliance is negligible), Re = sqrt(R_tip R_tine) for the
    crossed tip / tine cylinders. Tip hardness and size per band from the service manual (R05 W1/W2): 30/50/70/90
    Shore A neoprene, 1/4" .. 7/16"; the top band is maple wrapped in shrink tube (E_wrap, ESTIMATE)."""
    h = p["hammer"]
    bd = p["bands"]
    S = bd["shore"][b]
    E = shore_E(S) if S else h["E_wrap"]
    R_tip = 0.5 * bd["tip_in"][b] * 0.0254
    Re = math.sqrt(R_tip * 0.5 * fe.D_TINE)
    return 4.0 / 3.0 * E / (1 - 0.25) * math.sqrt(Re)


def hammer_mass(p, k):
    """Effective hammer mass at the tip (kg): the whole hammer (R02, 11 g) where the tine is heavy at the strike line,
    but never more than the tine's own effective mass there (mode 1, 1 / phi^2) / m_eff_ratio. A flexible hammer
    shank lends the tip only the mass within reach of the contact time (the short treble contacts see little
    more than the tip), and a regulated instrument gives one clean strike: with a heavier tip the hammer follows
    the tine and strikes it 2..12 times (the FM-1 scan's holes). m_eff_ratio = 3 is the single-contact bound of a
    two-mass collision (the tine returns faster than the hammer recoils when m_tine < 3 m_hammer)."""
    h = p["hammer"]
    m1 = 1.0 / k["fe_modes"][0][2] ** 2
    return min(h["mass_kg"], m1 / h["m_eff_ratio"])


def contact_cases(p, k, vels):
    h = p["hammer"]
    K = band_K(p, k["band"]) * jit_pct(p, k["midi"], "contact") ** 2.5   # S2: contact time ~ K^-0.4
    return [dict(v=hammer_speed(p, v), m_h=hammer_mass(p, k), K=K, p=h["p"], alpha=h["alpha"], modes=k["fe_modes"])
            for v in vels]


V_ANCH = [1, 8, 24, 40, 56, 72, 88, 104, 120, 127]   # velocity anchors of the per-key amplitude / rate laws


def area_resample(F, n=PLEN):
    """n samples spanning the contact, each the mean of F over its cell (the impulse is kept, spikes are not
    point-sampled away), peak-normalised to 32767."""
    m = len(F)
    if m < 2:
        F = np.array([F[0] if m else 0.0, 0.0]); m = 2
    C = np.concatenate([[0.0], np.cumsum(F)])            # integral at cell edges 0..m
    x = np.linspace(0, m - 1, n)                          # sample centres in F's index space
    lo = np.clip(x - 0.5 * (m - 1) / (n - 1), -0.5, m - 0.5) + 0.5
    hi = np.clip(x + 0.5 * (m - 1) / (n - 1), -0.5, m - 0.5) + 0.5
    I = lambda t: np.interp(t, np.arange(m + 1), C)
    sh = (I(hi) - I(lo)) / np.maximum(hi - lo, 1e-12)
    return [int(round(q * 32767 / max(sh.max(), 1e-30))) for q in sh]


def key_pulses_all(p, phys):
    """Every key's own coupled hammer-tine contact (§6.6; one batch over keys x velocity anchors): the force shape
    at the 8 layer velocities (64 points over the contact, peak 32767), and at every anchor the pulse rate (Q12
    samples of the shape per output sample) and the peak force (Q15 re the key's strongest anchor). Ints, exactly
    what the C tables hold. The hammer is its effective mass at the tip on a Hertz rubber tip of the key's band."""
    keys = sorted(phys)
    cases = []
    for n in keys:
        cases += contact_cases(p, phys[n], V_ANCH)
    res = hm.contact_batch(cases, fs=FS, t_max=0.03)
    out = {}
    for i, n in enumerate(keys):
        sims = dict(zip(V_ANCH, res[i * len(V_ANCH):(i + 1) * len(V_ANCH)]))
        # the pulse window: a light hammer can be caught again by the returning tine half a period later (a second,
        # weaker contact that comes and goes with velocity). The window is a fixed multiple of the first contact,
        # the same multiple at every velocity of the key, so the shape's time base stays continuous in velocity
        seg = {v: contact_segments(sims[v]["F"]) for v in V_ANCH}
        ratio = min(8.0, max(sg[-1][1] / sg[0][1] for sg in seg.values()))
        win = {v: ratio * seg[v][0][1] for v in V_ANCH}            # samples of the 16x grid
        shapes = []
        for v in LAYER_V:
            F = sims[v]["F"]
            nn = max(2, int(round(win[v])))
            F = np.concatenate([F, np.zeros(max(0, nn - len(F)))])[:nn]
            shapes.append(area_resample(F))
        dt = sims[V_ANCH[0]]["dt"]
        fmax = max(sims[v]["F"].max() for v in V_ANCH)
        prate = [int(round(64.0 / (win[v] * dt * FS) * Q12)) for v in V_ANCH]
        pamp = [max(1, int(round(sims[v]["F"].max() / fmax * 32767))) for v in V_ANCH]
        assert all(0 < q < 2 ** 31 for q in prate), prate
        out[n] = dict(shapes=shapes, prate=prate, pamp=pamp, pamp_phys=list(pamp), K=cases[i * len(V_ANCH)]["K"],
                      tc_ms=[seg[v][0][1] * dt * 1e3 for v in V_ANCH], win_ms=[win[v] * dt * 1e3 for v in V_ANCH],
                      ncont=[len(seg[v]) for v in V_ANCH])
    return out


def contact_segments(F, min_frac=0.005):
    """[(start, end)] sample ranges (16x grid) of the separate strikes carrying >= min_frac of the impulse."""
    on = F > 0
    e = np.flatnonzero(np.diff(np.concatenate([[0], on.astype(int), [0]])))
    segs = [(int(e[j]), int(e[j + 1])) for j in range(0, len(e), 2)]
    merged = []                                   # a gap shorter than half the contact so far is one strike whose
    for sg in segs:                               # face chatters on the tine's high modes, not a second strike
        if merged and sg[0] - merged[-1][1] < 0.5 * (merged[-1][1] - merged[-1][0]):
            merged[-1] = (merged[-1][0], sg[1])
        else:
            merged.append(sg)
    tot = float(F.sum())
    keep = [sg for sg in merged if F[sg[0]:sg[1]].sum() >= min_frac * tot]
    return keep or merged[:1]


def h2_over_h1(y, f0, t0=0.03, t1=0.30):
    """H2/H1 (dB) of a rendered note over [t0, t1] (zero-padded Hann FFT, +-3 % bands)."""
    seg = y[int(t0 * FS):int(t1 * FS)]
    S = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), 1 << 18)) ** 2
    fr = np.fft.rfftfreq(1 << 18, 1 / FS)
    pw = lambda f: float(np.sum(S[(fr >= 0.97 * f) & (fr <= 1.03 * f)]))
    return 10 * math.log10(max(pw(2 * f0), 1e-30) / max(pw(f0), 1e-30))


def voicing_h2_target(p, n):
    pts = p["voicing"]["h2_v100_points"]
    return float(np.interp(n, [q[0] for q in pts], [q[1] for q in pts]))


def voice_pickups(p, spec_keys, fams):
    """Voicing (what a technician does with the pickup distance, R05 W3 / W6): the tip's swing against the gap sets
    the bark, so each key's tip scale (all its b) is set so that a v = 100 strike has the H2/H1 of
    params voicing.h2_v100_points (mostly fundamental at mf; the bark then grows with the swing toward v = 127).
    H2/H1 grows ~1 dB per dB of tip swing at these levels, so a few multiplicative steps converge."""
    import rhodes_model as gm
    for it in range(5):
        y = gm.render_batch(spec_keys, fams, [100] * len(spec_keys), 0.35)
        err = []
        for spec, r in zip(spec_keys, y):
            e = voicing_h2_target(p, spec["midi"]) - h2_over_h1(r, spec["f0"])
            err.append(e)
            s = 10 ** (float(np.clip(e, -12, 12)) / 20)
            bmax = max(abs(m["b"]) for m in spec["modes"]) * s
            if bmax * Q30 >= 2 ** 31 - 1:
                s *= (2 ** 31 - 2) / (bmax * Q30)
            for m in spec["modes"]:
                m["b"] *= s
        print("voicing %d: H2/H1 at v100, worst error %.2f dB" % (it, float(np.max(np.abs(err)))), file=sys.stderr)


def _pspec(seg):
    """mean-square spectrum (Parseval: a band's bins sum to its mean square in the window), Hann, zero-padded"""
    w = np.hanning(len(seg))
    nf = max(1 << 16, len(seg))
    X = np.abs(np.fft.rfft(seg * w, nf)) ** 2
    return np.fft.rfftfreq(nf, 1 / FS), 2.0 * X / (nf * float(np.sum(w * w)))


def tine_band_db(y, f0):
    """the tine-mode band (6.3-7.7 f0) in 0-20 ms re H1 (f0 +-25 %) in 30-300 ms of a rendered note, dB (the reference
    study's measure; NaN where the band reaches 20 kHz)"""
    if 7.7 * f0 >= 20000:
        return float("nan")
    fa, Sa = _pspec(y[:int(0.02 * FS)])
    fb, Sb = _pspec(y[int(0.03 * FS):int(0.30 * FS)])
    bd = lambda fr, S, lo, hi: float(np.sum(S[(fr >= lo) & (fr < hi)])) + 1e-30
    return 10 * math.log10(bd(fa, Sa, 6.3 * f0, 7.7 * f0) / bd(fb, Sb, 0.75 * f0, 1.25 * f0))


def strike_fit(p, spec_keys, fams):
    """S2 (0.9.10, the reference study, finding 4): the tine's 2nd mode (O1, at 6.3-6.9 f0, inharmonic) rang 20-37 dB
    over the reference's in the upper register. Per key from params strike_fit.tine_v127_points' first key up, O1's
    force weight is turned down (never up from its physical weight) until the tine-mode band at v = 127 (0-20 ms re
    the 30-300 ms H1) is no stronger than the points (-40 dB at key 72, -55 at 84, -65 at 96). The golden model's
    numbers (the host C engine within ~1 dB); a few multiplicative steps (O1 is the band where it binds)."""
    import rhodes_model as gm
    sf = p.get("strike_fit")
    if not sf:
        return
    tp = sf["tine_v127_points"]
    sel = [s for s in spec_keys if s["midi"] >= tp[0][0]]
    want = {s["midi"]: float(np.interp(s["midi"], [q[0] for q in tp], [q[1] for q in tp])) for s in sel}
    trim = {s["midi"]: 0.0 for s in sel}
    for it in range(sf.get("iterations", 6)):
        y = gm.render_batch(sel, fams, [127] * len(sel), 0.30)
        worst = 0.0
        for spec, r in zip(sel, y):
            n = spec["midi"]
            tine = tine_band_db(r, spec["f0"])
            e = want[n] - tine if tine == tine else 0.0
            # down from the physics; back up toward it (half the error) where an earlier step went too far
            step = min(float(np.clip(e, -24.0, 6.0)) * (1.0 if e < 0 else 0.5), -trim[n])
            step = max(step, -60.0 - trim[n])
            trim[n] += step
            worst = max(worst, -e)
            spec["modes"][2]["b"] *= 10 ** (step / 20)
        print("strike fit %d: tine band worst %.2f dB over its target" % (it, worst), file=sys.stderr)
    for spec in sel:
        spec["o1_trim_db"] = trim[spec["midi"]]
def bark_h1(y, f0, t0=0.03, t1=0.15):
    """(bark, H1) of a rendered note over [t0, t1]: bark = H2..H5 re H1 (dB, the harmonics under 0.45 fs), H1 its
    level (dB, any reference); zero-padded Hann FFT, +-3 % bands"""
    seg = y[int(t0 * FS):int(t1 * FS)]
    S = np.abs(np.fft.rfft(seg * np.hanning(len(seg)), 1 << 16)) ** 2
    fr = np.fft.rfftfreq(1 << 16, 1 / FS)
    pw = lambda f: float(np.sum(S[(fr >= 0.97 * f) & (fr <= 1.03 * f)])) + 1e-30
    hs = [pw(k * f0) for k in range(1, 6) if k * f0 < 0.45 * FS]
    return 10 * math.log10(sum(hs[1:]) / hs[0]) if len(hs) > 1 else -99.0, 10 * math.log10(hs[0])


def drive_targets(p, n):
    """the pickup drive's targets for key n (params.json pickup_drive): the bark (dB) at each velocity anchor (flat
    at the soft colour up to the knee, then slope dB per velocity step, a soft corner corner_vel wide (10-90 %)), and
    the H1 saturation (dB of H1 from v64 to v127; None: the fundamental's velocity law stays as it is)"""
    c = p["pickup_drive"]
    ip = lambda pts: float(np.interp(n, [q[0] for q in pts], [q[1] for q in pts]))
    b0 = ip(c["soft_bark_points"])
    w = c["corner_vel"] / 4.39
    if n >= c["no_rise_key"]:
        bt = [b0] * len(V_ANCH)
    else:
        vk = ip(c["knee_points"])
        bt = [b0 + c["slope_db_per_vel"] * w * float(np.logaddexp(0.0, (v - vk) / w)) for v in V_ANCH]
    sp = c["h1_sat_points"]                     # [midi, dB], interpolated; above the last key: the law unchanged
    sat = ip(sp) if sp and n <= sp[-1][0] else None   # (empty: the fundamental's own law on every key)
    return bt, sat


def h1_sat_curve(L, d64, w):
    """the fundamental's velocity law with a saturating top: L (dB re v127 per anchor, the law as it was) shifted up
    by c and soft-limited at 0 dB (corner w dB), c chosen so that H1(v127) - H1(v64) = d64; re its own v127"""
    L = np.asarray(L, float)
    i127 = len(V_ANCH) - 1
    f = lambda c: -w * np.logaddexp(0.0, -(L + c) / w)
    v64 = lambda c: float(np.interp(64, V_ANCH, f(c) - f(c)[i127]))
    lo, hi = -60.0, 60.0
    for _ in range(60):                                  # v64(c) rises toward 0 as c grows
        c = 0.5 * (lo + hi)
        lo, hi = (c, hi) if v64(c) < -d64 else (lo, c)
    T = f(c)
    return T - T[i127]


def drive_pins(mdb, step, midis, anchors):
    """the pickup drive's bisected excursions (dB per key and anchor) as solved on the reference Mac
    (docs/model/data/rhodes_drive_pins.json). Where a key's target is the physical swing itself (bark_physical with
    no offset at that key) the answer is 0 dB and the bisection, comparing two measures equal to the last bits, ends
    on float noise inside its final bracket (-3e-8 or -1.5e-7 dB); the integer rounding downstream turned that noise
    into different header words on Linux (key 31, 2026-12-29). Each job takes the pinned value when it lies within 4
    of its final brackets of this machine's own result (the same solution to the solver's accuracy), else this
    machine's (a model change: --repin). --repin writes this machine's results."""
    key = ["%d/%d" % (m, a) for m, a in zip(midis, anchors)]
    if REPIN_DRIVE:
        txt = "{\n" + ",\n".join(' "%s": %r' % (k, float(v)) for k, v in zip(key, mdb)) + "\n}\n"
        assert [json.loads(txt)[k] for k in key] == [float(v) for v in mdb]
        open(DRIVE_PINS_PATH, "w").write(txt)
        return mdb
    if not os.path.exists(DRIVE_PINS_PATH):
        print("rhodes_drive_pins.json is missing (python3 tools/gen_rhodes.py --repin): the drive's bisection is this "
              "machine's and the tables may differ in the last bits", file=sys.stderr)
        return mdb
    pins = json.load(open(DRIVE_PINS_PATH))
    out, stale = mdb.copy(), 0
    for j, k in enumerate(key):
        v = pins.get(k)
        if v is not None and abs(v - mdb[j]) <= 4 * step[j]:
            out[j] = v
        else:
            stale += 1
    if stale:
        print("rhodes_drive_pins.json: %d of %d excursions stale (python3 tools/gen_rhodes.py --repin): this "
              "machine's used" % (stale, len(key)), file=sys.stderr)
    return out


def pickup_drive(p, spec_keys, fams):
    """S1a, the pickup drive (params.json pickup_drive): the velocity response of a struck tine heard through its
    pickup. The tine's swing against the pickup sets the bark (the flux function folds when the swing passes the
    offset: the fundamental saturates, H2..H5 take the energy), so each key gets an excursion law per velocity
    anchor (pdrv: the force the modes get) that holds the soft colour flat up to the key's knee and then grows the
    bark slope dB per velocity step, and an output gain law (pgf: gain x pdrv) that gives the fundamental its velocity law:
    as it was where pickup_drive.h1_sat names no saturation, else saturating by h1_sat dB from v64 to v127. The
    physical force law (pamp) stays for the knock, the key-up noises and the thump cap. Solved with the golden model
    (bisection on the excursion per key and anchor), so the C engine plays the same numbers."""
    import rhodes_model as gm
    c = p["pickup_drive"]
    nk, na = len(spec_keys), len(V_ANCH)
    BT = np.zeros((nk, na))
    SAT = []
    for k, spec in enumerate(spec_keys):
        bt, sat = drive_targets(p, spec["midi"])
        BT[k] = bt
        SAT.append(sat)
    jobs = [(k, a) for k in range(nk) for a in range(na)]
    vels = [V_ANCH[a] for k, a in jobs]

    def measure(mdb):
        """bark, H1 of every (key, anchor) with the excursion x 10^(mdb / 20) (the b scaled: the force is linear)"""
        specs = []
        for (k, a), m in zip(jobs, mdb):
            s = dict(spec_keys[k])
            s["modes"] = [dict(md, b=md["b"] * 10 ** (m / 20)) for md in spec_keys[k]["modes"]]
            specs.append(s)
        y = gm.render_batch(specs, fams, vels, c.get("dur_s", 0.16))
        r = [bark_h1(yy, spec_keys[k]["f0"]) for yy, (k, a) in zip(y, jobs)]
        return np.array([q[0] for q in r]), np.array([q[1] for q in r])

    bk0, H1o = measure(np.zeros(len(jobs)))               # the fundamental's law as it is
    lo = np.full(len(jobs), float(c.get("min_db", -40.0)))
    hi = np.full(len(jobs), float(c.get("max_db", 40.0)))
    tgt = np.array([BT[k, a] for k, a in jobs])
    phys = bool(c.get("bark_physical"))                    # 0.9.10 (the user: a clean Rhodes at every velocity):
    # the swing is the physical force law's on every key and velocity (0.9.9's through the pickup: clean at the
    # bottom, still brighter with velocity at the top); the targets above are not used, only the gain laws below
    if phys:                                               # (bark_physical_offset_points [[midi, dB]]: the bark
        # that far under the physical law's, interpolated; the top keys' upper partials stand out more since 0.9.9)
        po = c.get("bark_physical_offset_points", [])
        off = np.array([float(np.interp(spec_keys[k]["midi"], [q[0] for q in po], [q[1] for q in po])) if po else 0.0
                        for k, a in jobs])
        tgt = bk0 + off
        hi = np.zeros(len(jobs))                           # (never over the physical swing; never more than 3x
        lo = np.minimum(np.maximum(lo, np.minimum(off, 0.0) * 3.0), -1e-3)   # the offset under it:
        # where the bark no longer falls with the swing (soft notes at the top, the pickup's own floor) it stays there)
        phys = not np.any(off)                             # (an offset: solved as before)
    nit = 0 if phys else c.get("iterations", 14)
    step = (hi - lo) / 2.0 ** nit                          # (the bisection's final bracket per job)
    for it in range(nit):
        mid = 0.5 * (lo + hi)
        bk, _ = measure(mid)
        up = bk < tgt
        lo = np.where(up, mid, lo)
        hi = np.where(up, hi, mid)
    mdb = np.zeros(len(jobs)) if phys else 0.5 * (lo + hi)
    if not phys:
        mdb = drive_pins(mdb, step, [spec_keys[k]["midi"] for k, a in jobs], [a for k, a in jobs])
    for kn, sh0, sg in (("tilt", [[64, 0], [127, 1]], -1.0), ("lift", [[64, 1], [104, 0]], 1.0)):
        pts = c.get(f"swing_vel_{kn}_points")              # 2026-12-28 (the seam): the excursion per key and velocity,
        if not pts:                                        # [[midi, dB]] interpolated (0 outside the points' keys) x
            continue                                       # the shape's weight [[velocity, w]] (held past its ends):
        sh = c.get(f"swing_vel_{kn}_shape", sh0)           # tilt = that many dB less drive on the hard strikes, lift
        ks = [q[0] for q in pts]                           # that many more on the soft ones. The 1/16" family's H2
        for j, (k, a) in enumerate(jobs):                  # grows ~13.5 dB from v64 to v104 at the bass swing, the
            m = spec_keys[k]["midi"]                       # 1/32" one's ~9: the slope eased over the keys either side
            t = float(np.interp(m, ks, [q[1] for q in pts])) if ks[0] <= m <= ks[-1] else 0.0
            mdb[j] += sg * t * float(np.interp(V_ANCH[a], [q[0] for q in sh], [q[1] for q in sh]))   # of 32 / 33
    tc = c.get("top_cap")                                  # the swung bass keys' hardest strikes: less swing (the felt's
    if tc and p["voicing"].get("swing_db_points"):         # compression; 2026-12-27: their harmonics over a held
        sp = p["voicing"]["swing_db_points"]               # instrument note's at v110..127), db at v127, none at v0
        if "v_knee" in tc:                                 # "v_knee": the felt saturates: above the knee anchor the
            ka = V_ANCH.index(tc["v_knee"])                # tip swings no further than at the knee (V1's peak, the
            pk = {}                                        # golden model, with the excursion solved above), x the
            for j, (k, a) in enumerate(jobs):              # key's weight; a harder strike never swings less
                if a >= ka:
                    s = dict(spec_keys[k])
                    s["modes"] = [dict(md, b=md["b"] * 10 ** (mdb[j] / 20)) for md in spec_keys[k]["modes"]]
                    pk[(k, a)] = gm.v1_peak(s, V_ANCH[a])
        for j, (k, a) in enumerate(jobs):                  # and below (linear), x the key's swing / full_db (<= 1)
            sw = float(np.interp(spec_keys[k]["midi"], [q[0] for q in sp], [q[1] for q in sp]))
            w = min(1.0, max(0.0, sw / tc["full_db"]))
            v = V_ANCH[a]
            if "v_knee" in tc:
                if w > 0 and a > ka:
                    mdb[j] -= w * max(0.0, 20 * math.log10(pk[(k, a)] / pk[(k, ka)]))
            elif w > 0 and v > tc["v0"]:
                mdb[j] -= tc["db"] * w * (v - tc["v0"]) / (127.0 - tc["v0"])
        if tc.get("mono"):                                 # "mono": a harder strike never swings less: from the
            am = V_ANCH.index(tc["mono"])                  # anchor "mono" up, each anchor's V1 peak at least the
            ix = {kv: j for j, kv in enumerate(jobs)}      # one under it's (the swung keys only)
            for k in range(nk):
                if float(np.interp(spec_keys[k]["midi"], [q[0] for q in sp], [q[1] for q in sp])) <= 0:
                    continue
                prv = None
                for a in range(am, na):
                    j = ix[(k, a)]
                    s = dict(spec_keys[k])
                    s["modes"] = [dict(md, b=md["b"] * 10 ** (mdb[j] / 20)) for md in spec_keys[k]["modes"]]
                    q = gm.v1_peak(s, V_ANCH[a])
                    if prv is not None and q < prv:
                        mdb[j] += 20 * math.log10(prv / q)
                        q = prv
                    prv = q
    bk, H1n = measure(mdb)
    print("pickup drive: bark error worst %.2f dB, median %.2f dB; excursion %.1f .. %.1f dB" % (
        float(np.max(np.abs(bk - tgt))), float(np.median(np.abs(bk - tgt))), float(mdb.min()), float(mdb.max())),
        file=sys.stderr)
    MDB = mdb.reshape(nk, na)
    H1o = H1o.reshape(nk, na)
    H1n = H1n.reshape(nk, na)
    BK = bk.reshape(nk, na)
    for k, spec in enumerate(spec_keys):
        L = H1o[k] - H1o[k, -1]
        if "h1_law" in spec:                             # voice_swing: the fundamental's law before the swing grew
            L = np.array(spec["h1_law"])
        T = L if SAT[k] is None else h1_sat_curve(L, SAT[k], c["h1_corner_db"])
        G = T - (H1n[k] - H1n[k, -1])
        G -= G.max()
        pa = spec["pulse"]["pamp"]
        drv = [pa[a] * 10 ** (MDB[k, a] / 20) for a in range(na)]
        sc = max(drv) / 32767.0
        for md in spec["modes"]:
            md["b"] *= sc
        bmax = max(abs(md["b"]) for md in spec["modes"])
        assert bmax * Q30 < 2 ** 31 - 1, (spec["midi"], bmax)
        spec["pulse"]["pdrv"] = [max(1, int(round(x / sc))) for x in drv]
        # the gain law stored as gain x force (Q16 x Q15 >> 15): the engine interpolates that product and the force
        # between the anchors and divides (rh_init), so the output (~ their product while the swing is small) is
        # linear between anchors: two straight lines multiplied bulged up to 0.6 dB over the next anchor's level
        spec["pulse"]["pgf"] = [max(1, min(65535, int(round(65536 * 10 ** (g / 20) * d / 32768))))
                                for g, d in zip(G, spec["pulse"]["pdrv"])]
        spec["drive"] = dict(m_db=[float(x) for x in MDB[k]], bark=[float(x) for x in BK[k]],
                             bark_t=[float(x) for x in BT[k]], h1_t=[float(x) for x in T],
                             m127=float(10 ** (MDB[k, -1] / 20)), bsc=float(sc))
    # the note's level law (RMS 50..300 ms re v127, Q15, made monotonic): the measure of the note the key-up felt
    # noise, the pedal thud and the thump cap take (rh_left), as the physical force was before the drive
    y = gm.render_batch([spec_keys[k] for k, a in jobs], fams, vels, 0.3)
    lv = np.array([20 * math.log10(float(np.sqrt(np.mean(r[2205:13230] ** 2))) + 1e-12) for r in y]).reshape(nk, na)
    # the whole note's velocity law (H1 and the bark together) smoothed across the keys (a Gaussian, sigma
    # level_smooth_keys): the knee moves 18 velocity steps from key 64 to key 69, so the bark at v127 (and the
    # level it adds) fell 2.8 dB a key there and the v127 level stepped 1.9 dB between neighbours; the reference's
    # range v20..v127 is within 27..31 dB on every register. The correction goes into the gain law (pgf) only
    sk = c.get("level_smooth_keys", 0)
    if sk:
        rel = lv - lv[:, -1:]
        if os.environ.get("GEN_DUMP_REL"):               # the unswung laws, for smooth_rel_ref (study tool)
            json.dump({str(s["midi"]): [float(x) for x in r] for s, r in zip(spec_keys, rel)},
                      open(os.environ["GEN_DUMP_REL"], "w"))
        rin = rel.copy()
        ref = c.get("smooth_rel_ref") or {}
        for k, spec in enumerate(spec_keys):             # voice_swing's keys enter their neighbours' smoothing with
            if "swing_db" in spec and str(spec["midi"]) in ref:   # their unswung law: the keys above stay as they were
                rin[k] = ref[str(spec["midi"])]
        ks = np.arange(nk)
        wt = np.exp(-0.5 * ((ks[:, None] - ks[None, :]) / sk) ** 2)
        sm = (wt @ rin) / wt.sum(axis=1, keepdims=True)
        corr = sm - rel
        print("pickup drive: level smoothing worst %.2f dB" % float(np.abs(corr).max()), file=sys.stderr)
        for k, spec in enumerate(spec_keys):
            spec["pulse"]["pgf"] = [max(1, min(65535, int(round(q * 10 ** (d / 20)))))
                                    for q, d in zip(spec["pulse"]["pgf"], corr[k])]
        lv = lv + corr
    # re-strike headroom: a re-strike keeps the voice's gain, so its force is pdrv(v2) x G(v2) / G(v1) (rhodes.c
    # rh_load_pulse), at most 65535 (mul15s): where the gain law spans more than the force law (the top keys: a flat
    # force, the gain ~25 dB) the force law is scaled down and b up, the product the same
    for k, spec in enumerate(spec_keys):
        pz = spec["pulse"]
        gl = [q / (2.0 * d) for q, d in zip(pz["pgf"], pz["pdrv"])]
        hk = min(1.0, 65535.0 * min(gl) / max(d * g for d, g in zip(pz["pdrv"], gl)))
        if hk < 1.0:
            pz["pdrv"] = [max(1, int(round(d * hk))) for d in pz["pdrv"]]
            pz["pgf"] = [max(1, min(65535, int(round(q * hk)))) for q in pz["pgf"]]
            for md in spec["modes"]:
                md["b"] /= hk
            spec["drive"]["bsc"] /= hk
            assert max(abs(md["b"]) for md in spec["modes"]) * Q30 < 2 ** 31 - 1, spec["midi"]
    for k, spec in enumerate(spec_keys):
        lk = np.maximum.accumulate(lv[k]) - max(lv[k])
        spec["pulse"]["plev"] = [max(1, min(32767, int(round(32767 * 10 ** (x / 20))))) for x in lk]
        if c.get("bark_physical"):                     # 0.9.10: the swing is the physical force law's again, so the
            # note's measure for the noises is 0.9.9's too (the physical force: the noises were set against it; the
            # level law above put a v1 note's felt / thud 3-5 dB over 0.9.9's, test_release_never_louder)
            spec["pulse"]["plev"] = [max(1, min(32767, int(x))) for x in spec["pulse"]["pamp"]]


def voice_swing(p, spec_keys, fams):
    """The low register (2026-12 study): the bass tine's swing and its pickup's rest offset, as a technician voices a
    bass pickup. voice_pickups' one H2 target at v100 left every bass tine swinging ~0.05 of its gap at v127 (the
    hammer physics gives it several gaps), so the pickup ran in its small-signal regime: a sine with a little H2 at
    every velocity, and the partials it makes (H2 ~ swing, H3 ~ swing^2) gone within a second or two. Per key:
    voicing.swing_db_points raises the swing (all the key's b, dB, interpolated; 0 or absent: unchanged), and
    pickup.off_gap_points sets the rest offset (in the 1/32" gap like off_gap, interpolated, divided by the family's
    gap_rel; absent: off_gap). A larger swing through the field is the growl and the slow evolution: the tine stays in
    the field's nonlinear part for seconds, so H2..H5 fade with it instead of within the strike. The fundamental keeps
    its velocity law (h1_law: H1 per anchor before, which pickup_drive's gain law restores): only the partials grow.
    Keys whose swing and offset are unchanged stay byte-identical."""
    import rhodes_model as gm
    sp = p["voicing"].get("swing_db_points")
    op = p["pickup"].get("off_gap_points")
    if not sp and not op:
        return
    ip = lambda pts, n: float(np.interp(n, [q[0] for q in pts], [q[1] for q in pts]))
    sel = []
    for k, spec in enumerate(spec_keys):
        n = spec["midi"]
        d = ip(sp, n) if sp else 0.0
        o = ip(op, n) / p["pickup"]["gap_rel"][spec["fam"]] if op else spec["off"]
        if abs(d) > 1e-9 or abs(o - spec["off"]) > 1e-12:
            sel.append((k, d, o))
    if not sel:
        return
    c = p.get("pickup_drive", {})
    sk = [spec_keys[k] for k, _, _ in sel]
    jobs = [(i, a) for i in range(len(sk)) for a in range(len(V_ANCH))]
    y = gm.render_batch([sk[i] for i, a in jobs], fams, [V_ANCH[a] for i, a in jobs], c.get("dur_s", 0.16))
    h1 = np.array([bark_h1(r, sk[i]["f0"])[1] for r, (i, a) in zip(y, jobs)]).reshape(len(sk), len(V_ANCH))
    for (k, d, o), spec, law in zip(sel, sk, h1):
        g = 10 ** (d / 20)
        for m in spec["modes"]:
            m["b"] *= g
        assert max(abs(m["b"]) for m in spec["modes"]) * Q30 < 2 ** 31 - 1, spec["midi"]
        spec["off"] = float(o)
        if p["voicing"].get("swing_h1_law", 1):          # 0: the level law follows the swung pickup (its H1 compresses)
            spec["h1_law"] = [float(x) for x in law - law[-1]]
        spec["swing_db"] = float(d)
    print("swing: keys %d..%d, %+.1f..%+.1f dB, offsets %.3f..%.3f gap" % (
        sel[0][0] + KEY_LO, sel[-1][0] + KEY_LO, min(d for _, d, _ in sel), max(d for _, d, _ in sel),
        min(o for _, _, o in sel), max(o for _, _, o in sel)), file=sys.stderr)


TOFF_K0, TOFF_N, TOFF_V = 21, 60, (64, 120)   # rhodes.c RH_TOFF_K: keys 21..80, the scale at v64 and at v120


def toff_q7(p, n, t, v=64):
    """TYPE t's offset step at key n and velocity v over its family's own, Q7 as rhodes.c RH_TOFF_K_T (pickup.
    type_off_points: per TYPE index [[midi, x]] or [[midi, x at v64, x at v120]], linear in velocity between, 1 outside
    the points and keys 21..80). The 1/16" family takes half the step in its own gap (S8), so a TYPE played two sounds
    across keys 32 / 33, and EARLY FELT's step took the 1/32" bass keys through their 2nd harmonic's null (36-43: H2
    -40 dB at v100 among -15): the seam keys blend the families' steps, EARLY FELT's stays short of the null. Keys
    53-64 (2026-12-29): the mid register's TYPE steps per key, so one TYPE's 2nd-harmonic null (EARLY FELT's near key
    55) is smoothed without moving the others; keys 65-80 likewise for EARLY FELT's second null near key 77"""
    pts = (p["pickup"].get("type_off_points") or {}).get(str(t))
    if not pts or not pts[0][0] <= n <= pts[-1][0] or not TOFF_K0 <= n < TOFF_K0 + TOFF_N:
        return 128
    q = []
    for c in (1, 2):
        x = float(np.interp(n, [a[0] for a in pts], [a[c] if len(a) > 2 else a[1] for a in pts]))
        q.append(max(0, min(255, int(round(128 * x)))))
    if v <= TOFF_V[0]:
        return q[0]
    if v >= TOFF_V[1]:
        return q[1]
    return q[0] + (q[1] - q[0]) * (v - TOFF_V[0]) // (TOFF_V[1] - TOFF_V[0])   # (as rhodes.c)


TSW_K0, TSW_N = 48, 25                         # rhodes.c RH_TSW: keys 48..72


def tsw_q7(p, n, t):
    """TYPE t's swing scale at key n, Q7 as rhodes.c RH_TSW_T (pickup.type_swing_points: per TYPE index [[midi, dB]],
    linear between, 0 dB outside the points and keys 48..72): x every mode's force gain at the strike. In the mid
    register M1's swing makes the harmonics (H3 at key 57: -12 dB re H1 on every TYPE) and the TYPE's offset barely
    moves them, so the TYPEs drew together (SUITCASE / EARLY FELT); a swing of their own per key parts them"""
    pts = (p["pickup"].get("type_swing_points") or {}).get(str(t))
    if not pts or not pts[0][0] <= n <= pts[-1][0] or not TSW_K0 <= n < TSW_K0 + TSW_N:
        return 128
    db = float(np.interp(n, [a[0] for a in pts], [a[1] for a in pts]))
    return max(1, min(255, int(round(128 * 10 ** (db / 20)))))


def type_level_keys(p, spec_keys, fams):
    """voice_swing's rest offsets per key (pickup.off_gap_points): a TYPE's offset step and swing scale (types[*].off,
    bark) change a key's level by an amount that depends on where its rest offset sits in the field and how far it
    swings, while RH_TYPE_FG corrects per pickup family at the family's own offset. Per key whose offset moved and per
    TYPE: the level (RMS 50..300 ms, v = 100, golden model) with the TYPE's offset and swing over STAGE 77's, x the
    TYPE's 1 / bark, made equal to the reference family's small-signal ratio r1 (what every other key plays) by the
    factor spec["tfg"][type] (Q14 in RH_TYPE_FGK, x RH_TYPE_FG). Keys at their family's offset: exactly 1."""
    import rhodes_model as gm
    if not p["pickup"].get("off_gap_points"):
        return
    ty = p["types"]
    names = ("STAGE77", "SUITCASE", "FELT", "DYNO")
    gs = lambda u, R: abs(float(pu.g(np.array([u]), R)[0]))
    cap = p["tone"]["off_max_gap"]
    R1, o1 = p["pickup"]["R"][1], pickup_off(p, 1)
    sel = [s for s in spec_keys if abs(s["off"] - pickup_off(p, s["fam"])) > 1e-12]
    for s in spec_keys:
        s["tfg"] = [1.0] * 4
    vt = p.get("pickup_drive", {}).get("type_vel_tilt") or {}
    for s in spec_keys:                              # (RH_TYPE_VTK's dB per TYPE, kept for the golden model)
        s["vtk"] = [float(vt.get(str(t), {}).get(str(s["midi"]), 0.0)) for t in range(4)]
    if not sel:
        return
    rms = lambda r: float(np.sqrt(np.mean(r[2205:13230] ** 2))) + 1e-12
    y0 = gm.render_batch(sel, fams, [100] * len(sel), 0.3)
    for t, name in enumerate(names):
        d, bk = ty[name]["off"], ty[name]["bark"]
        if d == 0 and bk == 1.0 and not (p["pickup"].get("type_swing_points") or {}).get(str(t)):
            continue
        r1 = gs(min(o1 + d, cap), R1) / gs(o1, R1)
        sk = []
        for s in sel:
            gr = p["pickup"]["gap_rel"][s["fam"]]
            q = dict(s, off=min(s["off"] + d * toff_q7(p, s["midi"], t, 100) / 128 / gr, cap / gr))
            sw = tsw_q7(p, s["midi"], t) / 128      # (RH_TSW: its level change is the factor's to take, all of it)
            q["modes"] = [dict(m, b=m["b"] * bk * sw) for m in s["modes"]]
            sk.append(q)
        yt = gm.render_batch(sk, fams, [100] * len(sk), 0.3)
        for s, a, b in zip(sel, y0, yt):
            gr = p["pickup"]["gap_rel"][s["fam"]]
            Rf, of = p["pickup"]["R"][s["fam"]], pickup_off(p, s["fam"])
            fv = 1.0 if gr == 1 or d == 0 else r1 / (gs(min(of + d / gr, cap / gr), Rf) / gs(of, Rf))
            m = rms(b) / rms(a) / bk
            s["tfg"][t] = float(r1 / (m * fv))
    tc = p.get("pickup_drive", {}).get("type_loud_corr") or {}   # the host engine's measured per-TYPE residual (dB)
    for s in sel:
        for t in range(4):
            s["tfg"][t] *= 10 ** (tc.get(str(t), {}).get(str(s["midi"]), 0.0) / 20)
    w = [s["tfg"] for s in sel]
    print("type levels per key: %d keys, x %.2f .. %.2f dB" % (len(sel), 20 * math.log10(min(min(x) for x in w)),
                                                              20 * math.log10(max(max(x) for x in w))), file=sys.stderr)


def vlayers():
    """Per MIDI velocity: the pulse layer below it and the Q15 weight of the next layer (the engine crossfades the
    two shapes: a nearest-layer switch made steps of up to 1.4 dB in the level against velocity)."""
    li, lw = [0] * 128, [0] * 128
    for v in range(128):
        if v >= LAYER_V[-1]:
            li[v], lw[v] = len(LAYER_V) - 1, 0
        elif v > LAYER_V[0]:
            j = max(a for a in range(len(LAYER_V)) if LAYER_V[a] <= v)
            li[v] = j
            lw[v] = int(round(32768 * (v - LAYER_V[j]) / (LAYER_V[j + 1] - LAYER_V[j])))
    return li, lw


def vpos():
    """Per MIDI velocity: the anchor index below it and the Q8 fraction toward the next (shared by C and model)."""
    idx, frac = [0] * 128, [0] * 128
    for v in range(1, 128):
        i = max(a for a in range(len(V_ANCH) - 1) if V_ANCH[a] <= v)
        idx[v] = i
        frac[v] = int(round(256 * (v - V_ANCH[i]) / (V_ANCH[i + 1] - V_ANCH[i])))
    return idx, frac


# ---------------------------------------------------------------- coefficients
from rh_coefs import mode_coefs  # noqa: E402  (shared with the golden model)


def biquad(kind, f0, q, gain_db):
    """RBJ cookbook biquad, normalised (b0, b1, b2, a1, a2)."""
    A = 10 ** (gain_db / 40)
    w0 = 2 * math.pi * f0 / FS
    c, al = math.cos(w0), math.sin(w0) / (2 * q)
    if kind == "lp2":       # prewarped bilinear, as before (bit-identical for the STAGE 77 load)
        K = math.tan(math.pi * f0 / FS)
        nrm = 1 / (1 + K / q + K * K)
        b0 = K * K * nrm
        return (b0, 2 * b0, b0, 2 * (K * K - 1) * nrm, (1 - K / q + K * K) * nrm)
    if kind == "hp2":
        b, a = [(1 + c) / 2, -(1 + c), (1 + c) / 2], [1 + al, -2 * c, 1 - al]
    elif kind == "peak":
        b, a = [1 + al * A, -2 * c, 1 - al * A], [1 + al / A, -2 * c, 1 - al / A]
    elif kind in ("lshelf", "hshelf"):
        sq = 2 * math.sqrt(A) * al
        if kind == "lshelf":
            b = [A * ((A + 1) - (A - 1) * c + sq), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - sq)]
            a = [(A + 1) + (A - 1) * c + sq, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - sq]
        else:
            b = [A * ((A + 1) + (A - 1) * c + sq), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sq)]
            a = [(A + 1) - (A - 1) * c + sq, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sq]
    else:
        raise ValueError(kind)
    return (b[0] / a[0], b[1] / a[0], b[2] / a[0], a[1] / a[0], a[2] / a[0])


def rom_safe(v):
    """Nudge a 32-bit word out of the chip-ROM window (§3.6)."""
    u = v & 0xFFFFFFFF
    while ROM_LO <= u <= ROM_HI:
        v += 1 if v < 0 else -1
        u = v & 0xFFFFFFFF
    return v


# ---------------------------------------------------------------- pickup tables
def fam_shift(p, f):
    """S8: the pickup families differ by their gap (params pickup.gap_rel: 1/16" = 2 x the 1/32" gap). Lengths are
    in each family's own gap, so the same pole piece is R1 / gap_rel there and every vertical offset (the rest
    position, TYPE, TONE, the cap) is divided by gap_rel: a power of two, the engine shifts by this."""
    g = p["pickup"]["gap_rel"][f]
    sh = int(round(math.log2(g)))
    assert g == 1 << sh and abs(p["pickup"]["R"][f] * g - p["pickup"]["R"][1]) < 1e-12, (f, g)
    return sh


def pickup_off(p, f):
    """the rest offset of family f's keys (gap): params pickup.off_gap in the 1/32" gap, divided by gap_rel"""
    return p["pickup"]["off_gap"] / p["pickup"]["gap_rel"][f]


def pickup_tables(R):
    s = np.arange(PU_N + 1) * (S_MAX_GAP2 / PU_N)
    phi = pu.phi_s(s, R)
    dds = pu.dphi_ds(s, R) * (S_MAX_GAP2 / PU_N)      # slope per cell
    A = float(max(np.max(np.abs(phi)), np.max(np.abs(dds))))
    # stored negated, Phi~ plus a bias (PHI_BIAS - Phi~, -slope): every word exact and out of the chip-ROM window.
    # rom_safe() used to move the words inside it to its edge: 11 slopes of the 1/16" family (0.64-0.70 gap, up to
    # 25 %) and one Phi~ knot of each family (1.15 / 1.44 gap) were off, kinks the swing crossed at each pass (aliased
    # pickup harmonics > 10 kHz on hard bass / middle notes and with the tine far from the axis). The engine reads
    # flux differences only (the bias cancels; rhodes.c takes them the other way round for the sign)
    P = [PHI_BIAS - int(round(x * Q28 / A)) for x in phi]
    M = [-int(round(x * Q28 / A)) for x in dds]
    assert not any(ROM_LO <= (v & 0xFFFFFFFF) <= ROM_HI for v in P + M), "pickup table word in the ROM window"
    assert all(0 <= v < (1 << 29) for v in P) and all(abs(v) < (1 << 23) for v in M)   # rhodes.c rh_hermite_u bounds
    return P, M, A


def rom_window_b(spec_keys):
    """No force gain b (Q30) may sit in the chip-ROM window (0xFFC00000-0xFFCFFFFF = -4194304 .. -3145729 as int32):
    rom_safe() used to move such a word to the window's edge, up to 25 % of its value (0.9.5: O1 of keys 51-58
    played 0.76-0.98 of its level in C, Gate B's -53 dB on those keys). Instead the key's b are all scaled up by the
    smallest s (<= 4/3) that takes every b out of the window, and its pulse amplitudes (RH_PAMP) down by s: the
    force products F * b stay the same (to the pamp rounding), the words are exact and the golden model plays the
    same numbers as the C engine."""
    lo, hi = -(1 << 22), -(3 << 20) - 1                 # -4194304 .. -3145729
    inw = lambda m, sc: lo <= int(round(m["b"] * sc * Q30)) <= hi
    for spec in spec_keys:
        live = [m for m in spec["modes"] if mode_coefs(m["f"], m["t60"], m["t60_rel"])["th"]]
        if not any(inw(m, 1.0) for m in live):
            continue
        sc = next(1 + i / 4096 for i in range(1, 1366) if not any(inw(m, 1 + i / 4096) for m in live))
        for m in spec["modes"]:
            m["b"] *= sc
        pa = spec["pulse"]["pdrv"] if "pdrv" in spec["pulse"] else spec["pulse"]["pamp"]   # the force the modes get
        for a in range(len(pa)):
            pa[a] = max(1, int(round(pa[a] / sc)))
        if "pgf" in spec["pulse"]:                       # gain x force: the force's scale, so the gain stays
            pg = spec["pulse"]["pgf"]
            for a in range(len(pg)):
                pg[a] = max(1, int(round(pg[a] / sc)))
            spec["drive"]["bsc"] *= sc
        spec["rom_b_scale"] = sc


# ---------------------------------------------------------------- main
def build(repin=False, repin_drive=False):
    global PINS, REPIN_DRIVE
    p = load_params()
    Ls = tine_lengths()
    REPIN_DRIVE = repin or repin_drive
    if repin:
        rp.save(p, {n: fe_key(p, n, Ls[n]) for n in range(KEY_LO, KEY_HI + 1)})
    PINS = rp.load(p)
    if PINS is None:
        print("rhodes_pins.json is missing or stale (python3 tools/gen_rhodes.py --repin): the FE runs on this machine "
              "and the tables may differ in the last bits", file=sys.stderr)
    phys = {n: key_physics(p, n, Ls[n]) for n in range(KEY_LO, KEY_HI + 1)}
    for k in phys.values():                            # S8: the rest offset in the key's own gap
        k["off"] = pickup_off(p, k["fam"])
    pulses = key_pulses_all(p, phys)
    fam_tabs = [pickup_tables(R) for R in p["pickup"]["R"]]
    fams = [dict(A=t[2], R=R) for t, R in zip(fam_tabs, p["pickup"]["R"])]
    import rhodes_model as gm                          # the golden model calibrates b, gain, kill
    tp = p["tip_peak_gap_v127"]
    spec_keys = []
    for n in range(KEY_LO, KEY_HI + 1):
        k = phys[n]
        b = k["band"]
        frac = (n - KEY_LO) / (KEY_HI - KEY_LO)
        target_peak = tp["lo"] + (tp["hi"] - tp["lo"]) * frac
        pz = pulses[n]
        spec = dict(midi=n, f0=k["f0"], band=b, fam=k["fam"], off=k["off"], pulse=pz,
                    tc_ms=float(np.interp(100, V_ANCH, pz["tc_ms"])),
                    modes=[dict(name=m["name"], f=m["f"], t60=m["t60"], t60_rel=m["t60_rel"], w=m["amp"],
                                **{q: m[q] for q in ("beat_hz", "w_rel") if q in m}) for m in k["modes"]],
                    ratios=k["ratios"], spring_g=k["spring_g"], L=k["L"])
        # unit b = mode amplitude per unit force-sample; scale so V1 peaks at target_peak (gap) at v = 127
        w1 = spec["modes"][0]["w"]
        for m in spec["modes"]:
            m["b"] = m["w"] / abs(w1) if w1 else 0.0
        pk = gm.v1_peak(spec, 127)
        scale = target_peak / pk
        bmax = max(abs(m["b"]) for m in spec["modes"]) * scale
        if bmax * Q30 >= 2 ** 31 - 1:                  # extremely short treble contacts: keep b in int32
            scale *= (2 ** 31 - 2) / (bmax * Q30)
        for m in spec["modes"]:
            m["b"] *= scale
        spec_keys.append(spec)
    voice_pickups(p, spec_keys, fams)
    strike_fit(p, spec_keys, fams)
    # velocity calibration (FM-1 scan, 0.6): on some keys the hammer's contact at middle velocities partly cancels
    # the tine's fundamental, so their level against velocity had holes of up to 20 dB next to normal keys. Each
    # key's force amplitude per velocity anchor is fitted so its level curve (re the v = 104 anchor) follows the
    # median curve of all keys (made monotonic); the physics still shapes the timbre, the level is made even.
    def anchor_levels():
        out = np.zeros((len(spec_keys), len(V_ANCH)))
        for a, v in enumerate(V_ANCH):
            yv = gm.render_batch(spec_keys, fams, [v] * len(spec_keys), 0.5)
            out[:, a] = [20 * np.log10(np.sqrt(np.mean(r[2205:13230] ** 2)) + 1e-9) for r in yv]
        return out
    ref = V_ANCH.index(104)
    vt = p.get("velocity_trim", {})
    for it in range(int(vt.get("iterations", 4))):
        Lv = anchor_levels()
        rel = Lv - Lv[:, ref:ref + 1]
        tgt = np.median(rel, axis=0)
        tgt = np.maximum.accumulate(tgt)                    # louder with velocity, never less
        if "target_db" in vt:                               # frozen (params.json): edits to some keys stay local
            tgt = np.array(vt["target_db"][it], dtype=float)
        else:
            print("velocity target %d: %r" % (it, [float(x) for x in tgt]), file=sys.stderr)
        corr = np.clip(tgt[None, :] - rel, -vt.get("max_db", 24.0), vt.get("max_db", 24.0))
        corr[:, ref] = 0
        print("velocity fit %d: worst %.1f dB, median |err| %.2f dB" % (it, np.abs(corr).max(), np.median(np.abs(corr))),
              file=sys.stderr)
        for k, spec in zip(range(len(spec_keys)), spec_keys):
            pa = spec["pulse"]["pamp"]
            for a in range(len(V_ANCH)):
                pa[a] = int(min(32767, max(8, round(pa[a] * 10 ** (vt.get("gain", 0.85) * corr[k, a] / 20)))))
    voice_swing(p, spec_keys, fams)
    # S4's amplitude -> pitch (rhodes.c RH_KAP, keys < 48) was set for the V1 swing of params voicing.kap_a127_ref (the
    # v127 peak, gap, right after the voicing): a voicing that moves the swing scales RH_KAP_X by (ref / a127)^2, so the
    # detune in cents stays (the low-register study: a larger bass swing would detune a hard note x the swing^2)
    kref = p["voicing"].get("kap_a127_ref")
    for spec in spec_keys:
        if spec["midi"] < 48:
            a = gm.v1_peak(spec, 127)
            spec["kap_sv"] = 1.0 if not kref else (kref[spec["midi"] - KEY_LO] / a) ** 2
            spec["a127"] = a
    if "pickup_drive" in p:
        pickup_drive(p, spec_keys, fams)
    # gain: v = 100, RMS of 50..300 ms (what is heard as the note's level) -> target dBFS, per key exactly: the
    # contact time against the tine's period makes the raw output of neighbouring keys differ by up to 18 dB, and
    # a +-3-key smoothing kept those holes (FM-1 scan, 0.6); kill: output below 1 LSB, x2 margin
    y = gm.render_batch(spec_keys, fams, [100] * len(spec_keys), 1.0)
    rms = [float(np.sqrt(np.mean(r[2205:13230] ** 2))) + 1e-12 for r in y]
    target = 10 ** (p["gain_target_dbfs"] / 20) * 32767
    g_raw = np.array([target / r for r in rms])
    # headroom: one voice struck at v = 127 must peak at or below peak_dbfs (the bark spike of the attack)
    yp = gm.render_batch(spec_keys, fams, [127] * len(spec_keys), 0.25)
    pk = np.array([float(np.max(np.abs(r))) + 1e-12 for r in yp])
    g_cap = 10 ** (p.get("peak_dbfs", -9.0) / 20) * 32767 / pk
    # a global cap (never per key: that undid the level calibration, FM-1 scan 0.6): 90 % of the keys' v = 127
    # peaks stay under peak_dbfs + 3 dB; it only binds if gain_target_dbfs is set too hot for the headroom
    cap = min(1.0, float(np.percentile(g_cap * 10 ** (3 / 20) / g_raw, 10)))
    print("gain: target %.1f dBFS, global peak cap %.2f dB" % (p["gain_target_dbfs"], 20 * math.log10(cap)), file=sys.stderr)
    g_s = g_raw * cap
    lref = p.get("gain_loud_ref") or {}                 # voice_swing's keys: today's loudness (cb_loud, 50..300 ms) at
    if lref or os.environ.get("GEN_DUMP_LOUD"):          # every velocity anchor, matched through the gain law and the
        import cb_loud                                   # key's gain: a swung pickup's partials carry the level, so
        ya = [gm.render_batch(spec_keys, fams, [v] * len(spec_keys), 0.3) for v in V_ANCH]   # RMS alone misplays it
        lo = {}
        for k, spec in enumerate(spec_keys):
            bs = [cb_loud.bands(ya[a][k][2205:13230] * g_s[k] / 32768.0) for a in range(len(V_ANCH))]
            lo[str(spec["midi"])] = [cb_loud.loud(b) for b in bs]
            t = lref.get(str(spec["midi"])) if "swing_db" in spec else None
            if t:
                d = [cb_loud.match_db(bs[a], t[a]) if V_ANCH[a] >= 24 else None for a in range(len(V_ANCH))]
                d = [x if x is not None else d[V_ANCH.index(24)] for x in d]
                fc = (p.get("pickup_drive", {}).get("loud_corr") or {}).get(str(spec["midi"]))
                if fc:                                   # the host engine's measured residual (every tine TYPE's
                    d = [x + y for x, y in zip(d, fc)]   # mean shape, dB per anchor)
                dm = max(d)
                spec["pulse"]["pgf"] = [max(1, min(65535, int(round(q * 10 ** ((x - dm) / 20)))))
                                        for q, x in zip(spec["pulse"]["pgf"], d)]
                g_s[k] *= 10 ** (dm / 20)
        if os.environ.get("GEN_DUMP_LOUD"):
            json.dump(lo, open(os.environ["GEN_DUMP_LOUD"], "w"))
    g_s = np.minimum(g_s, (2 ** 31 - 1) / Q16)         # Q16 in int32
    if "pickup_drive" in p:
        # the velocity method MAP (rhodes.c rh_vm_level) plays the engine without the drive: the force gains / bsc,
        # the physical force, and the gain the key had then (gain_target at noise_ref_dbfs, the level the map was
        # fitted at); stored as its ratio to the drive's gain (RH_DRV_SG)
        import copy
        pre = []
        for spec in spec_keys:
            q = copy.deepcopy(spec)
            for md in q["modes"]:
                md["b"] /= q["drive"]["bsc"]
            for kk in ("pdrv", "pgf", "plev"):
                q["pulse"].pop(kk, None)
            pre.append(q)
        y0 = gm.render_batch(pre, fams, [100] * len(pre), 1.0)
        t0 = 10 ** (p["pickup_drive"].get("noise_ref_dbfs", p["gain_target_dbfs"]) / 20) * 32767
        g_pre = np.array([t0 / (float(np.sqrt(np.mean(r[2205:13230] ** 2))) + 1e-12) for r in y0]) * cap
        for spec, gp, g in zip(spec_keys, g_pre, g_s):
            spec["drive"]["sg"] = float(gp / g)
    for spec, g in zip(spec_keys, g_s):
        g *= 10 ** (p.get("jitter", {}).get("level_db", 0.0) * jit(p, spec["midi"], "level") / 20)   # S2
        spec["gain"] = float(g)
        spec["kill"] = gm.kill_level(spec, fams, g)
        t60 = max(spec["modes"][0]["t60"], spec["modes"][1]["t60"] if "beat_hz" in spec["modes"][1] else 0.0)
        spec["life_blocks"] = int(min(6891, math.ceil((2 * t60 + 1.0) * FS / 256)))
    rom_window_b(spec_keys)
    type_level_keys(p, spec_keys, fams)
    idx, frac = vpos()
    spec = dict(gen_version=GEN_VERSION, fs=FS, params=p, keys=spec_keys, v_anchors=V_ANCH,
                vpos_idx=idx, vpos_frac=frac, layer_v=LAYER_V, pickup=fams)
    return spec, fam_tabs


def emit(spec, fam_tabs):
    p = spec["params"]
    L = []
    w = L.append
    w("/* SPDX-License-Identifier: GPL-3.0-only */")
    w("/* GENERATED by tools/gen_rhodes.py from docs/model/data/params.json - do not edit. */")
    w(f"#define RH_GEN_VERSION {GEN_VERSION}")
    w(f"#define RH_KEY_LO {KEY_LO}\n#define RH_NKEY {KEY_HI - KEY_LO + 1}\n#define RH_NM {NM}")
    w(f"#define RH_NBAND {NBAND}\n#define RH_NLAYER {NLAYER}\n#define RH_PLEN {PLEN}\n#define RH_PU_N {PU_N}")
    w("")
    rows = []
    for k in spec["keys"]:
        ms = []
        assert all(m["f"] == 0.0 and m.get("amp", 0.0) == 0.0 and m.get("b", 0.0) == 0.0 for m in k["modes"][NM:]), k["midi"]    # the dropped slots are empty
        for m in k["modes"][:NM]:
            c = mode_coefs(m["f"], m["t60"], m["t60_rel"])
            # y (Q25) += (F (Q15) * b) >> 20  =>  b = w_gap * 2^25 * 2^20 / 2^15 = w * 2^30
            b = int(round(m["b"] * Q30)) if c["th"] else 0
            assert rom_safe(b) == b, (k["midi"], m["name"], b)      # rom_window_b() keeps b out of the window
            ms.append("{%d,%d,%d,%d,%d,%d,%d}" % (rom_safe(c["sh"]), rom_safe(c["ch"]), rom_safe(c["th"]),
                                                  rom_safe(c["d"]), rom_safe(c["drel"]), rom_safe(c["cr"]), b))
        prate = min(65535, k["pulse"]["prate"][V_ANCH.index(104)])   # informational only (per-key tables rule)
        rows.append("    {{%s}, %d, %d, %d, 0, 0, %d, %d, %d, %d, 0xFF, 0}," % (
            ",".join(ms), rom_safe(int(round(k["off"] * Q25))), int(round(k["gain"] * Q16)),
            int(round(k["kill"] * Q25)), prate, k["life_blocks"], k["band"], k["fam"]))
    w("static const rh_key_t RH_KEYS[RH_NKEY] = {")
    L.extend(rows)
    w("};")
    w("static const int16_t RH_PULSE[RH_NKEY][RH_NLAYER][RH_PLEN + 2] = {")
    for k in spec["keys"]:
        w("  {" + ",".join("{" + ",".join(map(str, sh)) + ",0,0}" for sh in k["pulse"]["shapes"]) + "},")
    w("};")
    w(f"#define RH_NANCH {len(V_ANCH)}")
    # the pulse rates (up to 69905: over 16 bits) as a 16-bit offset from each key's smallest (every key's span is
    # under 2^16): RH_PRATE_B[key] + RH_PRATE[key][i], the same numbers in 1.9 KB instead of 3.5 KB (the flash)
    w("static const uint16_t RH_PRATE_B[RH_NKEY] = {" + ",".join(str(min(k["pulse"]["prate"])) for k in spec["keys"]) + "};")
    w("static const uint16_t RH_PRATE[RH_NKEY][RH_NANCH] = {")
    for k in spec["keys"]:
        b0 = min(k["pulse"]["prate"])
        assert b0 < 65536 and max(k["pulse"]["prate"]) - b0 < 65536
        w("  {" + ",".join(str(x - b0) for x in k["pulse"]["prate"]) + "},")
    w("};")
    w("static const uint16_t RH_PAMP[RH_NKEY][RH_NANCH] = {")
    for k in spec["keys"]:
        w("  {" + ",".join(map(str, k["pulse"]["pamp"])) + "},")
    w("};")
    if "pdrv" in spec["keys"][0]["pulse"]:
        # S1a, the pickup drive (pickup_drive): the excursion law (the force the modes get, Q15) and the output gain
        # law (Q16) per key and velocity anchor; S4's amplitude -> pitch scale 1 / m127^2 (Q16) for keys < 48
        w("#define RH_DRIVE 1")
        w("static const uint16_t RH_PDRV[RH_NKEY][RH_NANCH] = {")
        for k in spec["keys"]:
            w("  {" + ",".join(map(str, k["pulse"]["pdrv"])) + "},")
        w("};")
        w("static const uint16_t RH_PGF[RH_NKEY][RH_NANCH] = {   /* the gain law x RH_PDRV >> 15 (rh_drive_g) */")
        for k in spec["keys"]:
            w("  {" + ",".join(map(str, k["pulse"]["pgf"])) + "},")
        w("};")
        w("static const uint16_t RH_PLEV[RH_NKEY][RH_NANCH] = {   /* the note's level law, Q15 re v127 (rh_left) */")
        for k in spec["keys"]:
            w("  {" + ",".join(map(str, k["pulse"]["plev"])) + "},")
        w("};")
        nzg = 10 ** ((p["gain_target_dbfs"] - p["pickup_drive"].get("noise_ref_dbfs", p["gain_target_dbfs"])) / 20)
        w("#define RH_NZ_G %du   /* Q15: the mechanical noises follow the notes' level (gain_target_dbfs re "
          "pickup_drive.noise_ref_dbfs) */" % min(32768, int(round(32768 * nzg))))
        w("static const uint16_t RH_DRV_IB[RH_NKEY] = {   /* 4096 / the force gains' scale (the steal score) */")
        w("  " + ",".join(str(max(1, min(65535, int(round(4096 / k["drive"]["bsc"]))))) for k in spec["keys"]) + "};")
        w("static const uint16_t RH_SWQ[RH_NKEY] = {   /* Q15: 1 / the key's swing (voicing.swing_db_points): the steal "
          "score in the notes' heard level (rh_phys_sum) */")
        w("  " + ",".join(str(max(1, min(32768, int(round(32768 * 10 ** (-k.get("swing_db", 0.0) / 20))))))
                          for k in spec["keys"]) + "};")
        w("static const uint8_t RH_DYT[RH_NKEY] = {   /* Q7: BELL DYNO's TONE-under-64 trim fade per key, 1 - the "
          "swing / 17 dB (rh_init) */")
        w("  " + ",".join(str(int(round(128 * min(1.0, max(0.0, 1.0 - k.get("swing_db", 0.0) / 17.0)))))
                          for k in spec["keys"]) + "};")
        kq = p.get("voicing", {}).get("keyup_knock_swing", 0.0)
        w("static const uint8_t RH_KNQ[RH_NKEY] = {   /* Q8: the cut of the key-up knock above NOISE 48 per key, 1 - "
          "10^(-voicing.keyup_knock_swing x the swing / 20) (rhodes.c; 0 = none) */")
        w("  " + ",".join(str(256 - int(round(256 * 10 ** (-kq * k.get("swing_db", 0.0) / 20))))
                          for k in spec["keys"]) + "};")
        w("static const uint32_t RH_DRV_SG[RH_NKEY] = {   /* Q16: the velocity method MAP's gain over the drive's (rh_vm_level) */")
        w("  " + ",".join(str(max(1, min(0xFFFFFFFF, int(round(65536 * k["drive"]["sg"]))))) for k in spec["keys"]) + "};")
        w("#ifdef FR_HQ   /* the Move's HQ live contact: the force gains' scale over the physical ones (hq_pulse) */")
        # (voice_swing's keys: their b carry the swing over the physics too, so the live contact meets the tine's
        # physical swing, the modes' state / (bsc x the swing); the swung keys from HQ_LIVE_LO up, 2026-12-27)
        w("static const float RH_DRV_BSC[RH_NKEY] = {" + ",".join(
            "%.9gf" % (k["drive"]["bsc"] * 10 ** (k.get("swing_db", 0.0) / 20)) for k in spec["keys"]) + "};")
        w("#endif")
        w("static const uint16_t RH_KAP_X[48 - RH_KEY_LO] = {" + ",".join(
            str(max(1, min(65535, int(round(65536 * k["kap_sv"] / k["drive"]["m127"] ** 2))))) for k in spec["keys"]
            if k["midi"] < 48) + "};")
    w("static const uint8_t RH_VPOS_I[128] = {" + ",".join(map(str, spec["vpos_idx"])) + "};")
    w("static const uint8_t RH_VPOS_F[128] = {" + ",".join(str(min(255, f)) for f in spec["vpos_frac"]) + "};")
    li, lw = vlayers()
    w("static const uint8_t RH_VLAY_I[128] = {" + ",".join(map(str, li)) + "};")
    w("static const uint16_t RH_VLAY_W[128] = {" + ",".join(map(str, lw)) + "};")
    # one row per DISTINCT pickup family and a pointer table, so RH_PHI[k->fam] / RH_SLOPE[k->fam] give the row
    # (tools/gen_phim.py interleaves them into rhodes_phim.h). S8: family 0 (the 1/16" gap) has R = 0.5, family 1
    # (1/32") R = 1.0 (params.json pickup.R), so each has its own row; equal R would share one
    for name, col in (("RH_PHI", 0), ("RH_SLOPE", 1)):
        rows, idx = [], []
        for t in fam_tabs:
            r = list(t[col])
            if r not in rows:
                rows.append(r)
            idx.append(rows.index(r))
        for j, r in enumerate(rows):
            w("static const int32_t %s_%d[RH_PU_N + 1] = {%s};" % (name, j, ",".join(map(str, r))))
        w("static const int32_t *const %s[%d] = {%s};" % (name, len(fam_tabs),
                                                          ", ".join("%s_%d" % (name, j) for j in idx)))
    # per TYPE (physical voicing, docs/model/data/params.json "types"): the pickup load (RLC low-pass), then the
    # instrument's amp / speaker "body" (up to 2 biquads, identity when unused); all Q28 DF1 (b0 b1 b2 a1 a2)
    ty = p["types"]
    names = ("STAGE77", "SUITCASE", "FELT", "DYNO")
    q28 = lambda c: "{" + ",".join(str(rom_safe(int(round(x * Q28)))) for x in c) + "}"
    w("static const int32_t RH_RLC[4][5] = {")
    for name in names:
        f0, q = ty[name]["rlc"]
        w("  " + q28(biquad("lp2", f0, q, 0.0)) + ",")
    w("};")
    w("static const int32_t RH_BODY[4][2][5] = {")
    for name in names:
        bq = [biquad(*b) for b in ty[name]["body"]] + [(1.0, 0.0, 0.0, 0.0, 0.0)] * 2
        w("  {" + ",".join(q28(c) for c in bq[:2]) + "},")
    w("};")
    w("static const rh_type_t RH_TYPE[4] = {   /* off (Q25 gap), bark, level/bark, bell, ham (Q16), body biquads, drive row */")
    for i, name in enumerate(names):
        t = ty[name]
        w("  {%d, %d, %d, %d, %d, %d, %d}," % (int(round(t["off"] * Q25)), int(round(t["bark"] * Q16)),
                                               int(round(Q16 * 10 ** (t.get("level_db", 0.0) / 20) / t["bark"])), int(round(t["bell"] * Q16)),
                                               int(round(t["ham"] * Q16)), len(t["body"]), t["drive_row"]))
    w("};")
    # S8: the TYPEs' level/bark above was set on the 1/32" family (R = 1). On the 1/16" family a TYPE's offset step
    # (divided by gap_rel there, as the rest offset) changes the pickup's slope at rest by a different amount, so each
    # family gets the first-order level correction [g(o1 + d; R1) / g(o1; R1)] / [g(of + df; Rf) / g(of; Rf)]:
    # exactly 1 (Q16 65536) on the 1/32" family and on STAGE 77 (d = 0)
    gs = lambda u, R: abs(float(pu.g(np.array([u]), R)[0]))
    cap = p["tone"]["off_max_gap"]
    fams = range(len(p["pickup"]["R"]))
    w("static const uint8_t RH_FAM_SH[%d] = {%s};   /* per pickup family: offsets >> this (1/16\" = 2 gaps) */"
      % (len(fams), ", ".join(str(fam_shift(p, f)) for f in fams)))
    w("static const int32_t RH_TYPE_FG[4][%d] = {   /* per TYPE x pickup family: level correction (Q16) */" % len(fams))
    for name in names:
        d = ty[name]["off"]
        row = []
        for f in fams:
            gr = p["pickup"]["gap_rel"][f]
            R, R1, o1, of = p["pickup"]["R"][f], p["pickup"]["R"][1], pickup_off(p, 1), pickup_off(p, f)
            if gr == 1 or d == 0:
                row.append(Q16)
                continue
            r1 = gs(min(o1 + d, cap), R1) / gs(o1, R1)
            rf = gs(min(of + d / gr, cap / gr), R) / gs(of, R)
            row.append(int(round(Q16 * r1 / rf)))
        w("  {%s}," % ", ".join(map(str, row)))
    w("};")
    if "tfg" in spec["keys"][0]:                     # type_level_keys: the per-key factor over RH_TYPE_FG (Q14)
        w("#define RH_TYPE_FGK 1")
        w("static const uint16_t RH_TYPE_FGK_T[4][RH_NKEY] = {   /* per TYPE x key: level factor over RH_TYPE_FG (Q14) */")
        for t in range(4):
            vals = [max(1, min(65535, int(round(16384 * k["tfg"][t])))) for k in spec["keys"]]
            assert not any(ROM_LO <= v <= ROM_HI for v in vals)
            w("  {%s}," % ",".join(map(str, vals)))
        w("};")
    if p["pickup"].get("type_off_points"):          # rhodes.c RH_TOFF_K: the TYPE's offset step per key (Q7)
        w("#define RH_TOFF_K 1")
        w("#define RH_TOFF_K0 %du" % TOFF_K0)
        w("#define RH_TOFF_N %du" % TOFF_N)
        w("static const uint8_t RH_TOFF_K_T[4][RH_TOFF_N][2] = {   /* Q7: the TYPE's offset step per TYPE x key "
          "(RH_TOFF_K0 up) over its family's own at v64 and v120 (pickup.type_off_points; 128 = the family's) */")
        for t in range(4):
            w("  {%s}," % ",".join("{%d,%d}" % (toff_q7(p, n, t, 64), toff_q7(p, n, t, 120))
                                   for n in range(TOFF_K0, TOFF_K0 + TOFF_N)))
        w("};")
    if p["pickup"].get("type_swing_points"):        # rhodes.c RH_TSW: the TYPE's swing per key (Q7), at the strike
        w("#define RH_TSW 1")
        w("#define RH_TSW_K0 %du" % TSW_K0)
        w("#define RH_TSW_N %du" % TSW_N)
        w("static const uint8_t RH_TSW_T[4][RH_TSW_N] = {   /* Q7: the TYPE's swing per TYPE x key (RH_TSW_K0 up): x "
          "every mode's force gain at the strike (pickup.type_swing_points; 128 = none) */")
        for t in range(4):
            w("  {%s}," % ",".join(str(tsw_q7(p, n, t)) for n in range(TSW_K0, TSW_K0 + TSW_N)))
        w("};")
    tlo = p["tone"].get("lo_points")
    if tlo:                                          # rhodes.c RH_TONE_LO: TONE's lower half per TYPE x key (Q7)
        w("#define RH_TONE_LO 1")
        w("static const uint8_t RH_TONE_LO_T[4][RH_NKEY] = {   /* Q7: the share of TONE's lower half (to -0.5 gap) "
          "a key takes, per TYPE (tone.lo_points: to its H2 null at v100; 128 = all) */")
        for t in range(4):
            pt = tlo.get(str(t)) or [[21, 1.0], [108, 1.0]]
            vals = [int(round(128 * min(1.0, max(0.0, float(np.interp(k["midi"], [a for a, _ in pt],
                                                                       [c for _, c in pt]))))))
                    for k in spec["keys"]]
            w("  {%s}," % ",".join(map(str, vals)))
        w("};")
    bsw = p["voicing"].get("bark_swung_db")
    if bsw is not None and p["voicing"].get("swing_db_points"):   # rhodes.c RH_BARK_KW: BARK's rise on the swung keys
        sp = p["voicing"]["swing_db_points"]
        full = 2 ** (63 / 64) - 1                    # BARK 127's tip scale rise (KN_P64)
        kw = []
        for k in spec["keys"]:
            s = float(np.interp(k["midi"], [a for a, _ in sp], [b for _, b in sp]))
            allow = 6.0 if s <= 0 else min(6.0, max(bsw, 6.0 - s))      # dB BARK 127 may add on top of the swing
            kw.append(256 if s <= 0 else max(0, min(256, int(round(256 * (10 ** (allow / 20) - 1) / full)))))
        w("#define RH_BARK_KW RH_BARK_KW")
        w("static const uint16_t RH_BARK_KW[RH_NKEY] = {   /* per key: BARK's rise above 64, of 256 (the swung keys less) */")
        w("  %s};" % ",".join(map(str, kw)))
    ss = p["voicing"].get("strike_swing")
    if ss:                                           # rhodes.c RH_SWX: a hard strike's extra V1 swing, decaying fast
        assert 0 < ss["db"] < 12 and 0 <= ss["v0"] < 127 and 0.02 <= ss["tau_s"] <= 2.0
        rx = math.exp(-1.0 / (ss["tau_s"] * 44100.0))              # the extra decay's amplitude factor per sample
        dx = int(round((1 - rx * rx) * (1 << 30)))
        nfull = int(round(math.log(10 ** (ss["db"] / 20)) * ss["tau_s"] * 44100.0 / 32))
        assert 0 < nfull * 64 < 1 << 22 and nfull < 65536
        tb = [int(round(65536 * 10 ** (ss["db"] * q / 64 / 20))) for q in range(65)]
        assert not any(ROM_LO <= x <= ROM_HI for x in tb + [dx])
        w("#define RH_SWX 1\n#define RH_SWX_V0 %du\n#define RH_SWX_D %d\n#define RH_SWX_N %du" % (ss["v0"], dx, nfull))
        w("static const uint32_t RH_SWX_B[65] = {   /* the strike swing's V1 force factor per Q6 step of its dB (Q16) */")
        w("  %s};" % ",".join(map(str, tb)))
    vtk = p.get("pickup_drive", {}).get("type_vel_tilt") or {}
    if vtk:                                          # rhodes.c RH_TYPE_VTK: per TYPE x key, dB from v24 to v127 -> Q14/step
        w("#define RH_TYPE_VTK 1")
        w("static const int16_t RH_TYPE_VTK_T[4][RH_NKEY] = {   /* per TYPE x key: Q14 level slope per velocity step */")
        for t in range(4):
            row = []
            for k in spec["keys"]:
                db = vtk.get(str(t), {}).get(str(k["midi"]), 0.0)
                row.append(int(round(16384 * (10 ** (db / 40) - 10 ** (-db / 40)) / 103)))
            assert all(abs(x) < 200 for x in row)
            w("  {%s}," % ",".join(map(str, row)))
        w("};")
    if p["voicing"].get("hd_bass"):                  # rhodes.c RH_HD_BASS: the low register's offset follows V1 (sustain)
        w("#define RH_HD_BASS %d" % int(p["voicing"]["hd_bass"]))
    if p["voicing"].get("hd_keys"):                  # rhodes.c RH_HD_KLO / RH_HD_KFULL: the glide's low-register taper
        w("#define RH_HD_KLO %du\n#define RH_HD_KFULL %du" % tuple(p["voicing"]["hd_keys"]))
    tsp = p["voicing"].get("top_scale_points")
    if tsp:                                          # rhodes.c RH_TOP_K: the clean top's cut (rh_top.h) scaled per key
        tk = [max(0, min(128, int(round(128 * float(np.interp(k["midi"], [a for a, _ in tsp], [b for _, b in tsp]))))))
              for k in spec["keys"]]
        w("#define RH_TOP_K RH_TOP_K")
        w("static const uint8_t RH_TOP_K[RH_NKEY] = {   /* per key: the clean top's cut and gain back, of 128 */")
        w("  %s};" % ",".join(map(str, tk)))
    tn = p["tone"]           # the TONE knob's upper half and the offset cap (params.json "tone"; params.c P_TONE)
    w("#define RH_TONE_UP %d   /* Q25 gap per TONE step above 64 */" % int(round(tn["up_gap"] * Q25 / 63)))
    w("#define RH_OFF_MAX (%d) /* Q25 gap: no voice's pickup offset goes nearer the pole axis (out of the ROM window) */" % rom_safe(int(round(tn["off_max_gap"] * Q25))))
    w("static const int32_t TUNE_T[101] = {" + ",".join(
        str(rom_safe(int(round((2 ** (c / 1200) - 1) * Q30)))) for c in range(-50, 51)) + "};")
    w("static const uint32_t DECAY_K[128] = {" + ",".join(
        str(int(round(Q16 / 2 ** ((v - 64) / 32)))) for v in range(128)) + "};")
    w("static const uint16_t PEDAL_W[128] = {" + ",".join(str(x) for x in pedal_w()) + "};")
    w("/* hammer bands (Hertz tip K, N/m^1.5): " + ", ".join("%s %.3g" % (nm, band_K(p, b)) for b, nm in enumerate(p["bands"]["names"])) + " */")
    body = "\n".join(L) + "\n"
    digest = hashlib.sha256(body.encode()).hexdigest()
    return body + f"/* sha256(body) = {digest} */\n"


def pedal_w():
    """Damper weight (Q15) vs CC64: a sampled reference piano's half-pedal curve inverted (§5.7)."""
    pts = [(0, 32768), (41, 32768), (42, 29491), (54, 22938), (62, 19661), (63, 19661), (64, 0), (127, 0)]
    xs, ys = zip(*pts)
    return [int(round(np.interp(v, xs, ys))) for v in range(128)]   # full damping 32768, as the boot value


def main():
    spec, fam_tabs = build(repin="--repin" in sys.argv[1:], repin_drive="--repin-drive" in sys.argv[1:])
    hdr = emit(spec, fam_tabs)
    os.makedirs(os.path.join(ROOT, "firmware/gen"), exist_ok=True)
    open(os.path.join(ROOT, "firmware/gen/rhodes_tables.h"), "w").write(hdr)
    js = json.dumps(spec, indent=1, sort_keys=True, default=float)
    open(os.path.join(ROOT, "docs/model/data/rhodes_spec.json"), "w").write(js + "\n")
    k = {s["midi"]: s for s in spec["keys"]}
    for n in (28, 45, 60, 69, 84, 96):
        s = k[n]
        print("key %3d f0 %7.1f band %d fam %d ratio %.2f  V1 %.1fHz T60 %.1fs | V2 %.1fHz T60 %.1fs w %.3f | O1 T60 %.2fs  gain %.0f" % (
            n, s["f0"], s["band"], s["fam"], s["ratios"][0], s["modes"][0]["f"], s["modes"][0]["t60"], s["modes"][1]["f"],
            s["modes"][1]["t60"], abs(s["modes"][1]["w"] / s["modes"][0]["w"]), s["modes"][2]["t60"], s["gain"]))
    for n in (28, 60, 84, 100):
        print("key %d contact ms at v=%s: %s" % (n, V_ANCH, " ".join("%.2f" % t for t in k[n]["pulse"]["tc_ms"])))


if __name__ == "__main__":
    main()
