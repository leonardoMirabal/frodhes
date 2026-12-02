/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Mirabal */
/* MIDI out, the sending half (0.9.17, GitHub #65): what the player plays and moves goes out on USB-MIDI, and on the
 * SMK-37 also on its TRS MIDI OUT jack (hal/smk_midi_tx.h; the MIDI page's TRS OUT). frodhes.c includes this before
 * tempo.c (arp.c and notes.c send their notes through mo_send); midi_out.c, after the app, has the rest: the
 * controllers, the bend, the clock. Main loop only (and LCD_IDLE, which runs in the main loop's place).
 *
 *   mo_send(st, d1, d2)   a channel message, USB and the TRS jack (the notes: the keys, chord mode, the arpeggiator,
 *                         the sequencer). platform.c midi_send stays USB only: the developer CCs' replies (CC 4-6,
 *                         33-40, 97-118 ...) call it directly and never reach the jack
 *   mo_hold(1) .. mo_hold(0)   what changes in between is not the player's (a MIDI message in, a preset load): it is
 *                         not sent back out (nests)
 *   mo_act(cc)            a one-shot action of the panel that has a CC (the sequencer's CLEAR 43, UNDO 44): sent as
 *                         CC cc = 127 unless inside mo_hold
 * The plugin, the Move and the emulator have no MIDI out (their midi_send drops everything): none of this is built
 * there (MO_ON 0) */
#pragma once
#if !defined(DINGHY_WEB) && !FR_OWN_HAL
#define MO_ON 1
#else
#define MO_ON 0
#endif
#if MO_ON && BOARD_SMK37
#define MO_TRS 1                                /* the SMK-37's TRS MIDI OUT (hal/smk_midi_tx.h; tests/host.c) */
#else
#define MO_TRS 0
#endif

FR_COLD static void mo_send(uint32_t st, uint32_t d1, uint32_t d2)
{
    midi_send(st, d1, d2);
#if MO_TRS
    smk_midi_tx_put(st, d1, d2);
#endif
}
#if MO_ON
static void mo_hold(int on);
static void mo_act(uint32_t cc);
#else
FR_COLD static void mo_hold(int on) { (void)on; }
FR_COLD static void mo_act(uint32_t cc) { (void)cc; }
#endif
