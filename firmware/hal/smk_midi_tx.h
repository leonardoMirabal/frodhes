/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Mirabal */
/* SMK-37 TRS MIDI OUT (0.9.17, GitHub #65): UART1 transmit on PC7, 31250 baud, polled, no interrupt.
 * The pin and the routing are M. Geisler's finding (genkigenki, the SMK-37 port and the fm1-to-smk37 kit): UART1's
 * transmit line onto an output channel (IOMAP_CON3 bit 7 clear, [23:20] = 1) and PC7 an output with its input enabled,
 * as the stock firmware sets it; the jack is TRS type A: the same setup plays a synth from an SMK-37 Pro (a type A
 * cable) and an Elite in other firmwares (ChoralRoot, B3 ORGAN). PC7 is free on the SMK (the FM-1's LCD chip select; the SMK's is PC8). The clock and
 * the divider are the FM-1's MIDI IN's (fm1_uart.h): PLL48M, 48 MHz / 31250 / 4 - 1 = 383.
 *
 *   smk_midi_tx_init()      once, before TIMER5 starts (PORTC and IOMAP read-modify-write)
 *   smk_midi_tx_put(st, d1, d2)   main loop only: a three-byte message into the ring; when it is nearly full a note-on
 *                           is dropped, never a note-off (no stuck notes)
 *   smk_midi_tx_tick()      the 10 kHz timer: the next byte once the last one has gone (a byte takes 320 us)
 *   smk_midi_tx_on          0: nothing goes out (the MIDI page's TRS OUT) */
#pragma once
#include <stdint.h>
#include "fm1_cc.h"

#define SMK_TX_CON0   (*(volatile uint32_t *)0x12100u)
#define SMK_TX_CON1   (*(volatile uint32_t *)0x12104u)
#define SMK_TX_BAUD   (*(volatile uint32_t *)0x12108u)
#define SMK_TX_BUF    (*(volatile uint32_t *)0x1210Cu)
#define SMK_TX_CLK1   (*(volatile uint32_t *)0x10010u)   /* [11:10] UART clock: 1 = PLL48M */
#define SMK_TX_IOMAP3 (*(volatile uint32_t *)0x51028u)   /* UART1: bit 7 fixed pins; [23:20] its TX onto an output channel */
#define SMK_TX_PC_OUT (*(volatile uint32_t *)0x50080u)
#define SMK_TX_PC_DIR (*(volatile uint32_t *)0x50088u)
#define SMK_TX_PC_DIE (*(volatile uint32_t *)0x5008Cu)
#define SMK_TX_PC_PU  (*(volatile uint32_t *)0x50090u)
#define SMK_TX_PC_PD  (*(volatile uint32_t *)0x50094u)
#define SMK_TX_PC7    (1u << 7)
#define SMK_TX_SENT   0x8000u                             /* CON0: the byte has gone (TPND) */
#define SMK_TX_CLR    0x2000u                             /* CON0: clear it */
#define SMK_TX_RING   128u                                /* bytes, a power of two: 42 notes */
#define SMK_TX_OFFS   24u                                 /* bytes kept for note-offs (8): a note-on needs them free too */
#define SMK_TX_WAIT   20u                                 /* ticks (2 ms, six bytes' time): a byte not done by then is let go */

static volatile uint8_t smk_tx_ring[SMK_TX_RING];
static volatile uint8_t smk_tx_w, smk_tx_r;               /* the main loop writes smk_tx_w, the tick smk_tx_r */
static volatile uint8_t smk_midi_tx_on = 1;
static uint8_t smk_tx_busy;                               /* (the tick's: ticks a byte has been on its way, 0 = none) */

FM1_INLINE void smk_midi_tx_init(void)
{
    SMK_TX_CON0 = 0x3400u;                                /* off, every pending cleared */
    SMK_TX_CON1 = 0;
    SMK_TX_CLK1 = (SMK_TX_CLK1 & ~(3u << 10)) | (1u << 10);
    SMK_TX_IOMAP3 = (SMK_TX_IOMAP3 & ~(0x80u | 0xF00000u)) | 0x100000u;
    SMK_TX_PC_PU |= SMK_TX_PC7;
    SMK_TX_PC_PD |= SMK_TX_PC7;
    SMK_TX_PC_OUT &= ~SMK_TX_PC7;
    SMK_TX_PC_DIR &= ~SMK_TX_PC7;                         /* an output */
    SMK_TX_PC_DIE |= SMK_TX_PC7;
    SMK_TX_BAUD = 48000000u / 31250u / 4u - 1u;
    __asm__ volatile("csync" ::: "memory");
    SMK_TX_CON0 |= 1u;                                    /* enabled: transmit only, no interrupts */
    __asm__ volatile("csync" ::: "memory");
}

FM1_INLINE void smk_midi_tx_put(uint32_t st, uint32_t d1, uint32_t d2)
{
    uint32_t w = smk_tx_w, room = (smk_tx_r - w - 1u) & (SMK_TX_RING - 1u);
    if (!smk_midi_tx_on || room < ((st & 0xF0u) == 0x90u && d2 ? 3u + SMK_TX_OFFS : 3u)) return;
    smk_tx_ring[w] = (uint8_t)st;
    smk_tx_ring[(w + 1u) & (SMK_TX_RING - 1u)] = (uint8_t)(d1 & 0x7Fu);
    smk_tx_ring[(w + 2u) & (SMK_TX_RING - 1u)] = (uint8_t)(d2 & 0x7Fu);
    __asm__ volatile("csync" ::: "memory");               /* (the bytes before the index) */
    smk_tx_w = (uint8_t)((w + 3u) & (SMK_TX_RING - 1u));
}

FM1_INLINE void smk_midi_tx_tick(void)
{
    uint32_t r = smk_tx_r;
    if (smk_tx_busy) {
        if (!(SMK_TX_CON0 & SMK_TX_SENT) && ++smk_tx_busy < SMK_TX_WAIT) return;
        smk_tx_busy = 0;
    }
    if (r == smk_tx_w) return;
    SMK_TX_CON0 |= SMK_TX_CLR;
    SMK_TX_BUF = smk_tx_ring[r];                          /* (a word write, as the firmwares that play a synth with it) */
    __asm__ volatile("csync" ::: "memory");
    smk_tx_r = (uint8_t)((r + 1u) & (SMK_TX_RING - 1u));
    smk_tx_busy = 1;
}
