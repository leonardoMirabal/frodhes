/* SPDX-License-Identifier: GPL-3.0-only */
/* The REVERB's TYPEs at the full rate (FR_REV_HQ 1, a build switch; off by default): the framework of rev_types.c with
 * every TYPE a kernel at 44.1 kHz, so the tails keep the band up to ~20 kHz (the half-rate TYPEs stop at ~11 kHz) and
 * no down / up sampling filter sits in the path. Included by rev_types.c in place of its own framework; the panel, the
 * ranges, the records and the behaviour are the same (MIX, DECAY, TONE, PRE-DELAY, SIZE, MOD, LOW CUT; INFINITE's
 * SUSTAIN / FREEZE; tails end in exact silence; a TYPE change fades over RV_FADE control blocks; CC 10 to rest):
 *   HALL     rev_hq_hall.c   8 lines of 32 .. 91 ms, a Hadamard mix, 4 input diffusers (the half-rate HALL: 8 lines of
 *                            21 .. 34 ms, 2 diffusers)
 *   PLATE    rev_hq_plate.c  the figure-8 plate tank at 44.1 kHz (the half-rate one ran the paper's design at 22 kHz)
 *   INFINITE rev_hq_inf.c    the bright tank as designed (4 diffusers, 4 line allpasses, 8 modulated lines) at 44.1 kHz
 * The kernel API (as rev_types.c's, at the full rate): one control block = CTL = 32 samples a call;
 *   in[]: CTL mono samples, sent, LOW CUT, pre-delayed, level-scaled (HL_IN) and DC-blocked (rq_in);
 *   mid[] / side[]: CTL samples in the half-rate kernels' scale; the framework adds L = M + S, R = M - S with MIX's
 *   return (no upsample: the output is not delayed).
 * HALL is a kernel here (in the union rev_u): fx.c's rev_hall and its lines are not used (fx.c makes them small). */

#define FR_REV_HQ_ON 1
#define RQ_NC CTL                                       /* a kernel's samples a call */
#define RQ_FLASH 0                                      /* (nothing) */
#include "rev_hq_hall.c"
#include "rev_hq_plate.c"
#include "rev_hq_inf.c"

static union { rev_hqh_t h; rev_plate_t p; rev_inf_t i; } rev_u POOL;

/* the cost, us per 256-frame block (fx_cost_us: the voice shedder and the bar engine's budget see it). The compiled
 * loops' instructions per sample (pi32v2 clang -Os, tools/drive_insns.py -D FR_REV_HQ=1 --firmware ..., the loud
 * paths) x 256, + the per-control-block code x 8, at the half-rate HALL's measured rate: its 45152 instructions a
 * block (5644 a control block) for REV_US_HALL 223 us = 4.94 ns an instruction (the effects' CPU study: ~5 ns):
 *   REV_US_FRONT  the send ~10 + rq_in 17 + rq_ret 21 = 48 a sample: 12.3k                       ->  61 -> 70
 *   HALL          rqh_end 4 x 20 + 4 x 15, rqh_mix8 109, rqh_dif 4 x 21 = 333 a sample + ~600 a control
 *                 block: 90k                                                                    -> 445
 *   PLATE         pl_in 65, pl_half 2 x (38 + 32), pl_taps 16 + 31 = 252 + rev_plate_run ~780: 70.7k -> 350
 *   INFINITE      4 diffusers 80, 8 line ends 144, 4 line allpasses 56, DC 10, ri_mix 97, ri_input 22, out
 *                 5 = 414 + the per-line control ~2000 a control block: 122k                       -> 600
 * The half-rate TYPEs (rev_types.c): HALL 311 (FX_US_REVERB), PLATE 88 + 23 + 200 = 311, INFINITE 88 + 23 + 369 = 480.
 * (tools/drive_insns.py's own rule, 1.6 us per instruction a sample, reads ~1.3x higher: HALL ~610, PLATE ~450,
 * INFINITE ~780; the FM-1 decides: tools/hil_cpu.py) */
#define REV_US_FRONT 70u
#define REV_US_LOCUT 16u
#define REV_US_HQ_MAX 1000u                            /* a full-rate TYPE's budget (the core-1 plan: the reverb before
                                                         * the voices; ~1000-2000 us a block freed on core 0) */
_Static_assert(REV_US_HQH <= REV_US_HQ_MAX && REV_US_PLATE <= REV_US_HQ_MAX && REV_US_INF <= REV_US_HQ_MAX,
               "a full-rate REVERB TYPE over its CPU budget");
static const uint16_t REV_US[RV_N] = {0, REV_US_HQH, REV_US_PLATE, REV_US_INF};

#define RV_INF_AUTO 64                                  /* (rev_types.c: INFINITE's AUTO SIZE, fixed) */
static REV_BSS int32_t rv_pz;
static void rev_relatch(void) { *(volatile int32_t *)&rv_pz = -1; }
#define RV_FADE 8u
/* the kernels' DC blocker and the TYPE that runs, one object: rq_in reads all three from one base (its HALL input
 * level from the TYPE, 2026-11-15: rq_in's size and core 1's hot-code layout as before the level change) */
static REV_DATA struct { int32_t hp, he; uint8_t cur; } rq_st = {0, 0, RV_HALL};
#define rv_cur rq_st.cur
#define rv_hp rq_st.hp
#define rv_he rq_st.he
static REV_BSS uint8_t rv_fade;
static REV_BSS int32_t rv_m[RQ_NC], rv_s[RQ_NC];        /* the TYPE's mid / side, this control block */
static REV_DATA int32_t rv_dk = 64;
static REV_BSS int32_t rv_lc, rv_lca, rv_lcv;
static REV_BSS int32_t rv_x[RQ_NC];

static int32_t rev_locut_a(int32_t v) { return (3734 * (int32_t)exp2_neg((uint32_t)(127 - v) * 2767u)) >> 15; }
static __attribute__((noinline)) void rev_locut(int32_t *x, int32_t v)
{
    uint32_t j;
    int32_t lc = rv_lc, a;
    if (v != rv_lcv) { rv_lcv = v; rv_lca = v ? rev_locut_a(v) : 0; }
    if (!v) { rv_lc = 0; return; }
    a = rv_lca;
    for (j = 0; j < CTL; j++) {
        int32_t u = clampi(x[j], -(1 << 21), 1 << 21);
        lc += (int32_t)(((int64_t)((u << 8) - lc) * a) >> 15);
        x[j] = u - (lc >> 8);
    }
    rv_lc = lc;
}
/* the kernels' input at the full rate: the clamp and HL_IN as rev_down (HALL: RQ_IN_HALL), its DC blocker at the same
 * corner (>> 6 at twice the rate: ~110 Hz -> 0.9.5's ~110 Hz) */
#ifndef RQ_IN_HALL                                      /* (a build may set it: tools/mix_law_proof.py --rev-level) */
#define RQ_IN_HALL 12266                                /* HL_IN + 1.5 dB (0.9.13): the full-rate HALL at the half-rate
                                                         * HALL's level in band (K-weighted, 100 Hz .. 8 kHz; its taps
                                                         * had been matched on the Bark loudness, which counts the band
                                                         * above 11 kHz the half rate does not have: 1.1 dB under in band
                                                         * on noise at every MIX / DECAY, 1.4 .. 2 dB on Rhodes chords).
                                                         * At the input, not the taps (rev_hq_hall.c RQH_OUT): the tank's
                                                         * rounding stays where it was against the wet (tools/fx_pristine.py
                                                         * nl at MIX 127 -75.2 dBFS; +1.5 dB on the taps read -73.3, over
                                                         * the -74 limit) */
#endif
static FX_RAM __attribute__((noinline)) void rq_in(const int32_t *in, int32_t *out)
{
    const int32_t hl = rv_cur == RV_HALL ? RQ_IN_HALL : HL_IN;   /* (here, not a third argument: fx_process
                                                        * keeps 0.9.12's size and core 1's hot code its layout) */
    int32_t hp = rv_hp, he = rv_he;
    uint32_t i;
    for (i = 0; i < RQ_NC; i++) {
#if FR_OWN
        int32_t x = mulq15(clampi(FX_HC(1, in[i], -131071, 131071), -131071, 131071), hl);
        out[i] = own_dc_hp(x, &hp, &he);
#else
        int32_t x = mulq15(clampi(FX_HC(1, in[i], -131071, 131071), -131071, 131071), hl), v;
        v = x - hp + he;
        he = v & 63;
        hp += v >> 6;
        out[i] = x - hp;
#endif
    }
    rv_hp = hp, rv_he = he;
}
/* a new TYPE's input fades in (Q15, +128 a sample: 5.8 ms; 32768 none), as rev_types.c's rv_xin (0.9.10: it started
 * at the send's full level, a step into empty lines under a ringing chord) */
static int32_t rv_xin RH_SP_SEC(".data.fx_rvxin") = 32768;
FX_C1_SZ static __attribute__((noinline)) void rev_begin(uint32_t t)
{
    rv_xin = 0;
    memset(rv_m, 0, sizeof rv_m); memset(rv_s, 0, sizeof rv_s); rv_hp = rv_he = 0;
    rv_cur = (uint8_t)t;
    if (t == RV_HALL) rev_hqh_start(&rev_u.h);
    else if (t == RV_PLATE) rev_plate_start(&rev_u.p), rv_pz = -1;
    else if (t == RV_INF) rev_inf_start(&rev_u.i);
}
static int rev_active(uint32_t t)
{
    return t == RV_HALL ? rev_hqh_active(&rev_u.h) : t == RV_PLATE ? rev_plate_active(&rev_u.p)
           : t == RV_INF ? rev_inf_active(&rev_u.i) : 0;
}
static void rev_poll(void) {}                           /* (HALL is a kernel: nothing to clear in the main loop) */
static int rev_frozen(void)
{
    return !rv_running || *(volatile uint8_t *)&rv_cur != RV_INF || fx_p[FXP_RV_TYPE] != RV_INF || rv_dk < 120 ? 0
           : rv_dk < 127 ? 1 : 2;
}
static void rev_reset_state(void)
{
    memset(rv_m, 0, sizeof rv_m); memset(rv_s, 0, sizeof rv_s); memset(rv_inb, 0, sizeof rv_inb); rv_hp = rv_he = 0;
    rv_lc = 0; rv_fade = 0;
    if (!rv_cur) rv_cur = RV_HALL;
    rev_begin(rv_cur); rv_xin = 32768;           /* (CC 10: the boot state, no fade) */
}

#define RV_RET(w) ((int32_t)(((int64_t)(w) * rk) >> 30) + (int32_t)((uint32_t)(w) >> 31))
#define RV_RETH(w) ((int32_t)(((int64_t)(w) * rk + (1ll << 33)) >> 34))   /* (HALL: its taps 16x, rounded) */
/* MIX's law (fx.c RV_SEND, RV_DRY): the wet in the send, the return x0.5; INFINITE as rev_types.c */
#define RV_RK ((1 << 29) + 1)
static int32_t rv_vl RH_SP_SEC(".data.fx_rvvl") = -1, rv_sk RH_SP_SEC(".bss.fx_rvsk"), rv_sko RH_SP_SEC(".bss.fx_rvsko");
static int32_t rv_mg RH_SP_SEC(".bss.fx_rvmg");
__attribute__((noinline)) static void rv_send_ramp(const int32_t *L, const int32_t *R, int32_t s0, int32_t s1)
{
    int32_t q = s0 << 5, dq = s1 - s0;
    uint32_t j;
    for (j = 0; j < CTL; j++) {
        q += dq;
        rv_in[j] = clampi(FX_HC(1, (int32_t)(((int64_t)((L[j] + R[j]) >> 1) * (q >> 5)) >> 15), -131071, 131071), -131071, 131071);
    }
}
/* the return of one control block (rk: x0.5, RV_RK, or INFINITE's x1 .. x0.5 by the latched MIX; at MIX 0 exactly x1) */
static FX_RAM __attribute__((noinline)) void rq_ret(int32_t *L, int32_t *R, int32_t rk)
{
    uint32_t j;
    if (rv_cur == RV_HALL)                              /* (HALL's taps 16x: rounded once, to the output's LSB) */
        for (j = 0; j < RQ_NC; j++) {
            int32_t m = RV_RETH(rv_m[j]), s = RV_RETH(rv_s[j]);
            L[j] += m + s;
            R[j] += m - s;
        }
    else for (j = 0; j < RQ_NC; j++) {
        int32_t m = RV_RET(rv_m[j]), s = RV_RET(rv_s[j]);
        L[j] += m + s;
        R[j] += m - s;
    }
}
/* fx_reverb's fade step (a TYPE change, or MIX at 0 with a tail): out of its hot path (noinline: the lines core 1
 * reads every pass; the same integers). Returns act */
__attribute__((noinline)) static int32_t rv_fade_step(void)
{
    int32_t g = (int32_t)rv_fade << 12, act = 0;
    uint32_t i;
    for (i = 0; i < RQ_NC; i++) {
        g -= 4096 / (int32_t)RQ_NC;
        act |= rv_m[i] | rv_s[i];
        if (rv_fade) { rv_m[i] = mul15(rv_m[i], g); rv_s[i] = mul15(rv_s[i], g); }
    }
    return rv_fade ? 1 : act;
}
#if FR_CHUNK
/* fx_reverb for a chunk (fx.c fxc_o / fxc_e): the settings, MIX's send and return at the first chunk, the control
 * blocks of the chunk */
static struct {                                         /* (the block's, from its start: fx_reverb_blk) */
    int32_t v, tgt, zv, sendn, sendo, size, dv, lcv, off, damp, rko, rq, vl, skn, sko, rest, dryt;
    uint32_t pd;
    int quiet;
} rv_b;
/* fx_reverb's block start: the settings, MIX's send and return (the parameters and the reverb's own state only: fx.c
 * fx_blk_pre runs it before the block's first chunk, or the first chunk does) */
static __attribute__((noinline)) void fx_reverb_blk(void)
{
    int32_t v, tgt, zv, sendn, sendo, dv, tv, rq, vl;
    v = fx_p[FXP_RV_DEPTH]; tgt = fx_p[FXP_RV_TYPE]; zv = fx_p[FXP_RV_SIZE];
    sendn = tgt ? RV_SEND(v) : 0; sendo = tgt ? RV_SEND(v) : 0; rv_b.size = 40 + (zv ? zv : v) * 70 / 127;
    dv = fx_p[FXP_RV_DECAY]; tv = fx_p[FXP_RV_TONE]; rv_b.lcv = fx_p[FXP_RV_LOCUT];
    rv_b.off = ((dv - 64) * 15) / 32;
    rv_b.damp = tv >= 64 ? 60 - ((tv - 64) * 60) / 63 : 60 + ((64 - tv) * 90) / 64;
    rv_b.pd = FX_PDLY_SAMPLES(fx_p[FXP_RV_PREDLY]);
    rv_b.quiet = !rv_running;
    if (tgt >= (int32_t)RV_N) tgt = RV_HALL;
    if (!rv_running) rv_mg = fx_p[FXP_RV_MOD] << 4;
    if (!rv_running || rv_vl < 0 || fx_quiet_blocks >= 2u) { rv_vl = v; rv_sk = sendn; rv_sko = sendo ? v * 258 : 0; }
    vl = rv_vl;
    rq = vl > 0 ? (RV_SEND(vl) << 14) / (vl * 258) : 32768;   /* (INFINITE: its return x rq / 2^15) */
    if (sendo) sendo = v == vl ? v * 258 : (RV_SEND(v) << 14) / rq;
    rv_b.rko = (rq << 15) + 1;
    rv_b.skn = rv_sk; rv_sk = sendn; rv_b.sko = rv_sko; rv_sko = sendo;
    rv_b.dryt = RV_DRYT(v, tgt, dv);
    rv_b.rest = !sendn && !rv_running && !rv_fade;
    if (!rv_b.rest) rv_running = 1;
    rv_b.v = v; rv_b.tgt = tgt; rv_b.zv = zv; rv_b.sendn = sendn; rv_b.sendo = sendo; rv_b.dv = dv;
    rv_b.rq = rq; rv_b.vl = vl;
}
static void fx_reverb(int32_t *L, int32_t *R, uint32_t n)
{
    uint32_t sb, j;
    if (FXC_1 && FXB_IN) fx_reverb_blk();
    if (rv_b.rest) {                                    /* (the dry back to whole) */
        FR_FAR2(rv_dry)(L + fxc_o, R + fxc_o, fxc_e - fxc_o, 32768);
        return;
    }
    const int32_t v = rv_b.v, tgt = rv_b.tgt, zv = rv_b.zv, sendn = rv_b.sendn, sendo = rv_b.sendo, size = rv_b.size;
    const int32_t dv = rv_b.dv, lcv = rv_b.lcv, off = rv_b.off, damp = rv_b.damp, rko = rv_b.rko, skn = rv_b.skn;
    const int32_t sko = rv_b.sko, dryt = rv_b.dryt;
    const uint32_t pd = rv_b.pd;
    int quiet = rv_b.quiet;
    for (sb = fxc_o; sb < fxc_e; sb += CTL) {
#else
static void fx_reverb(int32_t *L, int32_t *R, uint32_t n)
{
    int32_t v = fx_p[FXP_RV_DEPTH], tgt = fx_p[FXP_RV_TYPE], zv = fx_p[FXP_RV_SIZE];
    int32_t sendn = tgt ? RV_SEND(v) : 0, sendo = tgt ? RV_SEND(v) : 0, size = 40 + (zv ? zv : v) * 70 / 127;
    int32_t dv = fx_p[FXP_RV_DECAY], tv = fx_p[FXP_RV_TONE], lcv = fx_p[FXP_RV_LOCUT];
    int32_t off = ((dv - 64) * 15) / 32;
    int32_t damp = tv >= 64 ? 60 - ((tv - 64) * 60) / 63 : 60 + ((64 - tv) * 90) / 64;
    uint32_t sb, i, j, pd = FX_PDLY_SAMPLES(fx_p[FXP_RV_PREDLY]);
    int32_t rko, rq, vl, skn, sko, dryt = RV_DRYT(v, tgt, dv);
    int quiet = !rv_running;
    if (tgt >= (int32_t)RV_N) tgt = RV_HALL;
    if (!rv_running) rv_mg = fx_p[FXP_RV_MOD] << 4;
    if (!rv_running || rv_vl < 0 || fx_quiet_blocks >= 2u) { rv_vl = v; rv_sk = sendn; rv_sko = sendo ? v * 258 : 0; }
    vl = rv_vl;
    rq = vl > 0 ? (RV_SEND(vl) << 14) / (vl * 258) : 32768;   /* (INFINITE: its return x rq / 2^15) */
    if (sendo) sendo = v == vl ? v * 258 : (RV_SEND(v) << 14) / rq;
    rko = (rq << 15) + 1;
    skn = rv_sk; rv_sk = sendn; sko = rv_sko; rv_sko = sendo;
    if (!sendn && !rv_running && !rv_fade) { FR_FAR2(rv_dry)(L, R, n, 32768); return; }   /* (the dry back to whole) */
    rv_running = 1;
    for (sb = 0; sb < n; sb += CTL) {
#endif
        int32_t act = 0, send, sk, rk;
        uint32_t cur;
        if (FX_UNL(tgt && (uint32_t)tgt != rv_cur && !rv_fade)) {
            if (quiet || !rv_cur) rev_begin((uint32_t)tgt);
            else rv_fade = RV_FADE;
        }
        else if (FX_UNL(quiet && rv_cur == RV_INF && tgt == RV_INF)) {   /* (0.9.13: INFINITE again after its tail ended (OFF,
                                                        * MIX 0): its whole state to rest, as from another TYPE; it
                                                        * kept its held level, its glides, its lines' read phases) */
            rev_begin(RV_INF);
            quiet = 0;
        }
        if (rv_cur == RV_INF) send = sendo, sk = sko, rk = rko;   /* (the TYPE that runs now: its law) */
        else send = sendn, sk = skn, rk = RV_RK;
        if (sk != send)
            rv_send_ramp(L + sb, R + sb, sk + (int32_t)(((int64_t)(send - sk) * (int32_t)sb) / (int32_t)n),
                         sk + (int32_t)(((int64_t)(send - sk) * (int32_t)(sb + CTL)) / (int32_t)n));
        else
        for (j = 0; j < CTL; j++)
            rv_in[j] = clampi(FX_HC(1, (int32_t)(((int64_t)((L[sb + j] + R[sb + j]) >> 1) * send) >> 15), -131071, 131071), -131071, 131071);
        FR_FAR2(rv_dry)(L + sb, R + sb, CTL, dryt);              /* (MIX past 64: the dry falls; the send took it whole) */
        if (lcv || rv_lc) rev_locut(rv_in, lcv);
        if (pd || pd_on) fx_predelay(rv_in, pd);
        if (FX_UNL(rv_xin < 32768))                    /* (a TYPE just started: its input fades in) */
            for (j = 0; j < CTL; j++) {
                rv_xin = rv_xin + 128 < 32768 ? rv_xin + 128 : 32768;
                rv_in[j] = (int32_t)(((int64_t)rv_in[j] * rv_xin) >> 15);
            }
        if (rv_off != off) rv_off += rv_off < off ? 1 : -1;
        if (rv_damp != damp) rv_damp += rv_damp < damp ? (damp - rv_damp > 2 ? 2 : damp - rv_damp)
                                                      : -(rv_damp - damp > 2 ? 2 : rv_damp - damp);
        if (rv_dk != dv) rv_dk += rv_dk < dv ? 1 : -1;
        if (rv_mg != fx_p[FXP_RV_MOD] << 4) rv_mg += rv_mg < fx_p[FXP_RV_MOD] << 4 ? 1 : -1;
        cur = rv_cur;
        if (cur) {
            rev_ctl_t c;
            if (cur == RV_PLATE && (rv_pz < 0 || !rev_plate_active(&rev_u.p))) rv_pz = v;
            c.decay = rv_dk; c.damp = rv_damp; c.mod = rv_mg;
            c.size = cur == RV_HALL ? size + rv_off
                     : zv ? zv : cur == RV_INF ? RV_INF_AUTO : rv_pz;   /* (HALL: its size from MIX / SIZE and
                                                        * DECAY, as rev_hall's; the others: SIZE or AUTO) */
            c.freeze = cur != RV_INF || tgt != RV_INF || rv_dk < 120 ? 0 : rv_dk < 127 ? 1 : 2;
            FR_FAR(rq_in)(rv_in, rv_x);
            if (cur == RV_HALL) FR_FAR(rev_hqh_run)(&rev_u.h, rv_x, rv_m, rv_s, &c);
            else if (cur == RV_PLATE) rev_plate_run(&rev_u.p, rv_x, rv_m, rv_s, &c);
            else FR_FAR(rev_inf_run)(&rev_u.i, rv_x, rv_m, rv_s, &c);
        }
        if (FX_UNL(cur && (rv_fade || !send))) {               /* (the step before each sample: the fade ends at 0, as
                                                        * rev_types.c's; it ended at 1/256, then a step to the new
                                                        * TYPE's empty start) */
            act = FR_FAR(rv_fade_step)();               /* (act was 0 here) */
        }
        if (cur) FR_FAR(rq_ret)(L + sb, R + sb, rk);
        if (rv_fade && !--rv_fade) {
            rev_begin(tgt ? (uint32_t)tgt : cur ? cur : RV_HALL);
        }
        else if (!send && !act && !rev_active(cur)) {
            rv_running = 0; pd_on = 0; quiet = 1;
            memset(rv_inb, 0, sizeof rv_inb);
        }
    }
#if FR_CHUNK
    rv_b.quiet = quiet;                                /* (the chunks after this one: as it left it) */
#endif
}

static uint32_t rev_cost_us(void)
{
    uint32_t t = (uint32_t)fx_p[FXP_RV_TYPE], a = rv_cur, us;
    if (t >= RV_N) t = RV_HALL;
    if (!rv_running && !(fx_p[FXP_RV_DEPTH] && t)) return 0;
    us = REV_US[a];
    if (t && REV_US[t] > us) us = REV_US[t];
    return REV_US_FRONT + us + (fx_p[FXP_RV_LOCUT] ? REV_US_LOCUT : 0u);
}
