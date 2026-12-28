/* SPDX-License-Identifier: GPL-3.0-only */
/* REVERB TYPE HALL at the full rate (FR_REV_HQ; rev_hq.c): a feedback delay network of 8 lines (J.-M. Jot and A. Chaigne,
 * "Digital delay networks for designing artificial reverberators", AES 90th Convention, 1991: a lossless feedback
 * matrix, each line's gain from its length and the T60, a low-pass in each line for the T60 over frequency), the
 * matrix an 8-point Hadamard / sqrt 8 (orthogonal: every line feeds every line), behind 4 series allpass diffusers
 * (M. R. Schroeder, "Natural sounding artificial reverberation", JAES 10(3), 1962). Written here from the papers
 * (integer, 44.1 kHz).
 *
 *   in (CTL samples, rq_in's level) -> 4 allpasses (210 / 158 / 561 / 410, g 0.75 / 0.75 / 0.625 / 0.625) -> + into
 *   the 8 lines (+-x, a sign pattern) -> each line: its read (4 of 8 modulated: a slow sine each, linear
 *   interpolation) -> TONE's one-pole -> its gain (T60) -> the Hadamard mix -> back into the lines (int16, clamped).
 *   Mid = the mix's row 0 (the sum of the 8), side = row 1 (the alternate signs): free taps.
 *
 * The lengths: 8 between 32 and 91 ms, coprime (0.49 s in all: ~0.49 modes per Hz, against the half-rate HALL's 0.22
 * (8 lines of 21 .. 34 ms): its long DECAYs rang metallic). (A 16-line version of this file, Hadamard 16, cost ~2x:
 * git 30f22c2c.) SIZE (rev_hq.c: HALL's size, 40 .. 110 from MIX or SIZE, DECAY's offset) moves the T60 only, as the
 * half-rate HALL: 0.5 x 2^(size / 30) s (no length moves: no pitch bend while a tail rings). TONE (damp 0 .. 150, 60
 * the default): the lines' one-pole (bright .. dark; at 60 the half-rate HALL's T60 per octave, 500 Hz .. 8 kHz, within
 * 3 %). MOD (x 16, 64 = 1024): +-16 samples at MOD 64 (the half-rate HALL's +-8 at 22.05 kHz: the same time),
 * 0.31 .. 0.59 Hz.
 *
 * Memory: one ring of RQH_R rows, a row = the 8 lines' samples written at one time (the half-rate HALL's layout): the
 * mix writes a row with plain stores; line k reads its column RQH_LEN[k] rows back (+ its modulation). RQH_R is a
 * multiple of the block, so a block's 32 rows never wrap; a read across the end is copied (rarely).
 * Exact silence: while the tank is quiet (every line end under RQH_LOUD) the products truncate toward zero (sh_tz), the
 * one-pole decays toward its input, the diffusers and the mix's / 16 truncate: without input every line can only
 * shrink; loud, the line ends, the diffusers and the mix round (no bias: the T60 holds at any level). The line ends
 * keep 2 bits under the ring's LSB (16x the line's scale; quiet: the ring's 4x as before, x 4) into the mix and the
 * taps, and the return rounds once (0.9.10 rev-grain: at a low MIX the tank never leaves the quiet state; the taps at
 * the ring's LSB, the return truncated after them, left harmonics up to 8 dB over the linear reverb's; loud, the
 * diffusers' and the mix's truncation put the superposition residual at MIX 127 at -73.7 dBFS, now -76.4 (RQH_LOUD): the
 * effects' pristine gate's -74). rev_hqh_active() is 0 once the input and every line end have been 0 for longer than the longest line. Start: O(1) (the ring is not cleared): until a line has been written through,
 * its reads older than the start read 0 (through the copy of the ring's end, the first 93 ms). */

#ifndef FR_RAM
#define FR_RAM
#define FR_FAR(fn) fn
#endif
#ifndef FX_RAM                                  /* (frodhes.c: FR_RAM, or flash in FR_C1 builds: core 1 runs the effects from XIP) */
#define FX_RAM FR_RAM
#endif
/* the cost, us per 256-frame block (instruction counts of the compiled loops, rev_hq.c's REV_US_* comment). The
 * ring's headroom (RQH_SHM, 2026-12-28): the mix's loop 121 / 89 a sample (120 / 98 before), the run ~20 more a line
 * and control block (~+7 us a block); a row at the coarser step ~+70, a line that reads a marked block 34 / 28 / 26 / 19
 * a sample (27 / 21 / 23 / 15). The hardest case found, a 14-note v127 chord struck 8 times 0.45 s apart at MIX /
 * DECAY / SIZE / TONE 127: 132 of 256 rows and 56 of 64 line reads in its worst block, ~+110 us: HALL ~560, under
 * INFINITE's 600 (a single strike: 27 rows, 14 reads, ~+25 us) */
#define REV_US_HQH 445u

#define RQH_NL 8u
#define RQH_SW 66u                                      /* a modulated line's room: 2 x 31.75 (MOD 127) + 2 */
#define RQH_MODM 0xAAu                                  /* the modulated lines (the odd ones) */
#define RQH_AN 4u
#define RQH_ASUM (210u + 158u + 561u + 410u)
static const uint16_t RQH_LEN[RQH_NL] = {1427, 1789, 2161, 2539, 2903, 3271, 3637, 4019};
#define RQH_LMAX 4019u
#define RQH_R 4128u                                     /* the ring's rows: >= RQH_LMAX + RQH_SW + 1 + a block, x 32 */
_Static_assert(RQH_R >= RQH_LMAX + RQH_SW + 1u + 32u && RQH_R % 32u == 0u, "rev_hq_hall.c: the ring");
#define RQH_KP 340                                      /* TONE's pole per damp step (Q15), damp 0 .. 60 (TONE 64 .. 127) */
/* TONE darker than its middle (damp 60 .. 150, TONE 63 .. 0): the pole at damp 60, 70 .. 150, linear between. The
 * linear law (damp x 340) reached its 31500 cap at damp 93 and from there lost ~100 dB/s at 440 Hz against the half-rate
 * HALL's ~3-28: TONE 0 killed the tail's fundamental too (vibes_fx REVERB TONE, the FR_C1 host: the tail 20 dB down,
 * V2 re V1 -9.3 / -11.6 / +1.7 dB at TONE 0 / 64 / 127, brighter at 0 than at 64). Now 1 - pole falls geometrically
 * from damp 60's (12368) to 3000 at 150: TONE 0's tail keeps its fundamental as the half-rate HALL's does (A4 v108, the
 * tail's V1 8.3 dB under TONE 64's; one core 8.5), V2 re V1 -32.1 / -11.6 / +1.7 dB (one core -38.4 / -12.6 / -5.9).
 * (The cap's 31500 left 1 - pole 1268.) Computed when TONE moves, not per sample */
static const uint16_t RQH_KD[10] = {20400, 22201, 23740, 25055, 26178, 27138, 27958, 28658, 29257, 29768};
static int32_t rqh_pole(int32_t d)
{
    int32_t i;
    if (d <= 60) return clampi(d * RQH_KP, 0, 20400);
    if (d >= 150) return RQH_KD[9];
    i = (d - 60) / 10;
    return RQH_KD[i] + (((int32_t)RQH_KD[i + 1] - (int32_t)RQH_KD[i]) * (d - 60 - i * 10)) / 10;
}
#define RQH_SGN 0x96u                                   /* the input's sign per line (bit k: - for line k) */
#ifndef RQH_OUT                                         /* (a build may set it: tests/py's fault injection, -3 dB) */
#define RQH_OUT 13800                                   /* the taps (Q13 of the row / 16 x 16: the half-rate HALL's Bark
                                                         * loudness; rev_hq.c's return takes the 16 out; 0.9.13: + 1.5 dB
                                                         * at the input, rev_hq.c RQ_IN_HALL, the level in band) */
#endif
#define RQH_LOUD 2048                                   /* a line end this quiet (16x the line's scale, all 8, the last block)
                                                         * truncates: it then dies to exact zero; louder, they round. (It was
                                                         * 1024 at 4x: a loud tail switched to truncating while a louder one
                                                         * still rounded, the superposition residual of HALL MIX 127 -73.7 dBFS
                                                         * against the bypass' -80 + 6, tools/fx_pristine.py; 128 at 4x: -79.9,
                                                         * the tail's exact zero ~0.1 s later at DECAY 127, 2026-11-08. With
                                                         * 0.9.10 rev-grain's 2 extra bits and loud-mode rounding, 2048 at 16x
                                                         * (512 at 4x): -76.4; 512 at 16x put a click on the HQ MARIMBA's
                                                         * key-up (clk_off -48 dB, the quiet switch's step at a low level), 1024 one
                                                         * on F02 k93v110; 4096: -74.2, too near the -74 limit) */
static const uint16_t RQH_AL[RQH_AN] = {210, 158, 561, 410};
static const int16_t RQH_AG[RQH_AN] = {12288, 12288, 10240, 10240};   /* Q14: 0.75, 0.75, 0.625, 0.625 */
#define RQH_HZ(f) ((uint32_t)((f) * CTL / 44100.0 * 4294967296.0))
static const uint32_t RQH_INC[4] = {RQH_HZ(0.31), RQH_HZ(0.47), RQH_HZ(0.37), RQH_HZ(0.59)};
#define RQH_WARM (RQH_LMAX + RQH_SW + 1u)              /* samples since the start: no read older than it */

typedef struct {
    uint32_t amax;                  /* the last block's line ends + RQH_LOUD, ORed (< 2 RQH_LOUD: all quiet) */
    uint32_t w, e, quiet;           /* the write row, samples since the start (to RQH_WARM), quiet samples */
    uint32_t ph[4];                 /* the LFOs (the modulated lines) */
    int32_t lp[RQH_NL];             /* the one-poles */
    int32_t g[RQH_NL];              /* the gains, Q15, x sqrt 2 (the line ends 4 / sqrt 8 of the orthonormal's) */
    int32_t gsz, gdmp, p;           /* the size and damp the gains / pole were made for; the pole (Q15) */
    uint16_t ad[RQH_AN];            /* the allpasses' indices */
    uint8_t afull;                  /* an allpass written through (bit k) */
    uint8_t bh[RQH_R / RQ_NC];      /* a block of the ring holds a row stored at a coarser step (RQH_SHM: its sh) */
    uint8_t tsh[RQ_NC + 1u];        /* t's rows' steps */
    int32_t x[RQ_NC];
    int16_t t[(RQ_NC + 1u) * RQH_NL];   /* a read across the ring's end, contiguous */
    int32_t y[RQ_NC][RQH_NL];       /* the line ends of this block */
    int16_t ap[RQH_ASUM];
    int16_t ring[RQH_R * RQH_NL];
    uint8_t sh[RQH_R];              /* each row's step: its 8 samples x 2^sh (written with the row; valid where bh) */
} rev_hqh_t;
_Static_assert(RQ_NC == 32u, "rev_hq_hall.c: one control block = 32 samples");

/* the rounding (a loud tank) and the truncation toward zero (a quiet one: it dies to exact zero) */
#define RQH_RND(m, sh) (((m) + (1 << ((sh) - 1))) >> (sh))
#define RQH_TZ(m, sh) sh_tz(m, sh)
/* The ring's headroom (2026-12-28): a row of the mix (its 8 samples) that leaves int16 is stored at a coarser step,
 * x 2^sh (sh 1 .. RQH_SHM, rounded half away from zero), its sh in sh[]; a block with such a row is marked in bh[], and
 * a line that reads a marked block decodes its rows (rqh_end_h, its products in 64 bits). A clamp there cut the richer
 * low/mid register's long v127 chords at MIX / DECAY 127 (a 14-note chord: 96 .. 251 samples a take). Rows within
 * int16 are stored as before and every block without such a row runs the code as before, sample for sample: a tank
 * that never leaves int16 renders bit for bit as without it. RQH_SHM 2: +12 dB */
#define RQH_SHM 2u
#define RQH_NB (RQH_R / RQ_NC)
#define RQH_TZ64(m, n) ((int32_t)(((m) + (((m) >> 63) & ((1ll << (n)) - 1))) >> (n)))
#define RQH_RND64(m, n) ((int32_t)(((m) + (1ll << ((n) - 1))) >> (n)))
static void rev_hqh_start(rev_hqh_t *s)
{
    uint32_t k;
    memset(s, 0, __builtin_offsetof(rev_hqh_t, y));
    for (k = 0; k < 4u; k++)
        s->ph[k] = k * 0x2C000000u;
    s->gsz = s->gdmp = -1;
}
static int rev_hqh_active(const rev_hqh_t *s) { return s->quiet < RQH_WARM + RQ_NC; }

/* the gains (Q15 x sqrt 2) for size sz: T60 0.502 x 2^(sz / 30) s (the half-rate HALL's law), 2^(-9.966 len / (fs
 * T60)) */
static void rqh_gains(rev_hqh_t *s, int32_t sz)
{
    uint32_t q = exp2_neg((uint32_t)sz * 65536u / 30u), k, g;
    for (k = 0; k < RQH_NL; k++) {
        g = exp2_neg((RQH_LEN[k] * 59u * q) >> 16);
        g = g > 32700u ? 32700u : g;
        s->g[k] = (int32_t)((g * 46341u) >> 15);
    }
    s->gsz = sz;
}
/* the 4 diffusers over the block (v = x + g b, y = b - g v, Q14; lo (the tank quiet): truncated, no input, no growth;
 * loud: rounded), in runs that do not wrap */
static FX_RAM __attribute__((noinline)) void rqh_dif(rev_hqh_t *s, int32_t *x, int lo)
{
    int16_t *a = s->ap;
    uint32_t k, i;
    for (k = 0; k < RQH_AN; k++) {
        uint32_t d = s->ad[k], L = RQH_AL[k], m, j;
        int32_t g = RQH_AG[k];
        for (i = 0; i < RQ_NC; i += m) {
            int16_t *q = a + d;
            int32_t *u = x + i;
            m = L - d < RQ_NC - i ? L - d : RQ_NC - i;
            if (((s->afull >> k) & 1u) && lo)
                for (j = 0; j < m; j++) {
                    int32_t b = q[j], v = hl_c16(u[j] + sh_tz(b * g, 14));
                    q[j] = (int16_t)v;
                    u[j] = b - sh_tz(v * g, 14);
                }
            else if ((s->afull >> k) & 1u)                  /* (loud: rounded) */
                for (j = 0; j < m; j++) {
                    int32_t b = q[j], v = hl_c16(u[j] + RQH_RND(b * g, 14));
                    q[j] = (int16_t)v;
                    u[j] = b - RQH_RND(v * g, 14);
                }
            else                                        /* (not written through since the start: it reads 0) */
                for (j = 0; j < m; j++) {
                    int32_t v = hl_c16(u[j]);
                    q[j] = (int16_t)v;
                    u[j] = -sh_tz(v * g, 14);
                }
            d += m;
            if (d == L) d = 0, s->afull |= (uint8_t)(1u << k);
        }
        s->ad[k] = (uint16_t)d;
        a += L;
    }
}
/* one line's end over the block: q[i * 8] the read of sample i (q[i * 8 - 8] the next older: the interpolation's),
 * its one-pole (pole p, toward the read: it ends at 0) and gain g; f: the fraction (Q8) toward the older sample
 * (modulated lines), into y[i][0] (stride 8). lo (the tank quiet): truncated toward zero; loud: rounded. Returns the
 * line ends + RQH_LOUD ORed; *pao |= the line ends ORed (activity) */
#define RQH_END(RD, SH)                                                                                         \
    for (i = 0; i < RQ_NC; i++, q += RQH_NL, y += RQH_NL) {                                                     \
        int32_t u = RD, v;                                                                                      \
        l = u + SH((l - u) * p, 15);                                                                            \
        v = SH##V(l * g);                                                                                      \
        *y = v;                                                                                                 \
        ao |= v;                                                                                                \
        am |= (uint32_t)(v + RQH_LOUD);                                                                         \
    }
#define RQH_TZV(m) (sh_tz(m, 15) * 4)                   /* (the line end: quiet at the ring's 4x, as before; loud 16x) */
#define RQH_RNDV(m) RQH_RND(m, 13)
static FX_RAM __attribute__((noinline)) uint32_t rqh_end(const int16_t *q, int32_t f, int32_t *y, int32_t *lp, int32_t p,
                                                         int32_t g, int lo, int32_t *pao)
{
    int32_t l = *lp, ao = 0;
    uint32_t i, am = 0;
    if (f) {
        if (lo) RQH_END(q[0] + (((q[-(int32_t)RQH_NL] - q[0]) * f) >> 8), RQH_TZ)
        else RQH_END(q[0] + (((q[-(int32_t)RQH_NL] - q[0]) * f + 128) >> 8), RQH_RND)
    } else {
        if (lo) RQH_END(q[0], RQH_TZ)
        else RQH_END(q[0], RQH_RND)
    }
    *lp = l;
    *pao |= ao;
    return am;
}
/* rqh_end over rows of which some are stored at a coarser step (bh): sh[i] the step of q[i * 8]'s row (sh[-1] the
 * older one's); the same arithmetic in 64 bits (the decoded rows reach 2^17: |l - u| p and l g pass 2^31) */
#define RQH_TZ64V(m) (RQH_TZ64(m, 15) * 4)
#define RQH_RND64V(m) RQH_RND64(m, 13)
#define RQH_ENDH(FR, SH)                                                                                        \
    for (i = 0; i < RQ_NC; i++, q += RQH_NL, y += RQH_NL) {                                                     \
        int32_t c = q[0] * (1 << sh[i]), u = c + (FR), v;                                                       \
        o = c;                                                                                                  \
        l = u + SH((int64_t)(l - u) * p, 15);                                                                   \
        v = SH##V((int64_t)l * g);                                                                              \
        *y = v;                                                                                                 \
        ao |= v;                                                                                                \
        am |= (uint32_t)(v + RQH_LOUD);                                                                         \
    }
static FX_RAM __attribute__((noinline)) uint32_t rqh_end_h(const int16_t *q, const uint8_t *sh, int32_t f, int32_t *y,
                                                           int32_t *lp, int32_t p, int32_t g, int lo, int32_t *pao)
{
    int32_t l = *lp, ao = 0, o = q[-(int32_t)RQH_NL] * (1 << sh[-1]);
    uint32_t i, am = 0;
    if (f) {
        if (lo) RQH_ENDH(((o - c) * f) >> 8, RQH_TZ64)
        else RQH_ENDH(((o - c) * f + 128) >> 8, RQH_RND64)
    } else {
        if (lo) RQH_ENDH(0, RQH_TZ64)
        else RQH_ENDH(0, RQH_RND64)
    }
    (void)o;
    *lp = l;
    *pao |= ao;
    return am;
}
/* a row that left int16 (rqh_mix8): its 8 samples w[] at the step that holds them (1 .. RQH_SHM; past it the clamp) */
static __attribute__((noinline)) void rqh_row_sh(int16_t *o, const int32_t *w, uint8_t *sh)
{
    int32_t m = 0, v;
    uint32_t k, n = 1u;
    for (k = 0; k < RQH_NL; k++) { v = w[k] < 0 ? -w[k] : w[k]; m = v > m ? v : m; }
    while (n < RQH_SHM && (m >> n) > 32766) n++;
    for (k = 0; k < RQH_NL; k++)
        o[k] = (int16_t)hl_c16((w[k] + (1 << (n - 1u)) - (w[k] < 0)) >> n);
    *sh = (uint8_t)n;
}
/* the mix: the 8-point Hadamard of the line ends, its row / 16 (lo: truncated toward zero; loud: rounded) +- the
 * input, into the ring's rows o (8 plain stores a row; a row past int16: rqh_row_sh, its step in sh); row 0 the mid,
 * row 1 the side. Returns 1 when a row of the block took a coarser step */
/* the taps: |h| <= 8 x 4 x 46341, 64-bit; rounded symmetrically (half away from zero: p + 4096 - 1 when negative),
 * an odd function, so a quiet tank adds no even harmonic (0.9.10 rev-grain on rc-0910: the floor here lifted
 * hq F11 B k45v40 H6 1.5 dB, residual 51.7 against v0.9.9's 46.4; symmetric: 44.3) */
#define RQH_TAP(h) ((int32_t)(((int64_t)(h) * RQH_OUT + 4096 + ((int64_t)(h) * RQH_OUT >> 63)) >> 13))
#define RQH_BF(a, b) { int32_t t_ = a; a = t_ + b; b = t_ - b; }
#define RQH_H2(k, h) { int32_t v_ = (h + 1 - (h < 0)) >> 1; o[k] = (int16_t)v_; ov |= (uint32_t)(v_ + 32768); }
#define RQH_W8(SH, k, h) h = SH(h, 4) + (((RQH_SGN >> k) & 1u) ? -x : x); o[k] = (int16_t)h; ov |= (uint32_t)(h + 32768);
#define RQH_MIX8(SH)                                                                                            \
    for (i = 0; i < RQ_NC; i++, y += RQH_NL, o += RQH_NL) {                                                     \
        int32_t h0 = y[0], h1 = y[1], h2 = y[2], h3 = y[3], h4 = y[4], h5 = y[5], h6 = y[6], h7 = y[7], x = xs[i];\
        uint32_t ov = 0;                                                                                        \
        RQH_BF(h0, h1) RQH_BF(h2, h3) RQH_BF(h4, h5) RQH_BF(h6, h7)                                             \
        RQH_BF(h0, h2) RQH_BF(h1, h3) RQH_BF(h4, h6) RQH_BF(h5, h7)                                             \
        RQH_BF(h0, h4) RQH_BF(h1, h5) RQH_BF(h2, h6) RQH_BF(h3, h7)                                             \
        mid[i] = h0;                                                                                            \
        side[i] = h1;                                                                                           \
        RQH_W8(SH, 0, h0) RQH_W8(SH, 1, h1) RQH_W8(SH, 2, h2) RQH_W8(SH, 3, h3)                                 \
        RQH_W8(SH, 4, h4) RQH_W8(SH, 5, h5) RQH_W8(SH, 6, h6) RQH_W8(SH, 7, h7)                                 \
        if (ov > 0xFFFFu) {                     /* (past int16: the step x 2; past that too, rqh_row_sh) */      \
            ov = 0;                                                                                             \
            RQH_H2(0, h0) RQH_H2(1, h1) RQH_H2(2, h2) RQH_H2(3, h3)                                             \
            RQH_H2(4, h4) RQH_H2(5, h5) RQH_H2(6, h6) RQH_H2(7, h7)                                             \
            sh[i] = 1;                                                                                          \
            hot = 1;                                                                                            \
            if (ov > 0xFFFFu) {                                                                                 \
                int32_t w_[RQH_NL] = {h0, h1, h2, h3, h4, h5, h6, h7};                                          \
                rqh_row_sh(o, w_, sh + i);                                                                      \
            }                                                                                                   \
        }                                                                                                       \
    }
static FX_RAM __attribute__((noinline)) int rqh_mix8(int16_t *o, const int32_t *y, const int32_t *xs, int32_t *mid,
                                                     int32_t *side, int lo, uint8_t *sh)
{
    uint32_t i;
    int hot = 0;
    memset(sh, 0, RQ_NC);
    if (lo) RQH_MIX8(RQH_TZ)
    else RQH_MIX8(RQH_RND)
    for (i = 0; i < RQ_NC; i++) { mid[i] = RQH_TAP(mid[i]); side[i] = RQH_TAP(side[i]); }   /* the taps: their own
                                                         * pass (mid / side hold rows 0 and 1 till then), the mix's
                                                         * registers free of the 64-bit products */
    return hot;
}

static __attribute__((noinline)) void rev_hqh_run(rev_hqh_t *s, const int32_t *in, int32_t *mid, int32_t *side,
                                                  const rev_ctl_t *c)
{
    uint32_t k, i, am = 0;
    int32_t act = 0, lo, sw = c->mod << 2;              /* the swing, Q8 samples (MOD 64: 4096 = 16) */
    if (c->size != s->gsz)                              /* (SIZE / MIX moved: the gains glide one size step a control
                                                         * block, 2.3 % of T60: a jump would step the tail) */
        rqh_gains(s, s->gsz < 0 ? c->size : s->gsz + (c->size > s->gsz ? 1 : -1));
    if (c->damp != s->gdmp) { s->p = rqh_pole(c->damp); s->gdmp = c->damp; }
    for (i = 0; i < RQ_NC; i++) { s->x[i] = in[i]; act |= in[i]; }
    lo = s->amax < 2u * RQH_LOUD;
    FR_FAR(rqh_dif)(s, s->x, lo);
    for (k = 0; k < RQH_NL; k++) {
        uint32_t D = RQH_LEN[k], f = 0, r, b;
        const int16_t *q;
        const uint8_t *qs = 0;
        if ((RQH_MODM >> k) & 1u) {
            uint32_t j = k >> 1, d8;
            s->ph[j] += RQH_INC[j];
            d8 = (D << 8) + (uint32_t)(sw + ((osc_sine(s->ph[j]) * sw) >> 15));
            D = d8 >> 8, f = d8 & 255u;
        }
        r = s->w + RQH_R - D - 1u;                     /* (the row of sample 0's older sample) */
        r = r >= RQH_R ? r - RQH_R : r;
        b = r / RQ_NC;                                  /* (the rows r .. r + 32: blocks b and b + 1) */
        if (s->bh[b] | s->bh[b + 1u == RQH_NB ? 0u : b + 1u]) qs = s->sh + r + 1u;
        if (r + RQ_NC + 1u <= RQH_R && s->e >= D + 1u) q = s->ring + (r + 1u) * RQH_NL + k;   /* (every row read
                                                         * written since the start: this line's warm-up is over) */
        else {                                          /* (the ring's end inside, or the warm-up: a contiguous */
            uint32_t j, z = s->e >= D + 1u ? 0u : D + 1u - s->e;   /*  copy, the rows older than the start read
                                                         * as 0: z of them, then the ring from row r + z on) */
            int16_t *t = s->t + k;
            if (z > RQ_NC + 1u) z = RQ_NC + 1u;
            for (i = 0; i < z; i++) t[i * RQH_NL] = 0, s->tsh[i] = 0;
            for (j = r + z >= RQH_R ? r + z - RQH_R : r + z; i < RQ_NC + 1u; i++) {
                t[i * RQH_NL] = s->ring[j * RQH_NL + k];
                s->tsh[i] = s->sh[j];
                j = j + 1u == RQH_R ? 0u : j + 1u;
            }
            q = s->t + RQH_NL + k;
            if (qs) qs = s->tsh + 1u;
        }
        if (qs) am |= FR_FAR(rqh_end_h)(q, qs, (int32_t)f, &s->y[0][k], &s->lp[k], s->p, s->g[k], lo, &act);
        else am |= FR_FAR(rqh_end)(q, (int32_t)f, &s->y[0][k], &s->lp[k], s->p, s->g[k], lo, &act);
    }
    s->amax = am;                                       /* (< 2 RQH_LOUD: the tank is quiet) */
    s->bh[s->w / RQ_NC] = (uint8_t)FR_FAR(rqh_mix8)(s->ring + s->w * RQH_NL, &s->y[0][0], s->x, mid, side, lo,
                                                    s->sh + s->w);
    s->w = s->w + RQ_NC >= RQH_R ? 0u : s->w + RQ_NC;
    if (s->e < RQH_WARM) s->e += RQ_NC;
    s->quiet = act ? 0u : s->quiet < RQH_WARM + RQ_NC ? s->quiet + RQ_NC : s->quiet;
}
