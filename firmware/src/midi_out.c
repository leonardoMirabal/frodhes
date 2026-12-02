/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Mirabal */
/* MIDI out, the controllers, the wheels and the clock (0.9.17, GitHub #65; the sending half and its rules:
 * midi_out.h). Included by frodhes.c after the app's parts (frodhes_smk.h too), before app_main. Main loop only.
 *
 * - Controllers: every control with a CC in the MANUAL's MIDI table (the parameters' PARAMS[].cc, and CC 40, 43-46,
 *   52-64, 111, 114) is watched: each main loop pass compares its CC value with the last one each output got (mo_sh:
 *   USB-MIDI, and the SMK-37's TRS jack) and sends the ones that moved. The value is the one that, sent back in, sets
 *   the same (frodhes.c midi_cc: a band's lowest value, CC 80 / 79 by the TYPE's engine, CC 84 by the drive TYPE,
 *   CC 85 for the chorus switch). Only the newest value waits: an output without room (USB-MIDI's ring a quarter
 *   full; the jack's controller reserve, hal/smk_midi_tx.h) gets a moved control on a later pass, so a knob sweep
 *   thins out on the slow jack (31250 baud: ~800 messages a second) instead of crowding out the notes, and USB keeps
 *   every step. What changes inside mo_hold (a MIDI message in, a preset load or undo) counts as sent: never echoed.
 *   The developer CCs are not watched.
 * - The SMK-37's wheels: the pitch wheel as pitch bend (E0, 14 bits, 8192 exactly at rest: smk_wheel.h's dead
 *   band), the mod wheel as CC 1, each on a change.
 * - The clock: with CLOCK INT, F8 24 times a beat at the tempo, on the FM-1's own beat (beat_t0: a tap or a sequencer
 *   start re-phases it); FA when the sequencer starts, FC when it stops. With CLOCK EXT none of them (a clock in is
 *   never passed on: no loops).
 * Everything goes out on the MIDI page's CHANNEL (1 when ALL), as the notes. */

enum { MX_RESP, MX_BYP, MX_USBV, MX_ARP, MX_CHORD = MX_ARP + 4, MX_PLAY = MX_CHORD + 4, MX_BARS, MX_QUANT, MX_REC,
       MX_ERASE, MX_SWING, MX_SUS, MX_XPORT, MX_N };   /* the watched values after the parameters' (MX_XPORT: FA / FC) */
#define MO_N (P_COUNT + MX_N)
#define MO_NONE 0xFFu                           /* no CC value now (no CC, or not expressible: waits till it is) */
#define MO_NOUT (1 + MO_TRS)                    /* the outputs: 0 USB-MIDI, 1 the TRS jack */
static uint8_t mo_sh[MO_NOUT][MO_N], mo_tmp[MO_N];   /* each output's values last sent; the ones at mo_hold(1) */
static uint8_t mo_depth, mo_ready, mo_clk_run, mo_xport;
static uint8_t mo_acts[MO_NOUT];                /* CLEAR (1) / UNDO (2) still to send */
static uint16_t mo_bend_sh[MO_NOUT] = {8192u
#if MO_TRS
    , 8192u
#endif
};
static int16_t mo_mod_sh[MO_NOUT];
static uint32_t mo_clk_t0, mo_clk_bm, mo_clk_b, mo_clk_p;   /* the grid taken up (beat_t0, beat_ms); the next pulse:
                                                 * beat b since beat_t0, pulse p (0..23) in it */

FR_COLD static int mo_room(uint32_t o)          /* room for a controller on output o */
{
#if MO_TRS
    if (o) return smk_midi_tx_ctl_ok(3u);
#endif
    (void)o;
#if !defined(DINGHY_HOST)
    if (usb.config && mo_w - mo_r > MQ - 16u) return 0;   /* (usb.c's out ring: the notes keep three quarters) */
#endif
    return 1;
}
FR_COLD static void mo_put(uint32_t o, uint32_t st, uint32_t d1, uint32_t d2)
{
#if MO_TRS
    if (o) { smk_midi_tx_put(st, d1, d2); return; }
#endif
    (void)o;
    midi_send(st, d1, d2);
}
FR_COLD static void mo_rt(uint32_t b)           /* a realtime byte: USB, the jack (its own ring, ahead of the rest) */
{
    midi_send(b, 0, 0);
#if MO_TRS
    smk_midi_tx_rt(b);
#endif
}

/* item i's CC (*cc) and value, MO_NONE: none now */
FR_COLD static uint32_t mo_val(uint32_t i, uint32_t *cc)
{
    uint32_t x, hi;
    if (i < P_COUNT) {
        x = PV(i); hi = PARAMS[i].hi; *cc = PARAMS[i].cc;
        if (!*cc) return MO_NONE;
        if (i == P_TYPE) {                      /* the electric pianos on CC 80 (five bands), the bar types on CC 79 */
            uint32_t b;
            if (TYPE_IS_BARS(x)) { *cc = 79u; return TYPE_CC79[x]; }
            for (b = 0; b < 5u && TYPE_CC80[b] != x; b++) {}
            return b < 5u ? (b * 128u + 4u) / 5u : MO_NONE;
        }
        if (i == P_CP_SW) return x ? 43u : PV(P_PH_SW) ? 86u : 0u;   /* CC 85 (it sets the phaser too: CC 12 after) */
        if ((i == P_CP_DEPTH || i == P_CP_SPEED) && PV(P_PH_SW) && !PV(P_CP_SW)) return MO_NONE;   /* (CC 86 / 87 are the
                                                 * phaser's then: the chorus's value waits for its switch) */
        if (i == P_DRV_SW) return x < sizeof DRV_CC84 ? DRV_CC84[x] : MO_NONE;
        return hi >= 127u ? x : (x * 128u + hi) / (hi + 1u);   /* the band's lowest value: v * (hi + 1) >> 7 = x */
    }
    i -= P_COUNT;
    *cc = 0;
    switch (i) {
    case MX_RESP: *cc = 40u; return (set.vel_resp * 128u + VRESP_N - 1u) / VRESP_N;
    case MX_BYP: *cc = 111u; return fx_bypass ? 127u : 0u;
    case MX_USBV: *cc = 114u; return set.usb_fixed ? 127u : 0u;
    case MX_PLAY: *cc = 60u; return seq_play ? 127u : 0u;
    case MX_BARS: *cc = 61u; return SQ_BARS;
    case MX_QUANT: *cc = 62u; return SQ_QUANT;
    case MX_REC: *cc = 63u; return seq_rec ? 127u : 0u;
    case MX_ERASE: *cc = 45u; return sq_erase ? 127u : 0u;
    case MX_SWING: *cc = 46u; return SQ_SWING;
#if BOARD_SMK37
    case MX_SUS: *cc = 64u; return sus_held || sus_latched || smk_sus ? 127u : 0u;
#else
    case MX_SUS: *cc = 64u; return sus_held || sus_latched ? 127u : 0u;
#endif
    case MX_XPORT: return seq_play ? 1u : 0u;  /* (no CC: FA / FC with CLOCK INT) */
    default: break;
    }
    if (i >= MX_ARP && i < MX_ARP + 4u) { *cc = 52u + i - MX_ARP; return set.arp[i - MX_ARP] & 127u; }
    if (i >= MX_CHORD && i < MX_CHORD + 4u) { *cc = 56u + i - MX_CHORD; return set.chord[i - MX_CHORD] & 127u; }
    return MO_NONE;
}

static void mo_hold(int on)
{
    uint32_t i, o, cc;
    if (on) {
        if (!mo_depth++) for (i = 0; i < MO_N; i++) mo_tmp[i] = (uint8_t)mo_val(i, &cc);
    } else if (mo_depth && !--mo_depth)
        for (i = 0; i < MO_N; i++) {
            uint32_t v = mo_val(i, &cc);
            if (v != mo_tmp[i]) for (o = 0; o < MO_NOUT; o++) mo_sh[o][i] = (uint8_t)v;   /* (changed in between: as
                                                 * if sent) */
        }
}
static void mo_act(uint32_t cc)
{
    uint32_t o;
    if (!mo_depth) for (o = 0; o < MO_NOUT; o++) mo_acts[o] |= (uint8_t)(cc == 43u ? 1u : cc == 44u ? 2u : 0u);
}

/* the clock: CLOCK INT, F8 on the FM-1's own beat grid (beat_t0 + beat * beat_ms + pulse * beat_ms / 24: the grid the
 * arpeggiator and the sequencer play on, so a follower stays with them); up to 4 a pass (after a long screen draw).
 * A start, a tap or a new tempo takes up the grid at its next pulse */
FR_COLD static void mo_clock(void)
{
    uint32_t now = fm1_ms, bm = beat_ms ? beat_ms : 500u, n = 0;
    if (set.clock || !mo_ready) { mo_clk_run = 0; return; }
    if (!mo_clk_run || beat_t0 != mo_clk_t0 || bm != mo_clk_bm ||
        (int32_t)(now - beat_t0 - mo_clk_b * bm) > (int32_t)(2u * bm)) {   /* (or far behind: a long stall) */
        uint32_t d = now - beat_t0, r;
        mo_clk_run = 1; mo_clk_t0 = beat_t0; mo_clk_bm = bm;
        mo_clk_b = d / bm; r = d % bm;
        mo_clk_p = (r * 24u + bm - 1u) / bm;    /* (the next pulse at or after now) */
        if (mo_clk_p >= 24u) { mo_clk_p = 0; mo_clk_b++; }
    }
    while (n++ < 4u && (int32_t)(now - beat_t0 - mo_clk_b * bm - mo_clk_p * bm / 24u) >= 0) {
        mo_rt(0xF8u);
        if (++mo_clk_p == 24u) { mo_clk_p = 0; mo_clk_b++; }
    }
}

/* the main loop, once a pass (after the panel, the sequencer and the arpeggiator) */
FR_COLD static void mo_poll(void)
{
    uint32_t i, o, cc, v, ch = MIDI_OUT_CH;
    if (!mo_ready) {                            /* the first pass: the boot's state is not sent */
        for (i = 0; i < MO_N; i++) for (o = 0; o < MO_NOUT; o++) mo_sh[o][i] = (uint8_t)mo_val(i, &cc);
        for (o = 0; o < MO_NOUT; o++) mo_mod_sh[o] = -1;
        mo_xport = (uint8_t)mo_val(P_COUNT + MX_XPORT, &cc);
        mo_ready = 1;
        return;
    }
    v = mo_val(P_COUNT + MX_XPORT, &cc);        /* the transport first: FA before the first pulse */
    if (v != mo_xport) {
        mo_xport = (uint8_t)v;
        if (mo_sh[0][P_COUNT + MX_XPORT] != v && !set.clock) {   /* (not one a message in made) */
            mo_rt(v ? 0xFAu : 0xFCu);
            mo_clk_run = 0;                     /* (re-phased to the start's beat) */
        }
        for (o = 0; o < MO_NOUT; o++) mo_sh[o][P_COUNT + MX_XPORT] = (uint8_t)v;
    }
    mo_clock();
    for (o = 0; o < MO_NOUT; o++) {
        while (mo_acts[o] && mo_room(o)) {      /* CLEAR, UNDO */
            uint32_t a = mo_acts[o] & 1u ? 1u : 2u;
            mo_acts[o] &= (uint8_t)~a;
            mo_put(o, 0xB0u | ch, a == 1u ? 43u : 44u, 127u);
        }
#if BOARD_SMK37
        {
            int32_t b = 8192 + smk_bend16;
            b = b < 0 ? 0 : b > 16383 ? 16383 : b;
            if ((uint32_t)b != mo_bend_sh[o] && mo_room(o)) {
                mo_bend_sh[o] = (uint16_t)b;
                mo_put(o, 0xE0u | ch, (uint32_t)b & 127u, (uint32_t)b >> 7);
            }
            if (smk_modw >= 0 && smk_modw != mo_mod_sh[o]) {
                if (mo_mod_sh[o] < 0) mo_mod_sh[o] = (int16_t)smk_modw;   /* (its first reading: where it rests) */
                else if (mo_room(o)) { mo_mod_sh[o] = (int16_t)smk_modw; mo_put(o, 0xB0u | ch, 1u, (uint32_t)smk_modw); }
            }
        }
#endif
        for (i = 0; i < P_COUNT + MX_XPORT; i++) {
            v = mo_val(i, &cc);
            if (v == MO_NONE || v == mo_sh[o][i]) continue;
            if (!mo_room(o)) break;             /* (the rest on a later pass) */
            mo_put(o, 0xB0u | ch, cc, v);
            mo_sh[o][i] = (uint8_t)v;
            if (i == P_CP_SW) mo_sh[o][P_PH_SW] = MO_NONE;   /* (CC 85 set the phaser's switch too: CC 12 says it again) */
        }
    }
}
