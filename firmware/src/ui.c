/* SPDX-License-Identifier: GPL-3.0-only */
/* Frodhes UI: one page at a time, four big cards = the four knobs (the FM-1 has 4 knobs and a 240 x 240 screen,
 * so nothing else competes for them). A draw scheduler sends at most one screen element per main-loop pass
 * (a full screen is ~77 ms of SPI: drawn at once it would delay the keys).
 *
 *   SELECT     turns through the pages (the order of the chain):
 *              PERFORM FRODHES (the main page) VOICE DECAY COMP DRIVE FILTER TREM/WAH PHASER CHORUS DELAY REVERB
 *              REVERB 2 TEMPO SCALE CHORD ARPEGGIO LFO SEQUENCER ASSIGN SETUP MIDI (PG_ORDER)
 *   K1..K4     the four cards of the page, always
 *   ALGORITHM  TYPE (on SEQUENCER: a cursor, step by step)   PRESETS  sounds (presets.c; on SEQUENCER: bar by bar)
 *   shortcuts  HOME = PERFORM (again: the main page), EDIT = CHORD (on it: chord mode on / off), LFO / ENV / SEL =
 *              TREM / PHASER / DELAY (on that page: the effect on / off; SEL is HOLD on ARPEGGIO and, while the
 *              arpeggiator is on, on every page), SEQ = SEQUENCER (on it: REC), ARP = ARPEGGIO (on it: on / off),
 *              GLO = TEMPO (again: SETUP, MIDI).
 *   FX         all effects off / on (a bypass: no setting changes; not saved). PLAY: tap tempo (on SEQUENCER: start /
 *              stop, unless the arpeggiator is on: then a tap there too). REC: sustain. */
#include "fr_cold.h"   /* FR_COLD (the cold code: minsize on the firmware) */

#if !FR_OWN_HAL
#include "aatext.c"                                   /* anti-aliased Inter Tight text (Felucca), the FOCUS look */
#endif       /* (FR_OWN_HAL: plugin/src/own_gfx.h, already included by own_hal.c, has the no-op calls) */

#define PR_NF_UI PR_NF_SET                            /* presets.c: PR_NF factory presets, then the user ones */
#define PR_NALL_UI (PR_NF_SET + 16u)
static uint8_t pr_save_mode, pr_save_slot;            /* presets.c */
static void presets_poll(int32_t d_presets, int32_t d_k1, uint32_t b, uint32_t rel);
static void preset_name(uint32_t idx, char *s);
static void tempo_tap(void);                          /* tempo.c */
static void tempo_set10(uint32_t b);

/* the pages. The ids are the host API's (tests: card.<page>.<k>), so they stay: 4 was DECAY and 21 MOTOR until the
 * engines' pages came from their tables (eng_pages.h): VOICE 1/n .. n/n, one PG_VOICE page with its number ui_vp */
enum { PG_PERF, PG_ASSIGN, PG_PIANO, PG_VOICE, PG_RETIRED4, PG_COMP, PG_FILTER, PG_TREM, PG_PHA, PG_CHO, PG_DELAY,
       PG_TEMPO, PG_SCALE, PG_CHORD, PG_SEQ, PG_ARP, PG_LFO, PG_SETUP, PG_MIDI, PG_DRIVE, PG_REVERB, PG_DISPLAY,
       PG_REVERB2, PG_EQ, PG_SEQ2, PG_DISPLAY2, PG_N };                       /* REVERB 2 (0.9.5): PRE-DELAY, SIZE, MOD, LOW CUT; EQ: before
                                                         * the drive (fx_eq.c) */
enum { E_HEADER = 0, E_TITLE = 1, E_CARD0 = 2, E_FOOTER = 6, E_METER = 7, E_ROLL = 8, E_N = 9, E_CARDS = 10 };   /* E_CARDS: all four;
                                    * E_METER: COMP's meter / SEQUENCER's cells, E_ROLL: SEQUENCER's NOW / NEXT */
/* card slots: a parameter id (< P_COUNT) or one of these (not stored: set.focus is a column, set.perf a PERF_T index;
 * S_KVEL above P_SLOTS, 64 before the EQ's ids) */
enum { S_KVEL = 80, S_TUNE, S_BPM, S_CLOCK, S_SCMODE, S_SCALE, S_ROOT, S_TRANS, S_TWKIND, S_PERF0, S_ASG0 = S_PERF0 + 4,
       S_ARPMODE = S_ASG0 + 4, S_ARPRATE, S_ARPOCT, S_ARPGATE, S_USBVOL, S_CHTYPE, S_CHINV, S_CHVOICE, S_CHSTRUM,
       S_SQBARS, S_SQQUANT, S_SQSWING, S_SQEDIT, S_MCH, S_TRS, S_COLOR, S_BRIGHT, S_LEDS, S_TOUCH, S_PLED,
       S_SQSTEP, S_SQCHANCE, S_VRESP, S_SUSLED, S_VERSION, S_PADS, S_USBH, S_NONE = 0xFF };
#if FR_USB_CARD
#define UI_USBH S_USBH                                 /* SETUP K4: USB HOST, OFF / ON (usb_host.c; not saved) */
#define UI_USBH_LAB "USB HOST"
#else
#define UI_USBH S_NONE
#define UI_USBH_LAB ""
#endif
#ifndef FM1_NENC                                       /* the HAL's encoders and buttons (the FM-1: 7, 14; the SMK-37:
                                                         * 8, 18); the host and the emulator stand in for the FM-1 */
#define FM1_NENC 7u
#define FM1_NBTN 14u
#endif
#if BOARD_SMK37
/* the SMK-37 (frodhes_smk.h, docs/SMK37.md): a TRS MIDI OUT jack, no TRS MIDI IN, no key LEDs: MIDI's TRS card is
 * TRS OUT (0.9.17, the notes to the jack too), DISPLAY's LEDS card empty there; the cards are its knobs K5..K8 (K1 is MASTER); a text that names an FM-1 button or knob names the
 * SMK's as printed (ui_text) */
#define UI_TRS S_TRS
#define UI_TRS_LAB "TRS OUT"
#define UI_LEDS S_PADS                                 /* (DISPLAY K7: PAD GLOW in the LEDS card's place, issue #59) */
#define UI_LEDS_LAB "PAD GLOW"
#define UI_SUSLED S_NONE                               /* (no key lights: DISPLAY 2 not walked, PG_WALK) */
#define UI_SUSLED_LAB ""
#define UI_K1 '5'
static const char *const UI_SMK_TEXT[][2] = {           /* the FM-1's text -> the SMK-37's (tests/host.c too) */
    {"K1 THRESH: UP = ON, 0 = OFF", "K5 THRESH: UP = ON, 0 = OFF"}, {"LFO BUTTON: ON / OFF", "PAD 12: ON / OFF"},
    {"ENV BUTTON: ON / OFF", "PAD 13: ON / OFF"}, {"K1: ON / OFF", "K5: ON / OFF"},
    {"SEL: ON / OFF  K1: DIG / ANA / TAPE", "PAD 15: ON/OFF  K5: DIG/ANA/TAPE"}, {"EDIT: CHORDS ON / OFF", "CHORD: CHORDS ON / OFF"},
    {"ARP: ON / OFF   SEL: HOLD", "ARP: ON/OFF  REPEAT: HOLD"},
    {"USB AND TRS: THE SAME CHANNEL", "USB MIDI: ONE CHANNEL OR ALL"},
    {"THE SCREEN AND THE KEY LIGHTS", "THE SCREEN AND THE LIGHTS"},
    {"SEL: ARP HOLD  K1: DIG/ANA/TAPE", "REPEAT: HOLD  K5: DIG/ANA/TAPE"},
    {"SAVE: YES   HOME: NO", "BT: YES   PATCH: NO"}, {"K1 THRESH: TURN UP = ON", "K5 THRESH: TURN UP = ON"},
};
FR_COLD static const char *ui_text(const char *s)
{
    uint32_t i, k;
    for (i = 0; i < sizeof UI_SMK_TEXT / sizeof UI_SMK_TEXT[0]; i++) {
        const char *a = UI_SMK_TEXT[i][0];
        for (k = 0; a[k] && a[k] == s[k]; k++) {}
        if (a[k] == s[k]) return UI_SMK_TEXT[i][1];
    }
    return s;
}
#else
#define UI_TRS S_TRS
#define UI_TRS_LAB "TRS IN"
#define UI_LEDS S_LEDS
#define UI_LEDS_LAB "LEDS"
#define UI_SUSLED S_SUSLED
#define UI_SUSLED_LAB "SUSTAIN LEDS"
#define UI_K1 '1'
#define ui_text(s) (s)
#endif
#include "eng_pages.h"                                /* the engines' controls: VOICE pages, FRODHES K2 / K3, names */
FR_COLD static const engui_t *eng_ui(void) { return &ENG_UI[PV(P_TYPE) < N_TYPE_N ? TYPE_UI[PV(P_TYPE)] : 0u]; }   /* per TYPE */
static const ectl_t *eng_ctl(uint32_t id)              /* the TYPE's engine's control for a slot (0: not one of its) */
{
    const engui_t *e = eng_ui();
    uint32_t i;
    for (i = 0; i < e->n; i++) if (e->c[i].id == id) return &e->c[i];
    return 0;
}
FR_COLD static const ectl_t *eng_head(uint32_t h)              /* the engine's headline control h (1: FRODHES K2, 2: K3) */
{
    const engui_t *e = eng_ui();
    uint32_t i;
    for (i = 0; i < e->n; i++) if (e->c[i].head == h) return &e->c[i];
    return 0;
}
FR_COLD static uint32_t vp_eng(void) { return (eng_ui()->n + 3u) / 4u; }     /* the engine's own VOICE pages */
FR_COLD static uint32_t vp_count(void) { return vp_eng() + 1u; }               /* and the velocity page, the last */
/* the last VOICE page, every engine (0.9.10, the user): the two velocity layers side by side. RESPONSE, the sound's
 * answer to a velocity (every note: the keys, MIDI, the arpeggiator, the sequencer); TOUCH and KEY VEL, how the FM-1's
 * own keys turn a press into a velocity (a MIDI note's velocity is never changed). (They were FRODHES K4, SETUP K4
 * and MIDI K4 before; those cards stay empty.) */
static const uint8_t VEL_S[4] = {S_VRESP, S_TOUCH, S_KVEL, S_NONE};
static const char *const VEL_LAB[4] = {"RESPONSE", "TOUCH", "KEY VEL", ""};
#define VEL_HINT "K1: EVERY NOTE  K2 K3: THE KEYS"     /* its footer: RESPONSE for every note, TOUCH and KEY VEL the keys */
FR_COLD static const ectl_t *voice_ctl(uint32_t vp, uint32_t k)   /* VOICE page vp's K(k+1) (0: an empty row) */
{
    uint32_t i = vp * 4u + k;
    return i < eng_ui()->n ? &eng_ui()->c[i] : 0;
}

static int sq_browsing(void);                           /* the SEQUENCER page's cursor (below) */
static uint32_t sq_delete_step(void);
static void sq_browse(int32_t d);
static uint32_t sq_step_at(void);
static int32_t sq_step_chance(void);
static void sq_step_chance_set(int32_t d);
/* the SELECT order (0.9.3, user: the instrument pages next to each other right after PERFORM; ASSIGN, rarely used,
 * next to SETUP); VOICE stands for all the engine's VOICE pages */
#define PG_NORD 25u
static const uint8_t PG_ORDER[PG_NORD] = {PG_PERF, PG_PIANO, PG_VOICE, PG_COMP, PG_EQ, PG_DRIVE, PG_FILTER, PG_LFO, PG_TREM,
                                          PG_PHA, PG_CHO, PG_DELAY, PG_REVERB, PG_REVERB2, PG_TEMPO, PG_SCALE, PG_CHORD,
                                          PG_ARP, PG_SEQ, PG_SEQ2, PG_ASSIGN, PG_SETUP, PG_MIDI, PG_DISPLAY, PG_DISPLAY2};   /* (DISPLAY 2 last: the SMK-37 stops before it, PG_WALK) DRIVE before FILTER
                                    * (0.9.5, the user), REVERB the last effect, as in the chain, its second page right
                                    * after it (0.9.5); EQ between COMPRESSOR and DRIVE, as in the chain; FILTER LFO
                                    * right after FILTER, the one thing it moves (0.9.17, GitHub #64) */
static uint8_t ui_vp;                                   /* the VOICE page shown: 0 .. vp_count() - 1 */
FR_COLD static int ui_bars(void) { return TYPE_IS_BARS(PV(P_TYPE)); }    /* the main loop's TYPE (not the ISR's latch) */
static void ui_goto(uint32_t pg);
static void ui_goto_v(uint32_t pg, uint32_t vp);
#if BOARD_SMK37
#define PG_WALK (PG_NORD - 1u)                          /* the SMK-37: no key lights, so no DISPLAY 2 (PG_ORDER's last) */
#else
#define PG_WALK PG_NORD
#endif
FR_COLD static uint32_t pg_count(void) { return PG_WALK - 1u + vp_count(); }    /* the pages SELECT walks */
FR_COLD static uint32_t pg_pos(uint32_t pg, uint32_t vp)        /* a page's place in the SELECT order */
{
    uint32_t i, k = 0;
    for (i = 0; i < PG_WALK; i++) {
        if (PG_ORDER[i] == pg) return k + (pg == PG_VOICE ? vp : 0u);
        k += PG_ORDER[i] == PG_VOICE ? vp_count() : 1u;
    }
    return 0;
}
FR_COLD static uint32_t pg_at(uint32_t k, uint32_t *vp)         /* the k-th page (and its VOICE number) */
{
    uint32_t i, n;
    for (i = 0; i < PG_WALK; i++) {
        n = PG_ORDER[i] == PG_VOICE ? vp_count() : 1u;
        if (k < n) { *vp = PG_ORDER[i] == PG_VOICE ? k : 0u; return PG_ORDER[i]; }
        k -= n;
    }
    *vp = 0;
    return PG_PERF;
}
static const char *const PAGE_TITLE[PG_N] = {"PERFORM", "ASSIGN", "FRODHES", "VOICE", "", "COMPRESSOR", "FILTER", "TREM/WAH",
                                             "PHASER", "CHORUS", "DELAY", "TEMPO", "SCALE", "CHORD", "SEQUENCER",
                                             "ARPEGGIO", "FILTER LFO", "SETUP", "MIDI", "DRIVE", "REVERB", "DISPLAY",
                                             "REVERB 2", "EQ", "SEQUENCER 2", "DISPLAY 2"};
static const uint8_t PAGE_S[PG_N][4] = {                /* VOICE and FRODHES K2 / K3: the engine's (slot_at) */
    {S_PERF0, S_PERF0 + 1, S_PERF0 + 2, S_PERF0 + 3},
    {S_ASG0, S_ASG0 + 1, S_ASG0 + 2, S_ASG0 + 3},
    {P_TYPE, S_NONE, S_NONE, S_NONE},                  /* (K4 KEY VEL: the velocity page, VEL_S) */
    {S_NONE, S_NONE, S_NONE, S_NONE},
    {S_NONE, S_NONE, S_NONE, S_NONE},
    {P_CMP_AMT, P_CMP_RATIO, P_CMP_ATK, P_CMP_GAIN},
    {P_FL_TYPE, P_FL_FREQ, P_FL_RESO, P_FL_LFO},
    {S_TWKIND, P_TW_DEPTH, P_TW_RATE, P_TW_SHAPE},
    {P_PH_SW, P_PH_DEPTH, P_PH_SPEED, P_PH_FDBK},
    {P_CP_SW, P_CP_DEPTH, P_CP_SPEED, P_CP_SYNC},
    {P_DL_SW, P_DL_DEPTH, P_DL_TIME, P_DL_FDBK},
    {S_BPM, P_TW_SYNC, P_PH_SYNC, P_DL_SYNC},
    {S_SCMODE, S_SCALE, S_ROOT, S_TRANS},
    {S_CHTYPE, S_CHINV, S_CHVOICE, S_CHSTRUM},
    {S_SQBARS, S_SQQUANT, S_SQSWING, S_SQEDIT},
    {S_ARPMODE, S_ARPRATE, S_ARPOCT, S_ARPGATE},
    {P_LFO_SHAPE, P_LFO_RATE, P_LFO_SYNC, P_LFO_RETRIG},
    {P_DL_TONE, P_LEVEL, S_USBVOL, UI_USBH},            /* K4: USB HOST, the FM-1 only (TOUCH: the velocity page) */
    {S_MCH, UI_TRS, S_CLOCK, S_VERSION},               /* K4: the version, read only (RESPONSE: the velocity page) */
    {P_DRV_SW, P_DRIVE, P_DRV_TONE, P_DRV_MIX},
    {P_RV_TYPE, P_RV_DEPTH, P_RV_DECAY, P_RV_TONE},     /* REVERB (0.9.5): TYPE = on / off + the type, as DRIVE */
    {S_COLOR, S_BRIGHT, UI_LEDS, S_PLED},
    {P_RV_PREDLY, P_RV_SIZE, P_RV_MOD, P_RV_LOCUT},     /* REVERB 2: PRE-DELAY moved here from REVERB */
    {P_EQ_LO, P_EQ_MID, P_EQ_FREQ, P_EQ_HI},            /* EQ: before the drive */
    {S_SQSTEP, S_SQCHANCE, S_NONE, S_NONE},             /* SEQUENCER 2: a step's CHANCE (0.9.9) */
    {UI_SUSLED, S_NONE, S_NONE, S_NONE},                /* DISPLAY 2: SUSTAIN LEDS (issue #35) */
};
static const char *const PAGE_LAB[PG_N][4] = {
    {"", "", "", ""},                                   /* PERFORM: the assigned parameter's name (slot_label) */
    {"PLAYS", "PLAYS", "PLAYS", "PLAYS"},
    {"TYPE", "", "", ""},
    {"", "", "", ""},
    {"", "", "", ""},
    {"THRESH", "RATIO", "ATTACK", "MAKEUP"},
    {"TYPE", "FREQ", "RESO", "LFO"},
    {"EFFECT", "DEPTH", "RATE", "SHAPE"},
    {"EFFECT", "DEPTH", "SPEED", "FEEDBK"},
    {"EFFECT", "DEPTH", "SPEED", "SYNC"},
    {"EFFECT", "MIX", "TIME", "FEEDBK"},
    {"BPM", "TREM SYNC", "PHA SYNC", "DLY SYNC"},
    {"MODE", "SCALE", "ROOT", "TRANSP"},
    {"TYPE", "INVERSION", "VOICING", "STRUM"},
    {"BARS", "QUANT", "SWING", "EDIT"},
    {"MODE", "RATE", "OCTAVES", "GATE"},
    {"SHAPE", "RATE", "SYNC", "RETRIG"},
    {"DLY TONE", "LEVEL", "USB VOL", UI_USBH_LAB},
    {"CHANNEL", UI_TRS_LAB, "CLOCK", "VERSION"},
    {"EFFECT", "AMOUNT", "TONE", "MIX"},
    {"TYPE", "MIX", "DECAY", "TONE"},
    {"COLOR", "BRIGHTNESS", UI_LEDS_LAB, "PLAY LED"},
    {"PRE-DELAY", "SIZE", "MOD", "LOW CUT"},
    {"LOW", "MID", "MID FREQ", "HIGH"},
    {"STEP", "CHANCE", "", ""},
    {UI_SUSLED_LAB, "", "", ""},
};
static const char *const PAGE_HINT[PG_N] = {"THE KNOBS: SET ON ASSIGN", "WHAT EACH PERFORM KNOB PLAYS",
                                            "FX: ALL EFFECTS ON / OFF", "", "",
                                            "K1 THRESH: UP = ON, 0 = OFF", "THE LFO: ITS OWN PAGE", "LFO BUTTON: ON / OFF", "ENV BUTTON: ON / OFF",
                                            "K1: ON / OFF", "SEL: ON / OFF  K1: DIG / ANA / TAPE", "PLAY: TAP TEMPO", "DEGREE: WHITE KEYS PLAY IT",
                                            "EDIT: CHORDS ON / OFF", "", "ARP: ON / OFF   SEL: HOLD", "MOVES THE FILTER (ITS LFO)", "",
                                            "USB AND TRS: THE SAME CHANNEL", "K1: THE DRIVE TYPE", "NEXT PAGE: SIZE, MOD, LOW CUT",
                                            "THE SCREEN AND THE KEY LIGHTS", "SIZE AUTO: MIX SETS THE SIZE",
                                            "BEFORE THE DRIVE  0 DB: FLAT", "HOW OFTEN THE STEP'S NOTES PLAY",
                                            "KEY LIGHTS UNDER THE SUSTAIN"};
/* the reverb's TYPE card (P_RV_TYPE, as the drive's: 0 OFF, then the types; params.c N_RV / N_RV_LONG) */
#define RV_INF 3u                                       /* INFINITE: DECAY 120..126 SUSTAIN (the tail holds, the input
                                                         * open), 127 FREEZE (the input closed): rev_ctl_t.freeze */
#define RV_SUSTAIN_AT 120
#define RV_FREEZE_AT 127
FR_COLD static uint32_t ui_vp_ok(void) { return ui_vp < vp_count() ? ui_vp : vp_count() - 1u; }
FR_COLD static const char *page_hint(uint32_t pg)
{
    if (pg == PG_DELAY && arp_on()) return ui_text("SEL: ARP HOLD  K1: DIG/ANA/TAPE");
    if (pg == PG_REVERB && PV(P_RV_TYPE) == RV_INF) return "DECAY UP: SUSTAIN, TOP: FREEZE";   /* (slot_text) */
    if (pg == PG_VOICE && ui_vp_ok() == vp_eng()) return ui_text(VEL_HINT);   /* the velocity page */
    return pg == PG_VOICE ? eng_ui()->hint[ui_vp_ok()] : ui_text(PAGE_HINT[pg]);
}
static const char *const SCALE_NAME[11] = {"MAJOR", "MINOR", "DORIAN", "MIXO", "LYDIAN", "PHRYG", "HARMON", "MELODIC",
                                           "PENTA", "MPENTA", "BLUES"};
static const char *const NOTE_NAME[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static const char *const SCMODE_NAME[3] = {"OFF", "SNAP", "DEGREE"};
static const char *const TWKIND_NAME[4] = {"OFF", "PAN", "TREM", "WAH"};
static const char *const CLOCK_NAME[2] = {"INT", "EXT"};   /* EXT: MIDI clock from USB or TRS */

static uint8_t ui_page;
/* SEL is the arpeggiator's HOLD on ARPEGGIO and, while the arpeggiator is on, on every page (else DELAY); PLAY starts /
 * stops the sequencer on SEQUENCER only while the arpeggiator is off (else it taps the tempo, like everywhere) */
FR_COLD static int sel_is_hold(void) { return ui_page == PG_ARP || arp_on(); }
FR_COLD static int play_is_seq(void) { return ui_page == PG_SEQ && !arp_on(); }
static uint32_t ui_dirty = ~0u;
static uint32_t ui_msg_t, ui_hot_t, ui_last_draw;
#define UI_STARVE_MS 40u                       /* ui_draw: the SEQUENCER's strip or NOW / NEXT dirty this long is drawn next */
static uint32_t ui_dirty_t[E_N];               /* ui_draw: when each element (E_HEADER .. E_ROLL) went dirty */
static uint8_t ui_hot_card = 0xFF;
static char ui_msg[32];

/* ---- the look (METERS, the user's choice 2026-10-18): a header, the page's title, four
 * horizontal rows = K1..K4 (an amount fills its row from the left: a dim fill + a 2 px accent edge, the number large
 * at the right with its unit small; a choice has no fill, its whole name in the same large face: 2026-10-18, it
 * replaced one segment per option), a hint. Two faces: AF_S for all small text, AF_L for values and choice names.
 *
 * Its colours, every one here (mt, from MT_LOOKS and the palette, mt_update). The FM-1's panel lifts dark tones a lot
 * (tools/manual_shots.py DEVICE_LOOK: the mock-up's near-black RGB(16,16,18) shows light teal, one RGB565 green unit
 * lifts black from L* 24 to 41), so three candidates, to be chosen by eye on the FM-1 (developer CC 2: 0 A, 1 B, 2 C;
 * not saved; tools/meters_palettes.py draws them in the device look):
 *   A black          surfaces and tracks black, a track (the gain-reduction meter) a 1 px dim outline; the fill the
 *                    palette's darkest step x 5/16 (AMBER: RGB565 R 2 G 1), the edge, the frame, the title the accent;
 *   B dim outline    as A, a hairline on each row's top, the fill x 7/16 (AMBER: R 3 G 2);
 *   C model-matched  every grey, and on the AMBER palette the fill and the accent, picked by inverting DEVICE_LOOK
 *                    (tools/meters_palettes.py search: the RGB565 value shown closest to the mock-up's colour, keeping
 *                    surface < track < fill < edge and fill < dim < label < value at least 6 L* apart, the fill and
 *                    the edge amber); other palettes keep their own accent and A's fill. */
typedef struct {
    uint16_t surf, track, outline, hair, tag, lab, val, unit, dim, seq;   /* outline / hair 0: none */
    uint8_t fill_n;                                     /* the fill: the palette's darkest step x fill_n / 16 */
    uint16_t amb_acc, amb_fill;                         /* != 0: the accent / the fill on the AMBER palette */
} mt_look_t;
#define MT_DIMLINE RGB(16, 4, 8)                        /* RGB565 2 1 1: the panel's most neutral dim step (L* 47) */
static const mt_look_t MT_LOOKS[] = {
    {C_BLACK, C_BLACK, MT_DIMLINE, 0, RGB(100, 100, 106), RGB(122, 122, 128), RGB(236, 236, 230), RGB(122, 122, 128),
     RGB(90, 90, 96), MT_DIMLINE, 5, 0, 0},
    {C_BLACK, C_BLACK, MT_DIMLINE, MT_DIMLINE, RGB(100, 100, 106), RGB(122, 122, 128), RGB(236, 236, 230),
     RGB(122, 122, 128), RGB(90, 90, 96), MT_DIMLINE, 7, 0, 0},
    {C_BLACK, RGB(16, 0, 0), 0, 0, RGB(16, 8, 8), RGB(32, 12, 16), RGB(88, 40, 48), RGB(32, 12, 16), RGB(16, 8, 8),
     RGB(16, 0, 0), 0, RGB(104, 12, 0), RGB(24, 4, 0)},   /* C: tools/meters_palettes.py search, 2026-10-18 */
};
#define MT_NLOOKS (sizeof MT_LOOKS / sizeof MT_LOOKS[0])
static uint8_t ui_look;                                 /* developer CC 2 (not saved) */
/* the design pass (2026-10-18): the rows' typography and meter, three variants for
 * the user to choose from; developer CC 11 (not saved), the default by build (APP_DEFS=-DUI_CARDS_DEF=n):
 *   0 TODAY   the rows before the design pass (kept for comparing on the FM-1);
 *   1 FADER   the row's amber fill (the METERS look) on every card, a choice's too (its option's place in its list,
 *             OFF empty); one value size, one value edge, one baseline; the fill's bright edge stops 3 px short of
 *             any text (above and below it), so nothing crosses a digit or a letter; no edge at 0;
 *   2 LINE    the same typography with no fill: a 3 px meter line along each row's bottom, amber for the amount;
 * then the card kinds told apart at a glance (the user: "not clear what is a toggle or selector and what is a fader"),
 * an amount always the FADER fill:
 *   3 A       THE DEFAULT (the user's pick, 2026-10-18): selectors SEGMENTS (one block per option, 2 px apart, lit up to the option), toggles LED (a dot before
 *             ON / OFF: lit ON, a ring OFF);
 *   4 B       selectors PIPS (one small pip per option under the value, the option's amber), toggles LED;
 *   5 C       selectors SEGMENTS, toggles BACK (the whole card lit ON, nothing OFF, no edge).
 * The large face's size is the build's (aatext.c UI_VAL_PX: 24 the default, 25, 28), and its breathing room
 * (UI_BREATHE: 1 the default, 0 the tighter first version). */
#ifndef UI_CARDS_DEF
#define UI_CARDS_DEF 3
#endif
#define UI_CARDS_N 6u
/* the fader fill's strength (build define, for the strength sheet; 0 = the look's dim token): the accent x
 * UI_FILL_PCT / 100; UI_FILL_GRAD 1: a gradient from UI_FILL_LO % at the left to UI_FILL_PCT % at the edge */
#ifndef UI_FILL_PCT
#define UI_FILL_PCT 45                                  /* the user's pick, 2026-10-18 (final-A24-fill45.png) */
#endif
#ifndef UI_FILL_GRAD
#define UI_FILL_GRAD 0
#endif
#ifndef UI_FILL_LO
#define UI_FILL_LO 15
#endif
FR_COLD static uint16_t cd_shade(uint16_t c, uint32_t pct)      /* an RGB565 colour x pct / 100 */
{
    uint32_t r = (c >> 11) & 31u, g = (c >> 5) & 63u, b = c & 31u;
    return (uint16_t)((r * pct / 100u) << 11 | (g * pct / 100u) << 5 | (b * pct / 100u));
}
#if !FR_OWN_HAL      /* (the plugin's own-code build has no screen palette or lights: the DISPLAY cards below are inert) */
/* ---- COLOR (DISPLAY K1, 0.9.4): the screen's palette, set.palette. Step 0 is AMBER, gfx.c's own palette (the default,
 * the manual's pictures); then 25 pastel hues around the colour wheel, hue falling from peach through the pinks,
 * violets, blues, cyans and greens to yellow and back (the user's pick on the FM-1, 2026-10-19: the five anchors
 * PEACH ROSE LILAC SKY MINT exact, the 20 between them interpolated in hue, saturation and lightness), as one RGB565
 * accent each. The fill is cd_shade 45 as always; the palette's other steps are fractions of the accent, as AMBER's
 * are of its own, the brightest half way to white. Last, RED (the user, 2026-10-20: "missing red"), a saturated red as
 * AMBER is a saturated orange, appended so a saved step keeps its colour (set.palette is the index). */
#define COLOR_N 27u
static const uint16_t COLOR_ACC[COLOR_N] = {
    0xE3C1,                                           /* AMBER: PALETTES[1].c[3] (gfx.c) */
    0xFD0E, 0xFC50, 0xFCB5, 0xFCB9, 0xFCDC,
    0xFCFF, 0xED1F, 0xDD1F, 0xC53F, 0xACFF,
    0x94FF, 0x957F, 0x8E1F, 0x8EFF, 0x8FBE,
    0x8F9B, 0x8777, 0x8774, 0x8790, 0x9F90,
    0xB7AF, 0xD7AF, 0xF7CF, 0xFF0F, 0xFE2F,
    0xF8C3,                                           /* RED (0.9.4, appended: the saved steps keep their colours) */
};
static const char *const COLOR_NAME[COLOR_N] = {
    "AMBER", "PEACH", "CORAL", "ROSE", "PINK", "ORCHID", "MAUVE",
    "PURPLE", "VIOLET", "LILAC", "IRIS", "BLUE", "DENIM", "SKY",
    "OCEAN", "CYAN", "AQUA", "MINT", "JADE", "GREEN", "LEAF",
    "LIME", "PEAR", "LEMON", "GOLD", "MANGO", "RED",
};
FR_COLD static uint16_t cd_comp(uint16_t c)                    /* an RGB565 colour's complement: its hue turned half
                                                         * way, the same lightness and saturation (max + min - each;
                                                         * Textura's, a MIX card past 64) */
{
    uint32_t r = (c >> 11) & 31u, g = (c >> 5) & 63u, b = c & 31u;
    uint32_t r8 = r << 3 | r >> 2, g8 = g << 2 | g >> 4, b8 = b << 3 | b >> 2;
    uint32_t mx = r8 > g8 ? (r8 > b8 ? r8 : b8) : (g8 > b8 ? g8 : b8), mn = r8 < g8 ? (r8 < b8 ? r8 : b8) : (g8 < b8 ? g8 : b8);
    return RGB(mx + mn - r8, mx + mn - g8, mx + mn - b8);
}
#endif
#if !FR_OWN_HAL
FR_COLD static uint16_t cd_lighten(uint16_t c)                 /* an RGB565 colour half way to white */
{
    uint32_t r = (c >> 11) & 31u, g = (c >> 5) & 63u, b = c & 31u;
    return (uint16_t)((r + (31u - r) / 2u) << 11 | (g + (63u - g) / 2u) << 5 | (b + (31u - b) / 2u));
}
/* DISPLAY BRIGHTNESS (the user, 2026-10-19: one knob for a dark room): 10 (full) .. 1 dims the screen, colours and
 * text alike (the backlight itself is fixed: black stays as it is), and every light together. set.dim is the steps
 * down from full, 0 .. 9, between the ceiling and the floor picked by eye on the FM-1 (at 1 the keys are lit 1 frame
 * in 16, the buttons 2; the HAL's glow pulse would go dimmer but costs the audio ~1.5 us a glowing column, so it stays
 * the ROOTS landmarks' alone). Three groups, each with its own scale (the keys' LEDs are
 * brighter parts than the buttons'): the screen's colours at dim_scr percent of themselves; the keys' and the
 * buttons' lit duty (hal fm1_led_duty: 1 .. 16 lit on that many of 16 scan frames, spread evenly, no flicker from 2;
 * the HAL works the patterns out in the main loop, fm1_led_build, so the scan ISR costs what it did). At 10 the keys
 * are at full, as before DISPLAY (Leo's review: an update must not change how the FM-1 looks); below, a little under
 * the buttons (their LEDs are the brighter parts), every step a change in both. */
#define DIM_N 10
static const uint8_t dim_key[DIM_N] = {16, 12, 9, 7, 6, 5, 4, 3, 2, 1};
static const uint8_t dim_btn[DIM_N] = {16, 14, 12, 10, 8, 6, 5, 4, 3, 2};
static const uint8_t dim_scr[DIM_N] = {100, 86, 73, 63, 54, 46, 40, 34, 29, 25};
FR_COLD static uint32_t dim_pct(void) { return dim_scr[set.dim < DIM_N ? set.dim : 0u]; }
FR_COLD static void color_apply(uint32_t i)                     /* the COLOR step, at BRIGHTNESS, onto gfx.c's pal[] */
{
    uint16_t a;
    uint32_t k, pct = dim_pct();
    if (i >= COLOR_N) i = 0;
    if (i == 0u) {                                      /* AMBER: gfx.c's own ramp (exact at full) */
        for (k = 0; k < 5u; k++) pal[k] = cd_shade(PALETTES[1].c[k], pct);
        return;
    }
    a = cd_shade(COLOR_ACC[i], pct);
    pal[0] = cd_shade(a, 25); pal[1] = cd_shade(a, 45); pal[2] = cd_shade(a, 70); pal[3] = a; pal[4] = cd_lighten(a);
}
FR_COLD static void dim_apply(void)
{
    uint32_t d = set.dim < DIM_N ? set.dim : 0u;
    fm1_led_duty[0] = dim_key[d]; fm1_led_duty[1] = dim_btn[d];
    fm1_led_build();
    color_apply(set.palette);
}
/* DISPLAY LEDS: which keys light: OFF, PLAYED (as they sound), ROOTS (the played keys, and the scale's root keys glowing
 * as landmarks while a scale is on; the default, as before DISPLAY), ALL (every key lit, a light for playing in the dark; a
 * played key goes dark, as Felucca's INV), SCALE (0.9.4: ALL over the keys of the scale only, tempo.c scale_key_in: the
 * keys, white and black, whose own note is in the scale, SNAP and DEGREE alike; a played scale key goes dark, the others
 * stay dark, pressed too; no scale on: as ALL). The played and ALL keys use the lit layer (BRIGHTNESS scaling them), the
 * ROOTS landmarks the HAL's faint glow layer (~1/24 of a lit LED), dimmer than a played key at every BRIGHTNESS (1/16
 * at the lowest).
 * set.leds keeps 0 = ROOTS so an older record reads as today (SCALE appended: 4); the card shows the five in the order
 * OFF PLAYED ROOTS ALL SCALE. */
#define LEDS_N 5u
static const uint8_t LEDS_DISP[LEDS_N] = {2, 0, 1, 3, 4}, LEDS_STORED[LEDS_N] = {1, 2, 0, 3, 4};
static const char *const LEDS_NAME[LEDS_N] = {"OFF", "PLAYED", "ROOTS", "ALL", "SCALE"};
FR_COLD static uint32_t leds_disp(void) { return LEDS_DISP[set.leds < LEDS_N ? set.leds : 0u]; }
/* SUSTAIN LEDS (DISPLAY, issue #35): under ALL / SCALE, where a sounding key goes dark, a key let go while the sustain
 * rings its note on: DARK (as before: dark until the sound stops) or LIT (the map again as soon as it is let go). The
 * other LEDS ways light the sounding keys: unchanged */
FR_COLD static int leds_sus_lit(void) { return set.sus_leds && (set.leds == 3u || set.leds == 4u); }
#endif
static uint8_t ui_cards = UI_CARDS_DEF;
#if FR_OWN_HAL                                  /* the plugin has no screen: the tokens exist, unset (mt_update is empty) */
static struct {
    uint16_t acc;
    uint16_t dim;
    uint16_t edge;
    uint16_t fill;
    uint16_t frame;
    uint16_t hair;
    uint16_t lab;
    uint16_t mixl;
    uint16_t outline;
    uint16_t seq;
    uint16_t surf;
    uint16_t tag;
    uint16_t track;
    uint16_t unit;
    uint16_t val;
    uint16_t wet;
    uint16_t wfill;
    uint16_t white;
} mt;
#else
static struct { uint16_t surf, track, outline, hair, fill, edge, frame, tag, lab, val, unit, dim, acc, seq, white, wet, wfill,
                         mixl; } mt;                    /* wet, wfill, mixl: a MIX card's part past 64, its fill, the
                                                         * line at 64 */
#endif
#if !FR_OWN_HAL
/* a static in a section of its own, out of the compiler's global merge (merged in, it can split rhodes.c's rh_F / rh_x:
 * engine.c eq); nothing on the host */
#ifdef DINGHY_HOST
#define UI_OWN_SECTION(name)
#else
#define UI_OWN_SECTION(name) __attribute__((section(name)))
#endif
#endif
#if FR_OWN_HAL
FR_COLD static void mt_update(void) {}          /* no screen in the plugin: the colour tokens stay unset */
#else
FR_COLD static void mt_update(void)                             /* the tokens for the look and the palette (each pass; done
                                                         * again only when one of them changed: the dimmed tokens
                                                         * cost 33 divides) */
{
    static struct { uint16_t acc, line, pct; uint8_t look, done; } was UI_OWN_SECTION(".bss.ui_mt");
    const mt_look_t *l = &MT_LOOKS[ui_look < MT_NLOOKS ? ui_look : 0];
    uint32_t c = C_LINE, n = l->fill_n ? l->fill_n : 5u, rr = (c >> 11) & 31u, gg = (c >> 5) & 63u, bb = c & 31u;
    int amber = pal[3] == PALETTES[1].c[3];             /* (gfx.c: AMBER is the second palette) */
    if (was.done && was.look == ui_look && was.acc == pal[3] && was.line == pal[0] && was.pct == dim_pct()) return;
    was.done = 1; was.look = ui_look; was.acc = pal[3]; was.line = pal[0]; was.pct = (uint16_t)dim_pct();
    rr = rr ? (rr * n / 16u ? rr * n / 16u : 1u) : 0u;  /* a lit channel keeps at least one unit */
    gg = gg ? (gg * n / 16u ? gg * n / 16u : 1u) : 0u;
    bb = bb ? (bb * n / 16u ? bb * n / 16u : 1u) : 0u;
    mt.fill = amber && l->amb_fill ? l->amb_fill : (uint16_t)((rr << 11) | (gg << 5) | bb);
#if UI_FILL_PCT > 0                                     /* the fill as a share of the accent (the user: "the orange /
                                                         * yellow effect on the fader"; the strength sheet) */
    if (!(amber && l->amb_fill)) mt.fill = cd_shade(pal[3], UI_FILL_PCT);   /* (look C on AMBER: its own, matched) */
#endif
    mt.acc = mt.edge = mt.frame = amber && l->amb_acc ? l->amb_acc : pal[3];
    {                                                   /* DISPLAY BRIGHTNESS: the fixed tokens dimmed too */
        uint32_t pct = dim_pct();
        mt.surf = cd_shade(l->surf, pct); mt.track = cd_shade(l->track, pct); mt.outline = cd_shade(l->outline, pct);
        mt.hair = cd_shade(l->hair, pct); mt.seq = cd_shade(l->seq, pct);
        mt.tag = cd_shade(l->tag, pct); mt.lab = cd_shade(l->lab, pct); mt.val = cd_shade(l->val, pct);
        mt.unit = cd_shade(l->unit, pct); mt.dim = cd_shade(l->dim, pct); mt.white = cd_shade(C_WHITE, pct);
        mt.mixl = cd_shade(RGB(150, 150, 156), pct);
    }
    mt.wet = cd_comp(mt.edge); mt.wfill = cd_shade(mt.wet, UI_FILL_PCT > 0 ? UI_FILL_PCT : 45);   /* (the accent's
                                                         * complement: a MIX past 64, the wet side) */
}
#endif
#define UI_ACC mt.acc                                   /* the title, SUS, a turned knob's label, the frame */
#define FC_BG C_BLACK
#define FC_LAB mt.lab                                   /* names */
#define FC_VAL mt.val                                   /* values */
#define FC_DIM mt.dim                                   /* hints */
/* a track (the gain-reduction meter's scale): solid, or black in a 1 px outline */
FR_COLD static void mt_track(int32_t x, int32_t y, int32_t w, int32_t h)
{
    if (!mt.outline || w < 3 || h < 3) { cv_rect(x, y, w, h, mt.outline ? mt.outline : mt.track); return; }
    cv_rect(x, y, w, h, mt.outline);
    cv_rect(x + 1, y + 1, w - 2, h - 2, mt.track);
}
#define S_TOP(yc) ((yc) - AF_S_CAP_Y - AF_S_CAP_H / 2)  /* the line top that centres AF_S's capitals on row yc */
#define L_TOP(yc) ((yc) - AF_L_CAP_Y - AF_L_CAP_H / 2)
/* the large face for s: it has every character (aa_covers: AF_L is trimmed to the values' characters) and s fits w */
FR_COLD static int big_ok(const char *s, int32_t w) { return aa_covers(&AF_L, s) && aa_text_w(&AF_L, s) <= w; }
/* the screen: header 0..19, title 20..39, rows 46 + 42 k (38 high, x 6..233), footer 210..239 */
#define HD_H 20u
#define TI_Y 20u
#define TI_H 20u
#define RW_X 6u
#define RW_Y0 46u
#define RW_DY 42u
#define RW_W 228u
#define RW_H 38u
#define FT_Y 210u
#define FT_H 30u
#define MSG_MS 1500u
#define HOT_MS 1000u

FR_COLD static void ui_mark(uint32_t e)
{
    if (e == E_CARDS) ui_dirty |= 0xFu << E_CARD0;
    else ui_dirty |= 1u << e;
}
FR_COLD static void ui_mark_param(uint32_t id) { ui_mark(E_CARDS); if (id == P_RV_TYPE) ui_mark(E_FOOTER); }   /* cheap: the
                                                         * marks coalesce; REVERB's hint follows its TYPE */
static uint8_t ui_msg_big;                            /* the message in the large face (the TYPE flash) */
FR_COLD static void ui_say(const char *s)                     /* a message in the footer for MSG_MS, small */
{
    uint32_t i = 0;
    while (s[i] && i < sizeof ui_msg - 1u) { ui_msg[i] = s[i]; i++; }
    ui_msg[i] = 0;
    ui_msg_t = fm1_ms;
    ui_msg_big = 0;
    ui_mark(E_FOOTER);
}
FR_COLD static void ui_say_big(const char *s) { ui_say(s); ui_msg_big = 1; }
FR_COLD static void p_strcpy(char *d, const char *s, uint32_t max) { uint32_t i = 0; while (s[i] && i < max) { d[i] = s[i]; i++; } d[i] = 0; }
/* the version on screen: a release build's ("0.8.1"), else DEV (dev builds are "0.0", the Move's "0.0.0-dev", host /
 * web "dev" / "web") */
FR_COLD static const char *ui_version(void)
{
    static const char v[] = APP_VER;
    return v[0] < '0' || v[0] > '9' || (v[0] == '0' && v[1] == '.' && v[2] == '0' && (!v[3] || v[3] == '.')) ? "DEV" : v;
}
/* the MIDI page's VERSION card: a release build's version, else DEV and the commit (APP_GIT, tools/build.py: its short
 * hash; none on the host) */
#ifndef APP_GIT
#define APP_GIT ""
#endif
FR_COLD static const char *ui_version_long(void)
{
    static char t[16];
    const char *v = ui_version(), *g = APP_GIT;
    uint32_t i = 0, k = 0;
    if (v[0] != 'D' || !g[0]) return v;
    while (v[i] && i < 3) { t[i] = v[i]; i++; }
    t[i++] = ' ';
    while (g[k] && k < 4) t[i++] = g[k++];   /* (4 hex digits: the card's room) */
    t[i] = 0;
    return t;
}
FR_COLD static void ui_changed(void) { set_dirty = 1; set_t_change = fm1_ms; }
FR_COLD static int32_t sgn(int32_t d) { return d > 0 ? 1 : -1; }

/* switching an effect on from the panel while its depth is 0 would be silent (the depths default to 0): give it a
 * starting depth then; a depth the player set is never touched. The compressor's make-up: the engine's (cmp_mkup) */
static void fx_wake(uint32_t sw_id)
{
    static const uint8_t SW[7] = {P_TW_SW, P_PH_SW, P_CP_SW, P_DL_SW, P_CMP_SW, P_DRV_SW, P_RV_TYPE};
    static const uint8_t DEPTH[7] = {P_TW_DEPTH, P_PH_DEPTH, P_CP_DEPTH, P_DL_DEPTH, P_CMP_AMT, P_DRIVE, P_RV_DEPTH};
    static const uint8_t START[7] = {64, 80, 64, 50, 50, 40, 32};   /* (COMP: -16 dB, as cmp_wake) */
    uint32_t i;
    for (i = 0; i < 7u; i++)
        if (SW[i] == sw_id && PV(sw_id) && !PV(DEPTH[i])) {
            param_set(DEPTH[i], START[i]);
            if (sw_id == P_CMP_SW && !PV(P_CMP_GAIN)) param_set(P_CMP_GAIN, eng_ui()->cmp_mkup);
            ui_mark(E_CARDS);
        }
}

/* the compressor switched on from OFF (THRESH turned up on its page or on PERFORM, CC 106 over MIDI): THRESH starts
 * at -16 dB (5.0, where every preset sets it) at least, with the engine's make-up when none is set, so it comes on at
 * about the same volume (0.9.5 started it at THRESH 1, -0.3 dB, with +2.8 dB of make-up: 2.8 dB louder; CC 106 came on
 * without the make-up: quieter; the bug hunt, 2026-10-25) */
#define CMP_WAKE_THR 50
FR_COLD static void cmp_wake(int midi)                         /* midi: a THRESH already set over MIDI (CC 107) is kept, and
                                                        * so is its make-up (none unless CC 113 set one) */
{
    if (midi && PV(P_CMP_AMT)) { param_set(P_CMP_SW, 1); return; }
    if (PV(P_CMP_AMT) < CMP_WAKE_THR) param_set(P_CMP_AMT, CMP_WAKE_THR);
    if (!PV(P_CMP_GAIN)) param_set(P_CMP_GAIN, eng_ui()->cmp_mkup);
    param_set(P_CMP_SW, 1);
}

/* ---- PERFORM: four knobs that play whatever ASSIGN gives them; by default DRIVE, FILTER (the cutoff), DELAY and
 * REVERB, in the chain's order (after 0.9.4; params.c PERF_DEF, PERF_DEF_OLD). The list is
 * append-only (settings keep an index into it). An engine's parameter shows the engine's name for it (eng_pages.h) */
typedef struct { uint8_t id; const char *name; } perf_t;
static const perf_t PERF_T[] = {
    {P_TW_DEPTH, "TREM/WAH"}, {P_PH_DEPTH, "PHASER"}, {P_CP_DEPTH, "CHORUS"}, {P_DL_DEPTH, "DELAY"},
    {P_RV_DEPTH, "REVERB"}, {P_DRIVE, "DRIVE"}, {P_CMP_AMT, "COMP THR"}, {P_CMP_GAIN, "COMP MKUP"},
    {P_TW_RATE, "TREM RATE"}, {P_TW_SHAPE, "TREM SHAPE"}, {P_PH_SPEED, "PHA SPEED"}, {P_PH_FDBK, "PHA FEEDBK"},
    {P_CP_SPEED, "CHO SPEED"}, {P_DL_TIME, "DLY TIME"}, {P_DL_FDBK, "DLY FEEDBK"}, {P_DL_TONE, "DLY TONE"},
    {P_TONE, "TONE"}, {P_BARK, "BARK"}, {P_BELL, "BELL"}, {P_HAMMER, "HAMMER"},
    {P_DECAY, "DECAY"}, {P_RELEASE, "RELEASE"}, {P_NOISE, "NOISE"}, {S_KVEL, "KEY VEL"}, {P_LEVEL, "LEVEL"},
    {S_ARPRATE, "ARP RATE"}, {S_ARPGATE, "ARP GATE"},
    {P_FL_FREQ, "FILTER"}, {P_FL_RESO, "FILT RESO"}, {P_FL_LFO, "FILT LFO"}, {P_LFO_RATE, "LFO RATE"},   /* 0.9.3 */
};
#define PERF_N (sizeof PERF_T / sizeof PERF_T[0])
FR_COLD static uint32_t perf_idx(uint32_t k)                     /* knob k's entry in PERF_T */
{
    uint32_t v = set.perf[k];
    static const uint8_t DEF[4] = {PERF_DEF};            /* default: DRIVE, FILTER, DELAY, REVERB */
    return v && v <= PERF_N ? v - 1u : DEF[k & 3u];
}
FR_COLD static uint32_t perf_count(void) { return PERF_N; }     /* (params.c: the PERFORM defaults' update) */
/* turning an effect's amount up from PERFORM switches the effect on (TREM/WAH: as TREM unless WAH was chosen) */
FR_COLD static void perf_wake(uint32_t id)
{
    if (id == P_FL_FREQ) { if (!PV(P_FL_TYPE) && PV(P_FL_FREQ) < 127) param_set(P_FL_TYPE, 2); return; }   /* LP18 */
    if (!PV(id)) return;
    if (id == P_TW_DEPTH && !PV(P_TW_SW)) param_set(P_TW_SW, set.last_on[0]);   /* the type last on (0.9.6, #8: it was
                                                         * always TREM / DIG; set.last_on: the SEL / LFO buttons', checked
                                                         * at load) */
    else if (id == P_PH_DEPTH && !PV(P_PH_SW)) param_set(P_PH_SW, 1);
    else if (id == P_CP_DEPTH && !PV(P_CP_SW)) param_set(P_CP_SW, 1);
    else if (id == P_DL_DEPTH && !PV(P_DL_SW)) param_set(P_DL_SW, set.last_on[2]);
    else if (id == P_DRIVE && !PV(P_DRV_SW)) param_set(P_DRV_SW, drv_last);   /* the TYPE last on */
    else if (id == P_RV_DEPTH && !PV(P_RV_TYPE)) param_set(P_RV_TYPE, rv_last);   /* the reverb's too (0.9.5) */
    else if (id == P_CMP_AMT && !PV(P_CMP_SW)) cmp_wake(0);
}
/* the control a card shows from the engine's table: VOICE page vp, or FRODHES K2 / K3 (the headlines); 0: none */
FR_COLD static const ectl_t *page_ctl(uint32_t pg, uint32_t vp, uint32_t k)
{
    if (pg == PG_VOICE) return voice_ctl(vp, k);
    if (pg == PG_PIANO && (k == 1u || k == 2u)) return eng_head(k);
    return 0;
}
/* the slot a card shows: the engine's, else the page's; PERFORM's are resolved to the assigned parameter */
FR_COLD static uint32_t slot_at_v(uint32_t pg, uint32_t vp, uint32_t k)
{
    const ectl_t *c = page_ctl(pg, vp, k);
    uint32_t s = c ? c->id : pg == PG_VOICE ? (vp == vp_eng() ? VEL_S[k & 3u] : S_NONE) : PAGE_S[pg][k];
    return s >= S_PERF0 && s < S_PERF0 + 4u ? PERF_T[perf_idx(s - S_PERF0)].id : s;
}
FR_COLD static uint32_t slot_at(uint32_t pg, uint32_t k) { return slot_at_v(pg, ui_vp_ok(), k); }
static const char *perf_name(uint32_t i) { const ectl_t *c = eng_ctl(PERF_T[i].id); return c ? c->name : PERF_T[i].name; }
FR_COLD static const char *slot_label_v(uint32_t pg, uint32_t vp, uint32_t k)
{
    const ectl_t *c = page_ctl(pg, vp, k);
    if (pg == PG_PERF) return perf_name(perf_idx(k));
    if (c) return c->name;
    return pg == PG_VOICE ? (vp == vp_eng() ? VEL_LAB[k & 3u] : "") : PAGE_LAB[pg][k];
}
FR_COLD static const char *slot_label(uint32_t pg, uint32_t k) { return slot_label_v(pg, ui_vp_ok(), k); }
/* ---- card slots */
FR_COLD static uint32_t tw_kind(void)                          /* OFF PAN TREM WAH */
{
    uint32_t sw = PV(P_TW_SW), m = PV(P_TW_MODE);
    return sw == 2u ? 3u : sw != 1u ? 0u : m ? 2u : 1u;
}
#if !FR_OWN_HAL
FR_COLD static void color_text(char *v, uint32_t i) { p_strcpy(v, COLOR_NAME[i < COLOR_N ? i : 0u], 6); }
#endif
FR_COLD static int32_t slot_val(uint32_t s, int32_t *hi)
{
    if (s == P_TYPE) { *hi = PARAMS[s].hi; return PV(s) < N_TYPE_N ? TYPE_POS[PV(s)] : 0; }   /* the TYPE card: its position in the scroll order */
    if (s < P_COUNT) { *hi = PARAMS[s].hi; return PV(s); }
    switch (s) {
    case S_KVEL: *hi = 127; return set.key_vel;
    case S_TUNE: *hi = 100; return set.tune + 50;
    case S_BPM: *hi = 2000; return tempo_bpm10() - 400;
    case S_CLOCK: *hi = 1; return set.clock;
    case S_SCMODE: *hi = 2; return set.sc_mode;
    case S_SCALE: *hi = 10; return set.sc_scale;
    case S_ROOT: *hi = 11; return set.sc_root;
    case S_TRANS: *hi = 48; return set.sc_trans + 24;
    case S_TWKIND: *hi = 3; return (int32_t)tw_kind();
    case S_ASG0: case S_ASG0 + 1: case S_ASG0 + 2: case S_ASG0 + 3: *hi = PERF_N - 1; return (int32_t)perf_idx(s - S_ASG0);
    case S_ARPMODE: *hi = ARP_NMODE - 1; return ARP_MODE;
    case S_ARPRATE: *hi = 5; return ARP_RATE;
    case S_ARPOCT: *hi = 3; return ARP_OCT;
    case S_ARPGATE: *hi = 90; return ARP_GATE - 10;
    case S_USBVOL: *hi = 1; return set.usb_fixed;
#if FR_USB_CARD
    case S_USBH: *hi = 1; return uh.want;
#endif
    case S_MCH: *hi = 16; return set.midi_ch;
    case S_TRS: *hi = 1; return !set.trs_off;
#if FR_OWN_HAL
    case S_COLOR: case S_BRIGHT: case S_LEDS: *hi = 0; return 0;      /* (no colours or lights to set here) */
#else
    case S_COLOR: *hi = (int32_t)COLOR_N - 1; return set.palette;
    case S_BRIGHT: *hi = DIM_N - 1; return DIM_N - 1 - (int32_t)set.dim;
    case S_LEDS: *hi = (int32_t)LEDS_N - 1; return (int32_t)leds_disp();
#endif
    case S_TOUCH: *hi = KV_NTOUCH - 1; return (int32_t)kv_touch();   /* keyvel.h: LIGHT .. FIXED */
    case S_PLED: *hi = 1; return !set.play_off;
    case S_SUSLED: *hi = 1; return set.sus_leds;
    case S_PADS: *hi = 1; return !set.pad_still;
    case S_VRESP: *hi = VRESP_N - 1; return set.vel_resp;
    case S_VERSION: *hi = 0; return 0;
    case S_CHTYPE: *hi = CH_NTYPE - 1; return CH_TYPE;
    case S_CHINV: *hi = 3; return CH_INV;
    case S_CHVOICE: *hi = 2; return CH_VOICE;
    case S_CHSTRUM: *hi = 12; return CH_STRUM;
    case S_SQBARS: *hi = 16; return SQ_BARS;
    case S_SQQUANT: *hi = 5; return SQ_QUANT;
    case S_SQSWING: *hi = 25; return SQ_SWING - 50;
    case S_SQEDIT: *hi = 1; return sq_erase;
    case S_SQSTEP: *hi = (int32_t)SQ_BARS * 16 - 1; return sq_step_at();
    case S_SQCHANCE: { int32_t c = sq_step_chance(); *hi = 9; return c < 0 ? 9 : c / 10 - 1; }   /* 10 % .. 100 % */
    default: *hi = 0; return 0;
    }
}
FR_COLD static int slot_is_level(uint32_t s)                    /* a gauge only for amounts, not for choices */
{
    if (s < P_COUNT) return PARAMS[s].fmt != F_ENUM && PARAMS[s].fmt != F_DIV;
    return s == S_KVEL || s == S_TUNE || s == S_BPM || s == S_TRANS || s == S_ARPGATE || s == S_CHSTRUM
        || s == S_SQSTEP;                               /* (STEP: the cursor's place in the loop, up to 256 steps) */
}
FR_COLD static void fmt_signed(char *s, int32_t v) { if (v > 0) { s[0] = '+'; p_fmt_int(s + 1, v); } else p_fmt_int(s, v); }
/* a rate / time knob that is synced to the tempo: its SYNC parameter (the knob shows and steps the note value), else 0 */
FR_COLD static uint32_t slot_sync_id(uint32_t s)
{
    uint32_t y = s == P_DL_TIME ? P_DL_SYNC : s == P_CP_SPEED ? P_CP_SYNC : s == P_PH_SPEED ? P_PH_SYNC :
                 s == P_LFO_RATE ? P_LFO_SYNC : s == P_MOT_RATE ? P_MOT_SYNC :
                 s == P_TW_RATE && PV(P_TW_SW) != 2u ? P_TW_SYNC : 0u;   /* (WAH: RATE is a resonance) */
    return y && PV(y) ? y : 0u;
}
FR_COLD static int slot_synced(uint32_t s) { return slot_sync_id(s) != 0u; }
FR_COLD static void slot_text(uint32_t s, char *v)
{
    v[0] = 0;
    if (slot_synced(s)) { p_strcpy(v, N_SYNC[PV(slot_sync_id(s))], 5); return; }
    if (s < P_COUNT) {                                  /* an engine's named detents (STRIKE, MALLET): the name near one */
        const ectl_t *c = eng_ctl(s);
        uint32_t f;
        if (c && c->kind == EK_DETENT)
            for (f = 0; f < c->nn; f++)
                if (PV(s) + c->tol >= c->at[f] && PV(s) <= c->at[f] + c->tol) { p_strcpy(v, c->names[f], 8); return; }
    }
    switch (s) {
    case P_TYPE: p_strcpy(v, N_TYPE_LONG[PV(P_TYPE)], 12); return;
    case P_CMP_AMT: if (!PV(P_CMP_SW)) { p_strcpy(v, "OFF", 3); return; } break;
    case P_DRIVE: if (!PV(P_DRV_SW) && ui_page != PG_DRIVE) { p_strcpy(v, "OFF", 3); return; } break;   /* (its page: K1) */
    case P_RV_TYPE: p_strcpy(v, N_RV_LONG[PV(P_RV_TYPE) & 3u], 8); return;
    case P_RV_DEPTH: if (!PV(P_RV_TYPE) && ui_page != PG_REVERB) { p_strcpy(v, "OFF", 3); return; } break;   /* (K1) */
    case P_RV_DECAY:
        if (PV(P_RV_TYPE) == RV_INF && PV(s) >= RV_SUSTAIN_AT) {
            if (PV(s) >= RV_FREEZE_AT) p_strcpy(v, "FREEZE", 6); else p_strcpy(v, "SUSTAIN", 7);
            return;
        }
        break;
    case P_TW_RATE: if (PV(P_TW_SW) == 2) { fmt_r10(v, PV(s)); return; } break;   /* WAH: resonance */
    case P_TW_SHAPE: if (PV(P_TW_SW) == 2) { p_strcpy(v, "-", 1); return; } break;   /* WAH: no shape (0.9.6, #15; it
                                                     * keeps its value for TREM / PAN) */
    case P_MOT_RATE:                                                 /* the motor: 0.5 .. 10 Hz ("3.5HZ") */
        {
            uint32_t n = 0;
            fmt_hz(v, FX_LFO_INC[MOT_RATE_V(PV(s))]);   /* (params.c: rounded) */
            while (v[n]) n++;
            v[n++] = 'H'; v[n++] = 'Z'; v[n] = 0;
            return;
        }
    case S_KVEL: p_fmt_int(v, set.key_vel); return;
    case S_TUNE: fmt_signed(v, set.tune); return;
    case S_BPM: {
        uint32_t n = 0;
        p_fmt_int(v, tempo_bpm10() / 10);
        while (v[n]) n++;
        v[n++] = '.'; v[n++] = (char)('0' + tempo_bpm10() % 10); v[n] = 0;
        return;
    }
    case S_CLOCK: p_strcpy(v, CLOCK_NAME[set.clock], 5); return;
    case S_SCMODE: p_strcpy(v, SCMODE_NAME[set.sc_mode], 7); return;
    case S_SCALE: p_strcpy(v, SCALE_NAME[set.sc_scale], 8); return;
    case S_ROOT: p_strcpy(v, NOTE_NAME[set.sc_root], 3); return;
    case S_TRANS: fmt_signed(v, set.sc_trans); return;
    case S_TWKIND: p_strcpy(v, TWKIND_NAME[tw_kind()], 5); return;
    case S_ASG0: case S_ASG0 + 1: case S_ASG0 + 2: case S_ASG0 + 3: p_strcpy(v, perf_name(perf_idx(s - S_ASG0)), 12); return;
    case S_ARPMODE: p_strcpy(v, ARP_MODE_NAME[ARP_MODE], 7); return;
    case S_ARPRATE: p_strcpy(v, ARP_RATE_NAME[ARP_RATE], 6); return;
    case S_USBVOL: p_strcpy(v, set.usb_fixed ? "FIXED" : "KNOB", 5); return;
#if FR_USB_CARD
    case S_USBH: p_strcpy(v, uh.want ? "ON" : "OFF", 3); return;
#endif
    case S_MCH: if (set.midi_ch) p_fmt_int(v, set.midi_ch); else p_strcpy(v, "ALL", 3); return;
    case S_TRS: p_strcpy(v, set.trs_off ? "OFF" : "ON", 3); return;
#if FR_OWN_HAL
    case S_COLOR: case S_BRIGHT: case S_LEDS: v[0] = 0; return;
#else
    case S_COLOR: color_text(v, set.palette); return;
    case S_BRIGHT: p_fmt_int(v, DIM_N - (int32_t)set.dim); return;
    case S_LEDS: p_strcpy(v, LEDS_NAME[leds_disp()], 6); return;
#endif
    case S_TOUCH: p_strcpy(v, KV_TOUCH_NAME[kv_touch()], 6); return;
    case S_PLED: p_strcpy(v, set.play_off ? "OFF" : "BEAT", 4); return;
    case S_SUSLED: p_strcpy(v, set.sus_leds ? "LIT" : "DARK", 4); return;
    case S_PADS: p_strcpy(v, set.pad_still ? "OFF" : "ON", 4); return;
    case S_VRESP: p_strcpy(v, N_VRESP[set.vel_resp < VRESP_N ? set.vel_resp : 0u], 6); return;
    case S_VERSION: p_strcpy(v, ui_version_long(), 12); return;
    case S_CHTYPE: p_strcpy(v, CH_TYPE_NAME[CH_TYPE], 9); return;
    case S_CHINV: p_strcpy(v, CH_INV_NAME[CH_INV], 4); return;
    case S_CHVOICE: p_strcpy(v, CH_VOICE_NAME[CH_VOICE], 5); return;
    case S_CHSTRUM: { uint32_t n = 0; p_fmt_int(v, CH_STRUM * 5); while (v[n]) n++; p_strcpy(v + n, " MS", 3); return; }
    case S_SQBARS: p_fmt_int(v, SQ_BARS); return;
    case S_SQQUANT: p_strcpy(v, SQ_QUANT_NAME[SQ_QUANT], 5); return;
    case S_SQSWING: { uint32_t n = 0; p_fmt_int(v, SQ_SWING); while (v[n]) n++; v[n++] = '%'; v[n] = 0; return; }
    case S_SQEDIT: p_strcpy(v, sq_erase ? "ERASE" : sq_browsing() ? "DELETE" : "UNDO", 6); return;
    case S_SQSTEP: {                                    /* bar . beat . 16th, as SEQUENCER's */
        uint32_t c = sq_step_at(), n = 0;
        p_fmt_int(v, (int32_t)(c / 16u + 1u)); while (v[n]) n++;
        v[n++] = '.'; v[n++] = (char)('1' + c / 4u % 4u); v[n++] = '.'; v[n++] = (char)('1' + c % 4u); v[n] = 0;
        return;
    }
    case S_SQCHANCE: {                                  /* the step's notes: 100 % .. 10 %; none: - */
        int32_t c = sq_step_chance(), n = 0;
        if (c < 0) { p_strcpy(v, "-", 1); return; }
        p_fmt_int(v, c); while (v[n]) n++; v[n++] = '%'; v[n] = 0;
        return;
    }
    case S_ARPOCT: p_fmt_int(v, ARP_OCT + 1); return;
    case S_ARPGATE: { uint32_t n = 0; p_fmt_int(v, ARP_GATE); while (v[n]) n++; v[n++] = '%'; v[n] = 0; return; }
    case S_NONE: return;
    default: break;
    }
    if (s < P_COUNT) param_text(s, v);
}

#if !FR_OWN_HAL
static void ui_draw_page_change(void);                 /* (below: every element dirty) */
#endif
FR_COLD static void slot_turn(uint32_t s, int32_t d)
{
    if (!d || s == S_NONE || s == S_VERSION) return;   /* (VERSION: read only) */
    if (s < P_COUNT) {
        uint32_t id = s;
        int32_t step = PARAMS[id].fmt == F_ENUM || PARAMS[id].fmt == F_DIV ? sgn(d) : d, v;
        /* a synced rate / time knob steps the note value (clockwise: longer time, faster rate); never unsyncs */
        if (slot_synced(id)) { step = id == P_DL_TIME ? sgn(d) : -sgn(d); id = slot_sync_id(id); }
        v = id == P_TYPE ? (int32_t)TYPE_POS[PV(id) < N_TYPE_N ? PV(id) : 0u] + step : PV(id) + step;   /* TYPE: by position */
        if (id != s && v < 1) v = 1;
        if (id == P_MOT_RATE && v > 120) v = 120;       /* the motor's top speed (10 Hz) */
        if (id == P_TYPE) type_pick(TYPE_ORDER[clampi(v, 0, PARAMS[id].hi)]);   /* a TYPE change (bar types: the motor on) */
        else param_set(id, clampi(v, 0, PARAMS[id].hi));
        if (id == P_MOT_ON) set.mot_user_off = !PV(P_MOT_ON);        /* off by hand: no auto-on at TYPE VIBES */
        fx_wake(id);
        if (id == P_CMP_AMT) {                          /* THRESH is the compressor's switch: 0 = OFF, up = on */
            if (PV(P_CMP_AMT) && !PV(P_CMP_SW)) cmp_wake(0);   /* level-neutral */
            else param_set(P_CMP_SW, PV(P_CMP_AMT) != 0);
            ui_mark(E_CARDS); ui_mark(E_FOOTER);
        }
        if (id == P_TW_SYNC || id == P_CP_SYNC || id == P_DL_SYNC || id == P_PH_SYNC || id == P_LFO_SYNC || id == P_MOT_SYNC)
            tempo_sync_publish();
        return;
    }
    switch (s) {
    case S_KVEL: set.key_vel = (uint8_t)clampi(set.key_vel + d * (d > 1 || d < -1 ? 4 : 1), 1, 127); break;
    case S_TUNE: set.tune = (int8_t)clampi(set.tune + d, -50, 50); rh_tune_t = TUNE_T[set.tune + 50]; break;
    case S_BPM:                                         /* a slow click 0.1 BPM (120.1 -> 120.0); a fast turn (ui_accel
                                                         * 2 / 4 / 8) 1 / 2 / 4 BPM a click, so the range is one turn */
        tempo_set10((uint32_t)clampi((int32_t)tempo_bpm10() + (d == 1 || d == -1 ? d : d * 5), 400, 2400));
        bpm_hand = set.bpm10; break;                    /* (by hand: kept, params.c) */
    case S_CLOCK: set.clock = (uint8_t)clampi(set.clock + sgn(d), 0, 1); if (!set.clock) tempo_clock_int(); break;
    case S_SCMODE: set.sc_mode = (uint8_t)clampi(set.sc_mode + sgn(d), 0, 2); break;
    case S_SCALE: set.sc_scale = (uint8_t)clampi(set.sc_scale + sgn(d), 0, 10); break;
    case S_ROOT: set.sc_root = (uint8_t)((set.sc_root + (d > 0 ? 1u : 11u)) % 12u); break;
    case S_TRANS: set.sc_trans = (int8_t)clampi(set.sc_trans + d, -24, 24); break;
    case S_TWKIND: {                                    /* OFF PAN TREM WAH */
        /* the way down to OFF passes PAN (and TREM): OFF keeps the kind the run of down turns started from (sw in
         * set.last_on[0] as the LFO button does, the mode back in P_TW_MODE), so LFO / PERFORM bring that kind back */
        static uint32_t run_t;
        static uint8_t run_sw, run_mode;
        static int8_t run_dir;
        uint32_t k0 = tw_kind();
        int32_t k = clampi((int32_t)k0 + sgn(d), 0, 3);
        if (d < 0 && (run_dir >= 0 || fm1_ms - run_t > 1000u)) { run_sw = (uint8_t)PV(P_TW_SW); run_mode = (uint8_t)PV(P_TW_MODE); }
        run_dir = (int8_t)sgn(d); run_t = fm1_ms;
        param_set(P_TW_SW, k == 0 ? 0 : k == 3 ? 2 : 1);
        if (k == 1 || k == 2) param_set(P_TW_MODE, k - 1);
        if (k == 0 && k0 && run_sw) { set.last_on[0] = run_sw; param_set(P_TW_MODE, run_mode); }
        fx_wake(P_TW_SW);
        break;
    }
    case S_ASG0: case S_ASG0 + 1: case S_ASG0 + 2: case S_ASG0 + 3:
        set.perf[s - S_ASG0] = (uint8_t)(clampi((int32_t)perf_idx(s - S_ASG0) + sgn(d), 0, PERF_N - 1) + 1);
        break;
    case S_ARPMODE:
        ARP_MODE = (uint8_t)clampi(ARP_MODE + sgn(d), 0, ARP_NMODE - 1);
        if (ARP_MODE) ARP_LAST = ARP_MODE; else arp_clear();
        break;
    case S_ARPRATE: ARP_RATE = (uint8_t)clampi(ARP_RATE + sgn(d), 0, 5); break;
    case S_ARPOCT: ARP_OCT = (uint8_t)clampi(ARP_OCT + sgn(d), 0, 3); break;
    case S_ARPGATE: {                                   /* the 5 % grid; off it (CC 55) the first step lands on it */
        int32_t g = ARP_GATE;
        g = (d > 0 ? g / 5 : (g + 4) / 5) * 5 + 5 * sgn(d);
        ARP_GATE = (uint8_t)clampi(g, 10, 100); break;
    }
    case S_USBVOL: set.usb_fixed = d > 0; usb_pre_master = set.usb_fixed; break;
#if FR_USB_CARD
    case S_USBH: uh_switch(d > 0); break;          /* (as OCT- + OCT+ held: the footer says it, usb_host.c) */
#endif
    case S_MCH: set.midi_ch = (uint8_t)clampi(set.midi_ch + sgn(d), 0, 16); break;
    case S_TRS: set.trs_off = d < 0; uart_midi_on = !set.trs_off; break;
#if FR_OWN_HAL
    case S_COLOR: case S_BRIGHT: case S_LEDS: break;
#else
    case S_COLOR:                                   /* the screen's palette (COLOR_ACC): the whole page again in it */
        set.palette = (uint8_t)clampi(set.palette + sgn(d), 0, (int32_t)COLOR_N - 1);
        color_apply(set.palette);
        ui_draw_page_change();
        break;
    case S_BRIGHT:
        set.dim = (uint8_t)clampi((int32_t)set.dim - sgn(d), 0, DIM_N - 1);
        dim_apply();
        ui_draw_page_change();
        break;
    case S_LEDS: set.leds = LEDS_STORED[clampi((int32_t)leds_disp() + sgn(d), 0, (int32_t)LEDS_N - 1)]; break;
#endif
    case S_PLED: set.play_off = d < 0; break;
    case S_SUSLED: set.sus_leds = d > 0; break;
    case S_PADS: set.pad_still = d < 0; break;
    case S_VRESP: vresp_set((uint32_t)clampi((int32_t)set.vel_resp + sgn(d), 0, VRESP_N - 1)); break;   /* (next strike) */          /* PLAY's beat light: BEAT / OFF (the dark, issue #29) */
    case S_TOUCH:                                       /* how the keys' velocity follows the press (keyvel.c) */
        kv_touch_store((uint32_t)clampi((int32_t)kv_touch() + sgn(d), 0, KV_NTOUCH - 1));
        kv_apply();
        break;
    case S_CHTYPE: CH_TYPE = (uint8_t)clampi(CH_TYPE + sgn(d), 0, CH_NTYPE - 1); if (CH_TYPE) CH_LAST = CH_TYPE; break;
    case S_CHINV: CH_INV = (uint8_t)clampi(CH_INV + sgn(d), 0, 3); break;
    case S_CHVOICE: CH_VOICE = (uint8_t)clampi(CH_VOICE + sgn(d), 0, 2); break;
    case S_CHSTRUM: CH_STRUM = (uint8_t)clampi(CH_STRUM + sgn(d), 0, 12); break;
    case S_SQBARS: SQ_BARS = (uint8_t)clampi(SQ_BARS + sgn(d), 1, 16); sq_roll_dirty = 1; break;
    case S_SQQUANT: SQ_QUANT = (uint8_t)clampi(SQ_QUANT + sgn(d), 0, 5); sq_roll_dirty = 1; break;
    case S_SQSWING: SQ_SWING = (uint8_t)clampi(SQ_SWING + sgn(d), 50, 75); sq_roll_dirty = 1; break;
    case S_SQSTEP: {                                    /* from the step shown (sq_browse would start from the playing
                                                         * step while the loop plays and the cursor sat 4 s); CHANCE
                                                         * shows the new step's */
        int32_t n = (int32_t)SQ_BARS * 16;
        sq_cur = (((int32_t)sq_step_at() + sgn(d)) % n + n) % n; sq_cur_t = fm1_ms; ui_mark(E_CARDS); break;
    }
    case S_SQCHANCE: sq_step_chance_set(sgn(d)); break;
    case S_SQEDIT:                                      /* left: UNDO the last pass; right: ERASE on / off */
        if (d < 0) {
            char m[24];
            int del = sq_browsing();
            uint32_t n = del ? sq_delete_step() : seq_undo(), k = 0;
            if (del) sq_cur_t = fm1_ms;
            p_strcpy(m, del ? "DELETED: " : "UNDO: ", 9);
            while (m[k]) k++;
            p_fmt_int(m + k, (int32_t)n);
            while (m[k]) k++;
            p_strcpy(m + k, " NOTES", 6);
            ui_say(m);
        } else { sq_erase = (uint8_t)!sq_erase; if (sq_erase && seq_rec) seq_toggle_rec(); ui_say(sq_erase ? "ERASE: HOLD KEYS" : "ERASE OFF"); }
        break;
    default: break;
    }
    ui_changed();
}

/* ---- drawing */
#define GR_SEGS 15u
#define GR_X 6                                          /* the gain-reduction bar: x 6 .. 233 */
#define GR_W 228
static const int16_t GR_DB10[GR_SEGS] = {10, 20, 30, 40, 50, 60, 80, 100, 120, 150, 180, 200, 240, 270, 300};
static int32_t gr_db10;
static uint8_t gr_peak;
static uint32_t gr_shown = 0xFFFF;
/* ---- the battery (0.9.3, TODO 8): the FM-1's PB1 divider on ADC ch3 (hal/fm1_adc.h), read from the main loop every
 * BATT_POLL_MS (never in the audio ISR), smoothed over ~10 s, shown as 3 segments in the header with a hysteresis so
 * it never flickers between two. USB power: a bolt (the reading is the charger's then).
 * PROVISIONAL thresholds: the stock firmware's (Felucca uses the same 531 / 561 / 591); calibrate them on the FM-1
 * from the SETUP footer's BAT reading or the developer query CC 4 (frodhes.c). */
#define BATT_T1 531                                   /* >= : 1 segment  (PROVISIONAL) */
#define BATT_T2 561                                   /* >= : 2 segments (PROVISIONAL) */
#define BATT_T3 591                                   /* >= : 3 segments (PROVISIONAL) */
#define BATT_HYST 4                                   /* a step needs the reading this far past its threshold */
#define BATT_POLL_MS 500u
#define BATT_HOST_RAW 600                             /* the host / web build: no ADC, a full battery */
static const int16_t BATT_T[3] = {BATT_T1, BATT_T2, BATT_T3};
static int32_t batt_avg;                            /* the smoothed reading x 256 (0: none yet) */
static uint8_t batt_lvl, batt_sim;                    /* the segments shown; batt_sim: developer CC 8 (x 8, 0 = real) */
#ifdef DINGHY_HOST
FR_COLD static int32_t batt_adc(void) { return BATT_HOST_RAW; }
FR_COLD static int batt_usb(void) { return 0; }
#else
FR_COLD static int32_t batt_adc(void) { return fm1_adc_read(FM1_ADC_BATT); }
FR_COLD static int batt_usb(void) { return usb.config && !usb.suspended; }
#endif
FR_COLD static int32_t batt_raw(void) { return (batt_avg + 128) / 256; }
FR_COLD static uint32_t batt_shown(void) { return batt_usb() ? 4u : batt_lvl; }
FR_COLD static void batt_poll(void)
{
    static uint32_t t;
    static uint8_t shown = 0xFF;
    int32_t a, r;
    uint32_t l;
    if (batt_avg && fm1_ms - t < BATT_POLL_MS) return;
    t = fm1_ms;
    a = batt_sim ? (int32_t)batt_sim * 8 : batt_adc();
    if (a <= 0) return;                               /* (a timeout, or nothing on the pin) */
    if (!batt_avg) batt_avg = a * 256;
    else { int32_t d = a * 256 - batt_avg; batt_avg += (d + (d > 0 ? 10 : -10)) / 20; }   /* 500 ms x 20: ~10 s;
                                                    * rounded, so it settles on the reading itself */
    r = batt_raw();
    for (l = 0; l < 3u && r >= BATT_T[l]; l++) {}
    if (shown == 0xFF) batt_lvl = (uint8_t)l;        /* the first reading: at once */
    else if (l > batt_lvl && r >= BATT_T[l - 1u] + BATT_HYST) batt_lvl = (uint8_t)l;
    else if (l < batt_lvl && r < BATT_T[batt_lvl - 1u] - BATT_HYST) batt_lvl = (uint8_t)l;
    if (batt_shown() != shown) { shown = (uint8_t)batt_shown(); ui_mark(E_HEADER); }
}
/* the icon, 18 x 9 at (x, y): a body with a tip, three segments, or a bolt on USB power. ink: the outline; the
 * segments in hi, the last one (or the empty outline) in the accent */
FR_COLD static void batt_icon(int32_t x, int32_t y, uint16_t ink, uint16_t hi, uint16_t bg)
{
    static const uint8_t BOLT[7] = {0x08, 0x10, 0x30, 0x7E, 0x0C, 0x08, 0x10};   /* 7 x 7, bit 6 = left */
    uint32_t lv = batt_shown(), i, j;
    uint16_t o = lv == 0u ? UI_ACC : ink;
    cv_rect(x, y, 15, 9, o); cv_rect(x + 1, y + 1, 13, 7, bg);
    cv_rect(x + 15, y + 2, 2, 5, o);
    if (lv == 4u) {
        for (j = 0; j < 7u; j++)
            for (i = 0; i < 7u; i++)
                if (BOLT[j] >> (6u - i) & 1u) cv_pset(x + 4 + (int32_t)i, y + 1 + (int32_t)j, hi);
        return;
    }
    for (i = 0; i < lv; i++) cv_rect(x + 2 + 4 * (int32_t)i, y + 2, 3, 5, lv == 1u ? UI_ACC : hi);
}

/* the header, right to left: the battery (last, the user), the BPM, BYP, SUS, the octave; the preset name gets what is
 * left (cut only when the flags reach it) */
FR_COLD static void draw_header(void)
{
    char nm[20], b[8];
    int32_t x;
    uint32_t n = 0;
    cv_begin(240, HD_H, FC_BG);
    if (set.preset < PR_NALL_UI) preset_name(set.preset, nm); else p_strcpy(nm, "FRODHES", 8);
    nm[16] = 0;
    slot_text(S_BPM, b);
    batt_icon(230 - 17, 6, FC_LAB, FC_VAL, FC_BG);
    x = 230 - 17 - 6 - aa_text_w(&AF_S, b);
    aa_text(x, S_TOP(10), &AF_S, b, FC_LAB, FC_BG);
    x -= 6;
    if (fx_bypass) { x -= aa_text_w(&AF_S, "BYP"); aa_text(x, S_TOP(10), &AF_S, "BYP", FC_VAL, FC_BG); x -= 6; }
    if (rh_hold) { x -= aa_text_w(&AF_S, "SUS"); aa_text(x, S_TOP(10), &AF_S, "SUS", UI_ACC, FC_BG); x -= 6; }
    if (set.oct) {
        char o[4] = {'O', set.oct < 0 ? '-' : '+', (char)('0' + (set.oct < 0 ? -set.oct : set.oct)), 0};
        x -= aa_text_w(&AF_S, o); aa_text(x, S_TOP(10), &AF_S, o, FC_LAB, FC_BG); x -= 6;
    }
    while (nm[n]) n++;
    while (n && 10 + aa_text_w(&AF_S, nm) > x - 4) nm[--n] = 0;
    aa_text(10, S_TOP(10), &AF_S, nm, FC_LAB, FC_BG);
    cv_blit(0, 0);
}

static void seq_pos_text(char *t);
static uint32_t sq_view_tick(void);
static void sq_shown_beat_set(void);
FR_COLD static void fmt_frac(char *t, uint32_t a, uint32_t b)   /* "a/b" */
{
    uint32_t n = 0;
    p_fmt_int(t, (int32_t)a); while (t[n]) n++;
    t[n++] = '/'; p_fmt_int(t + n, (int32_t)b);
}
/* the title: the page's name in the accent, where we are at the right (the SEQUENCER: where the loop is) */
FR_COLD static void draw_title(void)
{
    char t[24];
    cv_begin(240, TI_H, FC_BG);
    int32_t x = aa_text(10, S_TOP(10), &AF_S, PAGE_TITLE[ui_page], UI_ACC, FC_BG);
    if (ui_page == PG_VOICE) {                          /* VOICE 2/3: which of the engine's pages */
        fmt_frac(t, ui_vp_ok() + 1u, vp_count());
        aa_text(x + 5, S_TOP(10), &AF_S, t, FC_VAL, FC_BG);
    }
    if (ui_page == PG_SEQ) {                            /* BAR 2/4 . 3 */
        seq_pos_text(t);
        sq_shown_beat_set();
    } else fmt_frac(t, pg_pos(ui_page, ui_vp_ok()) + 1u, pg_count());
    aa_text_r(230, S_TOP(10), &AF_S, t, FC_LAB, FC_BG);
    cv_blit(0, TI_Y);
}

/* a row's text and its unit: the number apart from its unit ("16K" -> "16" + "kHz", "3.5HZ" -> "3.5" + "Hz", "1.5S" ->
 * "1.5" + "s", "60 MS" -> "60" + "ms"); 0: no unit (a name, a note value, a plain number) */
static int slot_synced(uint32_t s);
FR_COLD static const char *slot_unit(uint32_t s, char *v)
{
    uint32_t n = 0, f = s < P_COUNT ? PARAMS[s].fmt : 0xFFu;
    while (v[n]) n++;
    if (!n || !((v[0] >= '0' && v[0] <= '9') || v[0] == '+' || v[0] == '-') || slot_synced(s)) return 0;
    if (s == P_TW_RATE && PV(P_TW_SW) == 2u) return 0;                 /* WAH: RATE is a resonance */
    if (f == F_HZ || f == F_HZH || f == F_FHZ || f == F_LCUT || s == P_MOT_RATE) {   /* (LOW CUT: 20 .. 800 Hz) */
        if (n > 2u && v[n - 2u] == 'H' && v[n - 1u] == 'Z') v[n -= 2u] = 0;
        if (v[n - 1u] == 'K') { v[n - 1u] = 0; return "kHz"; }
        return "Hz";
    }
    if (f == F_MS || f == F_PDLY || s == S_CHSTRUM) {
        if (n > 3u && v[n - 3u] == ' ') { v[n - 3u] = 0; return "ms"; }
        if (v[n - 1u] == 'S') { v[n - 1u] = 0; return "s"; }
        return "ms";
    }
    if (f == F_THR || f == F_GAIN || f == F_DB) return "dB";
    if (s == S_TUNE) return "c";
    return 0;
}
/* a row: K tag, label (accent while its knob turns, with a 1 px frame for HOT_MS), then its value at the right in the
 * large face (the small one only for a value too wide for its row): an amount fills the row (a dim fill, a 2 px edge)
 * with its number and its unit small; a choice (TYPE, EFFECT, ON / OFF, SYNC ...) has no fill and its whole name
 * written as large as a number (the user, 2026-10-18: easier to read than one segment per option) */
enum { RK_NONE, RK_AMOUNT, RK_DETENT, RK_CHOICE };
static struct {
    uint8_t kind, big, fit, shortf;                     /* fit: the value fits its room; shortf: its short form shown */
    uint8_t style;                                      /* the variants: how the card is drawn (CS_LETTER) */
    int16_t v, hi, fw, sn, si;                          /* fw: the fill / line width (px); a selector's n, its option
                                                         * lit (-1: none) */
    int16_t vx0, vx1, ux0, ux1, lx1;                    /* the variants: the value's, the unit's x, the label's end */
} ui_row_drawn[4];                                      /* what each row shows (the host's tests read it) */
static void draw_row_cards(uint32_t k);
FR_COLD static void draw_row(uint32_t k)
{
    uint32_t s = slot_at(ui_page, k);
    int hot = ui_hot_card == k && ui_hot_t && fm1_ms - ui_hot_t < HOT_MS;
    char v[16], kk[3] = {'K', (char)(UI_K1 + k), 0};
    if (ui_cards) { draw_row_cards(k); return; }        /* the design pass's variants (developer CC 11) */
    cv_begin(RW_W, RW_H, mt.surf);
    if (mt.hair) cv_rect(0, 0, RW_W, 1, mt.hair);         /* B: the row's top hairline (under the fill) */
    ui_row_drawn[k].kind = RK_NONE; ui_row_drawn[k].big = 0;
    if (s != S_NONE) {
        const char *lab = slot_label(ui_page, k), *u;
        int32_t hi, val = slot_val(s, &hi), le, xr;
        const ectl_t *c = eng_ctl(s);
        ui_row_drawn[k].v = (int16_t)(hi ? clampi(val, 0, hi) : 0);
        ui_row_drawn[k].hi = (int16_t)hi;
        if (hi && slot_is_level(s)) {                   /* the gauge: the row's fill to the value, a 2 px edge */
            int32_t fw = (int32_t)RW_W * clampi(val, 0, hi) / hi, ex = clampi(fw - 2, 0, (int32_t)RW_W - 2);
            cv_rect(0, 0, fw, RW_H, mt.fill);
            cv_rect(ex, 0, 2, RW_H, mt.edge);
            ui_row_drawn[k].kind = c && c->kind == EK_DETENT ? RK_DETENT : RK_AMOUNT;
        } else if (hi || s == S_VERSION) ui_row_drawn[k].kind = RK_CHOICE;   /* a choice: no fill, its whole name
                                                        * (TYPE: STAGE 77); VERSION, read only, drawn as one */
        aa_text_ov(6, S_TOP(9), &AF_S, kk, mt.tag);
        le = aa_text_ov(6, S_TOP(26), &AF_S, lab, hot ? UI_ACC : FC_LAB);   /* where the label ends */
        if (le < 6 + aa_text_w(&AF_S, kk)) le = 6 + aa_text_w(&AF_S, kk);
        slot_text(s, v);                                /* the value at the right: large, its unit small */
        u = slot_unit(s, v);                            /* (a choice has none: a name, a note value, 4:1, ALL / 1) */
        xr = 220 - (u ? aa_text_w(&AF_S, u) + 4 : 0);
        ui_row_drawn[k].big = (uint8_t)big_ok(v, xr - le - 8);
        if (ui_row_drawn[k].big) aa_text_ovr(xr, L_TOP(19), &AF_L, v, FC_VAL);
        else aa_text_ovr(xr, S_TOP(19), &AF_S, v, FC_VAL);   /* too wide for the large face (a test reports it) */
        if (u) aa_text_ovr(220, L_TOP(19) + AF_L.asc - AF_S.asc, &AF_S, u, mt.unit);   /* on the number's baseline */
        if (hot) {                                      /* the knob being turned: a 1 px frame */
            cv_rect(0, 0, RW_W, 1, mt.frame); cv_rect(0, RW_H - 1, RW_W, 1, mt.frame);
            cv_rect(0, 0, 1, RW_H, mt.frame); cv_rect(RW_W - 1, 0, 1, RW_H, mt.frame);
        }
    } else aa_text_ov(6, S_TOP(9), &AF_S, kk, mt.outline ? mt.outline : mt.track);   /* an empty row: its K tag, dim */
    cv_blit(RW_X, RW_Y0 + RW_DY * k);
}

/* ---- the design pass's rows (ui_cards 1 FADER, 2 LINE): one typographic system for every card of every page.
 *   - every value in the large face, right-aligned at CD_VR, on the baseline CD_BASE (the label's and the unit's too);
 *   - a unit (Hz kHz ms s dB c %) small, CD_UGAP right of the number, in a column every row keeps (CD_UNIT_W, the
 *     widest unit), so numbers, names and ON / OFF all end at the same x;
 *   - a value never changes size: one too wide for its room (the label's end + CD_GAP .. CD_VR) is written in its
 *     defined short form (CD_LONG / CD_SHORT); a test (host_state "fitscan") walks every value of every card of both
 *     engines and fails on one that still does not fit;
 *   - the meter: an amount's fraction; a choice's option at its place in its list ((i + 1) / n); OFF empty (a choice
 *     or an amount that reads OFF); a synced knob its note value's place;
 *   - FADER: the row filled from the left (the dim fill) with a 2 px bright edge that stops CD_KEEP px short of every
 *     text box (the K tag, the label, the value, the unit), above and below it: the fill's soft step may pass under
 *     a digit, a line never does; LINE: no fill, a CD_LINE_H px line at the row's bottom (a dim track, amber to the
 *     fraction);
 *   - the turned knob: its label in the accent and the 1 px frame (HOT_MS), as today. */
#define CD_PAD 6                                        /* the text's margin on the left */
#define CD_PAD_R (UI_BREATHE ? 12 : 10)                 /* and on the right (after the unit column) */
#define CD_UNIT_W 22                                    /* the unit column: "kHz" in AF_S */
#define CD_UGAP (UI_BREATHE ? 5 : 3)                    /* between the number and its unit */
#define CD_VR ((int32_t)RW_W - CD_PAD_R - CD_UNIT_W - CD_UGAP)   /* where every value ends (189; 193 tight) */
#define CD_BASE (((int32_t)RW_H + AF_L_CAP_H + 1) / 2)  /* the baseline of the label, the value and the unit: the
                                                         * capitals centred in the row (28 px: 30, 25: 29, 24: 28) */
#define CD_GAP (UI_BREATHE ? 14 : 12)                   /* the least room between the label and the value */
#define CD_KEEP 3                                       /* FADER: the edge stops this far from any text */
#define CD_MINSEG 3                                     /* FADER: an edge piece shorter than this is left out */
#define CD_LINE_H 3                                     /* LINE: the meter line, rows 34 .. 36 (37: the frame) */
#define CD_LINE_Y 34
#define CD_SEG_GAP 2                                    /* SEGMENTS: the gap between two options' blocks */
#define CD_SEGOFF RGB(8, 8, 8)                          /* SEGMENTS: an option not reached (RGB565 1 2 1, neutral) */
#define CD_SEG_CAP 2                                    /* SEGMENTS: the cap at each block's foot */
#define CD_SEG_MAX 16                                   /* SEGMENTS: more options (CHANNEL 17, ASSIGN 31): caps only */
#define CD_PIP_H 3                                      /* PIPS: the pips' height, CD_PIP_DY under the baseline */
#define CD_PIP_DY 4
#define CD_PIP_MAXP 10                                  /* PIPS: the pitch (pip + gap) at most, ... */
#define CD_PIP_SPAN 180                                 /* ... and so that n pips take at most this (31: 5 px) */
#define CD_PIPOFF RGB(56, 56, 60)                       /* PIPS: the other options */
#define CD_LED_D 12                                     /* LED: the dot's size, CD_LED_GAP left of the value */
#define CD_LED_GAP 8
#define CD_KTAG_TOP S_TOP(9)
/* the short forms, used only where the long one does not fit (at 28 px: TYPE 143 px, ASSIGN PLAYS 136; fewer at 25 / 24) */
static const char *const CD_LONG[] = {"EARLY FELT", "BELL DYNO", "TREM/WAH", "COMP THR", "COMP MKUP", "TREM RATE",
                                      "TREM SHAPE", "PHA SPEED", "PHA FEEDBK", "CHO SPEED", "DLY FEEDBK"};
static const char *const CD_SHORT[] = {"FELT", "DYNO", "TRM/WAH", "CMP THR", "CMP GAIN", "TRM RATE", "TRM SHP",
                                       "PHA SPD", "PHA FDBK", "CHO SPD", "DLY FDBK"};
_Static_assert(sizeof CD_LONG == sizeof CD_SHORT, "one short form per long one");
FR_COLD static int cd_eq(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
/* the value's text, its unit apart (slot_unit, and a number's "%"); 0: none */
FR_COLD static const char *cd_unit(uint32_t s, char *v)
{
    const char *u = slot_unit(s, v);
    uint32_t n = 0;
    while (v[n]) n++;
    if (!u && n > 1u && v[n - 1u] == '%' && v[0] >= '0' && v[0] <= '9') { v[n - 1u] = 0; u = "%"; }
    return u;
}
/* the meter's width (0 .. w) for slot s showing v */
FR_COLD static int32_t cd_frac(uint32_t s, const char *v, int32_t val, int32_t hi, int32_t w)
{
    if (!hi || cd_eq(v, "OFF")) return 0;
    if (slot_synced(s)) {                               /* the note value's place among the sync divisions */
        uint32_t y = slot_sync_id(s);
        return w * ((int32_t)PV(y) + 1) / ((int32_t)PARAMS[y].hi + 1);
    }
    if (slot_is_level(s)) return w * clampi(val, 0, hi) / hi;
    return w * (clampi(val, 0, hi) + 1) / (hi + 1);     /* a choice: option i of n at (i + 1) / n */
}
/* the value and the room it has (the label ends at le): its text (the short form if the long one does not fit) */
FR_COLD static int cd_fit(char *v, int32_t room, uint8_t *shortf)
{
    uint32_t i;
    *shortf = 0;
    if (aa_text_w(&AF_L, v) <= room) return 1;
    for (i = 0; i < sizeof CD_LONG / sizeof CD_LONG[0]; i++)
        if (cd_eq(v, CD_LONG[i])) { p_strcpy(v, CD_SHORT[i], 11); *shortf = 1; break; }
    return aa_text_w(&AF_L, v) <= room;
}
/* FADER: the bright edge at x ex (2 px), in the rows no text box (grown by CD_KEEP) covers at that x */
FR_COLD static void cd_edge(int32_t ex, const int16_t *bx, uint32_t nb, uint16_t col)
{
    uint64_t blocked = 0;
    uint32_t i;
    int32_t y, y0 = -1;
    for (i = 0; i < nb; i++) {
        const int16_t *b = bx + 4u * i;                 /* x0 x1 y0 y1 (inclusive) */
        if (ex + 1 < b[0] - CD_KEEP || ex > b[1] + CD_KEEP) continue;
        for (y = b[2] - CD_KEEP; y <= b[3] + CD_KEEP; y++) if (y >= 0 && y < (int32_t)RW_H) blocked |= 1ull << y;
    }
    for (y = 0; y <= (int32_t)RW_H; y++) {
        int free_row = y < (int32_t)RW_H && !(blocked >> y & 1u);
        if (free_row && y0 < 0) y0 = y;
        if (!free_row && y0 >= 0) { if (y - y0 >= CD_MINSEG) cv_rect(ex, y0, 2, y - y0, col); y0 = -1; }
    }
}
/* a dry / wet MIX (0.9.13, as Textura's variant B: DELAY MIX, DRIVE MIX, REVERB MIX, wherever they sit): its fill from
 * the left, to 64 in the accent, past 64 in the accent's complement (the wet side), a 1 px line at 64 (dry and wet both
 * whole); its text only DRY / 50/50 / WET at 0 / 64 / 127, nothing between (the bar says it) */
FR_COLD static int slot_is_mix(uint32_t s) { return s == P_DL_DEPTH || s == P_DRV_MIX || s == P_RV_DEPTH; }
FR_COLD static const char *cd_mix_text(int32_t val, int32_t hi)
{
    return val <= 0 ? "DRY" : val >= hi ? "WET" : val == 64 ? "50/50" : "";
}
/* the card's kind and how it is drawn (ui_cards 3..5: the kinds told apart at a glance; 1, 2: one meter for all) */
enum { CK_AMOUNT, CK_SELECT, CK_TOGGLE };
enum { CS_FADER, CS_LINE, CS_SEG, CS_PIPS, CS_LED, CS_BACK };
static const char CS_LETTER[] = "FLSPDB";
/* an amount (a fill); a selector (n options: a choice, or a synced knob's note value); a toggle (a choice of two that
 * reads ON / OFF). idx / n: the selector's option and its count */
FR_COLD static uint32_t cd_kind(uint32_t s, const char *v, int32_t val, int32_t hi, int32_t *idx, int32_t *n)
{
    if (slot_synced(s)) {
        uint32_t y = slot_sync_id(s);
        *idx = (int32_t)PV(y); *n = (int32_t)PARAMS[y].hi + 1;
        return CK_SELECT;
    }
    *idx = clampi(val, 0, hi); *n = hi + 1;
    if (!hi || slot_is_level(s)) return CK_AMOUNT;
    if (hi == 1 && (cd_eq(v, "ON") || cd_eq(v, "OFF"))) return CK_TOGGLE;
    return CK_SELECT;
}
FR_COLD static uint32_t cd_style(uint32_t kind)
{
    if (ui_cards == 1u) return CS_FADER;
    if (ui_cards == 2u) return CS_LINE;
    if (kind == CK_AMOUNT) return CS_FADER;
    if (kind == CK_TOGGLE) return ui_cards == 5u ? CS_BACK : CS_LED;
    return ui_cards == 4u ? CS_PIPS : CS_SEG;
}
/* the value's room: from the label's end + CD_GAP (and the LED's place) to CD_VR */
FR_COLD static int32_t cd_room(int32_t le, uint32_t style)
{
    return CD_VR - le - CD_GAP - (style == CS_LED ? CD_LED_D + CD_LED_GAP : 0);
}
/* LED: a 12 px dot (half-widths per row), OFF a ring (the hole's half-widths) */
static const uint8_t CD_DOT[CD_LED_D] = {2, 4, 5, 5, 6, 6, 6, 6, 5, 5, 4, 2};
static const uint8_t CD_HOLE[CD_LED_D] = {0, 0, 2, 3, 4, 4, 4, 4, 3, 2, 0, 0};
FR_COLD static void cd_led(int32_t x, int32_t y, int on)
{
    uint32_t r;
    for (r = 0; r < CD_LED_D; r++) {
        int32_t w = CD_DOT[r], h = CD_HOLE[r], cx = x + CD_LED_D / 2;
        if (on || !h) cv_rect(cx - w, y + (int32_t)r, 2 * w, 1, on ? mt.edge : mt.dim);
        else { cv_rect(cx - w, y + (int32_t)r, w - h, 1, mt.dim); cv_rect(cx + h, y + (int32_t)r, w - h, 1, mt.dim); }
    }
}
FR_COLD static void draw_row_cards(uint32_t k)
{
    uint32_t s = slot_at(ui_page, k);
    int hot = ui_hot_card == k && ui_hot_t && fm1_ms - ui_hot_t < HOT_MS;
    char v[16], kk[3] = {'K', (char)(UI_K1 + k), 0};
    const int32_t ltop = CD_BASE - AF_S.asc, vtop = CD_BASE - AF_L.asc;
    cv_begin(RW_W, RW_H, mt.surf);
    if (mt.hair) cv_rect(0, 0, RW_W, 1, mt.hair);         /* look B: the row's top hairline (under the fill) */
    ui_row_drawn[k].kind = RK_NONE; ui_row_drawn[k].big = 1; ui_row_drawn[k].fit = 1; ui_row_drawn[k].shortf = 0;
    ui_row_drawn[k].fw = 0; ui_row_drawn[k].vx0 = ui_row_drawn[k].vx1 = ui_row_drawn[k].ux0 = ui_row_drawn[k].ux1 = 0;
    ui_row_drawn[k].lx1 = 0; ui_row_drawn[k].style = '-'; ui_row_drawn[k].sn = ui_row_drawn[k].si = 0;
    if (s != S_NONE) {
        const char *lab = slot_label(ui_page, k), *u;
        int32_t hi, val = slot_val(s, &hi), le, kw = aa_text_w(&AF_S, kk), lw = aa_text_w(&AF_S, lab), vw, uw = 0, fw;
        int32_t idx, n, lit;
        int mix;
        const ectl_t *c = eng_ctl(s);
        int16_t bx[16];
        uint8_t shortf;
        uint32_t kind, style;
        ui_row_drawn[k].v = (int16_t)(hi ? clampi(val, 0, hi) : 0);
        ui_row_drawn[k].hi = (int16_t)hi;
        ui_row_drawn[k].kind = (uint8_t)(!hi ? RK_NONE : !slot_is_level(s) ? RK_CHOICE :
                                         c && c->kind == EK_DETENT ? RK_DETENT : RK_AMOUNT);
        slot_text(s, v);
        mix = slot_is_mix(s) && hi > 0 && !cd_eq(v, "OFF");   /* (the reverb off: OFF, no bar, as before) */
        kind = cd_kind(s, v, val, hi, &idx, &n);
        style = cd_style(kind);
        if (mix) p_strcpy(v, cd_mix_text(val, hi), 6);
        lit = cd_eq(v, "OFF") ? -1 : idx;               /* the option lit (OFF: none) */
        u = cd_unit(s, v);
        le = CD_PAD + (lw > kw ? lw : kw);
        ui_row_drawn[k].fit = (uint8_t)cd_fit(v, cd_room(le, style), &shortf);
        ui_row_drawn[k].shortf = shortf;
        vw = aa_text_w(&AF_L, v);
        if (u) uw = aa_text_w(&AF_S, u);
        fw = cd_frac(s, v, val, hi, (int32_t)RW_W);
        ui_row_drawn[k].fw = (int16_t)fw;
        ui_row_drawn[k].style = (uint8_t)CS_LETTER[style];
        ui_row_drawn[k].sn = (int16_t)n; ui_row_drawn[k].si = (int16_t)lit;
        ui_row_drawn[k].vx0 = (int16_t)(CD_VR - vw); ui_row_drawn[k].vx1 = (int16_t)CD_VR;
        ui_row_drawn[k].ux0 = (int16_t)(u ? CD_VR + CD_UGAP : 0);
        ui_row_drawn[k].ux1 = (int16_t)(u ? CD_VR + CD_UGAP + uw : 0);
        ui_row_drawn[k].lx1 = (int16_t)(CD_PAD + lw);
        if (style == CS_FADER && fw > 0) {              /* FADER: the fill, then its edge clear of the text */
            uint32_t nb = 0;
#if UI_FILL_GRAD && UI_FILL_PCT > 0
            {                                           /* brighter toward the edge */
                int32_t x;
                for (x = 0; x < fw; x++)
                    cv_rect(x, 0, 1, RW_H, cd_shade(mt.edge, (uint32_t)(UI_FILL_LO + (UI_FILL_PCT - UI_FILL_LO) * (x + 1) / fw)));
            }
#else
            if (mix) {                                  /* to 64 the accent, past it the complement */
                int32_t cx = (int32_t)RW_W * 64 / hi;
                cv_rect(0, 0, fw < cx ? fw : cx, RW_H, mt.fill);
                if (fw > cx) cv_rect(cx, 0, fw - cx, RW_H, mt.wfill);
            } else cv_rect(0, 0, fw, RW_H, mt.fill);
#endif
#define CD_BOX(a, b, c0, d) do { bx[4u * nb] = (int16_t)(a); bx[4u * nb + 1u] = (int16_t)(b); \
                                 bx[4u * nb + 2u] = (int16_t)(c0); bx[4u * nb + 3u] = (int16_t)(d); nb++; } while (0)
            CD_BOX(CD_PAD, CD_PAD + (lw > kw ? lw : kw) - 1, CD_KTAG_TOP + AF_S_CAP_Y, CD_BASE - 1);   /* the K tag and
                                                         * the label as one block: no stray bits between them */
            CD_BOX(CD_VR - vw, CD_VR - 1, CD_BASE - AF_L_CAP_H, CD_BASE - 1);
            if (u) CD_BOX(CD_VR + CD_UGAP, CD_VR + CD_UGAP + uw - 1, ltop + AF_S_CAP_Y, CD_BASE - 1);
#undef CD_BOX
            cd_edge(clampi(fw - 2, 0, (int32_t)RW_W - 2), bx, nb,
                    !mix || val < 64 ? mt.edge : val > 64 ? mt.wet : FC_VAL);   /* (a MIX at 64: white, both whole) */
        } else if (style == CS_LINE) {                  /* LINE: the track, amber to the fraction */
            cv_rect(0, CD_LINE_Y, RW_W, CD_LINE_H, mt.outline ? mt.outline : mt.track);
            if (fw > 0) cv_rect(0, CD_LINE_Y, fw, CD_LINE_H, mt.edge);
        } else if (style == CS_SEG) {                   /* SEGMENTS: one block per option, lit up to the option: the
                                                         * block's fill and a 2 px cap at its foot (amber lit, grey
                                                         * not); over CD_SEG_MAX options only the caps (a ruler) */
            int32_t i;
            for (i = 0; i < n; i++) {
                int32_t x0 = i * ((int32_t)RW_W + CD_SEG_GAP) / n;
                int32_t x1 = (i + 1) * ((int32_t)RW_W + CD_SEG_GAP) / n - CD_SEG_GAP;
                if (n <= CD_SEG_MAX) cv_rect(x0, 0, x1 - x0, RW_H - CD_SEG_CAP, i <= lit ? mt.fill : CD_SEGOFF);
                cv_rect(x0, RW_H - CD_SEG_CAP, x1 - x0, CD_SEG_CAP, i <= lit ? mt.edge : CD_PIPOFF);
            }
        } else if (style == CS_PIPS) {                  /* PIPS: one per option under the value, the option's amber */
            int32_t p = CD_PIP_SPAN / n, w, i;
            if (p > CD_PIP_MAXP) p = CD_PIP_MAXP;
            w = p / 2 > 2 ? p / 2 : 2;
            for (i = 0; i < n; i++)
                cv_rect(CD_VR - (n - i) * p + (p - w), CD_BASE + CD_PIP_DY, w, CD_PIP_H, i == lit ? mt.edge : CD_PIPOFF);
        } else if (style == CS_LED) {                   /* LED: a dot before the value, lit ON, a ring OFF */
            cd_led(CD_VR - vw - CD_LED_GAP - CD_LED_D, CD_BASE - AF_L_CAP_H / 2 - CD_LED_D / 2, lit == 1);
        } else if (style == CS_BACK && lit == 1)        /* BACK: the whole card lit ON, nothing OFF */
            cv_rect(0, 0, RW_W, RW_H, mt.fill);
#if UI_FILL_PCT >= 30                                   /* a strong fill under the K tag / label: lighter greys */
        if (fw > CD_PAD && (style == CS_FADER || (style == CS_SEG && lit >= 0))) {
            aa_text_ov(CD_PAD, CD_KTAG_TOP, &AF_S, kk, RGB(170, 170, 176));
            aa_text_ov(CD_PAD, ltop, &AF_S, lab, hot ? FC_VAL : RGB(206, 206, 210));
        } else
#endif
        {
            aa_text_ov(CD_PAD, CD_KTAG_TOP, &AF_S, kk, mt.tag);
            aa_text_ov(CD_PAD, ltop, &AF_S, lab, hot ? UI_ACC : FC_LAB);
        }
        if (mix && style == CS_FADER) cv_rect((int32_t)RW_W * 64 / hi, 0, 1, RW_H, mt.mixl);   /* (64) */
        aa_text_ovr(CD_VR, vtop, &AF_L, v, FC_VAL);
        if (u) aa_text_ov(CD_VR + CD_UGAP, ltop, &AF_S, u, mt.unit);
        if (hot) {                                      /* the knob being turned: a 1 px frame */
            cv_rect(0, 0, RW_W, 1, mt.frame); cv_rect(0, RW_H - 1, RW_W, 1, mt.frame);
            cv_rect(0, 0, 1, RW_H, mt.frame); cv_rect(RW_W - 1, 0, 1, RW_H, mt.frame);
        }
    } else aa_text_ov(CD_PAD, CD_KTAG_TOP, &AF_S, kk, mt.outline ? mt.outline : mt.track);   /* an empty row */
    cv_blit(RW_X, RW_Y0 + RW_DY * k);
}
#ifdef DINGHY_HOST
/* the host's fit scan (host_state "fitscan", tests/py/test_ui_cards.py): every value every card of every page can
 * show, on every TYPE, with the effects' switches as they are and all on (WAH, the compressor's and the drive's
 * numbers), the synced knobs' note values too; prints "FITSCAN BAD|SHORT page K label = value w room" and returns the
 * values that do not fit in the large face (0 = the rule holds). It walks the settings and restores them; the host
 * run it is in is for this alone (the side effects of the setup slots' turns are not undone). */
FR_COLD static uint32_t cd_check(uint32_t pg, uint32_t vp, uint32_t k, uint32_t s)
{
    char v[16], kk[3] = {'K', (char)(UI_K1 + k), 0};
    const char *lab = slot_label_v(pg, vp, k);
    int32_t kw = aa_text_w(&AF_S, kk), lw = aa_text_w(&AF_S, lab), room, hi, val = slot_val(s, &hi), idx, n;
    uint8_t sf;
    int fit;
    slot_text(s, v);
    room = cd_room(CD_PAD + (lw > kw ? lw : kw), cd_style(cd_kind(s, v, val, hi, &idx, &n)));
    (void)cd_unit(s, v);
    fit = cd_fit(v, room, &sf);
    if (!fit || sf || !aa_covers(&AF_L, v))
        printf("FITSCAN %s %s%s K%u %s = %s %d %d\n", !fit || !aa_covers(&AF_L, v) ? "BAD" : "SHORT", PAGE_TITLE[pg],
               pg == PG_VOICE ? (vp == 0 ? " 1" : vp == 1 ? " 2" : vp == 2 ? " 3" : " 4") : "", k + 1u, lab, v, aa_text_w(&AF_L, v), room);
    return !fit || !aa_covers(&AF_L, v);
}
FR_COLD static uint32_t ui_fit_scan(void)
{
    static settings_t keep;
    static const uint8_t SYNC[] = {P_TW_SYNC, P_CP_SYNC, P_PH_SYNC, P_DL_SYNC, P_LFO_SYNC, P_MOT_SYNC};
    uint32_t bad = 0, t, pass, pg, vp, k, i, nv;
    uint8_t page0 = ui_page, vp0 = ui_vp;
    keep = set;
    for (pass = 0; pass < 2u; pass++)
        for (t = 0; t < N_TYPE_N; t++) {
            PV(P_TYPE) = (uint8_t)t;
            if (pass) { PV(P_CMP_SW) = 1; PV(P_DRV_SW) = 1; PV(P_TW_SW) = 2; PV(P_RV_TYPE) = RV_INF; }
            for (pg = 0; pg < PG_N; pg++)
                for (vp = 0, nv = pg == PG_VOICE ? vp_count() : 1u; vp < nv; vp++) {
                    if (pg == PG_SEQ || !PAGE_TITLE[pg][0]) continue;
                    ui_page = (uint8_t)pg; ui_vp = (uint8_t)vp;
                    for (k = 0; k < 4u; k++) {
                        uint32_t s = slot_at_v(pg, vp, k), y = 0;
                        int32_t hi, v0, j;
                        if (s == S_NONE) continue;
                        v0 = slot_val(s, &hi);
                        if (s < P_COUNT) {
                            uint8_t sv[sizeof SYNC];
                            for (j = 0; j <= hi; j++) { PV(s) = (uint8_t)j; bad += cd_check(pg, vp, k, s); }
                            PV(s) = (uint8_t)v0;
                            if (s == P_TYPE) continue;
                            for (i = 0; i < sizeof SYNC; i++) { sv[i] = (uint8_t)PV(SYNC[i]); PV(SYNC[i]) = 1; }
                            y = slot_sync_id(s);
                            for (j = 1; y && j <= (int32_t)PARAMS[y].hi; j++) { PV(y) = (uint8_t)j; bad += cd_check(pg, vp, k, s); }
                            for (i = 0; i < sizeof SYNC; i++) PV(SYNC[i]) = sv[i];
                        } else {
                            for (j = 0; j <= hi + 2; j++) slot_turn(s, -1);
                            for (j = 0; j <= hi + 2; j++) { bad += cd_check(pg, vp, k, s); slot_turn(s, 1); }
                        }
                    }
                }
        }
    set = keep;
#if !FR_OWN_HAL
    dim_apply();                                        /* (S_COLOR and S_BRIGHT were turned through) */
#endif
    ui_page = page0; ui_vp = vp0;
    return bad;
}
#endif
/* ---- the SEQUENCER page, made to be read on a small screen: what plays NOW in big letters, what comes NEXT, and the
 * bar as 16 big cells (a filled cell: notes start there; white: playing). Its four cards are a compact row. */
#define SQ_NOW_Y 40
#define SQ_STRIP_Y 104
#define SQ_CARD_Y 171
#define SQ_CARD_H 38                                    /* 171 .. 208: the footer starts at 210 */
FR_COLD static int sq_browsing(void) { return (sq_cur >= 0 || (seq_rec && !seq_play)) && (!seq_play || fm1_ms - sq_cur_t < 4000u); }
FR_COLD static uint32_t sq_view_tick(void)                      /* the place looked at: the cursor's step, else the loop's */
{
    if (sq_browsing()) return (uint32_t)(sq_cur >= 0 && sq_cur < (int32_t)(SQ_BARS * 16u) ? sq_cur : 0) * 24u;
    return seq_play ? sq_tick() : 0u;
}
FR_COLD static void sq_browse(int32_t d)                        /* d in 16ths (a bar = 16), around the loop */
{
    int32_t n = (int32_t)SQ_BARS * 16, c = sq_browsing() ? sq_cur : (int32_t)(sq_view_tick() / 24u);
    sq_cur = ((c + d) % n + n) % n;
    sq_cur_t = fm1_ms;
}
FR_COLD static uint32_t sq_delete_step(void)                    /* the notes starting in the cursor's step go */
{
    uint32_t i, j, t0 = (uint32_t)(sq_cur < 0 ? 0 : sq_cur) * 24u, got = 0, L = sq_len();
    for (i = j = 0; i < sq_n; i++) {
        uint32_t t = sq_ev[i].tick < L ? sq_at(&sq_ev[i]) : 0xFFFFu;
        if (t >= t0 && t < t0 + 24u) got++; else sq_ev[j++] = sq_ev[i];
    }
    sq_n = j;
    if (got) { sq_all_off(); sq_changed(); }
    return got;
}
/* SEQUENCER 2 (0.9.9): CHANCE, per step: the notes starting in the cursor's step play on a pass with 100 .. 10 %
 * (seq.c sq_ev_t.rsv: 0 = 100 %, every pattern before; k = 100 - 10 k %) */
FR_COLD static uint32_t sq_step_at(void) { return sq_cur >= 0 && sq_cur < (int32_t)(SQ_BARS * 16u) ? (uint32_t)sq_cur : 0u; }
FR_COLD static int32_t sq_step_chance(void)                     /* the step's notes' chance (the highest), -1: none */
{
    uint32_t i, t0 = sq_step_at() * 24u, L = sq_len();
    int32_t c = -1;
    for (i = 0; i < sq_n; i++) {
        uint32_t t = sq_ev[i].tick < L ? sq_at(&sq_ev[i]) : 0xFFFFu;
        if (t >= t0 && t < t0 + 24u && 100 - 10 * (int32_t)sq_ev[i].rsv > c) c = 100 - 10 * (int32_t)sq_ev[i].rsv;
    }
    return c;
}
FR_COLD static void sq_step_chance_set(int32_t d)               /* every note of the step: one 10 % step (d: -1, +1) */
{
    uint32_t i, t0 = sq_step_at() * 24u, L = sq_len();
    int32_t c = sq_step_chance(), k;
    if (c < 0) return;
    k = (100 - clampi(c + 10 * d, 10, 100)) / 10;
    for (i = 0; i < sq_n; i++) {
        uint32_t t = sq_ev[i].tick < L ? sq_at(&sq_ev[i]) : 0xFFFFu;
        if (t >= t0 && t < t0 + 24u) sq_ev[i].rsv = (uint8_t)k;
    }
    sq_cur_t = fm1_ms;
    sq_changed();
}
FR_COLD static void seq_pos_text(char *t)                       /* BAR 2/4 . 3 (bar / bars . beat); on a step: . 3.2 (16th) */
{
    uint32_t p = sq_view_tick(), n = 0;
    p_strcpy(t, "BAR ", 4); n = 4;
    p_fmt_int(t + n, (int32_t)(p / (4u * SQ_PPQ) + 1u)); while (t[n]) n++;
    t[n++] = '/'; p_fmt_int(t + n, SQ_BARS); while (t[n]) n++;
    t[n++] = ' '; t[n++] = '.'; t[n++] = ' ';
    p_fmt_int(t + n, (int32_t)(p / SQ_PPQ % 4u + 1u)); while (t[n]) n++;
    if (sq_browsing()) { t[n++] = '.'; p_fmt_int(t + n, (int32_t)(p / 24u % 4u + 1u)); }
}
/* the notes struck together at tick g (their quantized start) and a name for them: a chord name, or C4 for one note */
FR_COLD static uint32_t sq_group(uint32_t g, uint8_t *notes)
{
    uint32_t i, j, c = 0, L = sq_len();
    for (i = 0; i < sq_n && c < CH_MAX; i++) {
        if (sq_ev[i].tick >= L || sq_at(&sq_ev[i]) != g) continue;
        for (j = 0; j < c && notes[j] != sq_ev[i].note; j++) {}
        if (j == c) notes[c++] = sq_ev[i].note;
    }
    return c;
}
FR_COLD static void sq_group_name(uint32_t g, char *v)
{
    uint8_t notes[CH_MAX];
    uint32_t c = sq_group(g, notes);
    if (c == 1u) { uint32_t n = 0; p_strcpy(v, NOTE_NAME_S[notes[0] % 12u], 2); while (v[n]) n++; p_fmt_int(v + n, (int32_t)notes[0] / 12 - 1); }
    else chord_name(notes, c, v);
}
/* the last start at or before tick p (around the loop), and the first after it; 0xFFFF: none */
FR_COLD static void sq_now_next(uint32_t p, uint32_t *now, uint32_t *next)
{
    uint32_t i, L = sq_len(), a = 0xFFFFu, b = 0xFFFFu, hi = 0xFFFFu, lo = 0xFFFFu;
    for (i = 0; i < sq_n; i++) {
        uint32_t t;
        if (sq_ev[i].tick >= L) continue;
        t = sq_at(&sq_ev[i]);
        if (t <= p && (a == 0xFFFFu || t > a)) a = t;
        if (t > p && (b == 0xFFFFu || t < b)) b = t;
        if (hi == 0xFFFFu || t > hi) hi = t;
        if (lo == 0xFFFFu || t < lo) lo = t;
    }
    *now = a != 0xFFFFu ? a : hi;                       /* nothing before: the last one of the loop goes on */
    *next = b != 0xFFFFu ? b : lo;                      /* nothing after: the loop's first */
}
static uint32_t sq_shown_now = 0xFFFFFFFFu, sq_shown_cell = 0xFFFFFFFFu, sq_shown_beat = 0xFFFFFFFFu, sq_shown_ph;
FR_COLD static void sq_shown_beat_set(void) { sq_shown_beat = sq_view_tick() / SQ_PPQ; }
/* centred text in the two faces (the SEQUENCER, the footer, the splash): small = AF_S, big = AF_L; yc: the row its
 * capitals are centred on */
FR_COLD static void ft_c(int32_t yc, const char *s, uint16_t c) { aa_text_c(0, S_TOP(yc), 240, &AF_S, s, c, FC_BG); }
FR_COLD static void ft_big(int32_t yc, const char *s, uint16_t c) { aa_text_c(0, L_TOP(yc), 240, &AF_L, s, c, FC_BG); }

FR_COLD static void draw_now(void)                              /* NOW (big) and NEXT */
{
    char v[20], t[40];
    uint32_t now, next, n = 0;
    int empty = 0;
    sq_now_next(sq_view_tick(), &now, &next);
    sq_shown_now = now;
    if (sq_browsing()) {                                /* the cursor's step: what starts there, or nothing */
        uint32_t t0 = sq_view_tick();
        empty = !(now != 0xFFFFu && now >= t0 && now < t0 + 24u);
        sq_now_next(empty ? t0 + 23u : now, &now, &next);
    }
    cv_begin(240, 60, FC_BG);
    if (!sq_n) {
        ft_big(22, "EMPTY", FC_DIM);
        ft_c(50, "SEQ: REC, THEN PLAY", FC_LAB);
    } else {
        if (empty) p_strcpy(v, "-", 1); else sq_group_name(now, v);
#if FR_OWN_HAL
        if (big_ok(v, 236)) ft_big(22, v, sq_browsing() ? UI_ACC : seq_play ? C_WHITE : FC_VAL);
#else
        if (big_ok(v, 236)) ft_big(22, v, sq_browsing() ? UI_ACC : seq_play ? mt.white : FC_VAL);
#endif
        else ft_c(22, v, FC_VAL);
        sq_group_name(next, v);
        p_strcpy(t, "NEXT ", 5); n = 5; p_strcpy(t + n, v, 12); while (t[n]) n++;
        p_strcpy(t + n, "  BAR ", 6); n += 6;
        p_fmt_int(t + n, (int32_t)(next / (4u * SQ_PPQ) + 1u)); while (t[n]) n++;
        t[n++] = '.'; p_fmt_int(t + n, (int32_t)(next / SQ_PPQ % 4u + 1u));
        ft_c(50, t, FC_LAB);
    }
    cv_blit(0, SQ_NOW_Y);
}
#ifdef DINGHY_HOST
static uint32_t sq_strip_t;                                     /* (host: the strip's last draw, frodhes.c "sqstale") */
#endif
FR_COLD static void draw_strip(void)                            /* the bar playing: 16 cells (16ths) in two rows of 8 */
{
#ifdef DINGHY_HOST
    sq_strip_t = fm1_ms;
#endif
    uint32_t p = sq_view_tick(), b0 = p / (4u * SQ_PPQ) * 4u * SQ_PPQ, i, L = sq_len();
    uint32_t cur = seq_play && sq_tick() >= b0 && sq_tick() < b0 + 4u * SQ_PPQ ? (sq_tick() - b0) / 24u : 99u;   /* the playhead */
    uint8_t hit[16] = {0};
    sq_shown_cell = p / 24u;
    sq_shown_ph = seq_play ? sq_tick() / 24u : 0u;
    for (i = 0; i < sq_n; i++) {
        uint32_t t;
        if (sq_ev[i].tick >= L) continue;
        t = sq_at(&sq_ev[i]);
        if (t >= b0 && t < b0 + 4u * SQ_PPQ) hit[(t - b0) / 24u] = 1;
        {                                               /* the steps it is held through: dim (2) */
            uint32_t e = t + (sq_ev[i].len < L ? sq_ev[i].len : L - 1u), k;
            for (k = 0; k < 16u; k++) {
                uint32_t c = b0 + k * 24u, c2 = c + L;      /* (and around the loop's end) */
                if (!hit[k] && ((c > t && c < e) || (c2 > t && c2 < e))) hit[k] = 2;
            }
        }
    }
    cv_begin(240, 62, C_BLACK);
    for (i = 0; i < 16u; i++) {
        int32_t x = 4 + (int32_t)(i % 8u) * 29, y = i < 8u ? 2 : 33;
#if FR_OWN_HAL
        uint16_t c = i == cur ? C_WHITE : hit[i] == 1u ? C_AMB : C_LINE;
#else
        uint16_t c = i == cur ? mt.white : hit[i] == 1u ? C_AMB : hit[i] ? C_LINE : C_LINE;
#endif
        if (hit[i] == 2u && i != cur) { cv_rect(x, y, 26, 26, C_LINE); cv_rect(x, y + 9, 26, 8, C_DIM); }   /* held */
        else if (hit[i] || i == cur) cv_rect(x, y, 26, 26, c);
        else { cv_rect(x, y, 26, 26, i % 4u == 0u ? C_DIM : C_LINE); cv_rect(x + 2, y + 2, 22, 22, C_BLACK); }
        if (sq_browsing() && i == (p - b0) / 24u) {    /* the cursor: a white frame around its cell (inside: */
#if FR_OWN_HAL
            cv_rect(x - 2, y - 2, 30, 30, C_WHITE);     /* (the cursor's cell: nothing is drawn in the plugin) */
#else
            cv_rect(x - 2, y - 2, 30, 3, mt.white); cv_rect(x - 2, y + 25, 30, 3, mt.white);   /* black on a filled */
            cv_rect(x - 2, y - 2, 3, 30, mt.white); cv_rect(x + 25, y - 2, 3, 30, mt.white);   /* one, so it shows) */
#endif
            if (hit[i] == 1u && i != cur) { cv_rect(x + 1, y + 1, 24, 2, C_BLACK); cv_rect(x + 1, y + 23, 24, 2, C_BLACK);
                                      cv_rect(x + 1, y + 1, 2, 24, C_BLACK); cv_rect(x + 23, y + 1, 2, 24, C_BLACK); }
        }
    }
    cv_blit(0, SQ_STRIP_Y);
}
FR_COLD static void draw_card_small(uint32_t k)                 /* the SEQUENCER's four: the name, the value, a hairline */
{
    uint32_t s = PAGE_S[PG_SEQ][k];
    int hot = ui_hot_card == k && ui_hot_t && fm1_ms - ui_hot_t < HOT_MS;
    uint16_t c = s == S_SQEDIT && sq_erase ? UI_ACC : FC_VAL;
    char v[16];
    cv_begin(58, SQ_CARD_H, FC_BG);
    slot_text(s, v);
    aa_text_c(0, S_TOP(7), 58, &AF_S, PAGE_LAB[PG_SEQ][k], hot ? UI_ACC : FC_LAB, FC_BG);
    if (big_ok(v, 56)) aa_text_c(0, L_TOP(24), 58, &AF_L, v, c, FC_BG);
    else aa_text_c(0, S_TOP(24), 58, &AF_S, v, c, FC_BG);
    cv_rect(4, SQ_CARD_H - 1, 50, 1, hot ? UI_ACC : mt.seq);
    cv_blit(1u + k * 60u, SQ_CARD_Y);
}

/* the footer (210..239): the save prompt, a message for MSG_MS (the TYPE flash large), the COMPRESSOR's meter, the
 * SEQUENCER's state, the ARPEGGIO's HOLD and the SETUP's readouts on two lines, else the page's hint */
static void draw_meter(void);
FR_COLD static void draw_footer(void)
{
    cv_begin(240, FT_H, FC_BG);
    if (pr_save_mode) {                                 /* the save mode owns the footer until it ends */
        char s[24], t[32];
        preset_name(PR_NF_UI + pr_save_slot, s);
        p_strcpy(t, "SAVE TO ", 8); p_strcpy(t + 8, s, 20);
        ft_c(7, t, FC_VAL);
        ft_c(22, ui_text("SAVE: YES   HOME: NO"), UI_ACC);
#if FR_C1
    } else if (c1_nv < FR_VOICES) {                     /* core 1 held for good (frodhes.c c1_one_core): effects off */
        ft_c(7, "FX CORE OFF: RESTART", UI_ACC);
        ft_c(22, page_hint(ui_page), FC_DIM);
#endif
    } else if (ui_msg_t && fm1_ms - ui_msg_t < MSG_MS) {
        if (ui_msg_big && big_ok(ui_msg, 236)) ft_big(15, ui_msg, FC_VAL);
        else ft_c(15, ui_msg, FC_VAL);
    } else if (ui_page == PG_COMP) {                    /* the gain-reduction meter (draw_meter), or how to start it */
        if (PV(P_CMP_SW)) { gr_shown = 0xFFFF; draw_meter(); return; }
        ft_c(19, ui_text("K1 THRESH: TURN UP = ON"), FC_DIM);
    } else if (ui_page == PG_SEQ) {                     /* the state, and what the buttons do */
        char t[32];
        uint32_t n = 0;
        if (seq_rec) p_strcpy(t, seq_play ? "REC: OVERDUB" : "STEP REC: PLAY NOTES", 20);
        else if (sq_erase) p_strcpy(t, "ERASE: HOLD KEYS", 20);
        else { p_strcpy(t, seq_play ? "PLAYING  " : "STOPPED  ", 10); n = 9; p_fmt_int(t + n, (int32_t)sq_n); while (t[n]) n++; p_strcpy(t + n, " NOTES", 6); }
        ft_c(7, t, seq_rec || sq_erase ? UI_ACC : FC_LAB);
        ft_c(22, "SEQ: REC   HOLD SEQ: CLEAR", FC_DIM);
    } else if (ui_page == PG_ARP) {
        ft_c(7, ARP_HOLD ? "HOLD ON: NOTES KEEP PLAYING" : "HOLD OFF", ARP_HOLD ? UI_ACC : FC_LAB);
        ft_c(22, page_hint(ui_page), FC_DIM);
    } else if (ui_page == PG_SETUP) {                   /* what this is: the name, the version, the battery's reading
                                                         * (calibration), the audio's time */
        char t[32];
        uint32_t n;
        p_strcpy(t, "FRODHES ", 8); p_strcpy(t + 8, ui_version(), 12);
        n = 0; while (t[n]) n++;
        p_strcpy(t + n, "  BAT ", 6); p_fmt_int(t + n + 6, batt_raw());
        ft_c(7, t, UI_ACC);
        p_strcpy(t, "AUDIO ", 6); p_fmt_int(t + 6, (int32_t)prof_us);
        n = 0; while (t[n]) n++;
        p_strcpy(t + n, " MAX ", 5); n += 5; p_fmt_int(t + n, (int32_t)prof_max_us);
        while (t[n]) n++;
        p_strcpy(t + n, " US", 3);
        ft_c(22, t, FC_DIM);
    } else ft_c(19, page_hint(ui_page), FC_DIM);
    cv_blit(0, FT_Y);
}

/* the compressor's gain reduction, as a hardware meter reads: a full-width bar filled from the right (1 .. 30 dB on the
 * scale GR_DB10, its 15 steps evenly apart), a peak that holds for a second, the reading in dB; the footer's canvas,
 * drawn again only when it changes (~30 Hz) */
FR_COLD static int32_t gr_px(int32_t db10)                      /* a reduction's place on the bar, from its right end */
{
    uint32_t i;
    int32_t lo = 0;
    for (i = 0; i < GR_SEGS; i++) {
        if (db10 <= GR_DB10[i]) return ((int32_t)i * GR_W + GR_W * (db10 - lo) / (GR_DB10[i] - lo)) / (int32_t)GR_SEGS;
        lo = GR_DB10[i];
    }
    return GR_W;
}
FR_COLD static void draw_meter(void)
{
    char t[12];
    uint32_t n = 0;
    int32_t db10 = gr_db10, fw = gr_px(db10), pk = gr_peak ? gr_px(GR_DB10[gr_peak - 1u]) : 0;
    cv_begin(240, FT_H, FC_BG);
    mt_track(GR_X, 3, GR_W, 9);
    cv_rect(GR_X + GR_W - fw, 3, fw, 9, mt.fill);
    cv_rect(GR_X + GR_W - (fw > 2 ? fw : 2), 3, 2, 9, mt.edge);   /* the fill's edge (at 0: the bar's right end) */
    if (pk > fw) cv_rect(GR_X + GR_W - pk, 3, 2, 9, FC_VAL);    /* the peak */
    t[n++] = '-'; p_fmt_int(t + n, db10 / 10);
    while (t[n]) n++;
    t[n++] = '.'; t[n++] = (char)('0' + db10 % 10); t[n++] = ' '; t[n++] = 'd'; t[n++] = 'B'; t[n] = 0;
    aa_text(10, S_TOP(21), &AF_S, "GAIN REDUCTION", FC_LAB, FC_BG);
    aa_text_r(230, S_TOP(21), &AF_S, db10 ? t : "0.0 dB", db10 ? FC_VAL : FC_DIM, FC_BG);
    cv_blit(0, FT_Y);
}
/* ~30 Hz on the COMP page: follow the ISR's reduction (it rises at once, falls at 15 dB/s, like a meter's needle) */
FR_COLD static void meter_poll(void)
{
    static uint32_t t, peak_t;
    int32_t g;
    uint32_t segs = 0, key;
    if (ui_page != PG_COMP || pr_save_mode || (ui_msg_t && fm1_ms - ui_msg_t < MSG_MS) || fm1_ms - t < 33u) return;
    t = fm1_ms;
    g = PV(P_CMP_SW) && (FR_BYP_KEEP_CMP || !fx_bypass) ? fx_cmp_gr * 301 / 20480 : 0;      /* log2 Q12 -> dB x 10 */
    if (g > 300) g = 300;
    gr_db10 = g > gr_db10 ? g : gr_db10 > g + 5 ? gr_db10 - 5 : g;
    while (segs < GR_SEGS && gr_db10 >= GR_DB10[segs]) segs++;
    if (segs >= gr_peak || fm1_ms - peak_t > 1000u) { gr_peak = (uint8_t)segs; peak_t = fm1_ms; }
    key = (uint32_t)gr_db10 | (uint32_t)gr_peak << 9;
    if (key != gr_shown) { gr_shown = key; ui_mark(E_METER); }
}

/* the start screen: the name, what it is, the version; the pages follow after UI_SPLASH_MS or at the first touch */
#define UI_SPLASH_MS 1600u
static uint32_t ui_splash_t;
static uint8_t ui_splash_on;
FR_COLD static void ui_splash(void)
{
    static char v[20];
    uint32_t i;
    mt_update();
    lcd_fill(0, 0, 240, 240, C_BLACK);
    cv_begin(240, 64, C_BLACK);
    for (i = 0; i < 9u; i++)                            /* nine tines, long to short, over the name */
        cv_rect(48 + 18 * (int32_t)i, 4 + 2 * (int32_t)i, 4, 22 - 2 * (int32_t)i, i == 4u ? C_HI : C_DIM);
    cv_rect(40, 30, 160, 2, C_LINE);
    cv_blit(0, 46);
    cv_begin(240, 64, C_BLACK);
    ft_big(16, "FRODHES", UI_ACC);
    ft_c(48, "ELECTRIC PIANO + VIBES + MARIMBA", FC_LAB);
    cv_blit(0, 110);
    cv_begin(240, 20, C_BLACK);
    p_strcpy(v, "VERSION ", 8); p_strcpy(v + 8, ui_version(), 10);
    ft_c(10, v, FC_DIM);
    cv_blit(0, 210);
    ui_splash_t = fm1_ms;
    ui_splash_on = 1;
}
FR_COLD static void ui_draw_page_change(void) { ui_dirty |= (1u << E_N) - 1u; }

/* one element per pass, in priority order: footer, header, title, cards */
/* developer (MIDI CC 3 >= 64, 0.9.3): a colour test pattern for calibrating the screenshots and the palettes against
 * the FM-1's panel (a photo of it). Rows of 30 px: the 6 palettes' 5 steps + white (40 px each), then a grey ramp
 * 0 32 64 128 192 255 and under it (15 px each) a dark ramp 0 4 8 12 16 20, then pure red, green, blue, yellow,
 * black, white. CC 3 < 64 draws the page again. */
static uint8_t ui_testpat, ui_testpat_shown;
FR_COLD static void ui_draw_testpat(void)
{
    static const uint8_t G[6] = {0, 32, 64, 128, 192, 255};
    static const uint16_t P[6] = {RGB(255, 0, 0), RGB(0, 255, 0), RGB(0, 0, 255), RGB(255, 255, 0), C_BLACK, C_WHITE};
    uint32_t r, i;
    for (r = 0; r < NPALETTES && r < 6u; r++) {
        for (i = 0; i < 5u; i++) lcd_fill(40 * i, 30 * r, 40, 30, PALETTES[r].c[i]);
        lcd_fill(200, 30 * r, 40, 30, C_WHITE);
    }
    for (i = 0; i < 6u; i++) lcd_fill(40 * i, 180, 40, 15, RGB(G[i], G[i], G[i]));
    for (i = 0; i < 6u; i++) lcd_fill(40 * i, 195, 40, 15, RGB(4 * i, 4 * i, 4 * i));   /* the dark end: 0 4 8 12 16 20 */
    for (i = 0; i < 6u; i++) lcd_fill(40 * i, 210, 40, 30, P[i]);
}

FR_COLD static void ui_draw(void)
{
    uint32_t e, d;
    static uint8_t cleared, eng_shown, look_shown, cards_shown = UI_CARDS_DEF;
    batt_poll();                                        /* (from the start: the splash too) */
    mt_update();
    if (ui_look != look_shown) { look_shown = ui_look; cleared = 0; ui_draw_page_change(); }   /* CC 2: all again */
    if (ui_cards != cards_shown) { cards_shown = ui_cards; ui_mark(E_CARDS); }                /* CC 11: the rows */
    if (eng_ui() != &ENG_UI[eng_shown]) {               /* the TYPE crossed engines (ALGORITHM, CC 80 / 79, a preset):
                                                         * other VOICE pages, names and hints; marked once per change */
        int was_vel = ui_vp == (ENG_UI[eng_shown].n + 3u) / 4u;   /* on the velocity page: it stays there */
        eng_shown = (uint8_t)(eng_ui() - ENG_UI);
        if (ui_page == PG_VOICE && was_vel) ui_goto_v(PG_VOICE, vp_count() - 1u);
        else if (ui_page == PG_VOICE && ui_vp >= vp_eng()) ui_goto_v(PG_VOICE, vp_eng() - 1u);   /* (VIBES 3/4 -> the
                                                         * Rhodes' last own page, 2/3) */
        ui_mark(E_TITLE); ui_mark(E_CARDS); ui_mark(E_FOOTER);
    }
    if (ui_testpat) {
        if (!ui_testpat_shown) { ui_draw_testpat(); ui_testpat_shown = 1; }
        return;
    }
    if (ui_testpat_shown) { ui_testpat_shown = 0; cleared = 0; ui_draw_page_change(); }
    if (ui_splash_on) {
        if (fm1_ms - ui_splash_t < UI_SPLASH_MS) return;
        ui_splash_on = 0;
        cleared = 0;
        ui_draw_page_change();
    }
    if (!cleared) { lcd_fill(0, 0, 240, 240, C_BLACK); cleared = 1; }
    if (ui_msg_t && fm1_ms - ui_msg_t >= MSG_MS && fm1_ms - ui_msg_t < MSG_MS + 100u) ui_mark(E_FOOTER);
    if (ui_hot_t && ui_hot_card < 4u && fm1_ms - ui_hot_t >= HOT_MS && fm1_ms - ui_hot_t < HOT_MS + 100u)
        ui_mark(E_CARD0 + ui_hot_card);
    if (ui_page == PG_SETUP && (fm1_ms & 255u) == 0u) ui_mark(E_FOOTER);   /* live readouts */
    meter_poll();
    if (ui_page == PG_SEQ) {                            /* the playhead ~25 Hz; the notes when they change (4 Hz) */
        static uint32_t ph_t, roll_t;
        uint32_t now, next, p = sq_view_tick();
        (void)ph_t;
        if (p / 24u != sq_shown_cell || (seq_play && sq_tick() / 24u != sq_shown_ph)) ui_mark(E_METER);
        if (p / SQ_PPQ != sq_shown_beat) ui_mark(E_TITLE);
        sq_now_next(p, &now, &next);
        if (now != sq_shown_now && !sq_browsing()) ui_mark(E_ROLL);
        {                                               /* the cursor timing out (playing): back to the loop */
            static int was;
            if (was != sq_browsing()) { was = sq_browsing(); ui_mark(E_ROLL); ui_mark(E_METER); ui_mark(E_TITLE); ui_mark(E_CARD0 + 3); }
        }
        if (sq_roll_dirty && fm1_ms - roll_t >= 250u) { roll_t = fm1_ms; sq_roll_dirty = 0; ui_mark(E_ROLL); ui_mark(E_METER); ui_mark(E_FOOTER); }
    }
    d = ui_dirty & ((1u << E_N) - 1u);
    for (e = 0; e < E_N; e++)                           /* when each element went dirty (0: clean) */
        if (!(d >> e & 1u)) ui_dirty_t[e] = 0;
        else if (!ui_dirty_t[e]) ui_dirty_t[e] = fm1_ms | 1u;
    if (!d || fm1_ms - ui_last_draw < 4u) return;
    e = d >> E_FOOTER & 1u ? E_FOOTER : d & 1u ? E_HEADER : d >> E_TITLE & 1u ? E_TITLE : 0xFF;
    if (e == 0xFF) for (e = E_CARD0; e < E_N && !(d >> e & 1u); e++) {}
    if (ui_page == PG_SEQ) {   /* the strip or NOW / NEXT waiting UI_STARVE_MS or more goes first: a fader or a knob moving
         * at every poll re-marks the footer's message, the header and the cards, and drawn first they starved the playhead
         * (it stood still while an SMK-37 fader moved, issue #53). The SEQUENCER only: on every page the same ageing drew
         * the cards a MIDI storm starves, and their transfers raised the ISR's worst by 200 .. 470 us (row-277 soak) */
        uint32_t k, age = UI_STARVE_MS - 1u;
        for (k = E_METER; k <= E_ROLL; k++)
            if (ui_dirty_t[k] && fm1_ms - ui_dirty_t[k] > age) { age = fm1_ms - ui_dirty_t[k]; e = k; }
    }
    ui_dirty &= ~(1u << e);
    ui_dirty_t[e] = 0;
    ui_last_draw = fm1_ms;
    if (e == E_HEADER) draw_header();
    else if (e == E_TITLE) draw_title();
    else if (e == E_FOOTER) draw_footer();
    else if (e == E_METER) {
        if (ui_page == PG_COMP && !pr_save_mode && !(ui_msg_t && fm1_ms - ui_msg_t < MSG_MS)) draw_meter();
        else if (ui_page == PG_SEQ) draw_strip();
    } else if (e == E_ROLL) { if (ui_page == PG_SEQ) draw_now(); }
    else if (ui_page == PG_SEQ) { draw_card_small(e - E_CARD0); if (e == E_CARD0) ui_mark(E_ROLL); }
    else draw_row(e - E_CARD0);
}

/* ---- input */
FR_COLD static void ui_goto_v(uint32_t pg, uint32_t vp)         /* a page (VOICE: its number vp) */
{
    if (pg >= PG_N || pg == PG_RETIRED4) pg = PG_PERF;
    if ((pg == PG_SEQ) != (ui_page == PG_SEQ)) lcd_fill(0, TI_Y, 240, FT_Y - TI_Y, C_BLACK);   /* its own layout: no leftovers */
    ui_page = (uint8_t)pg;
    ui_vp = (uint8_t)(pg == PG_VOICE && vp < vp_count() ? vp : 0u);
    for (vp = 0; vp < 4u; vp++) ui_row_drawn[vp].kind = RK_NONE;   /* (drawn again below) */
    ui_hot_card = 0xFF;
    ui_draw_page_change();
}
FR_COLD static void ui_goto(uint32_t pg) { ui_goto_v(pg, 0); }

/* LFO / SEQ / SEL / ENV: go to the effect's page; on it, the effect on <-> off (back to the last one used) */
FR_COLD static void ui_fx_button(uint32_t pg, uint32_t k)
{
    static const uint8_t SW[5] = {P_TW_SW, P_CP_SW, P_DL_SW, P_PH_SW, P_CMP_SW};
    static const char *const NAME[5] = {"TREM/WAH", "CHORUS", "DELAY", "PHASER", "COMP"};
    uint32_t id = SW[k], sw = PV(id), n = 0;
    char s[24];
    if (ui_page != pg) { ui_goto(pg); return; }
    if (sw) { if (k < 3u) set.last_on[k] = (uint8_t)sw; param_set(id, 0); }
    else param_set(id, k < 3u && set.last_on[k] <= PARAMS[id].hi ? set.last_on[k] : 1);
    fx_wake(id);
    p_strcpy(s, NAME[k], 12);
    while (s[n]) n++;
    p_strcpy(s + n, PV(id) ? " ON" : " OFF", 4);
    ui_say(s);
    ui_mark(E_CARDS);
}

/* knob acceleration (issue #25): a fast turn moves an amount more per detent, so 0 .. 127 takes about one turn; a
 * slow turn keeps single steps. The time per detent since that knob's last one: under 40 ms x2, 20 ms x4, 10 ms x8; a
 * turn's first detents (after 150 ms at rest) are single steps, however many arrive at once. Only amounts with 32
 * steps or more, BPM and TUNE; choices, note values and short ranges keep one step a detent */
static uint32_t ui_acc_t[4];
#if defined(DINGHY_HOST) && !defined(DINGHY_WEB)
static int ui_accel_on_ = -1;                            /* the host's scripts turn exact detents: off unless
                                                         * FRODHES_KNOB_ACCEL is set (test_knob_accel.py) */
#define ui_accel_on (ui_accel_on_ >= 0 ? ui_accel_on_ : (ui_accel_on_ = getenv("FRODHES_KNOB_ACCEL") != NULL))
#else
#define ui_accel_on 1
#endif
FR_COLD static int32_t ui_accel(uint32_t k, uint32_t s, int32_t d)
{
    uint32_t a = (uint32_t)(d < 0 ? -d : d), gap = fm1_ms - ui_acc_t[k], dt = gap / a;
    ui_acc_t[k] = fm1_ms;
    if (!ui_accel_on || gap > 150u || (s < P_COUNT ? PARAMS[s].fmt == F_ENUM || PARAMS[s].fmt == F_DIV || PARAMS[s].hi < 32u || slot_synced(s)
                                   : s != S_BPM && s != S_TUNE))
        return d;
    return d * (dt < 10u ? 8 : dt < 20u ? 4 : dt < 40u ? 2 : 1);
}

FR_COLD static void ui_input(uint32_t b, uint32_t rel)
{
    int32_t d[FM1_NENC];                                /* (the SMK-37: 8; its K1 = ENC_MASTER is platform.c's MASTER,
                                                         * never read here: it would steal MASTER's detents) */
    uint32_t k, i;
#if BOARD_SMK37
    for (i = 0; i < FM1_NENC; i++) d[i] = i == ENC_MASTER ? 0 : fm1_enc_take(i);
#else
    for (i = 0; i < FM1_NENC; i++) d[i] = fm1_enc_take(i);
#endif
    if (ui_splash_on) for (i = 0; i < FM1_NENC; i++) if (d[i] || b) ui_splash_t = fm1_ms - UI_SPLASH_MS;
    if (sq_btn_down) {                                  /* SEQ on SEQUENCER: a press toggles REC, a hold clears */
        if (!(fm1_in.buttons >> BTN_SEQ & 1u) || rel >> BTN_SEQ & 1u) {
            sq_btn_down = 0;
            seq_toggle_rec(); ui_say(seq_rec ? "REC ON" : "REC OFF");
        } else if (fm1_ms - sq_btn_t >= 1000u) { sq_btn_down = 0; seq_clear(); if (seq_rec) seq_toggle_rec(); ui_say("PATTERN CLEARED"); }
    }
    {
        uint8_t was = pr_save_mode;
        if (ui_page == PG_SEQ && !was && d[ENC_PRESETS]) {   /* on SEQUENCER: PRESETS moves the cursor bar by bar */
            sq_browse(sgn(d[ENC_PRESETS]) * 16);
            ui_mark(E_TITLE); ui_mark(E_ROLL); ui_mark(E_METER); ui_mark(E_CARD0 + 3);
            d[ENC_PRESETS] = 0;
        }
        presets_poll(d[ENC_PRESETS], was ? d[ENC_KNOB1] : 0, b, rel);
        if (was || pr_save_mode) { ui_mark(E_FOOTER); return; }      /* the save mode owns the pass */
    }
    if (b >> BTN_HOME & 1u) ui_goto(ui_page == PG_PERF ? PG_PIANO : PG_PERF);    /* PERFORM <-> the main page */
    if (b >> BTN_EDIT & 1u) {                           /* CHORD; on it: chord mode on / off (0.9.3: was VOICE) */
        if (ui_page != PG_CHORD) ui_goto(PG_CHORD);
        else { chord_toggle(); ui_say(chord_on() ? "CHORDS ON" : "CHORDS OFF"); ui_changed(); ui_mark(E_CARDS); }
    }
    if (b >> BTN_ENV & 1u) ui_fx_button(PG_PHA, 3);   /* PHASER; on it: on / off (0.9.2: was DECAY / COMP) */
#if FR_OWN_HAL
    if (b & (1u << BTN_GLO))                            /* TEMPO -> SETUP -> MIDI (the plugin has no DISPLAY page to reach) */
        ui_goto(ui_page == PG_TEMPO ? PG_SETUP : ui_page == PG_SETUP ? PG_MIDI : PG_TEMPO);
#else
    if (b >> BTN_GLO & 1u)                                                        /* TEMPO -> SETUP -> MIDI -> DISPLAY */
        ui_goto(ui_page == PG_TEMPO ? PG_SETUP : ui_page == PG_SETUP ? PG_MIDI : ui_page == PG_MIDI ? PG_DISPLAY : PG_TEMPO);
#endif
    if (b >> BTN_LFO & 1u) ui_fx_button(PG_TREM, 0);
    if (b >> BTN_SEL & 1u) {                            /* DELAY; on it: on / off (0.9.2: was CHORUS); HOLD on / off on
                                                         * ARPEGGIO and, while the arpeggiator is on, on every page (0.9.3) */
        if (sel_is_hold()) { arp_hold_toggle(); ui_say(ARP_HOLD ? "HOLD ON" : "HOLD OFF"); ui_changed(); ui_mark(E_FOOTER); }
        else ui_fx_button(PG_DELAY, 2);
    }
    if (b >> BTN_FX & 1u) {                             /* bypass all effects: nothing else changes */
        fx_bypass = !fx_bypass;
        ui_say(fx_bypass ? "EFFECTS OFF" : "EFFECTS ON");
        ui_mark(E_HEADER);
    }
    if (b >> BTN_SEQ & 1u) {                            /* SEQUENCER (0.9.3: no CHORD page on the way, EDIT has it);
                                                         * on SEQUENCER: recording on / off */
        if (ui_page == PG_SEQ) { sq_btn_down = 1; sq_btn_t = fm1_ms; }   /* short: REC on / off; held 1 s: CLEAR */
        else ui_goto(PG_SEQ);
    }
    if (b >> BTN_ARP & 1u) {                            /* ARPEGGIO; on it: the arpeggiator on / off */
        if (ui_page != PG_ARP) ui_goto(PG_ARP);
        else { arp_toggle(); ui_say(arp_on() ? "ARP ON" : "ARP OFF"); ui_changed(); ui_mark(E_CARDS); }
    }
    if (b >> BTN_PLAY & 1u) {                           /* tap tempo; on SEQUENCER start / stop, but only while the
                                                         * arpeggiator is off (0.9.3: with it on, PLAY taps everywhere) */
        if (play_is_seq()) seq_toggle_play();
        else { uint16_t b0 = set.bpm10; tempo_tap(); if (set.bpm10 != b0) bpm_hand = set.bpm10; }   /* a tap that set it */
    }
    {                                                   /* OCT- / OCT+ step; the second pressed while the first is
                                                         * held: OCTAVE 0 (0.9.6, issue #15; both in one pass, as
                                                         * held at power-on: the steps as before) */
        uint32_t ob = 1u << BTN_OCT_DOWN | 1u << BTN_OCT_UP, on = b & ob;
        static int8_t oct_was;                          /* (the octave before the first of them went down: the USB
                                                         * hold below gives it back) */
        if (on && (fm1_in.buttons & ob) == on) oct_was = set.oct;   /* (the first of them pressed, or both at once) */
        if (on && on != ob && (fm1_in.buttons & ob) == ob) { set.oct = 0; ui_say("OCT 0"); ui_changed(); ui_mark(E_HEADER); }
        else {
            if (on >> BTN_OCT_DOWN & 1u && set.oct > -2) { set.oct--; ui_changed(); ui_mark(E_HEADER); }
            if (on >> BTN_OCT_UP & 1u && set.oct < 2) { set.oct++; ui_changed(); ui_mark(E_HEADER); }
        }
#if FR_USB_CARD
        {                                               /* both held 1 s: the USB port a host for a keyboard, or the
                                                         * computer's again (usb_host.c; not saved; SETUP's USB HOST
                                                         * card too). The octave stays as it was before the hold */
            static uint32_t t_both;
            static uint8_t fired;
            if ((fm1_in.buttons & ob) != ob) { t_both = 0; fired = 0; }
            else if (!t_both) t_both = fm1_ms | 1u;
            else if (!fired && fm1_ms - t_both >= 1000u) {
                fired = 1;
                uh_switch(!uh.want);
                if (set.oct != oct_was) { set.oct = oct_was; ui_changed(); ui_mark(E_HEADER); }
                ui_mark(E_CARDS);
            }
        }
#endif
    }

    if (d[ENC_SELECT]) {                                /* the pages: no wrap, so the ends are easy to find */
        int32_t p = clampi((int32_t)pg_pos(ui_page, ui_vp_ok()) + sgn(d[ENC_SELECT]), 0, (int32_t)pg_count() - 1);
        uint32_t vp, pg = pg_at((uint32_t)p, &vp);
        if (pg != ui_page || vp != ui_vp) ui_goto_v(pg, vp);   /* (VOICE n -> n + 1: a page of its own) */
    }
    if (d[ENC_ALGORITHM] && ui_page == PG_SEQ) {        /* on SEQUENCER: the cursor, step by step */
        if (seq_step_held()) {                          /* step recording, keys held: the step gets longer */
            char m[24];
            uint32_t k = 0;
            seq_step_stretch(d[ENC_ALGORITHM]);
            p_strcpy(m, "LENGTH ", 7); k = 7; p_fmt_int(m + k, (int32_t)st_len); while (m[k]) k++;
            p_strcpy(m + k, st_len == 1u ? " STEP" : " STEPS", 6);
            ui_say(m);
        } else sq_browse(d[ENC_ALGORITHM]);
        ui_mark(E_TITLE); ui_mark(E_ROLL); ui_mark(E_METER); ui_mark(E_CARD0 + 3);
    } else if (d[ENC_ALGORITHM]) {
        slot_turn(P_TYPE, sgn(d[ENC_ALGORITHM]));
        ui_say_big(N_TYPE_LONG[PV(P_TYPE)]);           /* the TYPE flash: large */
        ui_mark(E_CARDS);
    }
    for (k = 0; k < 4u; k++) {
        uint32_t s = slot_at(ui_page, k);
        if (!d[ENC_KNOB1 + k] || s == S_NONE) continue;
        slot_turn(s, ui_accel(k, s, d[ENC_KNOB1 + k]));
        if ((ui_page == PG_PERF || (ui_page == PG_PIANO && s == P_DRIVE)) && s < P_COUNT) perf_wake(s);
        if (ui_msg_t) { ui_msg_t = 0; ui_mark(E_FOOTER); }   /* an old message would contradict the card */
        if (ui_hot_card != k && ui_hot_card < 4u) ui_mark(E_CARD0 + ui_hot_card);
        ui_hot_card = (uint8_t)k; ui_hot_t = fm1_ms;
        ui_mark(E_CARD0 + k);
        if (s == P_DL_SW || s == P_CP_SW || s == S_TWKIND || s == P_TW_SYNC || s == P_CP_SYNC || s == P_DL_SYNC ||
            s == P_PH_SYNC || s == P_CMP_SW || s == P_LFO_SYNC || s == P_FL_TYPE || s == P_DRV_SW || s == P_RV_TYPE)
            ui_mark(E_CARDS);                           /* a switch or sync changes what the other cards show */
        if (s == P_RV_TYPE) ui_mark(E_FOOTER);          /* the hint: INFINITE's freeze */
    }
}

/* ---- LEDs, once per pass: the page's shortcut button is lit; LFO / SEL / ENV: that effect is on (SEL while it is
 * HOLD: HOLD), ARP: the arpeggiator, EDIT: chord mode, SEQ: the sequencer playing (blinking: recording) */
#if FR_OWN_HAL
FR_COLD static void ui_leds(uint32_t lit, uint32_t beat_on) { (void)lit; (void)beat_on; }   /* no LEDs in the plugin */
#else
FR_COLD static void ui_leds(uint32_t lit, uint32_t beat_on)
{
    static struct { uint32_t lit, glow, btn; uint8_t done; } was UI_OWN_SECTION(".bss.ui_leds");
    uint32_t k, btn = 0, glow = 0, all = 0x7FFFFFFu;
#define BTN(id, on) btn |= (on) ? 1u << (id) : 0u            /* the buttons' LEDs as a mask: set below, only on a change */
    BTN(BTN_LFO, PV(P_TW_SW) != 0);
    BTN(BTN_FX, !fx_bypass);
    BTN(BTN_SEL, sel_is_hold() ? ARP_HOLD : PV(P_DL_SW) != 0);       /* HOLD (ARPEGGIO, or the arp on) */
    BTN(BTN_ARP, arp_on());
    BTN(BTN_SEQ, seq_rec ? (fm1_ms & 256u) != 0 : seq_play);     /* playing; blinks: recording */
    BTN(BTN_HOME, ui_page == PG_PIANO || ui_page == PG_PERF);
    BTN(BTN_EDIT, chord_on());                                  /* chord mode (0.9.3) */
    BTN(BTN_ENV, PV(P_PH_SW) != 0);
    BTN(BTN_GLO, ui_page == PG_TEMPO || ui_page == PG_SETUP || ui_page == PG_MIDI || ui_page == PG_DISPLAY ||
        ui_page == PG_DISPLAY2);
    BTN(BTN_SAVE, pr_save_mode && (fm1_ms & 256u));
    BTN(BTN_PLAY, !set.play_off && (play_is_seq() ? seq_play && beat_on : beat_on));   /* PLAY LED OFF: dark */
    BTN(BTN_OCT_DOWN, set.oct < 0);
    BTN(BTN_OCT_UP, set.oct > 0);
    BTN(BTN_REC, rh_hold);
#if BOARD_SMK37
    btn = (btn & ~SMK_BTN_OWN) | smk_btn_leds;                 /* KNOB / FADER BANK, < >, NOTE REPEAT, SCALE, PARA
                                                                 * (frodhes_smk.h smk_leds) */
#endif
#undef BTN
    for (k = 0; k < 27u; k++) if (set.leds == 0u && scale_is_root(k)) glow |= 1u << k;   /* ROOTS: the landmarks' glow */
    if (set.leds == 4u)                                                     /* SCALE: the scale's keys in place of all */
        for (k = 0; k < 27u; k++) if (!scale_key_in(k)) all &= ~(1u << k);
    lit = set.leds == 4u ? (all ^ lit) & all : set.leds == 3u ? (all ^ lit) & 0x7FFFFFFu : set.leds != 1u ? lit : 0u;
                                                                            /* LEDS (DISPLAY): ALL every key lit, a played one
                                                                             * dark; SCALE the same over the scale's keys, the
                                                                             * others (out of the scale / silent) always dark;
                                                                             * ROOTS, PLAYED the played keys; OFF none */
    if (was.done && lit == was.lit && glow == was.glow && btn == was.btn) return;   /* as last pass: nothing to set (each
                                                                             * fm1_led_key walks the key map; then the tables) */
    was.done = 1; was.lit = lit; was.glow = glow; was.btn = btn;
    for (k = 0; k < FM1_NBTN; k++) fm1_led_key(k, btn >> k & 1u);      /* the buttons: LED ids 0 .. 13 (SMK: 17) */
    for (k = 0; k < 27u; k++) {
        fm1_led_key(KEY_LED(k), lit >> k & 1u);
        fm1_led_key_glow(KEY_LED(k), glow >> k & 1u);
    }
    fm1_led_build();                                                    /* (the scan ISR's tables) */
}
#endif
