/* SPDX-License-Identifier: GPL-3.0-only */
/* Frodhes voice engines: the dispatcher. One engine runs at a time; the TYPE picks it.
 *
 *   TYPE 0..3  ST77 SUIT FELT DYNO   the Rhodes engine (rhodes.c, unchanged)
 *   TYPE 4     VIBES                 the bar engine (bars.c)
 *
 * The app calls only these entry points: eng_note_on / eng_note_off / eng_pedal_level / eng_all_off post events
 * into this file's ring (main loop -> ISR, single producer, single consumer); eng_set_type(TYPE); eng_quiet(),
 * eng_note_sounding(); the ISR calls eng_render(mono, n). eng_render drains the ring into the running engine: for
 * the Rhodes it re-posts each event into rhodes.c's own ring right before rh_render (in the same block, in order),
 * so the Rhodes engine sees exactly what it saw when the main loop posted to it directly: its output is unchanged.
 * rhodes.c only ever gets 0..3 (the pianos) or 4 (WHURLI) in rh_type. params.c (param_apply) calls eng_set_type, eng_is_bars, eng_bar_knob.
 *
 * TYPE change across engines: the running engine keeps playing for one more block with its output faded to zero over
 * those 256 samples, then all its voices stop and the other engine takes over; events wait in the ring during that
 * block (they are played by the new engine one block later). With no voice sounding the change is immediate.
 * A change between two bar types (VIBES <-> MARIMBA) goes the same way: the main loop asks
 * for a bar type in eng_want_sub, the ISR latches it into bar_sub only in eng_switch, after the fade and bar_kill_all,
 * so a voice never re-strikes with another type's tables and bar_sub is constant while any bar voice lives. A session
 * that never leaves VIBES never takes this path. */
#include "rhodes.c"
#include "bars.h"     /* the bar engine's state; its code (bars.c) comes last, in frodhes.c */

#define ENG_HAS_BARS 1                         /* params.c: the engine hooks below replace its stubs */
#define ENG_RHODES 0u
#define ENG_BARS 1u
/* The one TYPE -> engine map (params.c reads it as TYPE_ENGINE / TYPE_SUB: no range test on a TYPE anywhere): the TYPE's
 * engine (0 Rhodes, 1 bars) and the engine's own index (the Rhodes engine's rh_type: 0..3 the four pianos, 4 the reed
 * type WHURLI; the bar engine's bar_sub). Append-only, in step with params.c N_TYPE: 0..3 ST77 SUIT FELT DYNO, 4 VIBES,
 * 5 MARIMBA, 6 WHURLI */
#define ENG_NTYPE 7u
static const uint8_t ENG_TYPE_ENG[ENG_NTYPE] = {0, 0, 0, 0, 1, 1, 0};
static const uint8_t ENG_TYPE_SUB[ENG_NTYPE] = {0, 1, 2, 3, 0, 1, RH_T_REED};
/* the order a player scrolls the TYPEs in (ALGORITHM, the plugin's and the Move's lists, the TYPE card's segments): the four pianos,
 * WHURLI, VIBES, MARIMBA. Display only: the stored TYPE (presets, settings, CC 79 / 80, program changes, the plugin's and the Move's
 * state) keeps its id: WHURLI is 6. TYPE_ORDER[position] = id, TYPE_POS[id] = position */
static const uint8_t TYPE_ORDER[ENG_NTYPE] = {0, 1, 2, 3, 6, 4, 5};
static const uint8_t TYPE_POS[ENG_NTYPE] = {0, 1, 2, 3, 5, 6, 4};

/* the effects' view of the running engine's level (fx.c; a block's settings, read where each block's are worked out):
 * the bars into the effects at BAR_MIX_G (bars.h), lifted back by BAR_FX_K (a gain, Q15) / BAR_FX_DT (log2 Q12) where
 * an effect reads the absolute level, and its output given back by BAR_MIX_G; the Rhodes 1 / 0 (the same integers) */
static const int32_t FX_ENG_LV[2][3] = {{32768, 32768, 0}, {BAR_FX_K, BAR_MIX_G, BAR_FX_DT}};   /* by engine: K, G, DT */
#define FX_ENG_K FX_ENG_LV[FX_ENG_I][0]          /* FX_ENG_I (fx.c): the engine of the block the effects process */
#define FX_ENG_G FX_ENG_LV[FX_ENG_I][1]
#define FX_ENG_DT FX_ENG_LV[FX_ENG_I][2]

static volatile uint8_t eng_want;              /* main loop: the engine of the TYPE last set */
static volatile uint8_t eng_want_sub;          /* main loop: its bar type (bar_sub follows it in eng_switch) */
static int32_t eng_keyup_b;                    /* KN_KEYUP_B[NOISE] (params.c, before BK_NOISE): the bars' key-up knock */
static volatile uint8_t eng_cur;               /* ISR: the engine running */
static uint8_t eng_swapping;                   /* ISR: this block fades the old engine out */
#if FR_CHUNK
static volatile uint8_t engc_fx;               /* ISR: the engine the block's effects follow (fx.c fxc_eng): the one
                                                * eng_render leaves in eng_cur, the new one on a fade block; set at
                                                * the block's start (eng_render or eng_begin) */
#endif
#if FR_LAT_EV
static volatile uint32_t eng_mid_at;            /* ISR: the frame a note started at inside this block (eng_mid: an
                                                * interrupt's first frame), 0 = none; fx.c's silence gate opens from
                                                * there, as one core's opens from the block's start for a note there */
#endif
static uint8_t eng_shed_req;                   /* ISR (frodhes.c app_audio): shed a voice of the running engine */
static uint8_t eng_pedal_cc;                   /* ISR: the last pedal level (handed to the new engine at a change) */

/* the ring has a section of its own (firmware only) so the compiler's global merge leaves it out: merged in, it pushed
 * rhodes.c's rh_F and rh_x into two merged blocks, and the Rhodes mode loop needed a second base register and spilled
 * (about 35 us per block with 8 voices, 2026-10-17; tools/build.py checks that loop) */
#ifdef DINGHY_HOST
#define ENG_OWN_SECTION
#else
#define ENG_OWN_SECTION __attribute__((section(".bss.eng_eq")))
#endif
static volatile uint32_t eq[32] ENG_OWN_SECTION;
static volatile uint32_t eq_w, eq_r, eq_drop;
#ifdef DINGHY_PLUGIN
static uint16_t eq_ofs[32];                    /* the desktop plugin: each event's place in its block (web_hal.c
                                                * fr_ev_ofs, 1/256 sample): a note starts there (rhodes.c, bars.c) */
static uint16_t bar_ofs_in;                    /* the event bar_strike takes: its place (0 outside eng_render's ring
                                                * loop: a note that waited for a steal's fade starts at the block's start) */
#endif

static void eng_post(uint32_t type, uint32_t note, uint32_t val)
{
    uint32_t w = eq_w;
    if (w - eq_r >= 32u) { eq_drop++; return; }
#ifdef DINGHY_PLUGIN
    eq_ofs[w & 31u] = fr_ev_ofs;
#endif
#if BAR_CC
    if (type == EV_NOTE_ON && eng_want == ENG_BARS) bar_cc_fill(w, note, val);   /* (its strike's coefficients: bars.c) */
#endif
    eq[w & 31u] = type << 28 | (note & 127u) << 16 | (val & 0xFFFFu);
    RING_PUBLISH();
    eq_w = w + 1u;
}

/* ---- main loop */
static void eng_note_on(uint32_t note, uint32_t vel) { if (note < 128u && vel && vel < 128u) eng_post(EV_NOTE_ON, note, vel); }
/* rv: the release velocity, 1..127 (MIDI note-off velocity); 0 = none given (a note-on at velocity 0, a note-off at 0,
 * the FM-1's keys: their domes give no release speed): the neutral release. The Rhodes uses it (rhodes.c rh_events);
 * the bar engines ignore it */
static void eng_note_off(uint32_t note, uint32_t rv) { if (note < 128u) eng_post(EV_NOTE_OFF, note, rv < 128u ? rv : 0u); }
static void eng_pedal_level(uint32_t cc) { rh_hold = (uint8_t)(cc >= 64u); eng_post(EV_PEDAL, 0, cc > 127u ? 127u : cc); }
static void eng_all_off(void) { eng_post(EV_ALL_OFF, 0, 0); }

/* params.c param_apply(P_TYPE): rhodes.c only ever gets 0..4 in rh_type (a bar TYPE leaves it at the last Rhodes
 * one, so a Rhodes note still fading out at the change keeps its own voicing) */
static uint16_t eng_epoch;                     /* main loop: counts the TYPE changes that stop the sounding voices (to
                                                * another engine, or VIBES <-> MARIMBA); notes.c re-sounds a pitch
                                                * still held across one when it is pressed again (out_resound) */
static void eng_set_type(uint32_t t)               /* the TYPE (params.c), any of ENG_NTYPE */
{
    uint8_t w = eng_want, s = eng_want_sub;
    if (t >= ENG_NTYPE) t = 0;
    if (ENG_TYPE_ENG[t] == ENG_RHODES) { rh_type = ENG_TYPE_SUB[t]; eng_want = ENG_RHODES; }
    else { uint32_t b = ENG_TYPE_SUB[t]; eng_want_sub = (uint8_t)(b < BAR_NTYPE ? b : 0u); eng_want = ENG_BARS; }
    if (eng_want != w || (eng_want == ENG_BARS && eng_want_sub != s)) eng_epoch++;
}
static int eng_is_bars(void) { return eng_want == ENG_BARS; }   /* the main loop's TYPE, not the ISR latch */

/* ---- the pitch bend (main loop): every TYPE (rhodes.c rh_retune retunes the sounding tines, bars.c bar_retune the
 * sounding bars, in the next block where the bend changed; a new note starts at it; VIBES and MARIMBA from 0.9.17). +-2 semitones. v14: the 14-bit MIDI
 * value (8192 = centre; for an SMK-37 pitch wheel, 8192 + its bend in 1/4096 semitone). The table and rh_retune are
 * genkigenki's (PR #3, the SMK-37 pitch wheel) */
#if FR_OWN                                      /* the plugin's own-code build: the table from tools/gen_bend_own.py */
#include "bend_own.h"
#define ENG_BEND_T BEND_OWN_T
#else
static const int32_t ENG_BEND_T[17] = {   /* Q30: 2^(k/48) - 1, k = -8..8 (quarter semitones, +-2 semitones) */
    -117146609, -103232612, -89116230, -74794521, -60264498, -45523131, -30567345, -15394023, 0,
    15617934, 31463037, 47538612, 63848011, 80394637, 97181938, 114213416, 131492623};
#endif
#if FR_OWN
static uint16_t eng_bend14 = 1u << 13;          /* the last bend value, 14 bits, 1 << 13 = centre (the host tests read it) */
#else
static uint16_t eng_bend14 = 8192u;            /* the bend last set (the host tests read it) */
#endif
static void eng_bend_set(int32_t v14)
{
    int32_t q = v14 < 0 ? 0 : v14 > 16383 ? 16383 : v14, i = q >> 10, f = q & 1023;
    eng_bend14 = (uint16_t)q;
    rh_bend_t = ENG_BEND_T[i] + (int32_t)(((int64_t)(ENG_BEND_T[i + 1] - ENG_BEND_T[i]) * f) >> 10);
}
static void eng_bend_reset(void) { eng_bend_set(8192); }

/* params.c: the VOICE / DECAY cards and the motor, for the bar engine (the Rhodes keeps its own volatiles) */
enum { BK_STRIKE, BK_MALLET, BK_TUBE, BK_WEIGHT, BK_RING, BK_DAMPER, BK_NOISE,      /* the VOICE / DECAY cards, 0..127 */
       BK_MOT_ON, BK_MOT_DEPTH, BK_MOT_SHAPE, BK_MOT_INC };                          /* the motor (INC: a Q32 step) */
static void eng_bar_knob(uint32_t k, uint32_t v)
{
    uint32_t c = v > 127u ? 127u : v;
    switch (k) {
    case BK_STRIKE: bar_pos = (int32_t)c; break;
    case BK_MALLET: bar_fam = KN_FAM[eng_want_sub][c]; break;   /* the type's map: shared detents, MARIMBA re-spaced */
    case BK_TUBE: bar_tube = KN_TUBE[eng_want_sub][c]; bar_bell = (int32_t)c; break;
    case BK_WEIGHT: bar_mass = KN_MASS[eng_want_sub][c]; bar_massi = KN_MASSI[eng_want_sub][c]; break;
    case BK_RING: bar_k_decay = (int32_t)DECAY_K[c]; bar_ring = (int32_t)c; break;
    case BK_DAMPER: bar_k_rel = (int32_t)DECAY_K[c]; bar_mute = (int32_t)c * 258; break;   /* MUTE: no-damper types */
    case BK_NOISE:                  /* params.c sets rh_thump / rh_felt / eng_keyup_b first. The Rhodes levels did not fit the bars
                                     * (audit 2026-10-17): the contact noise came out 75 dB under the note (exactly 0
                                     * at the default), so it is 48 dB up (NOISE 127: about -25 dB re the note, the
                                     * default -50); the damper's knock struck the bar as hard as a v100 RUBBER mallet
                                     * (louder than the strike at 127, louder than the note it damps), so it is 30 dB
                                     * down and a felt (SOFT) pulse: the default -31 .. -40 dB re the strike */
        bar_nz = (int32_t)KN_NZ[eng_want_sub][c] << 8; bar_thump = eng_keyup_b; bar_felt = rh_felt; break;   /* (#72: the knock's own law) */
    case BK_MOT_ON: bar_mot_on = (uint8_t)(v != 0); break;
    case BK_MOT_DEPTH: bar_mot_depth = (uint8_t)c; break;
    case BK_MOT_SHAPE: bar_mot_shape = (uint8_t)c; break;
    case BK_MOT_INC: bar_mot_inc = v; break;
    default: break;
    }
}

static int eng_quiet(void)
{
    if (eq_w != eq_r || eng_swapping || eng_want != eng_cur || (eng_want == ENG_BARS && eng_want_sub != bar_sub)) return 0;
    return eng_cur == ENG_BARS ? bar_quiet() : rh_quiet();
}


static int eng_note_sounding(uint32_t n)
{
    uint32_t v;
    if (eng_cur == ENG_BARS) {
        uint32_t act = bar_active_bits;
        for (v = 0; v < BAR_NV; v++) if (act >> v & 1u && bar_notes[v] == n) return 1;
        return 0;
    }
    {
        uint32_t act = rh_active_bits;
        for (v = 0; v < RH_NV; v++) if (act >> v & 1u && rh_notes[v] == n) return 1;
    }
    return 0;
}

static uint32_t eng_shed_count(void) { return rh_shed_count + bar_shed_count; }

/* ---- ISR */
static void eng_rh_kill_all(void)               /* the Rhodes stops at once (after the fade block) */
{
    uint32_t i;
    for (i = 0; i < RH_NV; i++) { rv[i].alive = 0; rv[i].pend = 0; }
    memset(rh_st, 0, sizeof rh_st);
    rh_active_bits = rh_held_bits = 0;
}

static void eng_switch(uint32_t want)
{
    if (eng_cur == ENG_BARS) bar_kill_all(); else eng_rh_kill_all();
    eng_cur = (uint8_t)want;
    bar_sub = eng_want_sub;                                         /* the bar type: latched only here (C1) */
    if (want == ENG_BARS) bar_pedal(eng_pedal_cc);                  /* the pedal is global */
    else rh_post(EV_PEDAL, 0, eng_pedal_cc);
    eng_swapping = 0;
}

#if defined(DINGHY_HOST) && !defined(DINGHY_WEB)
static uint64_t eng_h_ms, eng_h_mul, eng_h_blocks;
static uint32_t eng_h_max_ms, eng_h_max_mul, eng_h_max_us[2];   /* us: per engine (ENG_RHODES, ENG_BARS) */
static uint32_t eng_h_max_nv[2];                                 /* the most voices alive at once, per engine */
static FILE *eng_h_log;
static int eng_h_log_open;
#endif

static void eng_render(int32_t *mono, uint32_t n)
{
    uint32_t want = eng_want == ENG_BARS ? ENG_BARS : ENG_RHODES, j;
    if ((want != eng_cur || (want == ENG_BARS && eng_want_sub != bar_sub)) && !eng_swapping) {   /* another engine,
                                                                    * or another bar type (C1) */
        uint32_t busy = eng_cur == ENG_BARS ? bar_active_bits : rh_active_bits;
        if (busy) eng_swapping = 1;                                 /* fade the old engine out this block */
        else eng_switch(want);                                      /* nothing sounding: change now */
    }
#if FR_CHUNK
    engc_fx = (uint8_t)((eng_swapping ? want : eng_cur) & 1u);     /* (whole blocks on a chunked build: as eng_begin) */
#endif
#if FR_LAT_EV
    eng_mid_at = 0;
#endif
    if (!eng_swapping)                                              /* events wait while the old engine fades */
        while (eq_r != eq_w) {
            uint32_t e = eq[eq_r & 31u], type = e >> 28, note = e >> 16 & 127u, val = e & 0xFFFFu;
#ifdef DINGHY_PLUGIN
            rh_ofs_in = bar_ofs_in = eq_ofs[eq_r & 31u];   /* (rh_post and bar_strike take it; a note that waits
                                                            * for the next block starts at its start) */
            eq_ofs[eq_r & 31u] = 0;
#endif
            if (eng_cur == ENG_BARS ? type == EV_NOTE_ON && !bar_strike(note, val) : ev_w - ev_r >= 32u) break;
                                                                    /* every voice waits for a note (BUGHUNT #21):
                                                                    * this one next block, in order; the Rhodes'
                                                                    * ring full (its note-ons can wait the same way) */
            eq_r = eq_r + 1u;
            if (type == EV_PEDAL) eng_pedal_cc = (uint8_t)val;
            if (eng_cur == ENG_RHODES) rh_post(type, note, val);    /* drained by rh_render below, in order */
            else if (type == EV_NOTE_ON) ;                          /* (struck above) */
            else if (type == EV_NOTE_OFF) bar_note_off(note);
            else if (type == EV_PEDAL) bar_pedal(val);
            else if (type == EV_ALL_OFF) bar_all_off();
        }
#ifdef DINGHY_PLUGIN
    rh_ofs_in = bar_ofs_in = 0;
#endif
    if (eng_shed_req) {
        eng_shed_req = 0;
        if (eng_cur == ENG_RHODES) rh_shed_req = 1; else bar_shed();
    }
    if (eng_cur == ENG_BARS) { bar_render(mono, n); rh_side_on = 0; } else rh_render(mono, n);   /* (SPREAD: Rhodes only) */
#if defined(DINGHY_HOST) && !defined(DINGHY_WEB)
    {   /* host counters: mode-samples and int64 multiplies this block (Rhodes: estimated from the live modes) */
        uint32_t ms = 0, mul = 0, ns = 0, i, m;
        if (eng_cur == ENG_BARS) { ms = bar_h_blk_ms; mul = bar_h_blk_mul; ns = bar_h_blk_ns; bar_h_blk_ms = bar_h_blk_mul = bar_h_blk_ns = 0; }
        else {
            for (i = 0; i < RH_NV; i++)
                if (rv[i].alive) {
                    for (m = 0; m < RH_NM; m++) if (rv[i].m[m].live) { ms += n; mul += 3u * n; ns += 170u * n; }
                    mul += 5u * n; ns += 870u * n;                  /* pickup: square, 3 Hermite, gain; P0: 0.54 + 0.33 us */
                }
        }
        eng_h_ms += ms; eng_h_mul += mul; eng_h_blocks++;
        if (ms > eng_h_max_ms) eng_h_max_ms = ms;
        if (mul > eng_h_max_mul) eng_h_max_mul = mul;
        if (ns / 1000u > eng_h_max_us[eng_cur & 1u]) eng_h_max_us[eng_cur & 1u] = ns / 1000u;
        {
            uint32_t a = eng_cur == ENG_BARS ? bar_active_bits : rh_active_bits, c = 0;
            for (; a; a &= a - 1u) c++;
            if (c > eng_h_max_nv[eng_cur & 1u]) eng_h_max_nv[eng_cur & 1u] = c;
        }
        if (!eng_h_log_open) {
            const char *p = getenv("FRODHES_MSLOG");
            eng_h_log = p ? fopen(p, "w") : 0; eng_h_log_open = 1;
            bar_h_nobudget = getenv("FRODHES_NOBUDGET") != 0; bar_h_nosleep = getenv("FRODHES_NOSLEEP") != 0;
            p = getenv("FRODHES_FXUS");
            if (p) bar_h_fxus = atoi(p);
            p = getenv("FRODHES_PREDLOG");
            bar_h_pred = p ? fopen(p, "w") : 0;
        }
        if (eng_h_log) fprintf(eng_h_log, "%u %u %u %u\n", (unsigned)eng_cur, ms, mul, ns / 1000u);
    }
#endif
    if (eng_swapping) {                                             /* the fade: 32768 -> 0 over the block */
        for (j = 0; j < n; j++) {
            int32_t g = 32768 - (int32_t)(((j + 1u) << 15) / n);
            mono[j] = (int32_t)(((int64_t)mono[j] * g) >> 15);
        }
        eng_switch(want);
    }
}

#if FR_CHUNK
/* FR_C1 (frodhes.c app_audio): the block in chunks, the voices of chunk [o, e) at a time: eng_begin, eng_chunk for
 * each chunk in order, eng_end give eng_render's integers exactly (mono and rh_side). eng_begin does what eng_render
 * does before the render (the TYPE change, the ring, the shed) and the engine's own block start (rh_begin / bar_begin:
 * rh_side_on is settled there); eng_chunk writes mono[o, e) and rh_side[o, e) only; eng_end the engine's end of block,
 * the host counters and the change of engine after the fade block */
static uint32_t engc_n, engc_want;
/* the bar engine's chunks (bars.c): bar_begin(n) the block's start (motor, budget, force lengths, the LFSR plan),
 * bar_chunk writes mono_out[o, e) final (Q15, as bar_render), bar_end the end of block (levels, ends, steals' notes,
 * summaries) */
static void bar_begin(uint32_t n);
static void bar_chunk(int32_t *mono_out, uint32_t o, uint32_t e);
static void bar_end(void);
static void eng_begin(uint32_t n)
{
    uint32_t want = eng_want == ENG_BARS ? ENG_BARS : ENG_RHODES;
    engc_n = n;
    if ((want != eng_cur || (want == ENG_BARS && eng_want_sub != bar_sub)) && !eng_swapping) {
        uint32_t busy = eng_cur == ENG_BARS ? bar_active_bits : rh_active_bits;
        if (busy) eng_swapping = 1;
        else eng_switch(want);
    }
    engc_want = want;
    engc_fx = (uint8_t)((eng_swapping ? want : eng_cur) & 1u);   /* (one-core reads eng_cur after eng_render) */
#if FR_LAT_EV
    eng_mid_at = 0;
#endif
    if (!eng_swapping)
        while (eq_r != eq_w) {
            uint32_t e = eq[eq_r & 31u], type = e >> 28, note = e >> 16 & 127u, val = e & 0xFFFFu;
            if (eng_cur == ENG_BARS ? type == EV_NOTE_ON && !bar_strike(note, val) : ev_w - ev_r >= 32u) break;
            eq_r = eq_r + 1u;
            if (type == EV_PEDAL) eng_pedal_cc = (uint8_t)val;
            if (eng_cur == ENG_RHODES) rh_post(type, note, val);
            else if (type == EV_NOTE_ON) ;
            else if (type == EV_NOTE_OFF) bar_note_off(note);
            else if (type == EV_PEDAL) bar_pedal(val);
            else if (type == EV_ALL_OFF) bar_all_off();
        }
    if (eng_shed_req) {
        eng_shed_req = 0;
        if (eng_cur == ENG_RHODES) rh_shed_req = 1; else bar_shed();
    }
    if (eng_cur == ENG_BARS) { bar_begin(n); rh_side_on = 0; } else rh_begin(n);
}
static void eng_chunk(int32_t *mono, uint32_t o, uint32_t e)
{
    uint32_t j;
#ifdef DINGHY_HOST
    if (o % 32u || e % 32u || e <= o || e > engc_n) { fprintf(stderr, "eng_chunk %u %u\n", (unsigned)o, (unsigned)e); abort(); }
#endif
    if (eng_cur == ENG_BARS) bar_chunk(mono, o, e); else rh_chunk(mono, o, e);
    if (eng_swapping)                                               /* the fade: 32768 -> 0 over the block */
        for (j = o; j < e; j++) {
            int32_t g = 32768 - (int32_t)(((j + 1u) << 15) / engc_n);
            mono[j] = (int32_t)(((int64_t)mono[j] * g) >> 15);
        }
}
static void eng_end(int32_t *mono, uint32_t n)
{
    (void)mono;
    if (eng_cur == ENG_BARS) bar_end(); else rh_end();
#if defined(DINGHY_HOST) && !defined(DINGHY_WEB)
    {   /* host counters: as eng_render */
        uint32_t ms = 0, mul = 0, ns = 0, i, m;
        if (eng_cur == ENG_BARS) { ms = bar_h_blk_ms; mul = bar_h_blk_mul; ns = bar_h_blk_ns; bar_h_blk_ms = bar_h_blk_mul = bar_h_blk_ns = 0; }
        else {
            for (i = 0; i < RH_NV; i++)
                if (rv[i].alive) {
                    for (m = 0; m < RH_NM; m++) if (rv[i].m[m].live) { ms += n; mul += 3u * n; ns += 170u * n; }
                    mul += 5u * n; ns += 870u * n;
                }
        }
        eng_h_ms += ms; eng_h_mul += mul; eng_h_blocks++;
        if (ms > eng_h_max_ms) eng_h_max_ms = ms;
        if (mul > eng_h_max_mul) eng_h_max_mul = mul;
        if (ns / 1000u > eng_h_max_us[eng_cur & 1u]) eng_h_max_us[eng_cur & 1u] = ns / 1000u;
        {
            uint32_t a = eng_cur == ENG_BARS ? bar_active_bits : rh_active_bits, c = 0;
            for (; a; a &= a - 1u) c++;
            if (c > eng_h_max_nv[eng_cur & 1u]) eng_h_max_nv[eng_cur & 1u] = c;
        }
        if (!eng_h_log_open) {
            const char *p = getenv("FRODHES_MSLOG");
            eng_h_log = p ? fopen(p, "w") : 0; eng_h_log_open = 1;
            bar_h_nobudget = getenv("FRODHES_NOBUDGET") != 0; bar_h_nosleep = getenv("FRODHES_NOSLEEP") != 0;
            p = getenv("FRODHES_FXUS");
            if (p) bar_h_fxus = atoi(p);
            p = getenv("FRODHES_PREDLOG");
            bar_h_pred = p ? fopen(p, "w") : 0;
        }
        if (eng_h_log) fprintf(eng_h_log, "%u %u %u %u\n", (unsigned)eng_cur, ms, mul, ns / 1000u);
    }
#endif
    if (eng_swapping) eng_switch(engc_want);
}
#if FR_LAT_EV
/* FR_LAT_EV (frodhes.c FR_LAT_HALF): between two interrupts of a block, the note-ons at the ring's head that the Rhodes
 * can start mid-block (rhodes.c rh_mid_strike), and VIBES / MARIMBA's on a free voice (bars.c bar_mid_one); anything
 * else at the next block's start */
static void bar_mid(uint32_t o, int last);
static int bar_mid_one(uint32_t note, uint32_t vel);
#ifdef DINGHY_HOST
static uint32_t bar_h_mid;
#endif
static void eng_mid(uint32_t o)
{
    if (eng_swapping || eng_want != eng_cur) return;
    if (eng_cur == ENG_BARS) {                  /* (VIBES / MARIMBA: the bar type unchanged too) */
        if (eng_want_sub != bar_sub) return;
        bar_mid(o, o + FR_LAT_HALF >= engc_n);
        while (eq_r != eq_w) {
            uint32_t e = eq[eq_r & 31u];
            if (e >> 28 != EV_NOTE_ON || !bar_mid_one(e >> 16 & 127u, e & 0xFFFFu)) break;
            eq_r = eq_r + 1u;
            eng_mid_at = o;
        }
        return;
    }
    rh_mid();
    while (eq_r != eq_w) {
        uint32_t e = eq[eq_r & 31u];
        if (e >> 28 != EV_NOTE_ON || !rh_mid_strike(e >> 16 & 127u, e & 0xFFFFu)) break;
        eq_r = eq_r + 1u;
        eng_mid_at = o;
    }
}
#endif
#endif

#if defined(DINGHY_HOST) && !defined(DINGHY_WEB)
/* fx.c FX_HC (host): the effects' headroom, samples a clamp cut: [0] the delay line's write (DIG / ANA's clamp, TAPE's
 * range before its curve), [1] the reverb's send and kernel inputs and every int16 ring write (fx.c hl_c16), [2] the
 * chorus line; [3] the limiter's sub-blocks with a gain under 1; [4] the touch wah's input (WAH_XM)
 * (tools/fx_pristine.py, tests/py/test_fx_clip.py) */
static uint32_t fx_h_clip[5];
static void eng_host_report(void)                /* tests/host.c, at the end of a run */
{
    printf("fx-clip delay %u reverb %u chorus %u limiter %u wah %u\n", fx_h_clip[0], fx_h_clip[1], fx_h_clip[2], fx_h_clip[3],
           fx_h_clip[4]);
    printf("sat28 hits %llu\n", (unsigned long long)bar_h_sat);
    printf("mode-samples %llu (max per block %u, blocks %llu)\n", (unsigned long long)eng_h_ms, eng_h_max_ms,
           (unsigned long long)eng_h_blocks);
    printf("mul64 %llu (max per block %u)\n", (unsigned long long)eng_h_mul, eng_h_max_mul);
    printf("cpu-proxy max %u us per block (%s)\n", eng_h_max_us[eng_cur & 1u], eng_cur == ENG_BARS ?
           "bars: the cost model's whole block, effects included" : "voices only, P0 costs; + 312 idle, + 1388 with every effect");
    printf("cpu-proxy-each rhodes %u bars %u\n", eng_h_max_us[ENG_RHODES], eng_h_max_us[ENG_BARS]);   /* a run on both */
    printf("voices max rhodes %u of %u bars %u of %u\n", eng_h_max_nv[ENG_RHODES], (unsigned)RH_NV,
           eng_h_max_nv[ENG_BARS], (unsigned)BAR_NV);               /* tools/hil_crackle.py: every voice taken */
    printf("ev_drop %u\n", (unsigned)(eq_drop + ev_drop));
#if FR_LAT_EV
    printf("mid starts %u restrikes %u steals %u\n", (unsigned)rh_h_mid[0], (unsigned)rh_h_mid[1], (unsigned)rh_h_mid[2]);
    printf("bar mid starts %u\n", (unsigned)bar_h_mid);
#endif
#if FR_LAT_TAIL
    printf("xip waits %u\n", (unsigned)lat_h_xip_waits);
#endif
    printf("rhodes steals %u\n", (unsigned)rh_h_steals);          /* tools/engine_ab.py */
    printf("bar starts max per block %u\n", (unsigned)bar_h_max_starts);   /* tests/py/test_bar_starts.py */
    {   /* the TYPE last rendered (C11): the one whose engine and index are the running ones */
        uint32_t t, cur = eng_cur == ENG_BARS ? bar_sub : rh_type, g = 0;
        for (t = 0; t < ENG_NTYPE; t++) if (ENG_TYPE_ENG[t] == eng_cur && ENG_TYPE_SUB[t] == cur) g = t;
        printf("type %u\n", g);
    }
    if (eng_h_log) fclose(eng_h_log);
    if (bar_h_pred) fclose(bar_h_pred);
}
#endif
