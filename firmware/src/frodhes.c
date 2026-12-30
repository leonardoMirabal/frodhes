/* SPDX-License-Identifier: GPL-3.0-only */
/* Frodhes: an electric piano (a Rhodes-style tine piano physical model) for the M-VAVE FM-1. Built on Dinghy.
 *
 *   keys       play the piano at KEY VEL (SELECT), through the scale mode; the notes go out over USB-MIDI too
 *   panel      vintage-stage-keyboard style: TYPE DRIVE TREM/WAH CHO/PHA DLY REVERB VOLUME (ui.c), voicing pages, tempo, scales
 *   REC        the sustain pedal: hold it, or tap it to latch (tap again to let go)
 *   MASTER     the volume (platform.c)
 *   USB-MIDI   notes in (with velocity), the panel CC map, CC 64 sustain with half-pedal
 *
 * This file is the app: panel, MIDI, screen, settings. The sound is rhodes.c. Below both is platform.c
 * (Dinghy / SLOOP / Felucca): updates, the USB rescue, USB-MIDI, USB audio, keys, knobs, LEDs, screen, settings.
 * Rules of the road (no FPU, no libgcc): integers only, no float, no 64-bit division. docs/RULES.md.
 * tests/host.c runs this file on a computer: the screen as a PNG, the sound as a WAV. */
#define APP_NAME "FRODHES"
#define APP_OUT_SHIFT 8u   /* the codec at full scale: +6 dB on the jack over Dinghy's -6 dBFS ceiling (the look-ahead
                            * limiter keeps every sample under -2.7 dBFS, so it never clips; 0.8) */
#define APP_OUT_WRITTEN 1   /* app_audio writes every sample of out (fx_process's limiter, with "="): platform.c does not
                             * clear it first; the host build fills it with garbage instead (tests/host.c) */
/* FR_RAM: an audio hot loop that runs from RAM (.ram_text, copied there at boot as the flash driver is), not from XIP
 * flash through its cache (0.9.5 cpu-trim). Leaf functions only (build.py: no calls in .ram_text); the same code */
#if defined(DINGHY_HOST) || defined(DINGHY_WEB)
#define FR_RAM
#define FR_FAR(fn) fn
#else
#if defined(FR_C1) && FR_C1
#define FR_RAM                  /* two cores: core 0's hot loops run from flash too (with both cores busy, code read from
                                 * RAM glitches on this chip: single high-bit flips, the stored code intact; the 0.9.10
                                 * RC soak's core-0 faults in rh_hd_step). tools/build.py --c1 checks .ram_text */
#else
#define FR_RAM __attribute__((section(".ram_text.fr")))
#endif
#include "fm1_keep.h"   /* hal/: the empty asm */
/* XIP (0x02xxxxxx) -> RAM (0x01C0xxxx) is beyond the 23-bit call range (as fm1_flash.h FL_FAR): an FR_RAM function is
 * called through its address in a register the compiler cannot fold back (one instruction more a call) */
#define FR_FAR(fn) (__extension__({ __typeof__(&fn) p_ = &fn; HAL_KEEP_REG(p_); p_; }))
#endif
/* FR_RAM2 (0.9.12): more audio hot loops in RAM on the one-core FM-1 image (tools/build.py sets FR_RAM2_ON and gives
 * .ram_text RAMTEXT up to 0x01C07F00, the room the two-core image uses for .ramx; crt0's boot status words stay at
 * 0x01C07F00). The audio's code read from flash had outgrown the 32 KB flash cache (8 ways of 4 KB, ~0.7 us a line
 * missed): code added anywhere moved the rest and cost the worst block 40-90 us. The same C at another address: the
 * same integers (a helper a RAM function calls is always_inline where flash inlined it anyway, or called through
 * FR_FAR2). FR_FAR2: a call between flash and an FR_RAM2 function. Everywhere else (the two-core image, the SMK-37,
 * the host) both are as before: flash, a direct call */
#if defined(FR_RAM2_ON) && !defined(DINGHY_HOST) && !defined(DINGHY_WEB) && !(defined(FR_C1) && FR_C1)
#define FR_RAM2 __attribute__((section(".ram_text.fr2")))
#define FR_FAR2(fn) FR_FAR(fn)
#else
#define FR_RAM2
#define FR_FAR2(fn) fn
#endif
/* FR_C1 (a build switch, off by default: ./build.sh with APP_DEFS=-DFR_C1=1, tools/build.py --c1): two cores. Core 0
 * renders the voices (14 by default, FR_VOICES), core 1 the whole effects chain and the master stage (fx_process, the
 * full-rate REVERB TYPEs, FR_REV_HQ), the block in C1_SUB chunks (app_audio below): core 1 runs chunk j - 1's effects
 * while core 0 renders chunk j's voices, so no latency over one core; no voice ever on core 1 (core 1 faulted in the
 * voice loops while core 0 multiplied, 2026-11-01). Every
 * function core 1 reaches runs from flash (FX_RAM empty): the two cores never fetch code from RAM at once. Core 1 refuses a job it read wrong (core 0 renders it, core 1 stays on); a late job, refusals too often or
 * a fault of core 1 hold it for good: one core from then on, at FR_C1_NV1 voices (the effects from flash, the shedder
 * as the last guard). hal/fm1_core1.h (the FM-1), c1_host.h (the host's twin), app_audio below. The FM-1 firmware and
 * the host and the web emulator (web/build.sh, since 2026-11-15: the FM-1's sound, 14 voices; c1_host.h runs core 1's
 * job on the page's thread) only: not the SMK-37, not the Move. */
#ifndef FR_OWN
#define FR_OWN 0                                /* the plugin's own-code build switch (plugin/cmake/slots.cmake): DRIVE TYPE 1 is drv_own1.c there */
#endif
#if FR_OWN && defined(DINGHY_PLUGIN)
#define FR_OWN_HAL 1
#else
#define FR_OWN_HAL 0
#endif
#ifndef FR_C1
#define FR_C1 0
#endif
#if FR_C1
#if defined(FR_HQ)
#error "FR_C1: the FM-1 and SMK-37 firmware and their host builds, not FR_HQ"
#endif
#ifndef FR_VOICES
#define FR_VOICES 14u
#endif
#ifndef FR_REV_HQ
#define FR_REV_HQ 1
#endif
#ifndef FR_C1_NV1
#define FR_C1_NV1 10u                           /* the voices a strike may take once core 1 is held (one core) */
#endif
#ifndef FR_C1_FX_US
#define FR_C1_FX_US 40u                         /* core 0's share of the effects while core 1 runs them (the hand-off,
                                                 * the side's copy): the bar engine's cost model (bars.c FX_COST_C0) */
#endif
#define FX_RAM                                  /* the effects from flash (XIP): core 1 runs them */
#define FX_PROC_ATTR static __attribute__((noinline))
#define RH_NA c1_nv
#define BAR_NA c1_nv
#define FX_COST_C0() (c1_nv > FR_C1_NV1 ? FR_C1_FX_US : fx_cost_us())
#include <stdint.h>
static uint32_t c1_nv = FR_VOICES;              /* the voices a strike may take: FR_VOICES with core 1 live */
static uint8_t c1_off_shown;                    /* (main loop: the footer told core 1 is held, ui.c) */
#if defined(DINGHY_HOST)
#define FX_XFD_SEC
#include "c1_host.h"
#else
#define FX_XFD_SEC __attribute__((section(".noinit.fx")))   /* fx.c xf_d (2 KB of scratch, written before it is read):
                                                 * the pool's room for the full-rate REVERB TYPEs */
#include "fm1_core1.h"
/* .ramx (tools/build.py --c1): RAMTEXT's room past .ram_text, NOLOAD; zeroed here, before core 1 starts and before
 * the audio (as .bss would be). Core 0's data only: rhodes.c rh_cc (14 KB, the note-on cache: the main loop fills it,
 * the ISR reads it) and seq.c sq_ev (3.5 KB, the pattern); no core 1 job touches .ramx */
#define RH_CC_SEC ".ramx.rh_cc"
#define BAR_CC_SEC ".ramx.bar_cc"                  /* (bars.c: the strike coefficient cache, 5.5 KB) */
#define SQ_EV_SEC __attribute__((section(".ramx.sq_ev")))
/* the main loop's cold buffers to .ramx too, so the pool has room for both pickup tables in RAM (rhodes.c): the user
 * presets (presets.c, 1.5 KB), the store's record buffer (set_store.c, 1.8 KB) and the text's Huffman tables
 * (aatext.c, 1 KB); core 1's small pool buffers (fx.c cho_buf, wd_buf, dly_m) go to .bss in their place */
#define PR_USER_SEC __attribute__((section(".ramx.pr_user")))
#define SET_SS_BSS __attribute__((section(".ramx.ss_save")))
#define AA_HC_SEC __attribute__((section(".ramx.aa_hc")))
#define FX_C1_BSS                                  /* (fx.c: .bss, not the pool) */
#if BOARD_SMK37
/* the SMK-37's two-core build: its main loop's larger .bss (the panel, the pads, the trims) passed RAM by 1.9 KB with
 * the low / mid-register sound (2026-12-28); two more main-loop buffers to .ramx (2 KB of the 2 KB left there): the
 * engine's waiting queue (notes.c engq) and the sequencer's recording state (seq.c rec_*) */
#define ENGQ_SEC __attribute__((section(".ramx.engq")))
#define SQ_REC_SEC __attribute__((section(".ramx.sq_rec")))
#endif
static void fr_ramx_clear(void)
{
    extern uint32_t _ramx_start[], _ramx_end[];
    uint32_t *d;
    for (d = _ramx_start; d < _ramx_end; d++) *d = 0;
}
extern void (*const fx_tab_ram_p)(void);      /* (fx.c fx_tab_ram: core 1's hottest tables to RAM, before the audio
                                                 * starts; through a pointer defined at the file's end, so the compiler
                                                 * emits the tables where it did, after the code that reads them: .rodata's
                                                 * order and addresses as they were) */
#define APP_EARLY() (fr_ramx_clear(), fx_tab_ram_p(), (void)fr_c1_boot())
#endif
#else
#define FX_RAM FR_RAM
#endif
/* FR_CHUNK: the block in chunks of 32 frames (engine.c eng_begin / eng_chunk / eng_end, fx.c fx_process's [fxc_o,
 * fxc_e)), the whole block's integers: FR_C1's machinery, on its own for one core (the Move, the plugin: FR_LAT_HALF
 * below 256 renders a block over several calls). The full-rate REVERB TYPEs only (FR_REV_HQ) */
#ifndef FR_CHUNK
#define FR_CHUNK FR_C1
#endif
#if FR_C1 && !FR_CHUNK
#error "FR_C1: the chunks (FR_CHUNK 1)"
#endif
/* FR_LAT_HALF (a build switch, latency study: APP_DEFS="-DFR_C1=1 -DFR_LAT_HALF=128"): the I2S half buffer (the ISR's
 * period and the output's buffering) in frames, 256 by default. Below 256 the app keeps its 256-frame block (every
 * once-a-block decision, ramp, counter and LFO as before) and renders it over 256 / FR_LAT_HALF interrupts, chunk by
 * chunk through FR_C1's chunk machinery (eng_begin / eng_chunk / eng_end, fx_process's [fxc_o, fxc_e)): the output is
 * the 256-frame build's integers, its frames out one half buffer sooner (5.8 -> 2.9 ms at 128). FR_LAT_EV 1: a note-on
 * that finds a free voice starts at the next interrupt instead of the next 256-frame block (app_audio_lat) */
/* FR_C1_LAT (tools/build.py --c1, 0.9.11): the two-core package's latency settings, each overridable: 128-frame
 * interrupts, note starts at the next interrupt, core 1's tail of 64 frames (2 chunks: core 0 never waits for the
 * block's first chunk's heavier effects, which made the first interrupt the worst one). MIDI -> audio about 6 ms
 * shorter than the 256-frame build; the same integers, the notes' starts on the interrupt grid (tests/py/test_latency.py) */
#if defined(FR_C1_LAT) && FR_C1_LAT
#if !FR_C1
#error "FR_C1_LAT: the two-core build only"
#endif
#ifndef FR_LAT_HALF
#define FR_LAT_HALF 128u
#endif
#ifndef FR_LAT_EV
#define FR_LAT_EV 1
#endif
#ifndef FR_LAT_TAIL
#define FR_LAT_TAIL 64u
#endif
#ifndef C1_LAT_WHOLE
#define C1_LAT_WHOLE 3                          /* (below: core 1's ranges in the block's second interrupt whole) */
#endif
#ifndef C1_PRE_C0
#define C1_PRE_C0 1                             /* (fx.c: the fronts chunk by chunk; core 0 takes the tail's first
                                                 * while it waits for core 1: app_audio lat_wait_help) */
#endif
#endif
#ifndef FR_LAT_HALF
#define FR_LAT_HALF 256u
#endif
#define FR_LAT (FR_LAT_HALF != 256u)
#if FR_LAT
#if !FR_CHUNK
#error "FR_LAT_HALF: the chunks only (FR_C1, or FR_CHUNK 1)"
#endif
_Static_assert(FR_LAT_HALF == 128u || FR_LAT_HALF == 64u || FR_LAT_HALF == 32u, "FR_LAT_HALF: 128, 64 or 32 frames");
#define HALF_FRAMES FR_LAT_HALF
#ifndef FR_LAT_EV
#define FR_LAT_EV 0
#endif
#ifndef FR_LAT_TAIL
#define FR_LAT_TAIL 0u                          /* 32, 64: each interrupt sends its frames that late (app_audio) */
#endif
_Static_assert(FR_LAT_TAIL == 0u || ((FR_LAT_TAIL & 31u) == 0u && FR_LAT_TAIL < FR_LAT_HALF), "FR_LAT_TAIL: 0, or whole chunks under FR_LAT_HALF");
#if FR_LAT_TAIL && !FR_C1
#error "FR_LAT_TAIL: two cores only (core 1 runs the tail)"
#endif
/* the bar engine's note starts (bars.c bar_init: 16 coefficient sets each, ~170 us on the FM-1, estimated from
 * hil_cpu) all fall in a block's first interrupt (eng_begin): at most BAR_NA x FR_LAT_HALF / 256 a block (7 of 14 at
 * 128: the 256-frame build's starts per frame), the rest the next block, in order, as the starts past BAR_NA always
 * did (a burst of more bar notes than that: 5.8 ms more per 7; the PC + 26-note burst, hil_cpu --worst: 14 starts in
 * one interrupt, 3260 us of 2902) */
#ifndef BAR_START_MAX
#if FR_LAT_EV && FR_LAT_HALF == 128u
#define BAR_START_MAX 5u                        /* per interrupt (bars.c bar_mid): a 10-note chord still starts within
                                                 * 2.9 ms (5 + 5); the PC + burst's bar inits (VIBES HELD, the steals'
                                                 * notes in the block's last interrupt) 2 fewer than at 7 */
#else
#define BAR_START_MAX (BAR_NA * FR_LAT_HALF / 256u)   /* (with FR_LAT_EV: per interrupt, bars.c bar_mid) */
#endif
#endif
#ifndef RH_START_MAX
#if FR_LAT_EV && FR_LAT_HALF == 128u
#define RH_START_MAX 5u                         /* per interrupt, as BAR_START_MAX: a 10-note chord starts within 2.9 ms
                                                 * (5 + 5); at 7 the two-core storm (hil_c1_soak row 277: PC bursts,
                                                 * HALL switch) peaked at 2416-2460 us whole ISR of 2400, at 5 2376 */
#else
#define RH_START_MAX (RH_NA * FR_LAT_HALF / 256u)   /* the Rhodes' the same (rh_init), per interrupt: with
                                                 * FR_LAT_EV the rest start at the block's next interrupt on free voices */
#endif
#endif
#if FR_LAT_TAIL && !defined(DINGHY_HOST)
/* the tail runs on core 1 after the interrupt, under the main loop: a flash slice (the flash off, the interrupts off)
 * waits for it to end, as the jobs run XIP code (fm1_core1.h: the flash goes off never under a job). Then the USB
 * audio's moment as before (platform.c, usb.c uac_slice_ok) */
static int lat_fl_ok(void);
#define FL_SLICE_OK() lat_fl_ok()
#endif
#if FR_LAT_TAIL
/* every moment the flash leaves XIP (fm1_flash.h's RAM functions: a slice, a read, the JEDEC id; platform.c
 * st_read), the interrupts already off: the tail done first, without a time limit but core 1's own (a job not done
 * in 3 ms: core 1 held for good, as a late job). FL_SLICE_OK's wait gives up after 1 ms and only picks the moment;
 * this one is the guarantee (an install's flash reads, the pattern's, a preset's: the flash went off under the
 * tail, the FM-1 hung, 2026-11-09). The host: the twin runs the tail here, tests/host.c's flash calls check it */
static void lat_xip_wait(void);
#define FL_XIP_OFF_WAIT() lat_xip_wait()
#ifdef DINGHY_HOST
static uint32_t lat_h_xip_waits;
#endif
#endif
#endif
#ifndef FR_LCD_IDLE
#define FR_LCD_IDLE 1                           /* the notes (the keys, MIDI) read while the screen's DMA sends a strip
                                                 * (lcd.c LCD_IDLE, Dinghy's: docs/API.md; 0: they wait for the strip) */
#endif
#if FR_LCD_IDLE
static void app_idle(void);
#define LCD_IDLE app_idle
#endif
#include "fr_cold.h"     /* FR_COLD: the cold code built for flash, not speed */
/* FX_C1_SZ: the two-core firmware's core-1 effects functions whose code clang's minsize makes smaller (-Oz for that
 * function; the same integers: it changes the instructions, not the arithmetic). Core 1 reads every effect's code
 * from flash on each of its passes over a block (~5) through the 32 KB cache the two cores share, and the chain's
 * code is about as large as the cache: each line missed costs ~0.7 us, so its code size is its time. 786 B less
 * (fx_filter, eq_coef, fx_eq, fx_process, rev_plate_run, fx_trem_x, dly_clear_step, xf_pre_c, fx_drive_types,
 * rev_begin; the others compile the same either way): core 1's work in hil_c1_soak row 277 4382..4400 -> 4245..4266
 * us median, the whole ISR 2252..2260 -> 2180..2192 (2026-12-03, 2 runs against 3). Never on core 0's code (its
 * layout stays as measured); empty on every other build. Before "static", as FR_COLD */
#if FR_C1 && defined(__PI32V2__) && !defined(DINGHY_HOST)
#define FX_C1_SZ __attribute__((minsize))
#else
#define FX_C1_SZ
#endif
#include "frodhes_store.h"   /* the flash Frodhes writes, per board, and its allow-list APP_FL_RANGE (store.h) */
#if FR_OWN_HAL
#include "../../plugin/src/own_touch.h"   /* the plugin's own-code build: its own TOUCH names, no FM-1 key path */
#else
#include "keyvel.h"     /* key velocity's interfaces: first, so the scan tick (platform.c) can reach its hooks */
#endif
#if FR_C1 && !defined(DINGHY_HOST)
static int fr_wd_c1_ok(uint32_t now)            /* the watchdog (platform.c wd_poll): core 1's jobs move while it is on */
{
    static uint32_t j, t;
    if (c1.st != C1_ON || c1.jobs != j) { j = c1.jobs; t = now; return 1; }
    return now - t < 3000000u * FM1_TICKS_PER_US;
}
#define APP_WD_OK(now) fr_wd_c1_ok(now)
#ifndef FR_TAIL_EARLY
#define FR_TAIL_EARLY 1                         /* the ISR tail's pieces while core 0 waits for core 1 (app_audio) */
#endif
#define APP_TAIL_EARLY FR_TAIL_EARLY
#endif
#ifndef FR_USB_HOST
#define FR_USB_HOST 0                           /* 1: the USB-C port can be the host of a USB-MIDI keyboard (usb_host.c;
                                                 * OCT- + OCT+ held 1 s). tools/build.py sets it for the FM-1's
                                                 * two-core build (FR_USB_HOST=0 ./build.sh --c1: without) */
#endif
#if FR_USB_HOST && (defined(DINGHY_HOST) || FR_OWN_HAL || BOARD_SMK37)
#undef FR_USB_HOST
#define FR_USB_HOST 0                           /* (the FM-1's own USB port only) */
#endif
#if FR_USB_HOST
static void uh_poll(void);
static volatile uint8_t uh_out_on;              /* the hosted device takes MIDI out (usb_host.c) */
#define USB_HOST_POLL() uh_poll()               /* (usb.c usb_poll, TIMER5, while the port is not the computer's) */
#define USB_OUT_OPEN() (usb.config || uh_out_on)   /* (usb.c midi_out_event: the out ring fills for it too) */
#endif
#if FR_OWN_HAL
#include "../../plugin/src/own_hal.c"       /* the plugin's own-code build: its own hardware layer */
#else
#include "platform.c"
#endif
#if FR_USB_HOST
#include "usb_host.c"
#define FR_USB_CARD 1                           /* SETUP's USB HOST card (ui.c) */
#elif defined(DINGHY_HOST) && !defined(DINGHY_PLUGIN) && !FR_OWN_HAL && !BOARD_SMK37
#define FR_USB_CARD 1                           /* the host build and the emulator show the FM-1's USB HOST card and
                                                 * the OCT- + OCT+ hold, with no port behind them (tests, screenshots) */
static struct { uint8_t want; } uh;
static void uh_switch(uint32_t on) { uh.want = on != 0; }
#else
#define FR_USB_CARD 0
#endif
#if defined(DINGHY_HOST) && !defined(HOST_FL_CHECK)
/* (the web build: no flash log; a place the firmware's allow-list refuses fails as on the device) */
FR_COLD static int host_fl_check(const char *what, uint32_t at, uint32_t n) { (void)what; return FL_GUARD(at, n) ? 0 : -1; }
#endif
#if BOARD_SMK37
/* the SMK-37's versions of the FM-1 HAL's names ui.c uses (smk_input.h has none of them): no TRS input (the MIDI page's
 * TRS card is TRS OUT, set.trs_off: the notes to the TRS MIDI OUT jack); DISPLAY BRIGHTNESS as the FM-1's lit duties /16, [0] the keys' (the SMK: the pads' colours,
 * frodhes_smk.h smk_leds), [1] the buttons'; fm1_led_build sets the button LEDs' brightness in the HAL (smk_led_dark:
 * the multiplexed LEDs can be lit fully, half or a quarter of the time without a visible flicker) */
#ifdef DINGHY_WEB
static volatile uint8_t uart_midi_on;           /* (the MIDI page's TRS OUT; no jack here) */
#else
#define uart_midi_on smk_midi_tx_on             /* the MIDI page's TRS OUT (0.9.17: hal/smk_midi_tx.h; tests/host.c) */
#endif
static uint8_t fm1_led_duty[2] = {16u, 16u};
FR_COLD static void fm1_led_group_ids(uint32_t id0, uint32_t id1) { (void)id0; (void)id1; }   /* (no key LEDs) */
FR_COLD static void fm1_led_build(void) { smk_led_dark = fm1_led_duty[1] >= 10u ? 0u : fm1_led_duty[1] >= 5u ? 2u : 6u; }
static uint32_t smk_btn_leds;                   /* the SMK's own buttons' LEDs (KNOB / FADER BANK, < >: smk_leds), as
                                                 * ui_leds' mask of button ids */
#define SMK_BTN_OWN (1u << BTN_LFO | 1u << BTN_SEL | 1u << BTN_ENV)   /* NOTE REPEAT, SCALE, PARA: the SMK's own
                                                 * meaning (frodhes_smk.h smk_buttons, 0.9.17), not the FM-1's */
#endif
#if defined(RH_PROF_STAGES) && !defined(DINGHY_HOST)
/* developer build only (APP_DEFS=-DRH_PROF_STAGES ./build.sh; never shipped): where the audio block's time goes.
 * PROF_STAMP(i) charges the 24 MHz ticks since the previous stamp to stage i (its maximum since the last CC 116
 * query); app_audio stamps 1 after the engine and 15 at the end, fx_process may stamp 2..14 between its stages.
 * tools/hil_cpu.py --stages reads them (CC 116 replies also CC 97 = stage, CC 98 / 99 = us MSB / LSB). */
#if FR_C1 && defined(C1_PROF)
/* and the two cores' timeline (APP_DEFS="-DRH_PROF_STAGES -DC1_PROF" ./build.sh --c1): C1PF(i, ticks) keeps item i's
 * maximum, written by either core (a lost maximum at the query's reset is fine here). Since the block's start: 16
 * core 0's voices done (the last chunk's, eng_end); 17 core 0's voice time in a block (the waits out); 18 core 1's block-start job (c1_pre_job); 19 its last wait,
 * 20 the waits before it summed; 21 core 0's wait with the tail's pieces (C1_STREAM, APP_TAIL_EARLY: before item 19's,
 * which then is only the rest), 22 core 1's last frame done (C1_STREAM, since the block's start); 23 the last chunk's effects, 24 the first's, 25 a middle one's; each stage's time in a
 * block (its chunks summed): 26 COMP, 27 EQ, 28 DRIVE, 29 FILTER, 30 TREM / WAH, 31 SPREAD + PHASER, 32 the delay
 * (chorus too), 33 the reverb, 34 fx_out; 35-43 the same stages in the first chunk alone; 44 (C1_PRE_C0) the chunks
 * whose front core 0 ran in a block (a count, not us); 45 core 0's eng_begin (the block's note starts, before its
 * first chunk). 46-51 one block's own values, not maxima: the block whose app_audio ended latest since the block's
 * start (46, that end) and in it 47 core 0's voices done @, 48 core 0's voice time, 49 its eng_begin, 50 core 1's last
 * frame done @, 51 the blocks since the last Program Change (presets.c preset_load; a count, not us) */
#define PROF_NST 74u                            /* (+ 52-55, FR_LAT_TAIL: core 1's ranges per block: 52 the tail's
                                                 * summed, 53 the others' summed, 54 the calls (a count x 24), 55
                                                 * fx_pre_c; 56-65 FR_LAT_TAIL + C1_PRE_C0, core 0's wait at an
                                                 * interrupt's end (lat_wait_help): 56 the most it noticed core 1's
                                                 * frames sent late (in a front of its own), 57 its wait, 58 its fronts;
                                                 * the interrupt with the longest whole since the last read: 59 that
                                                 * whole, 60 its voices done @, 61 its wait, 62 its late notice, 63 its
                                                 * fronts, 64 its wait for the last tail (lat_head), 65 which (24: the
                                                 * block's first, 48 its second)) */
static volatile uint32_t lat_pf_sent;
/* (66-73: the block's first interrupt with the longest whole: core 1's last tail done @ (0: before the block's start),
 * chunk 0 ready @, core 1 on it @, done @, chunk 1 ready @, frames sent done @, chunk 1's front on core 0 (24), the
 * whole) */
static volatile uint32_t lat_pf_tle, lat_pf_c0s, lat_pf_c0e, lat_pf_c1e;
static uint32_t lat_pf_r32, lat_pf_r64, lat_pf_tk;               /* core 1: its frames sent done, at (c1_stream_step) */
static uint32_t lat_pf_w, lat_pf_ov, lat_pf_fr, lat_pf_hw, lat_pf_vd;   /* core 0: this interrupt's (items 56-58, 64) */
static volatile uint32_t c1_pf_t0;
static volatile uint32_t c1_pf_d22;                 /* core 1: this block's item 22 (the snapshot's 50) */
static volatile uint8_t c1_pf_pc;                   /* the main loop: a Program Change was loaded (preset_load) */
#define C1PF_ON 1
#define C1PF(i, d) do { uint32_t d2_ = (d); if (d2_ > prof_st_max[i]) prof_st_max[i] = d2_; } while (0)
#else
#define PROF_NST 16u
#endif
static uint32_t prof_st_t __attribute__((section(".bss.prof_t")));     /* own sections: out of the global merge */
static volatile uint32_t prof_st_max[PROF_NST] __attribute__((section(".bss.prof_st")));     /* (engine.c eq) */
#define PROF_STAMP(i) do { uint32_t t_ = fm1_ticks(), d_ = t_ - prof_st_t; prof_st_t = t_; \
                           if (d_ > prof_st_max[i]) prof_st_max[i] = d_; } while (0)
#else
#define PROF_STAMP(i) ((void)0)
#endif
#ifndef C1PF
#define C1PF(i, d) ((void)0)
#endif
#include "engine.c"     /* the voice engines: rhodes.c (the Rhodes), bars.c (VIBES + MARIMBA), and the dispatcher */
#include "fx.c"
#include "rev_types.c"  /* the REVERB's TYPEs: the framework (fx.c's fx_reverb), rev_plate.c, rev_inf.c */
#include "params.c"
#if !FR_OWN_HAL
#include "keyvel.c"     /* the FM-1 keys' velocity (TOUCH, keyvel.h) */
#endif
#if KV_FM1KA
#include "fm1_keyadc.h" /* and its part of the scan tick (the hooks keyvel.h maps) */
#endif
/* external MIDI velocity through TOUCH and KEY VEL, and back to a strength for MIDI out (notes.c's header) */
#if defined(DINGHY_PLUGIN) || defined(DINGHY_MOVE)
#define vel_in(v) (v)
#define vel_out(v) (v)
#else
static uint32_t fr_ext_vel(uint32_t v);         /* (below): an external velocity 1..127, even in loudness */
FR_COLD static uint32_t vel_in(uint32_t v) { return kvm.ext_raw ? v : fr_ext_vel(v); }
FR_COLD static uint32_t vel_out(uint32_t v)     /* a note's velocity -> the strength sent: the least that plays it */
{
    uint32_t a = 1u, b = 127u;
    if (kvm.ext_raw) return v;
    while (a < b) { uint32_t m = (a + b) >> 1; if (fr_ext_vel(m) >= v) b = m; else a = m + 1u; }
    return a;
}
#ifdef DINGHY_HOST
static void host_ext_raw(int on) { kvm.ext_raw = (uint8_t)on; }   /* tests/host.c */
#endif
#endif
#include "midi_out.h"   /* MIDI out: mo_send (the notes: USB, and the SMK-37's TRS jack); the rest in midi_out.c */
#include "tempo.c"
#include "arp.c"
#include "notes.c"
/* Flash writes and the USB audio: an erase used to hold the interrupts off ~24 ms (no USB audio packet went out, and
 * macOS then handed a recording ~250 ms of stale input, 2026-10-18), so the automatic saves waited while a computer
 * read the USB audio. Now the HAL splits every erase and page program into slices of <= ~0.3 ms with the interrupts
 * off, the flash suspended between them while the ISRs run (fm1_flash.h fl_split_op), and the saves go as they do
 * without a stream: the settings 2 s after the last change once silent, the pattern 1.5 s after. */
#if !defined(DINGHY_HOST)
/* the CC 116 query's second half (main loop): the whole audio ISR and the USB audio stream's health since the last
 * query. CC 108 / 107 = the longest whole ISR (us / 4, MSB / LSB: entry .. the I2S ack, the USB tap and the 48 kHz
 * resampler included), CC 110 / 109 = the longest tail after app_audio (us / 4). Then one CC 100 = id, CC 101 / 102
 * = value (MSB / LSB, 14 bits, saturated) per item: 1 underrun packets (the ring ran dry: a repeated frame),
 * 2 missed (an IN token found no packet), 3 overruns (a block dropped: the ring full), 4 / 5 packets one frame
 * longer / shorter (the rate adaptation), 6 / 7 the lowest / highest fill at a render's start (frames), 8 the
 * lowest fill just before a block is tapped in (the true low point; 16383 = no stream), 9 / 10 the shortest /
 * longest spacing of the audio ISR's entries (us; 5805 nominal), 11 stalls, 12 the stream: 1 alt set + 2 flowing
 * + 4 at 48 kHz + 8 primed, 21 EP4 polls whose SIE access timed out (0.9.7: taken as still queued), 17 the
 * longest stretch a flash write held the interrupts off (us, fm1_flash.h; 0 = no write), and (not in an FM1_PROF_TICK build: the MIDI out ring holds 64) 18 the SR2 suspend bits the part set
 * (0x80 / 0x04; 0 = none), 19 the longest erase's own time (x 10 us, the part busy: the slices summed), 20 the longest
 * the main loop was held by a flash write (x 10 us: a preset's or the pattern's erase or page program from start to
 * end; the settings' auto save one slice, fm1_flash.h fl_op_poll, the ISRs meanwhile included). The counters are deltas since the last query; the ranges restart at each query. */
FR_COLD static void usb_health_send(uint32_t id, uint32_t v)
{
    if (v > 16383u) v = 16383u;
    midi_send(0xB0, 100, id); midi_send(0xB0, 101, v >> 7); midi_send(0xB0, 102, v & 127u);
}
FR_COLD static void usb_health_reply(void)
{
    static uint32_t seen[7] __attribute__((section(".bss.usb_seen")));   /* own section: out of the global merge */
    uint32_t now[7], i, v;
    now[0] = uac.underruns; now[1] = uac.missed; now[2] = uac.overruns;
    now[3] = uac.adj_up; now[4] = uac.adj_down; now[5] = uac.stalls;
    now[6] = uac.sie_to;
    v = isr_st.max_us >> 2; if (v > 16383u) v = 16383u;
    midi_send(0xB0, 108, v >> 7); midi_send(0xB0, 107, v & 127u);
    v = isr_st.tail_us >> 2; if (v > 16383u) v = 16383u;
    midi_send(0xB0, 110, v >> 7); midi_send(0xB0, 109, v & 127u);
#ifndef RH_PROF_STAGES                                 /* (a stage build answers its stages instead: the MIDI
                                                        * out ring holds 64 messages) */
    for (i = 0; i < 5u; i++)
#if FELUCCA_UAC_LOCK == 1
        if (i != 3u && i != 4u)                        /* (locked: no packet is ever a frame longer or shorter; 4 and 5
                                                        * left out, 6 messages: the reply stays well inside the MIDI out
                                                        * ring's 64, tests/py/test_usb_health_reply.py) */
#endif
        usb_health_send(i + 1u, now[i] - seen[i]);
    usb_health_send(6, uac.fill_lo == 0xFFFFFFFFu ? 16383u : uac.fill_lo);
    usb_health_send(7, uac.fill_hi);
    usb_health_send(8, isr_st.fill_low ? isr_st.fill_low - 1u : 16383u);
    usb_health_send(9, isr_st.per_min);
    usb_health_send(10, isr_st.per_max);
    usb_health_send(11, now[5] - seen[5]);
    usb_health_send(21, now[6] - seen[6]);
    usb_health_send(12, (uint32_t)(uac.alt != 0) | (uint32_t)(uac.flowing != 0) << 1 | (uint32_t)(uac.r48 != 0) << 2 |
                        (uint32_t)(uac.go != 0) << 3);
    usb_health_send(17, fl_off_max_us);
#ifndef FM1_PROF_TICK
    usb_health_send(18, fl_sus_seen);
    usb_health_send(19, fl_erase_max_us / 10u);
    usb_health_send(20, fl_wall_max_us / 10u);
#endif
#endif
#ifdef FM1_PROF_TICK
    tick_prof_reply();                                 /* (developer build: the timer tick's time, platform.c) */
#endif
    for (i = 0; i < 7u; i++)
        seen[i] = now[i];
    /* the ranges restart (single stores: an ISR between the read and the store only loses that one sample) */
    uac.fill_lo = 0xFFFFFFFFu; uac.fill_hi = 0;
    isr_st.max_us = isr_st.tail_us = isr_st.per_min = isr_st.per_max = isr_st.fill_low = 0;
    fl_off_max_us = fl_erase_max_us = fl_wall_max_us = 0;
    fl_sus_seen = 0;
}
#endif
#if !defined(DINGHY_HOST)
FR_COLD static int usb_link(void) { return usb.config != 0; }          /* a computer has the FM-1 configured (USB-MIDI up) */
#elif defined(DINGHY_WEB)
FR_COLD static int usb_link(void) { return 1; }
#else
FR_COLD static int usb_link(void) { return host_usb_link; }
#endif
#include "seq.c"
#include "ui.c"
#include "presets.c"
#include "bars.c"       /* last: the bar engine's code (see bars.c) */

#if FR_C1
/* two cores (FR_C1): each block in C1_SUB chunks of 256 / C1_SUB frames. Core 0 renders chunk j's voices (eng_chunk)
 * while core 1 runs the effects on chunk j - 1 (fx_process on fxc_o .. fxc_e, fx.c); core 0 waits for the last chunk's
 * effects before the block ends, so out holds this block's voices through every effect: no latency over one core.
 * The chunks render the one-block integers exactly (fx.c FXC_1 / FXC_Z, engine.c eng_chunk; the two-core build = the
 * one-core 14-voice build, sample for sample: tests/py/test_c1_subblock.py). Each chunk's effects start only once the
 * one before them is done (or done by core 0: refused, late, one core). A block the developer's CC 10 resets
 * (fx_reset_state ends the voices, touches the engines) and every block with core 1 held run on core 0, whole */
#ifndef C1_STREAM
#define C1_STREAM 1                             /* one job a block, core 1 takes the frames as they are ready (0: a job a
                                                 * chunk, lockstep: C1_SUB / C1_EDGES) */
#endif
#ifndef C1_SUB
#define C1_SUB 8u                               /* chunks a block: 8 (32 frames) or 4 (64) */
#endif
_Static_assert(C1_SUB == 1u || C1_SUB == 2u || C1_SUB == 4u || C1_SUB == 8u, "C1_SUB: 1, 2, 4 or 8 chunks a block");
#if C1_PRE_C0 && !C1_STREAM
#error "C1_PRE_C0: the C1_STREAM job only"
#endif
#ifdef C1_EDGES
/* uneven chunks (experiment: APP_DEFS=-DC1_EDGES=32,128,224): the inner edges of a 256-frame block, each a multiple of 32
 * (every effect's sub-block), rising */
static const uint16_t c1_ed[] = {0u, C1_EDGES, 256u};
#define C1_NED ((uint32_t)(sizeof c1_ed / sizeof c1_ed[0]) - 1u)
#endif
static int32_t c1_mono[256];
static struct { const int32_t *mono; int32_t *out; uint32_t n, o, e; } c1_job;
static void c1_fx_job(uint32_t a)               /* core 1 (or core 0: refused, late, one core) */
{
    (void)a;
#if defined(C1PF_ON)
    uint32_t a0 = fm1_ticks(), a1;
#endif
    fxc_o = c1_job.o; fxc_e = c1_job.e; fxc_n = c1_job.n;
    fx_process(c1_job.mono, c1_job.out, c1_job.n);
#if defined(C1PF_ON)
    a1 = fm1_ticks();
    if (fxc_e == fxc_n) C1PF(23, a1 - a0);
    else if (!fxc_o) C1PF(24, a1 - a0);
    else C1PF(25, a1 - a0);
#endif
}
/* the block's start (core 1, while core 0 renders chunk 0's voices): the work left from the block before that no
 * chunk needs to wait for (fx.c fx_pre_c). Run again by core 0 (refused, late) it finds it done */
static void c1_pre_job(uint32_t a)
{
    (void)a;
#if defined(C1PF_ON)
    uint32_t a0 = fm1_ticks();
#endif
    fx_pre_c();
#if defined(C1PF_ON)
    C1PF(18, fm1_ticks() - a0);
#endif
}
#if C1_STREAM
/* C1_STREAM: one job a block. Core 0 renders the voices chunk by chunk and raises c1_rdy (the frames ready); core 1
 * runs the block-start work, then the effects over every frame ready and not done yet, as one range (c1_fxd: done up
 * to), until the block's end: it never waits for a post, core 0 never waits for it before the block's end. Each word
 * read twice (a word read wrong once is not believed), checked (a multiple of 32, rising, within the block) */
static volatile uint32_t c1_rdy, c1_fxd;
#if C1_PRE_C0
/* C1_PRE_C0: core 0 runs chunk j's front itself (fx.c fx_front) when core 1 has no front left before it and is still
 * on the chunks handed before (behind: the effects are the longer path now), else core 1 does (fx_process). The
 * output is the same either way (tests/py/test_c1_pre_c0.py: forced placements); the host's FRODHES_C1 front=N forces
 * one: 1 core 0 always, 2 core 1 always, 3 alternating blocks, 4 random blocks, 5 random chunks (0: as on the FM-1) */
#if defined(DINGHY_HOST) && !defined(DINGHY_WEB)
#define FR_C1_FRONT() c1h.front
#else
#define FR_C1_FRONT() 0u
#endif
static int c1_front_take(uint32_t j, uint32_t k)
{
    uint32_t x, y;
    if (fxf_rd() != j * k) return 0;            /* (a chunk before it still core 1's) */
    switch (FR_C1_FRONT()) {
    case 1u: return 1;
    case 2u: return 0;
#if defined(DINGHY_HOST) && !defined(DINGHY_WEB)
    case 3u: return (int)(blk_n & 1u);
    case 4u: { static uint32_t b = 0xFFFFFFFFu, v; if (b != blk_n) { b = blk_n; c1h.rnd = c1h.rnd * 1664525u + 1013904223u; v = c1h.rnd >> 31; } return (int)v; }
    case 5u: c1h.rnd = c1h.rnd * 1664525u + 1013904223u; return (int)(c1h.rnd >> 31);
#endif
    default: break;
    }
    fr_c1_sync(); x = c1_fxd; fr_c1_sync(); y = c1_fxd;
    return x == y && x < j * k;                 /* core 1 behind: still on the chunks before */
}
#endif
/* C1_LAT_WHOLE (FR_LAT_TAIL): which of core 1's ranges wait to be whole (one pass of the effects chain over all their
 * frames) instead of taking the frames as they come, 32 at a time. Every pass reads the chain's code (~28 KB with
 * every effect on) through the flash cache the two cores share (32 KB, 8 ways: a line missed costs ~0.7 us), so a
 * pass saved is ~150-200 us of core 1's work (K29, the storm: hil_c1_soak row 277). 0 none; 1 every range (the most
 * saved, but core 0 then waits for the block's first range, its heavy first pass started late: the whole ISR over
 * 2400 us); 2 the tails; 3 the second interrupt's ranges (FR_C1_LAT's: its frames sent [128, 192) one pass, the tail
 * another; the first interrupt's front 32 frames at a time, as core 0 renders them) */
#ifndef C1_LAT_WHOLE
#define C1_LAT_WHOLE 0
#endif
#if FR_LAT && FR_LAT_TAIL
static int32_t *volatile lat_ob, *volatile lat_sb;   /* (app_audio below: the effects' out for the frames sent, for the tail) */
#endif
static int c1_stream_step(void)                 /* the frames ready, not done: their effects (1), or none ready (0) */
{
    uint32_t r, o = c1_fxd, n = c1_job.n;
    fr_c1_sync();
    r = c1_rdy;
    fr_c1_sync();
    if (r != c1_rdy || r <= o || r > n || (r & 31u)) return 0;
#if FR_LAT && FR_LAT_TAIL
    if (o < fxc_ce - FR_LAT_TAIL && r > fxc_ce - FR_LAT_TAIL) r = fxc_ce - FR_LAT_TAIL;   /* (the tail: its own range) */
#if C1_LAT_WHOLE == 1
    if (r != (o < fxc_ce - FR_LAT_TAIL ? fxc_ce - FR_LAT_TAIL : fxc_ce)) return 0;   /* (each range whole: one pass) */
#elif C1_LAT_WHOLE == 2
    if (o >= fxc_ce - FR_LAT_TAIL && r != fxc_ce) return 0;   /* (the tail whole: one pass) */
#elif C1_LAT_WHOLE == 3
    if (fxc_ce == 256u && r != (o < fxc_ce - FR_LAT_TAIL ? fxc_ce - FR_LAT_TAIL : fxc_ce)) return 0;
#endif
    fxc_o = o; fxc_e = r; fxc_n = n;
#if defined(C1PF_ON)
    {
        static uint32_t s_t, s_o, s_k;
        uint32_t a0 = fm1_ticks(), a1;
        if (!o) lat_pf_c0s = a0;
        fx_process(c1_job.mono, o < fxc_ce - FR_LAT_TAIL ? lat_ob : lat_sb, n);
        a1 = fm1_ticks();
        if (fxc_ce == 128u && r == 32u) lat_pf_c0e = a1;
        if (fxc_ce == 128u && r == 64u) lat_pf_c1e = a1;
        if (r == n) lat_pf_tle = a1;
        a0 = a1 - a0;
        if (!o) s_t = s_o = s_k = 0;
        if (o < fxc_ce - FR_LAT_TAIL) s_o += a0; else s_t += a0;
        s_k++;
        if (r == n) { C1PF(52, s_t); C1PF(53, s_o); C1PF(54, s_k * 24u); }
    }
#else
    fx_process(c1_job.mono, o < fxc_ce - FR_LAT_TAIL ? lat_ob : lat_sb, n);
#endif
#else
    fxc_o = o; fxc_e = r; fxc_n = n;
#if defined(C1PF_ON) && FR_LAT
    {
        uint32_t a0 = fm1_ticks();
        fx_process(c1_job.mono, c1_job.out, n);
        a0 = fm1_ticks() - a0;
        if (r == n) C1PF(23, a0); else if (!o) C1PF(24, a0); else C1PF(25, a0);
    }
#elif defined(C1PF_ON)
    {
        static uint32_t s_o, s_k;
        uint32_t a0 = fm1_ticks();
        fx_process(c1_job.mono, c1_job.out, n);
        a0 = fm1_ticks() - a0;
        if (!o) s_o = s_k = 0;
        s_o += a0; s_k++;
        if (r == n) { C1PF(53, s_o); C1PF(54, s_k * 24u); }
    }
#else
    fx_process(c1_job.mono, c1_job.out, n);
#endif
#endif
    fr_c1_sync();
    c1_fxd = r;
    fr_c1_sync();
#if defined(C1PF_ON) && FR_LAT && FR_LAT_TAIL
    if (r == fxc_ce - FR_LAT_TAIL) lat_pf_sent = fm1_ticks();
#endif
    return 1;
}
#if defined(FR_FAULT) && FR_C1 && !defined(DINGHY_HOST)
/* FR_FAULT (a diag build: APP_DEFS=-DFR_FAULT): extra load on demand, live, to find where the two-core build breaks.
 * CC 117 = core 0, CC 118 = core 1: value & 15 = the extra time in 100 us steps (0-1500 us a block), value & 64 =
 * the kind: 0 a spin on the timer, 64 reads over 32 KB of flash (XIP: the shared cache and the flash bus, as
 * the effects' and voices' own code) plus writes to RAM. Core 0 burns at app_audio's start, core 1 at its job's
 * start: once a block on the 256-frame build, once an interrupt on FR_C1_LAT's (two a block: core 1's busy, a block's,
 * grows by twice the value). Until 2026-11-15 FR_C1_LAT's app_audio and c1_lat_job had no burn: CC 117 / 118 were
 * stored and never read (K6c, the FM-1: whole and busy never moved). tools/build.py fails an FR_FAULT --c1 image
 * without flt_burn. noinline: the burn's loop stays out of app_audio (the hot code's pin). Never in a release build
 * (tools/build.py: no FR_FAULT without APP_DEFS). */
static volatile uint8_t flt_c0, flt_c1;
static volatile uint32_t flt_sink[64];         /* (volatile: the RAM writes stay) */
extern char _etext[];                           /* (app.ld: the end of the app's code in flash) */
/* the flash kind reads the app's own last 32 KB of code and constants (cold: the hot block sits at .text's start), not
 * a table of its own: a 32 KB table no longer fits the two-core image's slot (2026-11-15: XIP over by 6512 B) */
#define flt_tab ((const uint32_t *)(((uintptr_t)_etext - 32768u) & ~(uintptr_t)31u))
static __attribute__((noinline)) void flt_burn(uint32_t k)
{
    uint32_t us = (k & 15u) * 100u, t0, i = 0, a = 0;
    if (!us) return;
    t0 = fm1_ticks();
    while (fm1_ticks() - t0 < us * FM1_TICKS_PER_US)
        if (k & 64u) {
            a += *(volatile const uint32_t *)&flt_tab[i];
            flt_sink[i >> 3 & 63u] = a;
            i = (i + 8u) & 8191u;                      /* (one 32-byte line a read: every line of the table in turn) */
        }
}
#define FLT_BURN(k) flt_burn(k)
#else
#define FLT_BURN(k) ((void)0)
#endif
#if FR_C1 && !defined(DINGHY_HOST)
/* core 1's real work in a block (every two-core build since 0.9.11; FR_FAULT's before): its job's time less the time
 * it waited for core 0's frames (the job's time, core 1's "busy" (item 46), includes those waits: it ends with core
 * 0's last chunk, and with FR_LAT_HALF it spans the block's interrupts and the tail: c1_lat_job sums its jobs' work
 * and waits over the block); the most since the last read, and the least wait. The CC 116 = 30 reply's items 48 / 49 (us; tools/hil_c1_soak.py gates the LAT build on 48) */
static volatile uint32_t flt_work_max, flt_idle_min = 0xFFFFFFFFu;
#endif
static void c1_stream_job(uint32_t a)
{
    (void)a;
#if !defined(DINGHY_HOST)
    uint32_t j0 = fm1_ticks(), idle = 0, p0, w;
    FLT_BURN(flt_c1);
    fx_pre_c();
    while (c1_fxd < c1_job.n)                   /* (core 0's wait holds core 1 if this runs late: fr_c1_wait_us) */
        if (!c1_stream_step()) { p0 = fm1_ticks(); fr_c1_pause(); idle += fm1_ticks() - p0; }
    w = fm1_ticks() - j0 - idle;                /* (items 48 / 49: the work, the least wait) */
    if (w > flt_work_max) flt_work_max = w;
    if (idle < flt_idle_min) flt_idle_min = idle;
    fr_c1_sync();
    C1PF(22, fm1_ticks() - c1_pf_t0);           /* (C1_PROF: core 1's last frame done, since the block's start) */
#if defined(C1PF_ON)
    c1_pf_d22 = fm1_ticks() - c1_pf_t0;         /* (this block's: the snapshot, item 50) */
#endif
#else
    FLT_BURN(flt_c1);
    fx_pre_c();
    c1_stream_step();                           /* (the host twin: the rest at core 0's ticks and its wait) */
#endif
}
#endif
/* core 1 held for good: from now on strikes take FR_C1_NV1 voices, the ones above fade out as a steal, and the effects
 * are off (FXP_RAW: the voices to the output, as CC 119; not saved) till a restart: core 0 alone ran out of time with
 * them (2026-12-14, row 277 after a hold: underruns and the shedder every block); the footer says so (ui.c). noinline
 * (0.9.12): it runs once if ever, so its loops stay out of app_audio, which must end before the hot code's fixed
 * address (tools/build.py --c1: 0x02001400; the LAT gate's onset fix had grown app_audio 6 B past it) */
void c1_fx_raw(uint32_t n);                     /* (not static: its argument stays one, c1_one_core 0.9.19's size) */
static __attribute__((noinline)) void c1_one_core(void)
{
    uint32_t i;                                 /* (its callers: c1_nv > FR_C1_NV1) */
    c1_nv = FR_C1_NV1;
#if FR_LAT_TAIL && !defined(DINGHY_HOST)   /* (c1_fx_raw: the FM-1's; the host's LAT build has none) */
    c1_fx_raw(FR_LAT_TAIL);
#else
    fx_p[FXP_RAW] = 1;
#endif
    for (i = FR_C1_NV1; i < RH_NV; i++)
        if (rv[i].alive) { if (rv[i].fade == 32768) rv[i].fade = 32767; rv[i].pend = 0; }
    for (i = FR_C1_NV1; i < BAR_NV; i++)
        if (bv[i].alive) { if (bv[i].fade == 32768) bv[i].fade = 32767; bv[i].pend = 0; }
}
#define C1_DEADLINE_US 5100u                    /* a job not done this long after the block's start is late (the user
                                                 * 2026-11-09: 5100, it was 4600; the block 5805: a late job's one
                                                 * chunk of effects redone on core 0 + the tail still fit) */
#else
static int32_t voice_mono[256];
#endif
#if defined(DINGHY_HOST) && !defined(DINGHY_WEB)
/* host only (tests/py/test_race_fuzz.py): after each block, with nothing in flight (both rings empty, no TYPE change
 * pending), every voice held down must be a note the notes layer wants sounding (a source's pitch sent to the engine,
 * or the arpeggiator's note): "RACE STUCK" after 3 blocks without one; a voice that ended while a note waited for its
 * steal's fade lost that note: "RACE LOST" (the waiting note never starts) */
FR_COLD static void host_race_check(void)
{
    static uint8_t bad[16], lost[16];
    uint32_t i, nv = eng_cur == ENG_BARS ? BAR_NV : RH_NV;
    int calm = eq_r == eq_w && engq_r == engq_w && eng_want == eng_cur && !eng_swapping;
    for (i = 0; i < nv && i < 16u; i++) {
        uint32_t alive = eng_cur == ENG_BARS ? bv[i].alive : rv[i].alive, held = eng_cur == ENG_BARS ? bv[i].held : rv[i].held;
        uint32_t note = eng_cur == ENG_BARS ? bv[i].note : rv[i].note, pend = eng_cur == ENG_BARS ? bv[i].pend : rv[i].pend;
        uint32_t pn = eng_cur == ENG_BARS ? bv[i].pend_note : rv[i].pend_note;
        int want = (out_ref[note & 127u] && !note_to_arp[note & 127u]) || arp_playing == note;
        if (calm && alive && held && !want) { if (bad[i] < 255u && ++bad[i] == 3u) printf("%6u ms  RACE STUCK voice %u note %u\n", fm1_ms, i, note); }
        else bad[i] = 0;
        if (!alive && pend) { if (!lost[i]) printf("%6u ms  RACE LOST voice %u note %u (pend %u)\n", fm1_ms, i, pn, pend); lost[i] = 1; }
        else lost[i] = 0;
    }
}
#endif
#if FR_LAT && FR_C1
/* FR_LAT_HALF below 256 (the top of this file): each interrupt renders frames [lat_o, lat_o + n) of the 256-frame
 * block, as FR_C1's chunks: eng_begin at the block's first interrupt, eng_chunk per 32 frames, eng_end at its last;
 * core 1 one job an interrupt (c1_lat_job: the block's start work at the first, then the effects over the frames
 * ready, up to the interrupt's last). fx_process indexes out from the block's start (lat_ob: only the interrupt's
 * frames are written). The block's once-a-block work (the clock's phase lock, blk_n, the race check, the one-core
 * switch) at its last interrupt; the shedder's and the late job's limits scale with n. CC 10's block: the voices whole
 * at its first interrupt (as eng_render), the effects on core 0 interrupt by interrupt; with core 1 held the block is
 * chunked on core 0 (the same integers).
 *
 * FR_LAT_TAIL 0: core 0 waits for the effects of the interrupt's last 32 frames before it ends (as C1_STREAM at the
 * block's end): core 1's time for those 32 frames is core 0's too, once an interrupt.
 * FR_LAT_TAIL 32: the interrupt sends frames [lat_o - 32, lat_o + n - 32): the 32 before (the last interrupt's tail,
 * lat_tl) and its own but the last 32, whose effects core 1 runs after the interrupt (into lat_tl, lat_sb); core 0
 * waits only for the frames it sends, which core 1 finishes while core 0 renders the last chunk's voices. The output
 * is the same integers 32 frames later; the next interrupt first makes sure the job is over (it had the main loop's
 * time) */
#define LAT_LB 256u                             /* the app's block */
#define LAT_DEADLINE_US (C1_DEADLINE_US * FR_LAT_HALF / LAT_LB)
#define LAT_SHED_US (5000u * FR_LAT_HALF / LAT_LB)
static uint32_t lat_o;                          /* the block's frames done before this interrupt (core 1 reads it) */
static uint8_t lat_solo, lat_whole;             /* this block: the effects on core 0 / CC 10's block */
static uint32_t lat_ms0;                        /* fm1_ms at the block's first interrupt (tempo.c's phase lock) */
#ifndef DINGHY_HOST
static volatile uint32_t lat_blk_t0;            /* the block's start: its first interrupt's entry (TIMER4; core 1's
                                                 * span, item 46: c1_lat_job) */
#endif
#if FR_LAT_TAIL
static int32_t lat_tl[2u * FR_LAT_TAIL];        /* the tail: the last interrupt's last 32 frames, out at the start of this */
static uint32_t lat_pe;                         /* the last interrupt's end: its job may still run up to it */
static uint8_t lat_pend;
#endif
#if FR_LAT_EV
static void eng_mid(uint32_t o);
#endif
static void lat_fx(uint32_t o, uint32_t e)      /* core 0: the effects of frames [o, e) of this interrupt */
{
#if FR_LAT_TAIL
    uint32_t t = fxc_ce - FR_LAT_TAIL;
    if (o < t) { c1_job.o = o; c1_job.e = e < t ? e : t; c1_job.out = lat_ob; c1_fx_job(0); }
    if (e > t) { c1_job.o = o > t ? o : t; c1_job.e = e; c1_job.out = lat_sb; c1_fx_job(0); }
#else
    c1_job.o = o; c1_job.e = e; c1_fx_job(0);
#endif
    c1_fxd = e;
}
#if !defined(DINGHY_HOST) && defined(__PI32V2__)
/* C1_WARM (the FM-1's two-core build): in the block's first job, while core 1 waits for chunk 0's frames, it reads
 * ahead through the flash cache the code of its first pass over the block (chunk 0: every effect's code on a cold
 * cache, ~600 flash lines at ~0.7 us each): one load per 32-byte line, 4 lines a step between its checks for the
 * frames, until chunk 0's first frames are done. The spans (c1w.t: hot functions, c1_hot.txt) in chunk 0's order;
 * the effects switched off skipped. A read changes nothing but the cache: the same integers. C1_WARM: its budget, 8
 * lines a unit (0 off, 255 all); a .data byte, so the builds A/B'd on the FM-1 have the same code at the same
 * addresses. tools/build.py: the hot functions' start and end symbols. The risk to measure: core 1's flash reads in
 * that window share the flash with core 0's eng_begin and chunk 0 (DLY_PRE's reads there slowed core 0's voices) */
#ifndef C1_WARM
#define C1_WARM 0                              /* (off: its flash reads slowed core 0 on the FM-1, 2026-12-16) */
#endif
#define C1W_SPANS(X) X(fx_process, fx_process) X(cmp_gr_at, xf_post_c) X(eq_df1, fx_eq) X(drv_blend, fx_drive_types) \
    X(fx_trem_amp, fx_trem_k) X(wah_sub, ph_glide) X(fx_spread, fx_out) X(dly_wstep, dly_fade_a) X(dly_rd_c, dly_rd_c) \
    X(rq_in, rev_hqh_run) X(rqh_dif, rqh_mix8) X(rv_send_ramp, rev_plate_run) X(pl_in, pl_taps_ms) \
    X(rev_inf_run, rev_inf_run) X(rq_ret, rq_ret) X(ri_input, ri_mix) X(fx_width, fx_width)
#define C1W_SYM(a, e) extern const char __hot_##a[], __hot_end_##e[];
#define C1W_ROW(a, e) __hot_##a, __hot_end_##e,
C1W_SPANS(C1W_SYM)
static __attribute__((section(".data.c1_warm"))) struct {   /* (RAM, its own section: no table in flash moves, and
                                                 * clang's global merging leaves it out, so no other code changes) */
    const char *t[2u * 17u];                    /* the spans: start, end */
    uintptr_t a, e;                             /* the span being read: its next line, its end */
    uint32_t m, l, i;                           /* this block: its spans (a bit each), the lines left, the next span */
    volatile uint8_t budget;                    /* C1_WARM */
} c1w = { { C1W_SPANS(C1W_ROW) }, 0, 0, 0, 0, 0, C1_WARM };
#define C1W_N 17u
static __attribute__((noinline)) void c1_warm_blk(uint32_t on)   /* fx.c fx_blk_pre: this block's spans (on: its
                                                 * latches done there) */
{
    uint32_t m = 1u | 2u | 4u | 16u | 64u | 1u << 16, t = (uint32_t)fx_p[FXP_RV_TYPE];   /* (fx_process, COMP's and
                                                 * the crossfades', EQ, TREM, OUT, WIDTH: each from its switch only, so
                                                 * this reads no effect's state; a tail switched off: not read ahead) */
    if (fx_p[FXP_DRV_SW]) m |= 8u;
    if (fx_p[FXP_PH_SW] || fx_p[FXP_TW_SW] == 2) m |= 32u;
    if (fx_p[FXP_DL_SW]) m |= 3u << 7;
    if (t >= RV_N) t = RV_HALL;
    if (t && fx_p[FXP_RV_DEPTH]) m |= 1u << 14 | (t == RV_HALL ? 3u << 9 : t == RV_PLATE ? 3u << 11 : 5u << 13);
    c1w.m = on && !fx_p[FXP_RAW] ? m : 0u;
    c1w.l = 8u * c1w.budget; c1w.i = 0; c1w.a = c1w.e = 0;
}
static __attribute__((noinline)) int c1_warm_step(void)   /* 1: a step done; 0: none left this block */
{
    uint32_t k;
    if (c1_fxd) return 0;                       /* (chunk 0 done: its pass ran) */
    while (c1w.a >= c1w.e) {
        while (c1w.i < C1W_N && !(c1w.m >> c1w.i & 1u)) c1w.i++;
        if (!c1w.l || c1w.i >= C1W_N) return 0;
        c1w.a = (uintptr_t)c1w.t[2u * c1w.i] & ~(uintptr_t)31u; c1w.e = (uintptr_t)c1w.t[2u * c1w.i + 1u];
        c1w.i++;
    }
    for (k = 0; k < 4u && c1w.a < c1w.e && c1w.l; k++, c1w.a += 32u, c1w.l--) {
        uint32_t v = *(const uint32_t *)c1w.a;  /* (the line in; HAL_KEEP_REG: the load stays) */
        HAL_KEEP_REG(v);
    }
    return 1;
}
#define C1_WARM_STEP() c1_warm_step()
#else
#define C1_WARM_STEP() 0
#endif
#if DLY_PRE
/* core 1 waiting for core 0's frames in the block's second job: the delay's reads ahead of its frames (fx.c
 * dly_pre_step). Not in the first job: its waits overlap core 0's longest interrupt (eng_begin's, the whole ISR's
 * worst: hil_c1_soak whole_us), and core 1's reads there slowed core 0's voices */
static int c1_dly_step(void)
{
    return fxc_ce == LAT_LB ? dly_pre_step() : C1_WARM_STEP();   /* (the first job: C1_WARM's reads ahead) */
}
#else
#define c1_dly_step() C1_WARM_STEP()
#endif
static void c1_lat_job(uint32_t a)              /* core 1, one an interrupt */
{
    (void)a;
#ifndef DINGHY_HOST
    static uint32_t work, idle;                 /* this block's work and waits so far (items 48 / 49: per block) */
    uint32_t j0 = fm1_ticks(), i0 = 0, p0, ce = fxc_ce;
    if (!lat_o) { work = 0; idle = 0; }
#endif
    FLT_BURN(flt_c1);                           /* (FR_FAULT: core 1's extra load, CC 118; counted as its work) */
#if defined(C1PF_ON)
    if (!lat_o) { uint32_t q0 = fm1_ticks(); fx_blk_pre(LAT_LB); C1PF(55, fm1_ticks() - q0); }
#else
    if (!lat_o) fx_blk_pre(LAT_LB);             /* (the block's start only: it flushes the block before's rows, then
                                                 * the effects' settings, before chunk 0's voices are in: fx.c fxb) */
#endif
#ifndef DINGHY_HOST
    while (c1_fxd < fxc_ce)
        if (!c1_stream_step() && !c1_dly_step()) { p0 = fm1_ticks(); fr_c1_pause(); i0 += fm1_ticks() - p0; }   /* (the
                                                 * delay's reads ahead count as work) */
    work += fm1_ticks() - j0 - i0;
    idle += i0;
    if (ce == LAT_LB) {                         /* (the block's last job: its work, the waits of its jobs) */
        if (work > flt_work_max) flt_work_max = work;
        if (idle < flt_idle_min) flt_idle_min = idle;
        fr_c1_block_span(fm1_ticks() - lat_blk_t0);   /* (item 46: the block's start to its last frame done, the
                                                 * tail's included. Core 0 writes lat_blk_t0 at the next block's
                                                 * start only after this job is done: app_audio's lat_pend wait) */
        fr_c1_sync();
    }
#else
#if DLY_PRE
    { uint32_t q; for (q = 0; q < c1h.dpre; q++) c1_dly_step(); }   /* (FRODHES_C1 dpre=N: reads ahead at each job) */
#endif
    c1_stream_step();                           /* (the host twin: the rest at core 0's ticks and its waits) */
#endif
}
#if FR_LAT_TAIL && !defined(DINGHY_HOST) && !C1_PRE_C0
static int lat_wait_fxd(uint32_t want, uint32_t us)   /* core 0: core 1's effects done up to want (1), or not in time */
{
    uint32_t t0 = fm1_ticks();
    for (;;) {
        fr_c1_sync();
        if (c1_fxd >= want) { fr_c1_sync(); if (c1_fxd >= want) return 1; }   /* (twice, as c1_stream_step) */
        if (!fr_c1_busy() || fm1_ticks() - t0 > us * FM1_TICKS_PER_US) return 0;
        fr_c1_pause();
    }
}
#endif
static void lat_gate_pub(void)                  /* core 0: the gate's engine and note start (fx.c fxg_cur) for the
                                                 * frames it hands core 1 from now on */
{
    fxg_cur = eng_cur;
#if FR_LAT_EV
    fxg_mid = eng_mid_at;
#endif
}
/* the interrupt's start: the last interrupt's job over (its tail: core 1, or core 0 now), its tail out, this
 * interrupt's frames handed over (the block's start at its first). Core 0 runs it after its first chunk's voices
 * (app_audio): they touch nothing that job reads */
#if FR_LAT_TAIL && C1_PRE_C0
/* C1_PRE_C0 on the LAT build: core 1 gets the interrupt's frames up to its tail (c1_rdy) while core 0 renders; the
 * tail's chunks only once core 0 is done waiting for the frames sent. Meanwhile core 0 runs the front (fx.c fx_front:
 * COMP, EQ, DRIVE, FILTER) of up to LAT_HELP tail chunks, each once the fronts before it are done (fxf_done): its wait
 * becomes core 1's work, which no longer runs late into the next interrupt. Core 1 cannot reach those chunks before
 * c1_rdy rises (after this); the fronts run in order, one core at a time: the same integers (fx.c C1_PRE_C0) */
#ifndef LAT_HELP
#define LAT_HELP 2u
#endif
#ifndef LAT_TAKE
#define LAT_TAKE 1                              /* (app_audio: chunk 1's front on core 0 when core 1 is behind) */
#endif
/* LAT_TAKE2 (the FM-1, 1.0.3): LAT_TAKE's chunk 1 front on core 0, tried again after chunk 2's voices. Right after
 * chunk 1's voices core 1 is often still on chunk 0's front (a strike block: chunk 0 late, its pass on a cold cache),
 * so the front could not be taken and core 1 ran chunk 1 whole after chunk 0: the block's first interrupt waited for
 * that path (hil_cpu --worst's attack blocks). Now chunk 1 is held back from core 1 (c1_rdy stays at chunk 0's end)
 * while core 1 is still on chunk 0 and its front is not done; after chunk 2's voices core 0 runs chunk 1's front when
 * chunk 0's is done (in order, fxf_done), then hands chunk 1 over: core 1 runs only its back. Core 1 cannot reach chunk
 * 1 before c1_rdy rises, so the front runs on one core: the same integers on any placement (fx.c C1_PRE_C0) */
#ifndef LAT_TAKE2
#if LAT_TAKE && !defined(DINGHY_HOST)
#define LAT_TAKE2 1
#else
#define LAT_TAKE2 0
#endif
#endif
#ifndef LAT_EARLY
#if LAT_TAKE2 && !BOARD_SMK37
#define LAT_EARLY 1                             /* (app_audio: the block's job handed over at its first interrupt's
                                                 * start, before chunk 0's voices, when the last tail is over; 1.0.3:
                                                 * the bar engine's blocks only, lat_early. It slowed the Rhodes' core 0
                                                 * on the FM-1, 2026-12-16; off on the host and the SMK-37) */
#else
#define LAT_EARLY 0
#endif
#endif
#ifndef DINGHY_HOST
static int lat_wait_help(uint32_t e, uint32_t us)   /* core 0: the frames sent done (1), or not in time (0) */
{
    const uint32_t want = e - FR_LAT_TAIL, k = LAT_LB / C1_SUB;
    uint32_t t0 = fm1_ticks(), t = want, r = 0;
#if defined(C1PF_ON)
    uint32_t pf_fr = 0, pf_a;
    lat_pf_sent = 0;
#endif
    for (;;) {
        fr_c1_sync();
        if (c1_fxd >= want) { fr_c1_sync(); if (c1_fxd >= want) { r = 1; break; } }   /* (twice, as c1_stream_step) */
        if (!fr_c1_busy() || fm1_ticks() - t0 > us * FM1_TICKS_PER_US) break;
        if (t < want + LAT_HELP * k && t < e && fxf_rd() == t) {
#if defined(C1PF_ON)
            pf_a = fm1_ticks();
#endif
            fxf_chunk(c1_mono, t, t + k, LAT_LB); t += k;
#if defined(C1PF_ON)
            pf_fr += fm1_ticks() - pf_a;
#endif
        }
        else fr_c1_pause();
    }
#if defined(C1PF_ON)
    {
        uint32_t now = fm1_ticks(), sent = lat_pf_sent;
        lat_pf_w = now - t0; lat_pf_fr = pf_fr;
        lat_pf_ov = r && sent && now - sent < lat_pf_w ? now - sent : 0u;
        C1PF(56, lat_pf_ov); C1PF(57, lat_pf_w); C1PF(58, lat_pf_fr);
    }
#endif
    fr_c1_sync();
    c1_rdy = e;                                 /* core 1: the tail's frames too */
    fr_c1_sync();
    return (int)r;
}
#else
static void lat_help_host(uint32_t e)           /* the host twin: core 0's fronts of the tail (FRODHES_C1 front=N: 1 every
                                                 * tail chunk, 2 none, 3 / 4 / 5 alternating / random; 0 as the FM-1) */
{
    const uint32_t want = e - FR_LAT_TAIL, k = LAT_LB / C1_SUB;
    uint32_t t, m = LAT_HELP;
    switch (c1h.front) {
    case 1u: m = FR_LAT_TAIL / k; break;
    case 2u: m = 0; break;
    case 3u: m = blk_n & 1u ? FR_LAT_TAIL / k : 0u; break;
    case 4u: case 5u: c1h.rnd = c1h.rnd * 1664525u + 1013904223u; m = (c1h.rnd >> 30) % (FR_LAT_TAIL / k + 1u); break;
    default: break;
    }
    for (t = want; t < want + m * k && t < e; t += k)
        if (fxf_rd() == t) fxf_chunk(c1_mono, t, t + k, LAT_LB);
    c1_rdy = e;
}
#endif
#endif
#if LAT_TAKE2
static uint8_t lat_hold;                        /* (this block: chunk 1 held back from core 1) */
static __attribute__((noinline)) uint32_t lat_take2(uint32_t j, uint32_t k)   /* the block's first interrupt, after
                                                 * chunk j's voices (j = k, 2k): 0 = chunk j not handed over yet */
{
    uint32_t x, y;
    if (j == k) {
        lat_hold = 0;
        fr_c1_sync(); x = c1_fxd; fr_c1_sync(); y = c1_fxd;
        if (x != y || x >= k) return 1;         /* (core 1 done with chunk 0: it takes chunk 1 now) */
        if (fxf_rd() == k) { fxf_chunk(c1_mono, k, 2u * k, LAT_LB); return 1; }   /* (LAT_TAKE's) */
        lat_hold = 1;                           /* (chunk 0's front not done yet: chunk 1 waits) */
        return 0;
    }
    if (lat_hold) {
        lat_hold = 0;
        if (fxf_rd() == k) fxf_chunk(c1_mono, k, 2u * k, LAT_LB);   /* (else core 1 runs it whole, as before) */
    }
    return 1;
}
#endif
static __attribute__((noinline)) void lat_head(int32_t *out, uint32_t o, uint32_t e, uint32_t t0)
{
#if FR_LAT_TAIL
    uint32_t d;
    if (lat_pend) {                             /* the last interrupt's job: its tail done (core 1, or core 0 now) */
        lat_pend = 0;
#ifndef DINGHY_HOST
        {
#if defined(C1PF_ON)
            uint32_t hw0 = fm1_ticks();
#endif
            int r = fr_c1_wait_us(LAT_DEADLINE_US);   /* (0: done; -1: late, core 1 held: core 0 below) */
            (void)r;
#if defined(C1PF_ON)
            lat_pf_hw = fm1_ticks() - hw0;
#endif
        }
#else
        while (c1_fxd < lat_pe) c1_stream_step();   /* (the host twin: core 1's rest) */
#endif
        fr_c1_sync();
        d = c1_fxd;
        if (d < lat_pe) lat_fx(d, lat_pe);      /* (refused / late: core 0, with the last interrupt's bases) */
    }
    memcpy(out, lat_tl, sizeof lat_tl);         /* frames [o - 32, o): the last interrupt's tail */
    lat_pe = e;
#endif
    if (!o) {
        lat_ms0 = fm1_ms;
#ifndef DINGHY_HOST
        lat_blk_t0 = t0;                        /* (before the block's first job is handed over: fr_c1_run) */
#else
        (void)t0;
#endif
        lat_whole = fx_reset_req != 0;
        lat_solo = (uint8_t)(lat_whole || !fr_c1_live());
#if C1_PRE_C0
        fxc_front_whole = 0; fxf_done = 0; fxf_k = LAT_LB / C1_SUB;   /* (each chunk's front on either core) */
#endif
        c1_rdy = 0; c1_fxd = 0;
        c1_job.mono = c1_mono; c1_job.n = LAT_LB;
        fxb = 0;                                /* (the effects' block start not done: fx.c fx_blk_pre) */
    }
#if FR_LAT_TAIL
    lat_ob = (int32_t *)(uintptr_t)((uintptr_t)out + (uintptr_t)FR_LAT_TAIL * 2u * sizeof *out - (uintptr_t)o * 2u * sizeof *out);
    lat_sb = (int32_t *)(uintptr_t)((uintptr_t)lat_tl - (uintptr_t)(e - FR_LAT_TAIL) * 2u * sizeof *out);
#endif
    c1_job.out = (int32_t *)(uintptr_t)((uintptr_t)out - (uintptr_t)o * 2u * sizeof *out);
    fxc_ce = e;                                 /* (core 1's job stops there; fx.c's gate) */
    fr_c1_sync();
}
/* the interrupt's start (lat_head) and its job handed over to core 1: 1 = core 0 runs the effects itself (solo) */
static __attribute__((noinline)) uint32_t lat_start(int32_t *out, uint32_t o, uint32_t e, uint32_t t0)
{
    lat_head(out, o, e, t0);
    if (lat_solo || !fr_c1_run(c1_lat_job, 0)) { if (!o) fx_pre_c(); return 1; }
    return 0;
}
#if FR_LAT_TAIL && C1_PRE_C0 && LAT_EARLY
/* LAT_EARLY: at the block's first interrupt, with the last interrupt's tail over (core 1 free), the interrupt's start
 * and the job's hand-over come first (app_audio): core 1 then runs the block's start work (fx.c fx_blk_pre: the block
 * before's rows, the effects' settings) while core 0 renders chunk 0's voices, not after them (it waited for chunk 0
 * anyway: ~600 us at the block's start; the first chunk's pass was the block's longest). The tail over, lat_head waits
 * for nothing; neither it nor the job touches what the voices do (as in the order after chunk 0, where the tail may
 * still run meanwhile). 0: not now (lat_start after chunk 0), 2: done, 3: done, the effects on core 0 */
/* 1.0.3: the bar engine only. Its strike blocks wait on core 1 (VIBES' program change to MARIMBA + 26-note burst row:
 * chunk 0 ready at ~700 us, core 1 on it only at ~880, after the block's start work; core 0 then waited 400-700 us),
 * where the Rhodes' wait on core 0 (the hand-over first cost it 60-100 us: the two cores' passes share the cache) */
static __attribute__((noinline)) uint32_t lat_early(int32_t *out, uint32_t e, uint32_t t0)
{
    if (eng_cur != ENG_BARS || !fr_c1_live() || (lat_pend && fr_c1_busy())) return 0;
    return 2u | lat_start(out, 0, e, t0);
}
#endif
#if defined(C1PF_ON)
static __attribute__((noinline)) void lat_pf_rdy(uint32_t r)   /* (items 67 / 70: chunks 0 / 1 ready, at) */
{
    if (r == 32u) lat_pf_r32 = fm1_ticks();
    if (r == 64u) lat_pf_r64 = fm1_ticks();
}
static __attribute__((noinline)) void lat_pf_snap(uint32_t o, uint32_t t0)   /* (out of app_audio: its pin) */
{   /* the snapshot (items 59-65): the longest interrupt's parts */
        uint32_t wh = fm1_ticks() - t0;
        if (wh > prof_st_max[59]) {
            prof_st_max[59] = wh; prof_st_max[60] = lat_pf_vd; prof_st_max[61] = lat_pf_w; prof_st_max[62] = lat_pf_ov;
            prof_st_max[63] = lat_pf_fr; prof_st_max[64] = lat_pf_hw; prof_st_max[65] = o ? 48u : 24u;
        }
        if (!o && wh > prof_st_max[73]) {
#define LAT_PF_AT(x) ((x) - t0 < 0x80000000u ? (x) - t0 : 0u)
            prof_st_max[73] = wh; prof_st_max[66] = LAT_PF_AT(lat_pf_tle); prof_st_max[67] = LAT_PF_AT(lat_pf_r32);
            prof_st_max[68] = LAT_PF_AT(lat_pf_c0s); prof_st_max[69] = LAT_PF_AT(lat_pf_c0e);
            prof_st_max[70] = LAT_PF_AT(lat_pf_r64); prof_st_max[71] = LAT_PF_AT(lat_pf_c1e); prof_st_max[72] = lat_pf_tk;
#undef LAT_PF_AT
        }
        if (!o) lat_pf_tk = 0;
        lat_pf_vd = lat_pf_w = lat_pf_ov = lat_pf_fr = lat_pf_hw = 0;
}
#endif
static __attribute__((noinline)) void app_audio(int32_t *out, uint32_t n)
{
    uint32_t o = lat_o, e = o + n, j, k = LAT_LB / C1_SUB, solo = 0, d;
    int r;
#if APP_TAIL_EARLY && FR_LAT_TAIL
    uint32_t te = 0;
#endif
#ifndef DINGHY_HOST
    uint32_t t0 = fm1_ticks(), us;
#else
    const uint32_t t0 = 0;
#endif
    FLT_BURN(flt_c0);                           /* (FR_FAULT: core 0's extra load, CC 117; inside the measured ISR) */
    if (o ? lat_whole : fx_reset_req != 0) {    /* CC 10's block (fx_reset_state ends the voices: as one core) */
        lat_head(out, o, e, t0);
        if (!o) {
            eng_render(c1_mono, LAT_LB);
            lat_gate_pub();
#if defined(DINGHY_HOST) && !defined(DINGHY_WEB)
            host_race_check();
#endif
        }
        lat_fx(o, e);
        if (!o) rh_side_on = 0;                 /* (the voices CC 10 ended: as one core) */
    } else {
        /* the interrupt's first chunk's voices before lat_head, while core 1 may still run the last interrupt's
         * tail (its time was core 0's wait at the interrupt's start). They touch nothing that tail reads: eng_begin,
         * eng_mid and eng_chunk write the voices' state, c1_mono and rh_side [o, o + k) (the tail reads the frames
         * before o); the effects latch the engine's block values at the block's first chunk (fxc_side, fxc_eng), and
         * the gate reads eng_cur and eng_mid_at as core 0 publishes them (lat_gate_pub) once that tail is over */
#if FR_LAT_TAIL && C1_PRE_C0 && LAT_EARLY
        const uint32_t early = o ? 0u : lat_early(out, e, t0);   /* (the block's first interrupt: its start and
                                                 * the job's hand-over before chunk 0's voices, when it can) */
        solo = early & 1u;
#else
        const uint32_t early = 0;
#endif
        if (!o) eng_begin(LAT_LB);
#if FR_LAT_EV
        else eng_mid(o);                        /* (note-ons with a free voice: from this interrupt's first frame) */
#endif
        for (j = o; j < e; j += k) {
            eng_chunk(c1_mono, j, j + k);       /* core 0: chunk j's voices */
            if (j + k == LAT_LB) { eng_end(c1_mono, LAT_LB); lat_gate_pub(); }
            if (j == o) {
                if (!early) solo = lat_start(out, o, e, t0);
                lat_gate_pub();
#if APP_TAIL_EARLY && FR_LAT_TAIL
                /* out's first FR_LAT_TAIL frames (the last interrupt's tail) are final once that job is over (lat_head)
                 * when the silence gate leaves them alone: the block before's, gated at its end; this block's, gated
                 * at this interrupt's frames sent, which an open gate (open and staying so: it falls only at a block's
                 * end) does not touch. Their piece of the ISR's tail (platform.c tail_early: MASTER, the clip, the USB
                 * tap) then runs before core 0 waits for core 1 (the same samples) */
                te = !fx_p[FXP_RAW] && (!o || (gate_g == 32768 && gate_tgt == 32768));
#endif
            }
#ifndef DINGHY_HOST
            if (!solo && !fr_c1_busy()) {       /* (the job over before its frames: refused, or core 1 held) */
                r = fr_c1_wait_us(200u);
                (void)r;
                solo = 1;
            }
#endif
            if (solo) {
                fr_c1_sync();
                d = c1_fxd;
                if (d < j + k) lat_fx(d, j + k);
            } else {
#if FR_LAT_TAIL && C1_PRE_C0 && LAT_TAKE
                /* the block's first interrupt: a frame-sent chunk after its first (chunk 1), whose front core 0 runs
                 * itself when core 1 is still on the chunk before (c1_front_take): core 1's path there (the last
                 * block's tail, the block-start work, then these frames) is the interrupt's longer one when the
                 * effects run heavy; core 0's has the room */
#if LAT_TAKE2
                if (!o && j && j <= 2u * k && !lat_take2(j, k)) continue;   /* (chunk 1 held for its front on core 0) */
#else
                if (!o && j && j + k <= e - FR_LAT_TAIL && c1_front_take(j / k, k)) {
                    fxf_chunk(c1_mono, j, j + k, LAT_LB);
#if defined(C1PF_ON)
                    lat_pf_tk = 24u;
#endif
                }
#endif
#endif
                fr_c1_sync();
#if FR_LAT_TAIL && C1_PRE_C0
                c1_rdy = j + k < e - FR_LAT_TAIL ? j + k : e - FR_LAT_TAIL;   /* core 1: these frames are ready (the
                                                 * tail's: lat_wait_help) */
#if defined(C1PF_ON)
                if (!o) lat_pf_rdy(j + k);
#endif
#else
                c1_rdy = j + k;                 /* core 1: these frames are ready */
#endif
                fr_c1_sync();
#ifdef DINGHY_HOST
                if (fr_c1_host_tick()) c1_stream_step();
#endif
            }
        }
#if defined(C1PF_ON)
        C1PF(o ? 21u : 16u, fm1_ticks() - t0);  /* (C1_PROF: core 0's voices done, the block's first interrupt / a later one) */
        lat_pf_vd = fm1_ticks() - t0;
#endif
#if defined(DINGHY_HOST) && !defined(DINGHY_WEB)
        if (e == LAT_LB) host_race_check();
#endif
        if (!solo) {
#ifndef DINGHY_HOST
            uint32_t el, lim;
#if APP_TAIL_EARLY && FR_LAT_TAIL
            if (te) tail_early(FR_LAT_TAIL);
#endif
            el = (fm1_ticks() - t0) / 24u; lim = el + 200u < LAT_DEADLINE_US ? LAT_DEADLINE_US - el : 200u;
#if FR_LAT_TAIL
#if C1_PRE_C0
            if (lat_wait_help(e, lim)) lat_pend = 1;   /* (the frames sent are done; the tail runs on) */
#else
            if (lat_wait_fxd(e - FR_LAT_TAIL, lim)) lat_pend = 1;   /* (the frames sent are done; the tail runs on) */
#endif
            else
#endif
            {
                r = fr_c1_wait_us(lim);
                fr_c1_sync();
                d = c1_fxd;
                if (r && d < e) lat_fx(d, e);   /* (refused / late: core 0) */
            }
#else
            r = fr_c1_wait_us(LAT_DEADLINE_US);
#if FR_LAT_TAIL
            if (!r) { while (c1_fxd < e - FR_LAT_TAIL) c1_stream_step();
#if C1_PRE_C0
                      lat_help_host(e);
#endif
                      lat_pend = 1; }   /* (the twin: core 1 up to
                                                 * the frames sent; the tail at the next interrupt's start) */
            else
#endif
            {
                if (!r) while (c1_fxd < e) c1_stream_step();   /* (the host twin: core 1's rest) */
                fr_c1_sync();
                d = c1_fxd;
                if (r && d < e) lat_fx(d, e);   /* (refused / late: core 0) */
            }
#endif
        }
    }
    if (e == LAT_LB) {                          /* the block's end */
        /* (item 46, core 1's span in the block, comes from its last job: c1_lat_job's fr_c1_block_span. Until
         * 0.9.17 it was fr_c1_block_end's busy, the job time core 1 finished between two block ends here: with the
         * tail that is the block before's second job and this block's first, run back to back, so it read the
         * second interrupt's spacing (5805 us) plus the change in core 0's wait at that interrupt's start, and
         * crossed 5805 by up to ~100 us on a pass (FM-1, row 277, 2026-12-02: C1_BUSYDIAG, commit 695928410) */
        if (c1_nv > FR_C1_NV1 && !fr_c1_live()) c1_one_core();
        blk_ph[0] = tw_ph; blk_ph[1] = cp_ph; blk_ph[2] = ph_ph; blk_ph[3] = lfo_ph; blk_ph[4] = bar_mot_ph;
        blk_ms = lat_ms0;
        blk_n = blk_n + 1u;
        lat_o = 0;
    } else
        lat_o = e;
#ifndef DINGHY_HOST
    us = (fm1_ticks() - t0) / 24u;
    prof_us = us;
    if (us > prof_max_us) prof_max_us = us;
#if defined(C1PF_ON)
    C1PF(o ? 22u : 20u, fm1_ticks() - t0);      /* (C1_PROF: this interrupt's whole, the block's first / a later one) */
    lat_pf_snap(o, t0);                         /* (the snapshot, items 59-73) */
#endif
    prof_over = us > LAT_SHED_US ? prof_over + 1u : 0u;   /* (two interrupts over 5.0 ms x n / 256: shed a voice) */
    if (prof_over >= 2u) { eng_shed_req = 1; prof_over = 0; }
#endif
}
/* the main loop's writes (the knobs, CCs, presets, the bend, the tempo lock, HALL's clearing, the note-on
 * coefficients) land between blocks, never between two interrupts of one: a block renders with one set of parameters,
 * as the 256-frame build (where the main loop never runs inside a block). The notes go on meanwhile (the event ring,
 * FR_LAT_EV). With FR_LAT_TAIL the block's tail (core 1's effects after its last interrupt) is the block's too: the
 * main loop waits for it (the host twin: runs it, as core 1 would meanwhile). An interrupt may still come inside one
 * write (a preset's load), as in the 256-frame build at a block's edge */
static int lat_mid(void)
{
#if FR_LAT_TAIL
    if (lat_pend) {
#ifdef DINGHY_HOST
        while (c1_fxd < lat_pe) if (!c1_stream_step()) break;
#endif
        fr_c1_sync();
        if (c1_fxd < lat_pe) return 1;
    }
#endif
    return lat_o != 0u;
}
#if FR_LAT_TAIL
#ifdef DINGHY_HOST
static uint32_t lat_h_xip_waits;                /* (host: flash calls that found the tail running) */
static __attribute__((unused)) void host_xip_check(void)                /* tests/host.c's flash calls: never with the tail running */
{
    if (lat_pend && c1_fxd < lat_pe) { fprintf(stderr, "XIP OFF under core 1's tail (%u of %u)\n", c1_fxd, lat_pe); abort(); }
}
#endif
static void lat_xip_wait(void)                  /* (FL_XIP_OFF_WAIT, the interrupts off: no job starts meanwhile) */
{
#ifdef DINGHY_HOST
    if (lat_pend && c1_fxd < lat_pe) {
        lat_h_xip_waits++;
        while (c1_fxd < lat_pe) if (!c1_stream_step()) break;
    }
#else
    uint32_t t0 = fm1_ticks();
    if (!lat_pend) return;
    for (;;) {
        fr_c1_sync();
        if (c1_fxd >= lat_pe) { fr_c1_sync(); if (c1_fxd >= lat_pe) return; }   /* (twice, as c1_stream_step) */
        if (!fr_c1_busy()) return;              /* (no job on core 1: the next interrupt does the rest) */
        if (fm1_ticks() - t0 > (3000u + C1_HANG_US) * FM1_TICKS_PER_US) { c1.late++; c1_stop(C1_LATE); return; }   /* (C1_HANG_US: as fr_c1_wait_us) */
        fr_c1_pause();
    }
#endif
}
#endif
#ifndef FR_LAT_YIELD
#define FR_LAT_YIELD 1
#endif
#if FR_LAT_TAIL && FR_LAT_YIELD && !defined(DINGHY_HOST)
/* FR_LAT_YIELD: the main loop while core 1 runs a tail (its effects after an interrupt): it waits in a short loop, so the flash
 * cache the two cores share is core 1's meanwhile (K29: the main loop's code and tables evicted the effects' and cost
 * core 1 ~300 us a block in the two-core storm). At most 1.5 ms; the interrupts run meanwhile */
static void lat_yield(void)
{
    uint32_t t0;
    if (!lat_pend) return;
    t0 = fm1_ticks();
    for (;;) {
        fr_c1_sync();
        if (!lat_pend || c1_fxd >= lat_pe || !fr_c1_busy() || fm1_ticks() - t0 > 1500u * FM1_TICKS_PER_US) return;
        fr_c1_pause();
    }
}
#else
#define lat_yield() ((void)0)
#endif
#if FR_LAT_TAIL && !defined(DINGHY_HOST)
static int lat_fl_ok(void)                      /* (FL_SLICE_OK, the interrupts off: no job starts meanwhile) */
{
    uint32_t t0 = fm1_ticks();
    while (lat_pend && c1_fxd < lat_pe && fr_c1_busy() && fm1_ticks() - t0 < 1000u * FM1_TICKS_PER_US) fr_c1_pause();
#ifdef UAC_STAMP
    return uac_slice_ok();
#else
    return 1;
#endif
}
#endif
#elif FR_LAT
/* FR_LAT_HALF with FR_CHUNK on one core (the Move, the plugin; the FM-1 with FR_REV_HQ): each call renders frames
 * [lat_o, lat_o + n) of the 256-frame block, 32 frames at a time: the voices (eng_begin at the block's first call,
 * eng_mid at the others with FR_LAT_EV, eng_chunk, eng_end at its last), then the effects over the same frames
 * (fx_process's range, out indexed from the block's start), as FR_C1 with core 1 held. CC 10's block: the voices whole
 * at its first call. The block's once-a-block work at its last call. The same integers as the 256-frame build with
 * FR_CHUNK (sync: test_latency.py), its frames out one call sooner */
#define LAT_LB 256u
static uint32_t lat_o, lat_ms0;                 /* the block's frames done before this call; fm1_ms at its first */
static uint8_t lat_whole;                       /* this block: CC 10's */
#if FR_LAT_EV
static void eng_mid(uint32_t o);
#endif
static __attribute__((noinline)) void app_audio(int32_t *out, uint32_t n)
{
    uint32_t o = lat_o, e = o + n, j;
    int32_t *ob = (int32_t *)(uintptr_t)((uintptr_t)out - (uintptr_t)o * 2u * sizeof *out);   /* (the block's start) */
#ifndef DINGHY_HOST
    uint32_t t0 = fm1_ticks(), us;
#endif
    if (!o) {
        lat_ms0 = fm1_ms;
        lat_whole = fx_reset_req != 0;
        if (lat_whole) {
            eng_render(voice_mono, LAT_LB);
#if defined(DINGHY_HOST) && !defined(DINGHY_WEB)
            host_race_check();
#endif
        } else {
            fx_pre_c();
            eng_begin(LAT_LB);
        }
    }
#if FR_LAT_EV
    else if (!lat_whole) eng_mid(o);            /* (note-ons with a free voice: from this call's first frame) */
#endif
    fxc_ce = e;                                 /* (fx.c's gate: this call's frames end there) */
    for (j = o; j < e; j += 32u) {
        if (!lat_whole) {
            eng_chunk(voice_mono, j, j + 32u);
            if (j + 32u == LAT_LB) eng_end(voice_mono, LAT_LB);
        }
        fxc_o = j; fxc_e = j + 32u; fxc_n = LAT_LB;
        fx_process(voice_mono, ob, LAT_LB);
    }
    if (lat_whole && !o) rh_side_on = 0;        /* (the voices CC 10 ended: as FR_C1) */
    if (e == LAT_LB) {                          /* the block's end */
#if defined(DINGHY_HOST) && !defined(DINGHY_WEB)
        if (!lat_whole) host_race_check();
#endif
        blk_ph[0] = tw_ph; blk_ph[1] = cp_ph; blk_ph[2] = ph_ph; blk_ph[3] = lfo_ph; blk_ph[4] = bar_mot_ph;
        blk_ms = lat_ms0;
        blk_n = blk_n + 1u;
        lat_o = 0;
    } else
        lat_o = e;
#ifndef DINGHY_HOST
    us = (fm1_ticks() - t0) / 24u;
    prof_us = us;
    if (us > prof_max_us) prof_max_us = us;
    prof_over = us > 5000u * FR_LAT_HALF / LAT_LB ? prof_over + 1u : 0u;   /* (two calls over 5.0 ms x n / 256) */
    if (prof_over >= 2u) { eng_shed_req = 1; prof_over = 0; }
#endif
}
static int lat_mid(void) { return lat_o != 0u; }   /* (the main loop: a block under way, FR_LAT && FR_C1 above) */
#else
/* noinline (0.9.5): with the filter and the tremolo out of it, app_audio became small enough for the compiler to
 * inline it into the audio interrupt (fm1_alnk0_irq): its own function, as before (tools/build.py counts its loops) */
static __attribute__((noinline)) void app_audio(int32_t *out, uint32_t n)
{
    uint32_t ms0 = fm1_ms;                         /* (the block's start: the clock's phase lock, tempo.c) */
#ifndef DINGHY_HOST
    uint32_t t0 = fm1_ticks(), us;
#endif
#if defined(FR_FAULT) && FR_C1 && !defined(DINGHY_HOST)
    FLT_BURN(flt_c0);                              /* (FR_FAULT: core 0's extra load, CC 117; inside the measured ISR) */
#endif
#if defined(RH_PROF_STAGES) && !defined(DINGHY_HOST)
    prof_st_t = t0;
#endif
#if FR_C1
    if (fx_reset_req || !fr_c1_live()) {         /* CC 10's block, or one core: core 0, whole */
        int rst = fx_reset_req;
        eng_render(c1_mono, n);
#if defined(DINGHY_HOST) && !defined(DINGHY_WEB)
        host_race_check();
#endif
        PROF_STAMP(1);
        c1_job.mono = c1_mono; c1_job.out = out; c1_job.n = n; c1_job.o = 0; c1_job.e = n;
#if C1_PRE_C0
        fxc_front_whole = 1;                    /* (the whole chain here, the front over the block at once, as before) */
#endif
        c1_fx_job(0);
        if (rst) rh_side_on = 0;                /* (the voices CC 10 ended: as one core) */
    }
#if C1_STREAM
    else {
        uint32_t j, k = n / C1_SUB, solo = 0, d;
        int r;
#if APP_TAIL_EARLY
        /* the tail's pieces early (platform.c tail_early) only on frames no later effect touches: the silence gate
         * (fx.c fx_out, at the block's end over all of out) stays out of this block: open, not falling, and its hold
         * at least two blocks away (read before core 1 starts: only its block end writes them) */
        uint32_t tail_ok = gate_g == 32768 && gate_tgt == 32768 && gate_quiet + 1u < GATE_HOLD && !fx_p[FXP_RAW];
#endif
        c1_job.mono = c1_mono; c1_job.out = out; c1_job.n = n;
        c1_rdy = 0; c1_fxd = 0;
#if defined(C1PF_ON)
        c1_pf_t0 = t0;
#endif
#if C1_PRE_C0
        fxc_front_whole = 0; fxf_done = 0; fxf_k = k;   /* (each chunk's front on either core: c1_front_take) */
        uint32_t ftk = 0;
#endif
        fr_c1_sync();
        if (!fr_c1_run(c1_stream_job, 0)) { solo = 1; fx_pre_c(); }
#if defined(C1PF_ON)
        uint32_t pv = 0, pt, eb, c0d = 0;
        pt = fm1_ticks();
#endif
        eng_begin(n);
#if defined(C1PF_ON)
        eb = fm1_ticks() - pt;
        C1PF(45, eb);
#endif
        for (j = 0; j < C1_SUB; j++) {
#if defined(C1PF_ON)
            pt = fm1_ticks();
#endif
            eng_chunk(c1_mono, j * k, j * k + k);   /* core 0: chunk j's voices */
            if (j + 1u == C1_SUB) {
                eng_end(c1_mono, n);
#if defined(C1PF_ON)
                c0d = fm1_ticks() - t0;
#endif
                C1PF(16, fm1_ticks() - t0);
            }
#if defined(C1PF_ON)
            pv += fm1_ticks() - pt;
#endif
#if C1_PRE_C0
            if (!solo && c1_front_take(j, k)) { fxf_chunk(c1_mono, j * k, j * k + k, n); ftk++; }   /* core 0: chunk
                                                 * j's COMP, EQ, DRIVE, FILTER (fx.c C1_PRE_C0); else core 1's */
#endif
#ifndef DINGHY_HOST
            if (!solo && !fr_c1_busy()) {       /* (the job over before the block's end: refused, or core 1 held)
                                                 * core 0 does the rest */
                r = fr_c1_wait_us(200u);
                (void)r;
                solo = 1;
            }
#endif
            if (solo) {
                fr_c1_sync();
                d = c1_fxd;
                if (d < j * k + k) { c1_job.o = d; c1_job.e = j * k + k; c1_fx_job(0); c1_fxd = j * k + k; }
            } else {
                fr_c1_sync();
                c1_rdy = j * k + k;             /* core 1: these frames are ready */
                fr_c1_sync();
#ifdef DINGHY_HOST
                if (fr_c1_host_tick()) c1_stream_step();
#endif
            }
        }
#if defined(DINGHY_HOST) && !defined(DINGHY_WEB)
        host_race_check();
#endif
        PROF_STAMP(1);
        C1PF(17, pv);
#if C1_PRE_C0
        C1PF(44, ftk * 24u);                    /* (C1_PROF: the chunks whose front core 0 ran, as "us") */
        (void)ftk;
#endif
        if (!solo) {
#ifndef DINGHY_HOST
            uint32_t el = (fm1_ticks() - t0) / 24u, wu = el + 200u < C1_DEADLINE_US ? C1_DEADLINE_US - el : 200u;
#if APP_TAIL_EARLY
            if (tail_ok) {                      /* core 0's wait: the tail of each chunk core 1 has finished */
                uint32_t tw = fm1_ticks(), dl = wu * FM1_TICKS_PER_US, sp;
                uint32_t done = 0, x;
                while (fr_c1_busy() && fm1_ticks() - tw < dl) {
                    fr_c1_sync();
                    x = c1_fxd;
                    fr_c1_sync();
                    if (x == c1_fxd && x > done && x <= n && !(x & 31u)) { tail_early(x); done = x; }   /* (read twice) */
                    else fr_c1_pause();
                }
                sp = (fm1_ticks() - tw) / FM1_TICKS_PER_US;
                C1PF(21, fm1_ticks() - tw);     /* (C1_PROF: this wait, item 19 the one after it) */
                wu = sp < wu ? wu - sp : 1u;    /* (the wait's rest: late at the same time as without the pieces) */
            }
#endif
#if defined(C1PF_ON)
            pt = fm1_ticks();
#endif
            r = fr_c1_wait_us(wu);
#if defined(C1PF_ON)
            C1PF(19, fm1_ticks() - pt);
#endif
#else
            r = fr_c1_wait_us(C1_DEADLINE_US);
            if (!r) while (c1_fxd < n) c1_stream_step();   /* (the host twin: core 1's rest) */
#endif
            fr_c1_sync();
            d = c1_fxd;
            if (r && d < n) { c1_job.o = d; c1_job.e = n; c1_fx_job(0); c1_fxd = n; }   /* (refused / late: core 0) */
        }
#if defined(C1PF_ON)
        {   /* the snapshot (items 46-51): this block's own values, kept when it ended later than the one kept */
            static uint32_t pc_blk = 0xFFFFu;
            uint32_t end = fm1_ticks() - t0;
            if (c1_pf_pc) { c1_pf_pc = 0; pc_blk = 0; } else if (pc_blk < 0xFFFFu) pc_blk++;
            if (end > prof_st_max[46]) {
                prof_st_max[46] = end; prof_st_max[47] = c0d; prof_st_max[48] = pv; prof_st_max[49] = eb;
                prof_st_max[50] = solo ? 1u : c1_pf_d22; prof_st_max[51] = (pc_blk < 600u ? pc_blk : 600u) * 24u + 24u;
            }
        }
#endif
    }
#else
    else {
        uint32_t j, k = n / C1_SUB, posted = 0, nch = C1_SUB, co, ce;
#ifdef C1_EDGES
        if (n == 256u) nch = C1_NED;            /* (uneven chunks: c1_ed's edges) */
#endif
#if defined(C1PF_ON)
        uint32_t pw = 0, pv = 0, pt;
        c1_pf_t0 = t0;
#endif
        void (*jf)(uint32_t) = c1_pre_job;      /* (the job posted: what core 0 runs if it is refused or late) */
        c1_job.mono = c1_mono; c1_job.out = out; c1_job.n = n;
        posted = fr_c1_run(c1_pre_job, 0);
        if (!posted) c1_pre_job(0);
        eng_begin(n);
        for (j = 0; j < nch; j++) {
#ifdef C1_EDGES
            if (n == 256u) { co = c1_ed[j]; ce = c1_ed[j + 1u]; } else
#endif
            { co = j * k; ce = co + k; }
#if defined(C1PF_ON)
            pt = fm1_ticks();
#endif
            eng_chunk(c1_mono, co, ce);         /* core 0: chunk j's voices */
            if (j + 1u == nch) { eng_end(c1_mono, n); C1PF(16, fm1_ticks() - t0); }
#if defined(C1PF_ON)
            pv += fm1_ticks() - pt;
#endif
            if (posted) {                       /* chunk j - 1's effects: done, or core 0 does them */
                int r;
#ifndef DINGHY_HOST
                uint32_t el = (fm1_ticks() - t0) / 24u;
#if defined(C1PF_ON)
                pt = fm1_ticks();
                r = fr_c1_wait_us(el + 200u < C1_DEADLINE_US ? C1_DEADLINE_US - el : 200u);
                pw += fm1_ticks() - pt;
#else
                r = fr_c1_wait_us(el + 200u < C1_DEADLINE_US ? C1_DEADLINE_US - el : 200u);
#endif
#else
                r = fr_c1_wait_us(C1_DEADLINE_US);
#endif
                if (r) jf(0);                   /* (refused -2: core 1 stays on; late / held -1) */
            }
            c1_job.o = co; c1_job.e = ce;
            jf = c1_fx_job;
            posted = fr_c1_run(c1_fx_job, 0);   /* core 1: chunk j's effects, from now */
            if (!posted) c1_fx_job(0);
        }
#if defined(DINGHY_HOST) && !defined(DINGHY_WEB)
        host_race_check();
#endif
        PROF_STAMP(1);
        C1PF(20, pw); C1PF(17, pv);
        if (posted) {
            int r;
#ifndef DINGHY_HOST
            uint32_t el = (fm1_ticks() - t0) / 24u;
#if defined(C1PF_ON)
            pt = fm1_ticks();
            r = fr_c1_wait_us(el + 200u < C1_DEADLINE_US ? C1_DEADLINE_US - el : 200u);
            C1PF(19, fm1_ticks() - pt);
#else
            r = fr_c1_wait_us(el + 200u < C1_DEADLINE_US ? C1_DEADLINE_US - el : 200u);
#endif
#else
            r = fr_c1_wait_us(C1_DEADLINE_US);
#endif
            if (r) c1_fx_job(0);
        }
    }
#endif
    if (c1_nv > FR_C1_NV1 && !fr_c1_live()) c1_one_core();
    fr_c1_block_end();
#else
    eng_render(voice_mono, n);
#if defined(DINGHY_HOST) && !defined(DINGHY_WEB)
    host_race_check();
#endif
    PROF_STAMP(1);
    fx_process(voice_mono, out, n);
#endif
    PROF_STAMP(15);
#if FELUCCA_UAC_TONE == 2
    {   /* bench (BUGHUNT #24, builds with APP_DEFS=-DFELUCCA_UAC_TONE=2 only): the app's output replaced by triangles of
         * period 147 frames (300 Hz, L and R in antiphase, -12 dBFS) after the engine and the effects ran (their CPU
         * load stays), so the platform's tail, the USB tap, the 44.1 -> 48 kHz resampler, the ring and the rate
         * adjustment carry them as they carry music: 147 frames in are exactly 160 out, so the recording repeats
         * itself every 160 frames bit for bit (USB VOL fixed: the knob does not scale it); tools/hil_usb_bench.py */
        static uint32_t tph;
        uint32_t i;
        for (i = 0; i < n; i++, tph = tph == 146u ? 0u : tph + 1u) {
            int32_t v = (int32_t)(tph < 74u ? tph : 147u - tph) * 222 - 8200;
            out[2u * i] = v;
            out[2u * i + 1u] = -v;
        }
    }
#endif
    blk_ph[0] = tw_ph; blk_ph[1] = cp_ph; blk_ph[2] = ph_ph; blk_ph[3] = lfo_ph; blk_ph[4] = bar_mot_ph;
    blk_ms = ms0;                                  /* the LFOs at this block's end, for the clock's phase lock (tempo.c) */
    blk_n = blk_n + 1u;
#ifndef DINGHY_HOST
    us = (fm1_ticks() - t0) / 24u;                 /* 24 MHz ticks -> us (a constant divide) */
    prof_us = us;
    if (us > prof_max_us) prof_max_us = us;
    prof_over = us > 5000u ? prof_over + 1u : 0u;  /* two blocks over 5.0 ms of the 5.8 ms: shed a voice (every voice
                                                    * struck with every effect on: ~3.9 ms the Rhodes' 9, ~3.6 ms the
                                                    * bars' 9; tools/hil_cpu.py) */
    if (prof_over >= 2u) { eng_shed_req = 1; prof_over = 0; }
#endif
}
#endif


/* ---- the sustain pedal: REC held, or latched by a tap; MIDI CC 64 too. Either holds the dampers off; a CC 64 below 64
 * (the MIDI pedal let up) also releases the latch. */
#define BTN_SUSTAIN BTN_REC
#define SUS_TAP_MS 250u                         /* a press shorter than this is a tap: it latches */
#define NKEYS 27u
static uint8_t sus_held, sus_latched, sus_midi, sus_was_latched;
static uint32_t sus_t;

#if BOARD_SMK37
static uint8_t smk_sus;                         /* the SMK-37's SUSTAIN pad or its pedal jack (frodhes_smk.h) */
static void sustain_update(void) { eng_q(EV_PEDAL, 0, sus_held || sus_latched || smk_sus ? 127u : sus_midi); ui_mark(E_HEADER); }
#else
static void sustain_update(void) { eng_q(EV_PEDAL, 0, sus_held || sus_latched ? 127u : sus_midi); ui_mark(E_HEADER); }
#endif

FR_COLD static void sustain_button(uint32_t pressed, uint32_t released)
{
    if (pressed >> BTN_SUSTAIN & 1u) {
        sus_held = 1; sus_t = fm1_ms; sus_was_latched = sus_latched;
    } else if (sus_held && (released >> BTN_SUSTAIN & 1u || !(fm1_in.buttons >> BTN_SUSTAIN & 1u))) {
        sus_held = 0;
        sus_latched = fm1_ms - sus_t < SUS_TAP_MS ? !sus_was_latched : 0;   /* a tap flips the latch, a hold clears it */
    } else
        return;
    sustain_update();
}

/* MIDI CC: every parameter's CC from the PARAMS table (the panel CC map, after a vintage stage keyboard's: switch CCs 0-42 off,
 * 43-85 A, 86-127 B; TYPE in bands of 32), CC 64 sustain (continuous: half-pedal), 120/123 all off,
 * 119 developer: bypass the effects (tests of the voice engine); the other developer CCs below (2 3 4 8 9 10 11 116) */
FR_COLD static void midi_cc(uint32_t cc, uint32_t v)
{
    uint32_t id;
    if (cc == 64u) {                            /* a MIDI pedal let up also releases the REC latch */
        sus_midi = (uint8_t)v; if (v < 64u) sus_latched = 0;
        sustain_update(); return;
    }
    if (cc == 121u) { eng_bend_reset(); return; }               /* reset all controllers: the pitch bend to 0 */
    if (cc == 119u) { fx_set(FXP_RAW, v >= 64u); return; }
    if (cc == 9u) { bar_budget_force = (uint8_t)v; return; }   /* developer: the bar engine's mode cap (0 = auto) */
    if (cc == 10u) { if (v >= 64u) { fx_reset_req = 1; drv_rst_req = 1; lk_reset = 1; } return; }   /* developer: every LFO / line /
                                                                * noise to its boot state (fx.c; the drive's TYPEs: drive.c), and
                                                                * the FM-1's own beat from here (a synced LFO's cycle starts with it) */
    if (cc == 3u) { ui_testpat = v >= 64u; return; }            /* developer: the colour test pattern (ui.c) */
    if (cc == 2u) { ui_look = (uint8_t)(v < MT_NLOOKS ? v : MT_NLOOKS - 1u); return; }   /* developer: the METERS
                                                        * colour candidate, 0 A 1 B 2 C (ui.c MT_LOOKS; not saved) */
    if (cc == 11u) { ui_cards = (uint8_t)(v < UI_CARDS_N ? v : UI_CARDS_N - 1u); return; }   /* developer: the rows'
                                                        * design variant, 0 TODAY 1 FADER 2 LINE 3 A 4 B 5 C (ui.c; not saved) */
    if (cc == 4u) {                                    /* developer: the battery query (ui.c, for calibrating its
                                                        * thresholds): CC 4 / 5 = the smoothed 10-bit reading (MSB = raw
                                                        * >> 3, LSB = raw & 7), CC 6 = the segments shown (4 = USB power) */
        int32_t r = batt_raw();
        midi_send(0xB0, 4, (uint32_t)r >> 3 & 127u); midi_send(0xB0, 5, (uint32_t)r & 7u); midi_send(0xB0, 6, batt_shown());
        return;
    }
    if (cc == 8u) { batt_sim = (uint8_t)v; return; }           /* developer: a simulated battery reading (v x 8; 0 = the ADC) */
    if (cc == KV_CC_MODE || cc == KV_CC_QUERY) { kv_dev_cc(cc, v); return; }   /* developer: key velocity (keyvel.h) */
#if defined(FR_FAULT) && FR_C1 && !defined(DINGHY_HOST)
    if (cc == 117u) { flt_c0 = (uint8_t)v; return; }    /* FR_FAULT: core 0's extra load (value & 15 x 100 us, & 64 flash) */
    if (cc == 118u) { flt_c1 = (uint8_t)v; return; }    /* FR_FAULT: core 1's extra load, a block */
#endif
    if (cc == 111u) { fx_bypass = v >= 64u; ui_mark(E_HEADER); return; }    /* the FX button's bypass (0.8) */
    if (cc == 40u) { vresp_set(v * VRESP_N >> 7); ui_mark(E_CARDS); return; }   /* MIDI RESPONSE, the velocity
                                                        * response in VRESP_N bands (two: 0-63 A, 64-127 B; three: 0-42,
                                                        * 43-85, 86-127; params.c N_VRESP): the next strike; saved with the
                                                        * settings */
    if (cc == 114u) { set.usb_fixed = v >= 64u; usb_pre_master = set.usb_fixed; set_dirty = 1; ui_mark(E_CARDS); return; }   /* USB VOL */
#if FELUCCA_UAC_LOCK == 1 && !defined(DINGHY_HOST)
    if (cc == 116u && v == 22u) {                      /* the USB lock's query (CC 116 = 22): item 22 alone, the clock
                                                        * correction (0.1 ppm + 8192); not in the full reply (the MIDI
                                                        * out ring holds 64) */
        uint32_t u = (uint32_t)(uac.lk_u10 + 8192);
        usb_health_send(22, u > 16383u ? 16383u : u);
        return;
    }
#endif
#if FR_C1 && !defined(DINGHY_HOST)
    if (cc == 116u && (v == 30u || v == 31u)) {        /* FR_C1: core 1's items (hal/fm1_core1.h fr_c1_info), CC 100 id
                                                        * / 101-102 value as usb_health_reply's, each waiting (up to
                                                        * 50 ms) for room in the 64-message MIDI out ring. 30: the status,
                                                        * items 30 + FR_C1_INFO_* (30 the state: 0 never started, 1 live,
                                                        * held for good: 2 refusals too often, 3 a late job, 4 no answer
                                                        * at start, 5 the rails not raised, 6 a fault of core 1, 7 parked,
                                                        * 8 the mailbox not as left; 31 / 32 jobs done low / high 14 bits,
                                                        * 33 jobs refused (core 0 did them), 34 core 1's bad reads, 35 the
                                                        * longest wait (us), 36 / 37 VDC14 / SYSVDD as the boot loader left
                                                        * them, 38 / 39 now, 40 core 1's fault vector + 1, 41 its stack's
                                                        * deepest (B), 42 / 43 read-again recoveries on core 1 / core 0,
                                                        * 44 late jobs, 45 holds for good, 46 core 1's busiest block (us),
                                                        * 47 the voices a strike may take); 31: core 1's fault record
                                                        * after a fault of its own (items 50 on, each word as 3 items) */
        uint32_t k, k0 = v == 30u ? 0u : FR_C1_INFO_N, k1 = v == 30u ? FR_C1_INFO_N + 1u : fr_c1_info_n(), t1;
        for (k = k0; k < k1; k++) {
            t1 = fm1_ticks();
            while (usb.config && mo_w - mo_r > MQ - 3u && fm1_ticks() - t1 < 50000u * FM1_TICKS_PER_US)
                fm1_wdt_feed();
            if (v == 30u) usb_health_send(30u + k, k < FR_C1_INFO_N ? fr_c1_info(k) : c1_nv);
            else usb_health_send(50u + k - FR_C1_INFO_N, fr_c1_info(k));
        }
#if FR_C1 && !defined(DINGHY_HOST)
        if (v == 30u) {                                /* 48 core 1's most work in a block, 49 its least
                                                        * wait (us; since the last read) */
            uint32_t wm = flt_work_max / FM1_TICKS_PER_US, im = flt_idle_min;
            flt_work_max = 0; flt_idle_min = 0xFFFFFFFFu;
            im = im == 0xFFFFFFFFu ? 16383u : im / FM1_TICKS_PER_US;
            for (k = 0; k < 2u; k++) {
                t1 = fm1_ticks();
                while (usb.config && mo_w - mo_r > MQ - 3u && fm1_ticks() - t1 < 50000u * FM1_TICKS_PER_US)
                    fm1_wdt_feed();
                usb_health_send(48u + k, k ? (im > 16383u ? 16383u : im) : (wm > 16383u ? 16383u : wm));
            }
        }
#endif
        return;
    }
    if (cc == 116u && v == 32u) {                      /* the last boot's reason and core 0's last crash (hal/fm1_irq.h
                                                        * fm1_crash, kept in .noinit over the reboot; 0 without one): 14
                                                        * words, each as 3 items of 14 bits from item 86 (CC 100 / 101-102
                                                        * as above): the P33 reset source (bit 2 the watchdog, 6 soft),
                                                        * RST_SRC, the crashes counted, the vector, pc, rets, sp, emu,
                                                        * dbg, the uptime (ms), the branch trace (4). tools/hil_c1_soak.py
                                                        * reads it after a reset */
        uint32_t w[14], k, t1, ok = fm1_crash.magic == FM1_CRASH_MAGIC;
        w[0] = fm1_boot.p3_rst; w[1] = fm1_boot.rst_src;
        w[2] = ok ? fm1_crash.count : 0u; w[3] = ok ? fm1_crash.vec : 0u; w[4] = ok ? fm1_crash.pc : 0u;
        w[5] = ok ? fm1_crash.rets : 0u; w[6] = ok ? fm1_crash.sp : 0u; w[7] = ok ? fm1_crash.emu : 0u;
        w[8] = ok ? fm1_crash.dbg : 0u; w[9] = ok ? fm1_crash.uptime_ms : 0u;
        for (k = 0; k < 4u; k++) w[10u + k] = ok ? fm1_crash.etm[k] : 0u;
        for (k = 0; k < 42u; k++) {
            t1 = fm1_ticks();
            while (usb.config && mo_w - mo_r > MQ - 3u && fm1_ticks() - t1 < 50000u * FM1_TICKS_PER_US)
                fm1_wdt_feed();
            usb_health_send(86u + k, w[k / 3u] >> (14u * (k % 3u)) & 16383u);
        }
        return;
    }
#endif
#define FR_STK_MARK 0x53544B30u                /* (app_main: core 0's user stack paint; the SMK-37 has no FR_USB_HOST) */
#if FR_USB_HOST
    if (cc == 116u && v == 33u) {                      /* developer: the USB host's record (usb_host.c), CC 100 id /
                                                        * 101-102 value from item 50 (as CC 116 = 31's: one query at a
                                                        * time): the state, the last enumeration step that failed,
                                                        * connects, losses, control errors, packets, events (14 bits),
                                                        * packets held, packets sent, EP0 size, the IN endpoint, the hub's
                                                        * address, then the last device descriptor (18 items) */
        uint32_t w[30], k, t1;
        w[0] = uh.state; w[1] = uh.last_err; w[2] = uh.connects; w[3] = uh.faults; w[4] = uh.ctl_err;
        w[5] = uh.pkts; w[6] = uh.events; w[7] = uh.held; w[8] = uh.tx_pkts; w[9] = uh.mps0; w[10] = uh.in_ep;
        w[11] = uh.hub;
        for (k = 0; k < 18u; k++) w[12u + k] = uh.dd[k];
        for (k = 0; k < 30u; k++) {
            t1 = fm1_ticks();
            while (usb.config && mo_w - mo_r > MQ - 3u && fm1_ticks() - t1 < 50000u * FM1_TICKS_PER_US)
                fm1_wdt_feed();
            usb_health_send(50u + k, w[k] & 16383u);
        }
        return;
    }
    if (cc == 116u && v == 35u) {                      /* developer: core 0's user stack, the bytes it has used (painted
                                                        * at app_main: the deepest word no longer marked), CC 100 id 80 /
                                                        * 101-102 the bytes / 4 */
        const uint32_t *w = (const uint32_t *)(uintptr_t)_ustack_lo, *top = (const uint32_t *)(uintptr_t)_sstack_lo - 64;
        while (w < top && *w == FR_STK_MARK) w++;
        usb_health_send(80u, (uint32_t)(top - w) & 16383u);
        return;
    }
    if (cc == 116u && v == 34u) {                      /* developer: the port a USB host for 2 minutes, then the computer's
                                                        * again (a test with the cable moved by hand) */
        uh.until = fm1_ms + 120000u;
        if (!uh.until) uh.until = 1;
        uh_switch(1);
        return;
    }
#endif
    if (cc == 116u) {                                  /* profiler query: CC 116 -> CC 116/117 = max audio us (MSB, LSB
                                                        * of us / 4), CC 118 = this block's (us / 32), CC 115 = voices shed
                                                        * (mod 128); then the max resets */
        uint32_t mx = prof_max_us >> 2;
        if (mx > 16383u) mx = 16383u;
        midi_send(0xB0, 116, mx >> 7); midi_send(0xB0, 117, mx & 127u);
        midi_send(0xB0, 118, prof_us >> 5 > 127u ? 127u : prof_us >> 5);
        midi_send(0xB0, 115, eng_shed_count() & 127u);
        midi_send(0xB0, 112, bar_prof_cap > 127u ? 127u : bar_prof_cap);   /* the bar engine: the lowest mode cap */
        midi_send(0xB0, 113, bar_prof_used > 127u ? 127u : bar_prof_used); /* and the most live upper modes */
        bar_prof_cap = 0xFFFFu; bar_prof_used = 0;
#ifndef DINGHY_HOST
        usb_health_reply();
#endif
#if defined(RH_PROF_STAGES) && !defined(DINGHY_HOST)
        for (id = 1; id < PROF_NST; id++) {           /* the stage maxima (us), then they reset */
            uint32_t su = prof_st_max[id] / 24u;
            if (!prof_st_max[id]) continue;           /* a stage without a stamp (the MIDI out ring holds 64) */
#if defined(C1PF_ON)
            { uint32_t t1 = fm1_ticks();             /* (more stages than the ring holds: room for each) */
              while (usb.config && mo_w - mo_r > MQ - 3u && fm1_ticks() - t1 < 50000u * FM1_TICKS_PER_US) fm1_wdt_feed(); }
#endif
            if (su > 16383u) su = 16383u;
            midi_send(0xB0, 97, id); midi_send(0xB0, 98, su >> 7); midi_send(0xB0, 99, su & 127u);
            prof_st_max[id] = 0;
        }
#endif
        prof_max_us = 0;
        return;
    }
    if (cc >= 52u && cc <= 55u) {                      /* the arpeggiator (0.9): 52 MODE 0..5 (0 off), 53 RATE 0..5,
                                                        * 54 OCTAVES 0..3 (= 1..4), 55 GATE 10..100 % */
        if (cc == 52u) { ARP_MODE = (uint8_t)(v > 5u ? 5u : v); if (ARP_MODE) ARP_LAST = ARP_MODE; else arp_clear(); }
        else if (cc == 53u) ARP_RATE = (uint8_t)(v > 5u ? 5u : v);
        else if (cc == 54u) ARP_OCT = (uint8_t)(v > 3u ? 3u : v);
        else ARP_GATE = (uint8_t)(v < 10u ? 10u : v > 100u ? 100u : v);
        ui_mark(E_CARDS); ui_mark(E_FOOTER);             /* DELAY's hint: SEL is HOLD while the arp is on */
        return;
    }
    if (cc >= 56u && cc <= 63u) {                      /* chord mode and the sequencer (0.9.1): 56 TYPE 0..14, 57
                                                        * INVERSION 0..3, 58 VOICING 0..2, 59 STRUM 0..12 (x 5 ms); 60 play
                                                        * (>= 64) / stop, 61 BARS 1..16, 62 QUANT 0..5, 63 recording */
        if (cc == 56u) { CH_TYPE = (uint8_t)(v < CH_NTYPE ? v : CH_NTYPE - 1u); if (CH_TYPE) CH_LAST = CH_TYPE; }
        else if (cc == 57u) CH_INV = (uint8_t)(v > 3u ? 3u : v);
        else if (cc == 58u) CH_VOICE = (uint8_t)(v > 2u ? 2u : v);
        else if (cc == 59u) CH_STRUM = (uint8_t)(v > 12u ? 12u : v);
        else if (cc == 60u) { if ((v >= 64u) != (seq_play != 0)) seq_toggle_play(); }
        else if (cc == 61u) { SQ_BARS = (uint8_t)(v < 1u ? 1u : v > 16u ? 16u : v); sq_roll_dirty = 1; }
        else if (cc == 62u) { SQ_QUANT = (uint8_t)(v > 5u ? 5u : v); sq_roll_dirty = 1; }
        else { if ((v >= 64u) != (seq_rec != 0)) seq_toggle_rec(); }
        ui_mark(E_CARDS); ui_mark(E_FOOTER);
        return;
    }
    if (cc >= 43u && cc <= 46u) {                      /* the sequencer's edits: 43 CLEAR (>= 64), 44 UNDO (>= 64),
                                                        * 45 ERASE (>= 64 on), 46 SWING 50..75 */
        if (cc == 43u && v >= 64u) seq_clear();
        else if (cc == 44u && v >= 64u) seq_undo();
        else if (cc == 45u) sq_erase = v >= 64u;
        else if (cc == 46u) { SQ_SWING = (uint8_t)(v < 50u ? 50u : v > 75u ? 75u : v); sq_roll_dirty = 1; }
        ui_mark(E_CARDS); ui_mark(E_FOOTER);
        return;
    }
    if (cc == 79u) {                                   /* the bar types: each TYPE of the bar engine (TYPE_ENGINE 1) from
                                                        * its TYPE_CC79 value up to the next one's: VIBES 0..95 (every
                                                        * value 0.9.3 used for it up to 95, 0 and 64 included), MARIMBA
                                                        * 96..127 (0.9.4). CC 80: the electric pianos, WHURLI included
                                                        * (params.c TYPE_CC80) */
        uint32_t t, pick = 4u;
        for (t = 0; t < N_TYPE_N; t++) if (TYPE_ENGINE[t] == 1u && v >= TYPE_CC79[t]) pick = t;
        type_pick((int32_t)pick);                      /* (a TYPE change: the motor starts) */
        ui_mark_param(P_TYPE);
        return;
    }
    if (cc == 120u || cc == 123u) {                    /* all notes off: every MIDI note is let go as if its note-off
                                                        * came (0.9.3: a lost note-off left that note dead, and the
                                                        * arpeggiator playing it), then the dampers on everything */
        uint32_t n;
        out_quiet_off = 1;                             /* (one EV_ALL_OFF below damps them all) */
        for (n = 0; n < 128u; n++) src_off(SRC_MIDI + n);
        out_quiet_off = 0;
        eng_q(EV_ALL_OFF, 0, 0);
        return;
    }
    if (cc == 85u) {                                   /* the combined CHO/PHA switch: off / chorus / phaser (one) */
        param_set(P_CP_SW, v >= 43u && v < 86u); param_set(P_PH_SW, v >= 86u);
        ui_mark_param(P_CP_SW);
        return;
    }
    if ((cc == 86u || cc == 87u) && PV(P_PH_SW) && !PV(P_CP_SW)) cc += 13u - 86u;   /* the panel map: the phaser's */
    for (id = 0; id < P_COUNT; id++)
        if (PARAMS[id].cc && PARAMS[id].cc == cc) {        /* cc 0: a parameter without a CC */
            int32_t x = (int32_t)v;
            if (id == P_TW_MODE) x = v >= 64u;          /* PAN 0..63, AM 64..127 (records v3: MOTOR, 112..127 on a bar
                                                        * TYPE, is the motor's own CC 47 now) */
            else if (id == P_DRV_SW) x = drv_cc84(v);   /* the drive TYPE by band (params.c DRV_CC84) */
            else if (PARAMS[id].hi == 2u) x = v < 43u ? 0 : v < 86u ? 1 : 2;
            else if (id == P_TYPE) x = (int32_t)TYPE_CC80[(v & 127u) * 5u >> 7];   /* the electric pianos in five bands (params.c
                                                        * TYPE_CC80); bar types: CC 79 */
            else if (PARAMS[id].hi < 127u) x = (int32_t)(v * (PARAMS[id].hi + 1u) >> 7);
            if (id == P_CMP_SW && x && !PV(P_CMP_SW)) cmp_wake(1);   /* CC 106 on: as the panel (ui.c cmp_wake) */
            else if (id == P_TYPE) type_pick(x);        /* as ALGORITHM: WHURLI starts at its neutral voicing */
            else param_set(id, x);
            if (id == P_DL_SYNC || id == P_TW_SYNC || id == P_CP_SYNC || id == P_PH_SYNC || id == P_MOT_SYNC ||
                id == P_LFO_SYNC) tempo_sync_publish();   /* (LFO SYNC by CC 77 kept its free rate: the audit) */
            ui_mark_param(id);
            return;
        }
}

/* a note the pedal holds and a voice still sounds (the per-key LEDs under sustain; notes.c ped.sus) */
FR_COLD static int note_sustained(uint32_t n)
{
    return n < 128u && ped.sus[n >> 5] >> (n & 31u) & 1u && eng_note_sounding(n);
}

#if BOARD_SMK37
#include "frodhes_smk.h"   /* the SMK-37's app layer: velocity, the outer keys, pads, faders, wheels, the pedal, its
                            * buttons and lights, the panel check (hooks below) */
#else
#define FR_KEY_VEL(k) kv_vel(k)                  /* the FM-1's keys: their velocity (keyvel.c, TOUCH) */
#endif
#if MO_ON
#include "midi_out.c"                            /* MIDI out: the controllers, the SMK's wheels, the clock (mo_poll) */
#else
#define mo_poll() ((void)0)
#define mo_clock() ((void)0)
#endif
#if !defined(DINGHY_PLUGIN) && !defined(DINGHY_MOVE)
#include "ext_vel.h"                             /* (tools/gen_ext_vel.py) */
_Static_assert(sizeof EXT_VEL / sizeof EXT_VEL[0] == N_TYPE_N, "ext_vel.h: a table a TYPE");
/* an external note's velocity (notes.c vel_in; 0.9.17): even in loudness, the same on every TYPE: v1 the engine's
 * softest, v127 its loudest, each step in between an equal step in dB (the velocity whose level, in the TYPE's
 * table, is nearest (v - 1) / 126 of the span). TOUCH and KEY VEL are the unit's own keys' (the FM-1's keys,
 * the SMK-37's keybed): an external keyboard brings its own curve */
static uint32_t fr_ext_vel(uint32_t v)
{
    const uint16_t *t = EXT_VEL[PV(P_TYPE) < N_TYPE_N ? PV(P_TYPE) : 0u];
    uint32_t want, a = 0, b = 126u;
    if (v < 1u) v = 1u;
    if (v > 127u) v = 127u;
    want = ((v - 1u) * 65535u + 63u) / 126u;
    while (a < b) { uint32_t m = (a + b) >> 1; if (t[m] >= want) b = m; else a = m + 1u; }   /* the first at or above */
    if (a && want - t[a - 1u] < t[a] - want) a--;      /* or the one below, if nearer */
    return a + 1u;
}
#endif

/* the settings' auto save (params.c settings_record: the system setup, the sound as last loaded or saved, the tempo
 * set by hand): written 2 s after the record last changed and only when silent (the erase stalls the audio). A knob,
 * a CC or the MIDI clock leaves the record as it is, so they never write; nor restart the wait of a setup change.
 * The save runs beside the main loop, a slice of <= ~0.3 ms a pass (platform.c settings_save_start / _poll): one
 * call held the loop ~100 ms, and a MIDI note 2 s after a Program Change (the preset the record names) came ~100 ms
 * late over USB, later still over TRS (FM-1, hil_midi_parity, 2026-10-25; tests/scripts/pc_stall.txt) */
static settings_t set_pend, set_saved;          /* the record waiting to be written; the one written (or loaded) */
static uint32_t set_pend_t;
static uint8_t set_pend_new;                    /* set_pend is not what the flash holds */
static uint8_t set_saving KV_BSS(set_saving);                       /* a save runs (settings_save_poll) */
FR_COLD static int set_save_busy(void) { return set_saving; }   /* (seq.c seq_save_poll: not while it runs) */
static uint32_t set_chk_t;
FR_COLD static void settings_poll(void)
{
    if (set_saving && settings_save_poll() != 1) set_saving = 0;
    if (set_dirty || fm1_ms - set_chk_t >= 250u) {  /* (also every 250 ms: a setup change that marked nothing) */
        static settings_t r;
        set_dirty = 0;
        set_chk_t = fm1_ms;
        settings_record(&r);
        if (memcmp(&r, &set_pend, sizeof r)) { set_pend = r; set_pend_t = fm1_ms; }
        set_pend_new = memcmp(&set_pend, &set_saved, sizeof r) != 0;
    }
    if (!set_saving && set_pend_new && fm1_ms - set_pend_t > 2000u && eng_idle() && fx_quiet() &&
        !seq_save_busy()) {                     /* (the pattern's save runs: next pass; neither busy-finishes the other) */
        set_saved = set_pend;                   /* (written from set_saved: set_pend may move on meanwhile; a running MIDI clock does not hold it back: its pulses are stamped and counted on arrival, tempo.c) */
        set_saving = settings_save_start(&set_saved, sizeof set_saved) == 1;
        set_pend_new = 0;
    }
}

/* What of the places before 0.9.6 to take (st_mig). No record yet: all of it (the first boot after 0.9.5). A record:
 * only what 0.9.5 saved after the record took those places in (back to 0.9.5 and up again, BUGHUNT #40): each is
 * told by its id, which the record keeps (set.old_id); one that is gone is not newer. 0.9.5 ran last, so what it saved
 * is the newer (the FM-1: its settings share the record's two sectors, so a copy of the record left from before the
 * way back would else win, the 0.9.5 setup and pattern never read) */
FR_COLD static void st_old_scan(void)
{
    uint32_t i, was[3];
    st_mig = 0;
    if (!st_old_ok) return;
    st_oid[0] = settings_old_id(); st_oid[1] = pr_old_id(); st_oid[2] = sq_old_id();
    memcpy(was, set.old_id, sizeof was);
    for (i = 0; i < 3u; i++)
        if (!st_new || (st_oid[i] && st_oid[i] != was[i])) st_mig |= (uint8_t)(1u << i);
}

#if !FR_LAT
#define lat_mid() 0                             /* (FR_LAT: a block under way, above) */
#endif
#if !(FR_LAT && FR_C1)
#define lat_yield() ((void)0)                   /* (FR_LAT_TAIL: the main loop leaves core 1 its tail, above) */
#endif
/* MIDI in with one message held back: hold 1 keeps every message but a note in the queue (it waits, the notes after
 * it too: the order kept) for the main loop's next pass (FR_LAT: a block under way; LCD_IDLE: inside a strip's draw) */
static uint8_t mh_st, mh_d1, mh_d2;
static int mh_src;
static int midi_get_h(uint8_t *st, uint8_t *d1, uint8_t *d2, int hold)
{
    int s = mh_src;
    if (s) { *st = mh_st; *d1 = mh_d1; *d2 = mh_d2; mh_src = 0; }
    else if ((s = midi_get(st, d1, d2)) == 0) return 0;
    if (hold && (*st & 0xE0u) != 0x80u) { mh_st = *st; mh_d1 = *d1; mh_d2 = *d2; mh_src = s; return 0; }
    return s;
}
static void midi_note(uint8_t st, uint8_t d1, uint8_t d2)   /* a note on / off (the MIDI page's CHANNEL: 0 = all) */
{
    uint8_t ty = st & 0xF0u;
    if (set.midi_ch && (st & 0x0Fu) != set.midi_ch - 1u) return;
    if (ty == 0x90u && d2) src_on(SRC_MIDI + (d1 & 127u), d1 & 127u, vel_in(d2), 0);
    else if (ty == 0x80u) src_off_v(SRC_MIDI + (d1 & 127u), d2 & 127u);   /* its release velocity */
    else if (ty == 0x90u) src_off(SRC_MIDI + (d1 & 127u));                /* a note-on at 0: none */
}
static uint32_t keys_prev;
static void keys_pass(void)                     /* the FM-1's keys: a key stops exactly the notes it started */
{
    uint32_t keys = fm1_in.notes, down, up, go, k;   /* bit k: key k (0 = F3 .. 26 = G5) */
    down = keys & ~keys_prev;
    up = keys_prev & ~keys;
    keys_prev = keys;
    go = kv_keys(down, up);                     /* the presses whose velocity is known (keyvel.h: held up to 6 ms; a
                                                 * key let go first plays here, then stops below) */
    for (k = 0; k < NKEYS; k++) {               /* (notes.c sources) */
        if (go >> k & 1u) {
            uint32_t n = scale_key_note(k);
            if (n < 128u) src_on(SRC_KEYS + k, n, FR_KEY_VEL(k), 1);
        }
        if (up >> k & 1u) src_off(SRC_KEYS + k);
    }
}
/* the incoming MIDI (USB-MIDI, the TRS jack, a hosted USB device): the main loop's, and usb_host.c's while it waits on
 * the bus (uh_idle). hold: a block under way (FR_LAT), so only the notes now */
static void midi_pass(int hold)
{
    int src, mo_held;
    uint8_t st, d1, d2;
    mo_held = 0;
    while ((src = midi_get_h(&st, &d1, &d2, hold)) != 0) {   /* USB-MIDI and the TRS jack; the MIDI page's
                                             * CHANNEL (0 = all) */
        uint8_t ty = st & 0xF0u;
        if (!mo_held) { mo_held = 1; mo_hold(1); }   /* (what they change is never sent back out: midi_out.h) */
        if (ty == 0x80u || ty == 0x90u) { midi_note(st, d1, d2); continue; }
        if (st < 0xF0u && set.midi_ch && (st & 0x0Fu) != set.midi_ch - 1u) continue;
        if (ty == 0xB0u) midi_cc(d1, d2);
        else if (ty == 0xE0u) eng_bend_set((int32_t)(d1 & 127u) | (int32_t)(d2 & 127u) << 7);   /* the Rhodes */
        else if (st >= 0xF8u) {             /* clock and transport, from USB or TRS (CLOCK EXT) */
            if (tempo_clock(st, (uint32_t)d1 | (uint32_t)d2 << 8, src)) {   /* (d1 d2: the arrival, usb.c /
                                             * midi_uart.c; 0: CLOCK INT, or the other source of two) */
                if (st == 0xFAu || (st == 0xFBu && !seq_play)) seq_start_ext();   /* Start (again, too) / Continue */
                else if (st == 0xFCu && seq_play) seq_stop();                   /* Stop */
            }
        }
        else if (st == 0xF2u) tempo_spp((uint32_t)(d1 & 127u) | (uint32_t)(d2 & 127u) << 7, src);   /* Song Position */
        else if (ty == 0xC0u) preset_load(preset_of_pc(d1));
    }
    if (mo_held) mo_hold(0);
}
#if FR_USB_HOST
/* usb_host.c, while it waits on the bus (a device's enumeration: up to seconds with a slow one): the keys and the
 * incoming MIDI as the main loop takes them, the sequencer, the arpeggiator and the clock on, so no key goes unheard
 * and the ring (64 events, TRS and the clock filling it) never drops a note-off. The buttons and the screen wait for
 * the main loop. A pass a millisecond, never inside itself */
static void uh_idle(void)
{
    static uint32_t t;
    static uint8_t in;
    if (in || fm1_ms == t) return;
    in = 1;
    t = fm1_ms;
    lat_yield();
    keys_pass();
    midi_pass(lat_mid());
    src_poll();
    eng_pump();
    seq_poll();
    arp_poll();
    mo_poll();
    in = 0;
}
#endif
#if FR_LCD_IDLE
/* lcd.c, while a strip goes out (ui_draw only: idle_ok; never inside itself): the keys and the MIDI notes to the engine
 * now, not after the strip (up to ~20 ms at 12 MHz); anything else waits for the main loop (midi_get_h). Notes touch
 * nothing the drawing reads but what they mark for a redraw (ui.c clears an element's mark before drawing it) */
static uint8_t idle_ok, idle_in;
static void app_idle(void)
{
    uint8_t st, d1, d2;
    if (!idle_ok || idle_in) return;
    lat_yield();
    idle_in = 1;
    keys_pass();
    while (midi_get_h(&st, &d1, &d2, 1)) midi_note(st, d1, d2);
    mo_clock();                                 /* (the MIDI clock out keeps its time through a draw) */
    idle_in = 0;
}
#endif
FR_COLD static void app_main(void)
{
    uint32_t k;
    int link = 0, fresh;
#if FR_C1 && defined(DINGHY_HOST)
    fx_tab_ram();                                   /* (the FM-1: APP_EARLY, before the audio starts) */
#endif
#if !defined(DINGHY_HOST) && !FR_OWN_HAL
    {   /* core 0's user stack (the main loop's; the interrupts run on the system stack) painted below the frame in use,
         * so CC 116 = 35 can tell how deep it went (app.ld _ustack_lo .. _ustack_top) */
        uint32_t here = 0, *w, *lim = &here - 64;
        for (w = (uint32_t *)(uintptr_t)_ustack_lo; w < lim; w++) *w = FR_STK_MARK;
    }
#endif
    st_tail = (uint8_t *)pr_user;                   /* the record: the settings, then the user presets (set_store.c) */
    st_new = settings_load(&set, sizeof set) == 0;
#ifdef OLD_OWNER_AT
    st_old_ok = smk_old_ours();                     /* (SMK: the places before 0.9.6 only if ours, frodhes_store.h) */
#else
    st_old_ok = 1;
#endif
    st_old_scan();
    fresh = !st_new && (!st_old_ok || settings_load_old(&set, sizeof set) != 0);
    if (st_new && (st_mig & 1u)) {                  /* 0.9.5's settings, saved after the record took them in */
        uint32_t at = set_at, q = set_seq;
        if (!settings_load_old(&set, sizeof set)) {
            if (set_at != SETTINGS_AT && set_at != SETTINGS_B) set_at = at;   /* (SMK: the save to the record's older
                                                     * copy; the FM-1: to the record's, 0.9.5's copy kept till then) */
            if ((int32_t)(q - set_seq) > 0) set_seq = q;   /* (the save newer than both) */
        }
    }
    if (!fresh && set.ver != 1u && set.ver != SET_VER) fresh = 1;   /* a record this firmware cannot read (another
                                                                     * version): as a first boot, so it plays F01 too */
    if (fresh) params_defaults();
    params_sanitize();
    kv_apply();
    arp_sanitize();
    chord_sanitize();
    seq_sanitize();
    if (set.usb_fixed > 1u) set.usb_fixed = 0;
#if !FR_OWN_HAL
    if (set.palette >= COLOR_N) set.palette = 0;   /* AMBER (ui.c S_COLOR) */
    if (set.dim >= DIM_N) set.dim = 0;
#endif
    if (set.leds > 4u) set.leds = 0;                /* (ui.c LEDS_N: 0 ROOTS 1 OFF 2 PLAYED 3 ALL 4 SCALE) */
    if (set.play_off > 1u) set.play_off = 0;        /* (DISPLAY PLAY LED: 0 BEAT 1 OFF) */
    if (set.pad_still > 1u) set.pad_still = 0;      /* (the SMK-37's PAD GLOW: 0 ON 1 OFF) */
    usb_pre_master = set.usb_fixed;
    uart_midi_on = !set.trs_off;
#if !FR_OWN_HAL
    fm1_led_group_ids(KEY_LED(0), KEY_LED(26));     /* BRIGHTNESS: the keys' LEDs are their own group */
    dim_apply();                                    /* the palette and the LEDs at BRIGHTNESS (set.color is Dinghy's, unused) */
#endif
    params_apply_all();
    drv_boot();                                     /* (the DRIVE TYPEs' RAM tables, whole: never in an audio block) */
#if defined(RH_PU_RAM) || defined(RH_PU_C1)
    rh_pu_boot();                                   /* (rhodes.c: the pickup tables to RAM: the two-core FM-1, the O10 probe) */
#endif
    tempo_set10(set.bpm10);
    bpm_hand = set.bpm10;                       /* (the record holds the tempo set by hand) */
    presets_load_bank();
    snd_base_take();                            /* the record's sound: what plays if its preset is gone */
    if (fresh) {                                /* a first boot (or a lost record) plays F01, as the header says */
        preset_load(0);
        fx_pend_flush();                        /* (its effect values at once: no block to spread them over) */
        set.undo_valid = 0;
    } else if (preset_boot()) {                 /* the preset last loaded or saved, as it is stored (params.c: the
                                                 * knobs turned after it are not kept, on purpose) */
        /* not there: the record's sound runs its synced rates and PLATE AUTO size as a load sets them
         * (0.9.6, BUGHUNT #32: they waited for the next change) */
        rev_relatch();
        tempo_sync_publish();
    }
    snd_base_take();
    set_dirty = 0;
    memcpy(set.old_id, st_oid, sizeof st_oid);  /* (the places before 0.9.6 as this record has them now) */
    settings_record(&set_saved);                /* nothing to write at boot (a converted record: at the next change) */
    set_pend = set_saved;
    seq_load();
    if ((st_old_ok && (st_new ? (st_mig & 1u) != 0u || pr_old : !fresh || pr_old)) || sq_old)   /* the first boot
                                                     * after 0.9.5 (no record yet, its data there; or newer there):
                                                     * the migration. The pattern to its place, then the record (the
                                                     * commit): a cut before it finds no record and migrates again from
                                                     * the old places, which nothing writes */
        if (!sq_old || !seq_save_now()) (void)settings_save(&set_saved, sizeof set_saved);
    ui_goto(PG_PERF);
#if BOARD_SMK37
    smk_init();
#endif
    ui_splash();

    for (;;) {
        uint32_t rel, b, lit = 0;
        lat_yield();
#if FELUCCA_OTA && !defined(DINGHY_HOST)
        if (usb.ota_req) {                      /* an update comes: the auto saves to their end first (the settings'
                                                 * single sector half written would be lost) */
            while (seq_save_busy()) seq_save_poll();
            while (set_saving && settings_save_poll() == 1) ;
            set_saving = 0;
        }
#endif
        platform_poll();
#if FR_USB_HOST
        uh_task(fm1_ms);
        if (uh.msg) {                           /* the host's news, in the footer */
            static const char *const UHM_TXT[] = {"", "USB HOST", "USB COMPUTER", "", "NOT MIDI", "NOT MIDI", "NOT MIDI",
                                                  "UNPLUGGED", "NOT SUPPORTED"};   /* (UHM_*: the reference firmware's) */
            uint32_t m = uh.msg;
            uh.msg = 0;
            if (m == UHM_ON || m == UHM_OFF) ui_mark(E_CARDS);   /* (SETUP's USB HOST card) */
            if (m == UHM_PLAY) ui_say(uh.name[0] ? uh.name : "MIDI DEVICE");
            else if (m < sizeof UHM_TXT / sizeof UHM_TXT[0]) ui_say(UHM_TXT[m]);
        }
#endif

        keys_pass();
#if BOARD_SMK37
        smk_poll();                             /* the outer keys, pads, faders, wheels, the pedal (frodhes_smk.h) */
#endif

#if FR_LAT
        if (!lat_mid()) {                       /* (the buttons and knobs: between blocks) */
#endif
        b = fm1_input_edges(&rel);              /* buttons pressed / released since the last call */
        kv_dev_edges(b);
#if BOARD_SMK37
        smk_buttons(&b, &rel);                  /* the SMK's own buttons first (KNOB / FADER BANK, < >) */
#endif
        sustain_button(b, rel);
        ui_input(b, rel);
#if FR_LAT
        }
#endif

        if (link && !usb_link()) eng_bend_reset();   /* the USB cable out (or the computer let go): no bend left on */
        link = usb_link();
        midi_pass(lat_mid());

#if !FR_OWN_HAL                                 /* (the plugin has no key LEDs: lit stays 0) */
        for (k = 0; k < NKEYS; k++)             /* LEDs per key: held (the FM-1's key, or its note over MIDI), or its
                                                 * note still rings under the sustain (0.9.4: MIDI notes too; only
                                                 * a note the pedal holds, not one let go before it went down).
                                                 * SUSTAIN LEDS LIT (DISPLAY, issue #35): under LEDS ALL / SCALE a key
                                                 * let go shows the map again though its note rings on */
            if (src_active[SRC_KEYS + k]) lit |= 1u << k;
            else {
                uint32_t n = scale_key_note(k);
                if ((n < 128u && src_active[SRC_MIDI + n]) || (note_sustained(n) && !leds_sus_lit())) lit |= 1u << k;
            }
#endif
#if FR_LAT
        if (!lat_mid()) tempo_lock_poll();
        src_poll();
        eng_pump();
        if (!lat_mid()) { fx_pend_poll(); rev_poll(); rh_cc_poll(); }   /* (between blocks, as above) */
#else
        tempo_lock_poll();                      /* (tempo.c: the synced LFOs locked to the clock's beats) */
        src_poll();
        eng_pump();                             /* (notes.c: events that waited for room in the engine's ring) */
        fx_pend_poll();                         /* (presets.c: a Program Change's effect values, a step a block) */
        rev_poll();                             /* (rev_types.c: HALL's lines cleared after a TYPE change) */
        rh_cc_poll();                           /* (rhodes.c: the note-on coefficients, when TUNE / DECAY / RELEASE moved) */
#endif
        seq_poll();
        arp_poll();
        mo_poll();                              /* (midi_out.c: the controls moved, the wheels, the clock) */
#if FR_C1
        if (c1_nv < FR_VOICES && !c1_off_shown) { c1_off_shown = 1; ui_mark(E_FOOTER); }   /* (core 1 held: c1_one_core) */
#endif
        ui_leds(lit, tempo_beat_led() || (arp_on() && arp_n && arp_playing < 128u));
#if BOARD_SMK37
        smk_leds();
        if (!smk_panel())                       /* KNOB BANK held: the panel check owns the screen (frodhes_smk.h) */
#endif
#if FR_LCD_IDLE
        idle_ok = 1;
        ui_draw();
        idle_ok = 0;
#else
        ui_draw();
#endif
        presets_save_poll();
        seq_save_poll();

        settings_poll();
    }
}

#if defined(DINGHY_WEB) && !FR_OWN_HAL
/* the emulator (web/app.js): which page is shown, so the buttons' captions can say what they do there */
EMSCRIPTEN_KEEPALIVE const char *web_page(void) { return PAGE_TITLE[ui_page]; }
#endif

#if defined(DINGHY_HOST) && !defined(DINGHY_WEB)
FR_COLD static void host_shed(void) { eng_shed_req = 1; }   /* tests/host.c "T shed": as app_audio asks it on the FM-1 */
FR_COLD static void host_tune(int c)                          /* tests/host.c "T tune": as ui.c S_TUNE sets it */
{
    set.tune = (int8_t)clampi(c, -50, 50);
    rh_tune_t = TUNE_T[set.tune + 50];
}

/* tests/host.c "expect preset": the panel equals what the preset the header names sets (presets.c preset_load) */
FR_COLD static int host_preset_check(char *msg, unsigned n)
{
    uint8_t p[P_COUNT];
    char nm[20];
    uint32_t i, idx = set.preset;
    if (idx >= PR_NF + PR_NU) { snprintf(msg, n, "preset %u is no preset", idx); return 1; }
    preset_name(idx, nm);
    if (idx >= PR_NF && !pr_user[idx - PR_NF].used) { snprintf(msg, n, "%s: the header names an empty user preset", nm); return 1; }
    for (i = 0; i < P_COUNT; i++) p[i] = PARAMS[i].def;
    if (idx < PR_NF) {
        const uint8_t *d = pr_fdata(idx);
        for (i = 0; d[i] != 0xFF; i += 2u) p[d[i]] = d[i + 1u];
    } else
        for (i = 0; i < P_SLOTS && i < P_COUNT && i < pr_user[idx - PR_NF].np; i++)    /* as preset_load reads it */
            p[i] = pr_user[idx - PR_NF].p[i] <= PARAMS[i].hi ? pr_user[idx - PR_NF].p[i] : PARAMS[i].def;
    for (i = 0; i < P_COUNT; i++)
        if (PV(i) != p[i]) { snprintf(msg, n, "%s: %s (%u) is %u, the preset sets %u", nm, PARAMS[i].lab, i, PV(i), p[i]); return 1; }
    snprintf(msg, n, "%s", nm);
    return 0;
}

/* "expect sound": what the ISR runs with (the effects' fx_p, the Rhodes and bar volatiles, the engine, the synced
 * rates) is what the panel says: a copy, every parameter applied again (param_apply is idempotent), compared */
typedef struct {
    int32_t fx[FXP_N];
    uint32_t sync[5];
    int32_t rh[13];
    int32_t bar[16];
    uint8_t want;
} host_snd_t;
FR_COLD static void host_snd(host_snd_t *s)
{
    uint32_t i;
    memset(s, 0, sizeof *s);
    for (i = 0; i < FXP_N; i++) s->fx[i] = i == FXP_RAW ? 0 : fx_p[i];    /* RAW: CC 119, not the panel */
    s->sync[0] = fx_dly_sync_samples; s->sync[1] = lk_nom[LK_TW]; s->sync[2] = lk_nom[LK_CP];   /* (the nominal rates:
                                                    * the phase lock corrects the live ones, tempo.c) */
    s->sync[3] = lk_nom[LK_PH]; s->sync[4] = lk_nom[LK_LFO];
    s->rh[0] = rh_tone_off; s->rh[1] = rh_bark_s; s->rh[2] = rh_bark_g; s->rh[3] = rh_bell; s->rh[4] = rh_ham;
    s->rh[5] = rh_k_decay; s->rh[6] = rh_k_rel; s->rh[7] = rh_thump; s->rh[8] = rh_felt; s->rh[9] = rh_type;
    s->rh[10] = rh_tune_t; s->rh[11] = rh_knock; s->rh[12] = rh_pnz;
    s->bar[0] = bar_pos; s->bar[1] = bar_fam; s->bar[2] = bar_tube; s->bar[3] = bar_mass; s->bar[4] = bar_massi;
    s->bar[5] = bar_nz; s->bar[6] = bar_k_decay; s->bar[7] = bar_k_rel; s->bar[8] = bar_thump; s->bar[9] = bar_felt;
    s->bar[10] = bar_mot_on; s->bar[11] = bar_mot_depth; s->bar[12] = bar_mot_shape; s->bar[13] = (int32_t)bar_mot_inc;
    s->want = eng_want;
    s->bar[14] = bar_mute; s->bar[15] = eng_want_sub;          /* MUTE, the bar type asked for (MARIMBA) */
}
FR_COLD static int host_sound_check(char *msg, unsigned n)
{
    static const char *const FXN[FXP_N] = {"DRIVE", "TW_SW", "TW_DEPTH", "TW_RATE", "TW_MODE", "TW_SHAPE", "CP_SW",
        "CP_DEPTH", "CP_SPEED", "CP_FDBK", "DL_SW", "DL_DEPTH", "DL_TIME", "DL_FDBK", "DL_SYNC", "RV_DEPTH",
        "DRIVE_ROW", "RAW", "DL_TONE", "PH_SW", "PH_DEPTH", "PH_SPEED", "PH_FDBK", "CMP_SW", "CMP_AMT", "CMP_ATK",
        "CMP_REL", "LEVEL", "CMP_RATIO", "CMP_GAIN", "FL_TYPE", "FL_FREQ", "FL_RESO", "FL_LFO", "LFO_SHAPE", "LFO_RATE"};
    host_snd_t a, b;
    uint32_t i;
    host_snd(&a);
    params_apply_all();
    tempo_sync_publish();
    host_snd(&b);
    for (i = 0; i < FXP_N; i++)
        if (a.fx[i] != b.fx[i]) { snprintf(msg, n, "fx_p[FXP_%s] is %d, the panel says %d", FXN[i], a.fx[i], b.fx[i]); return 1; }
    for (i = 0; i < 5u; i++)
        if (a.sync[i] != b.sync[i]) { snprintf(msg, n, "synced rate %u is %u, the panel says %u", i, a.sync[i], b.sync[i]); return 1; }
    for (i = 0; i < 13u; i++)
        if (a.rh[i] != b.rh[i]) { snprintf(msg, n, "Rhodes volatile %u is %d, the panel says %d", i, a.rh[i], b.rh[i]); return 1; }
    for (i = 0; i < 16u; i++)
        if (a.bar[i] != b.bar[i]) { snprintf(msg, n, "bar knob %u is %d, the panel says %d", i, a.bar[i], b.bar[i]); return 1; }
    if (a.want != b.want) { snprintf(msg, n, "the engine is %u, TYPE says %u", a.want, b.want); return 1; }
    return 0;
}

/* "expect state" / "dump": what the screen, the LEDs and the state say, by name */
FR_COLD static uint32_t host_bits(uint32_t x) { uint32_t c = 0; while (x) { c += x & 1u; x >>= 1; } return c; }
FR_COLD static int host_state(const char *key, char *v, unsigned n)
{
    unsigned a = 0, b = 0;
    uint32_t i, c;
    char t[24];
    v[0] = 0;
    if (!strcmp(key, "header")) { if (set.preset < PR_NALL_UI) preset_name(set.preset, t); else p_strcpy(t, "FRODHES", 8); t[14] = 0; snprintf(v, n, "%s", t); }
    else if (!strcmp(key, "preset")) snprintf(v, n, "%u", set.preset);
    else if (!strcmp(key, "type")) snprintf(v, n, "%s", N_TYPE_LONG[PV(P_TYPE) < N_TYPE_N ? PV(P_TYPE) : 0u]);   /* the TYPE (tests/scripts/whurli.txt) */
    else if (!strcmp(key, "bpm10")) snprintf(v, n, "%u", tempo_bpm10());          /* the tempo shown (tempo.c) */
    else if (!strcmp(key, "setbpm")) snprintf(v, n, "%u", set.bpm10);             /* the tempo setting */
    else if (!strcmp(key, "vresp")) snprintf(v, n, "%u/%u", set.vel_resp, rh_touch_mode);   /* RESPONSE: the setting, the engine's */
    else if (!strcmp(key, "pubs")) snprintf(v, n, "%u", tempo_pubs);              /* the clock's tempo publishes */
    else if (!strcmp(key, "sqtick")) snprintf(v, n, "%u %u %u %u", sq_tick(), clk_sp, clk_k, sq_k0);   /* (seq.c) */
    else if (!strcmp(key, "twinc")) snprintf(v, n, "%u %u", fx_tw_sync_inc, lk_nom[LK_TW]);   /* the tremolo's rate, nominal */
    else if (!strcmp(key, "lfoinc")) snprintf(v, n, "%u %u", fx_lfo_sync_inc, lk_nom[LK_LFO]);   /* the filter LFO's */
    else if (!strcmp(key, "sqreads")) snprintf(v, n, "%u", sq_host_reads);        /* (seq.c: the pattern's flash reads) */
    else if (!strcmp(key, "bpmmarks")) snprintf(v, n, "%u", tempo_marks);         /* its BPM redraws */
    else if (!strcmp(key, "clklock")) snprintf(v, n, "%u", clk_follows());        /* the MIDI clock is followed */
    else if (!strcmp(key, "beatsmp")) snprintf(v, n, "%u", beat_samples());       /* samples a beat */
    else if (!strcmp(key, "dlysync")) snprintf(v, n, "%u", fx_dly_sync_samples);  /* the synced delay time */
    else if (sscanf(key, "show%u", &a) == 1 && a < 4u) {   /* the text card a draws: a MIX's DRY / 50/50 / WET, "BAR"
                                                         * between (its bar alone); else the card's own text */
        uint32_t s = slot_at(ui_page, a);
        int32_t hi, val = slot_val(s, &hi);
        slot_text(s, t);
        if (slot_is_mix(s) && hi > 0 && !cd_eq(t, "OFF")) { const char *x = cd_mix_text(val, hi); snprintf(v, n, "%s", *x ? x : "BAR"); }
        else snprintf(v, n, "%s", t);
    }
    else if (!strcmp(key, "mixg"))                    /* the MIX gains (Q15) as they run: the delay's dry and echo,
                                                         * the reverb's dry and send, the drive's dry and wet
                                                         * (tests/py/test_mix_law.py) */
        snprintf(v, n, "%d/%d/%d/%d/%d/%d", (int)dly_dg, (int)dly_wk, (int)rv_dg, (int)rv_sk, (int)dr_d, (int)dr_w);
    else if (!strcmp(key, "dlyrest")) {                /* the delay loop's rest (fx.c dly_rest_chk): its activity, its
                                                         * filters' states and the line's largest |row| (all 0 at rest) */
        uint32_t q, mx = 0;
        for (q = 0; q < DLY_LEN; q++) { int32_t x = dly_buf[q]; uint32_t ax = (uint32_t)(x < 0 ? -x : x); if (ax > mx) mx = ax; }
        snprintf(v, n, "%u/%d/%d/%u", (unsigned)dly_ring, (int)dly_lp, (int)dly_hp, (unsigned)mx);
    }
    else if (!strcmp(key, "keyup")) snprintf(v, n, "%d/%d", (int)rh_h_kth, (int)rh_h_kfelt);   /* the last key-up's
                                                         * knock force / felt gain (rhodes.c, bars.c; -1: none yet) */
    else if (!strcmp(key, "dlyring")) snprintf(v, n, "%u", (unsigned)dly_ring);   /* the line's activity (fx.c dly_ring) */
    else if (!strcmp(key, "dlyd")) snprintf(v, n, "%d", (int)(dly_d >> 8));     /* the delay time as it runs (samples) */
    else if (!strcmp(key, "fxcost")) snprintf(v, n, "%u", (unsigned)fx_cost_us());   /* the effects' cost (us a block) */
    else if (!strcmp(key, "twph")) snprintf(v, n, "%u", tw_ph);                   /* the tremolo's LFO phase (Q32) */
    else if (!strcmp(key, "cpph")) snprintf(v, n, "%u", cp_ph);                   /* the chorus' */
    else if (!strcmp(key, "phph")) snprintf(v, n, "%u", ph_ph);                   /* the phaser's */
    else if (!strcmp(key, "lfoph")) snprintf(v, n, "%u", lfo_ph);                 /* the filter LFO's */
    else if (!strcmp(key, "motph")) snprintf(v, n, "%u", bar_mot_ph);             /* the vibraphone motor's */
    else if (!strcmp(key, "wavn")) snprintf(v, n, "%u", wav_n);                   /* (host.c: the frames rendered) */
    else if (!strcmp(key, "bend")) snprintf(v, n, "%d", (int)eng_bend14 - 8192);   /* the pitch bend (-8192 .. 8191) */
    else if (!strcmp(key, "rtpend")) snprintf(v, n, "%u", (unsigned)rh_rt_pend);   /* voices still to retune (rhodes.c) */
    else if (!strcmp(key, "rtbend")) {                 /* the bend each voice slot is tuned to (Q30 2^(c/1200) - 1,
                                                         * rhodes.c rh_voice_t tb), "-" for a silent one, comma-separated */
        uint32_t q, o = 0;
        v[0] = 0;
        for (q = 0; q < RH_NV && o + 14u < n; q++) {
            const char *sep = q ? "," : "";
            if (rv[q].alive) o += (uint32_t)snprintf(v + o, n - o, "%s%d", sep, (int)rv[q].tb);
            else o += (uint32_t)snprintf(v + o, n - o, "%s-", sep);
        }
    }
    else if (!strcmp(key, "rtbusy")) snprintf(v, n, "%d", rh_rt_pend != 0u);        /* a retune still under way */
    else if (!strcmp(key, "page")) snprintf(v, n, "%s", PAGE_TITLE[ui_page]);
    else if (!strcmp(key, "hint")) snprintf(v, n, "%s", page_hint(ui_page));
    else if (!strcmp(key, "msg")) snprintf(v, n, "%s", ui_msg_t && fm1_ms - ui_msg_t < MSG_MS ? ui_msg : "");
    else if (sscanf(key, "card.%u.%u", &a, &b) == 2 && a < PG_N && b < 4u) { slot_text(slot_at_v(a, 0, b), t); snprintf(v, n, "%s", t); }
    else if (sscanf(key, "label.%u.%u", &a, &b) == 2 && a < PG_N && b < 4u) snprintf(v, n, "%s", slot_label_v(a, 0, b));
    else if (!strcmp(key, "vpage")) { if (ui_page == PG_VOICE) snprintf(v, n, "%u/%u", ui_vp_ok() + 1u, vp_count()); }   /* VOICE n/m */
    else if (sscanf(key, "vcard.%u.%u", &a, &b) == 2 && a < ENG_VP_MAX && b < 4u) { slot_text(slot_at_v(PG_VOICE, a, b), t); snprintf(v, n, "%s", t); }
    else if (sscanf(key, "vlabel.%u.%u", &a, &b) == 2 && a < ENG_VP_MAX && b < 4u) snprintf(v, n, "%s", slot_label_v(PG_VOICE, a, b));
    else if (sscanf(key, "vhint.%u", &a) == 1) snprintf(v, n, "%s", a < vp_eng() ? eng_ui()->hint[a] : a < vp_count() ? ui_text(VEL_HINT) : "");
    else if (!strcmp(key, "vpages")) snprintf(v, n, "%u", vp_count());
    else if (!strcmp(key, "cards")) snprintf(v, n, "%u", ui_cards);   /* the rows' design variant (CC 11) */
    else if (sscanf(key, "rowbox%u", &a) == 1 && a < 4u)   /* the variants' row a: FIT SHORT FW VX0 VX1 UX0 UX1 LX1 BASE
                                                        * CAP STYLE N LIT (row x; UX 0 0: no unit; STYLE ui.c
                                                        * CS_LETTER, N / LIT a selector's options and the one lit) */
        snprintf(v, n, "%u %u %d %d %d %d %d %d %d %d %c %d %d", ui_row_drawn[a].fit, ui_row_drawn[a].shortf,
                 ui_row_drawn[a].fw, ui_row_drawn[a].vx0, ui_row_drawn[a].vx1, ui_row_drawn[a].ux0, ui_row_drawn[a].ux1,
                 ui_row_drawn[a].lx1, (int)CD_BASE, AF_L_CAP_H, ui_row_drawn[a].style ? ui_row_drawn[a].style : '-',
                 ui_row_drawn[a].sn, ui_row_drawn[a].si);
    else if (!strcmp(key, "glyphmiss")) {              /* drawn characters without a glyph (aatext.c aa_h_note);
                                                        * printed: "GLYPHS S|L" and each character measured or drawn
                                                        * as hex code + 1 measured / 2 drawn / 3 both */
        for (a = 0; a < 2u; a++) {
            printf("GLYPHS %c", a ? 'L' : 'S');
            for (i = 32; i < 256u; i++) if (aa_h_used[a][i]) printf(" %02X%u", (unsigned)i, aa_h_used[a][i]);
            printf("\n");
        }
        snprintf(v, n, "%u", aa_h_miss);
    }
    else if (!strcmp(key, "fitscan")) snprintf(v, n, "%u", ui_fit_scan());   /* every value of every card: how many
                                                        * do not fit (printed: FITSCAN lines) */
    else if (sscanf(key, "row%u", &a) == 1 && a < 4u) {   /* what row a shows: KIND V HI FACE (ui_row_drawn; FACE L / S) */
        static const char *const RK[] = {"none", "amount", "detent", "choice"};
        snprintf(v, n, "%s %d %d %c", RK[ui_row_drawn[a].kind], ui_row_drawn[a].v, ui_row_drawn[a].hi,
                 ui_row_drawn[a].big ? 'L' : 'S');
    }
    else if (!strcmp(key, "look")) {                   /* the METERS colours (CC 2): letter, then RGB565 hex: surf track
                                                        * outline hair fill edge tag lab val dim */
        mt_update();
        snprintf(v, n, "%c %04X %04X %04X %04X %04X %04X %04X %04X %04X %04X", 'A' + ui_look, mt.surf, mt.track,
                 mt.outline, mt.hair, mt.fill, mt.edge, mt.tag, mt.lab, mt.val, mt.dim);
    }
    else if (!strcmp(key, "hot")) { if (ui_hot_card < 4u && ui_hot_t && fm1_ms - ui_hot_t < HOT_MS) snprintf(v, n, "%u", ui_hot_card); else snprintf(v, n, "-"); }
    else if (!strcmp(key, "title")) {                  /* the title line's left text: VOICE 2/3 */
        if (ui_page == PG_VOICE) snprintf(v, n, "%s %u/%u", PAGE_TITLE[ui_page], ui_vp_ok() + 1u, vp_count());
        else snprintf(v, n, "%s", PAGE_TITLE[ui_page]);
    }
    else if (!strcmp(key, "sqstale"))                   /* the SEQUENCER strip playing but not drawn for 300 ms (its playhead
                                                         * moves every 16th: 125 ms at 120 BPM) */
        snprintf(v, n, "%u", ui_page == PG_SEQ && seq_play && fm1_ms - sq_strip_t > 300u ? 1u : 0u);
    else if (!strcmp(key, "seqpos")) { seq_pos_text(t); snprintf(v, n, "%s", t); }   /* the SEQUENCER title's right text */
    else if (!strcmp(key, "count")) {                  /* the title's right text: the page n/m */
        fmt_frac(t, pg_pos(ui_page, ui_vp_ok()) + 1u, pg_count());   /* (the SEQUENCER draws seqpos there) */
        snprintf(v, n, "%s", t);
    }
    else if (!strcmp(key, "pages")) snprintf(v, n, "%u", pg_count());
    else if (sscanf(key, "card%u", &a) == 1 && a < 4u) { slot_text(slot_at(ui_page, a), t); snprintf(v, n, "%s", t); }
    else if (sscanf(key, "label%u", &a) == 1 && a < 4u) snprintf(v, n, "%s", slot_label(ui_page, a));
    else if (sscanf(key, "p.%u", &a) == 1 && a < P_COUNT) snprintf(v, n, "%u", PV(a));
    else if (!strcmp(key, "fxdrv")) snprintf(v, n, "%d", (int)fx_p[FXP_DRV_SW]);   /* the drive TYPE fx.c runs */
    else if (!strcmp(key, "fxrv")) snprintf(v, n, "%u%u%u", rv_cur, rv_running, rv_fade);   /* the reverb TYPE that
                                                        * runs (0: waiting for HALL's lines), its tail, the fade */
    else if (sscanf(key, "led.%u", &a) == 1 && a < 64u) snprintf(v, n, "%u", host_led[a]);
    else if (sscanf(key, "glow.%u", &a) == 1 && a < 64u) snprintf(v, n, "%u", host_glow[a]);
    else if (sscanf(key, "u.%u", &a) == 1 && a >= 1u && a <= PR_NU) { preset_name(PR_NF + a - 1u, t); snprintf(v, n, "%s", t); }
    else if (!strcmp(key, "oct")) snprintf(v, n, "%d", set.oct);
    else if (!strcmp(key, "bpm")) { slot_text(S_BPM, t); snprintf(v, n, "%s", t); }
    else if (!strcmp(key, "sus")) snprintf(v, n, "%u", rh_hold);
    else if (!strcmp(key, "byp")) snprintf(v, n, "%u", fx_bypass);
    else if (!strcmp(key, "arp")) snprintf(v, n, "%u", arp_on());
    else if (!strcmp(key, "hold")) snprintf(v, n, "%u", ARP_HOLD);
    else if (!strcmp(key, "arpn")) snprintf(v, n, "%u", arp_n);
    else if (!strcmp(key, "arpv")) snprintf(v, n, "%u", arp_n ? arp_vel[0] : 0u);   /* the velocity its steps play */
    else if (!strcmp(key, "arpends")) {                      /* the arpeggiator's oldest and newest note */
        if (arp_n) snprintf(v, n, "%u-%u", arp_note[0], arp_note[arp_n - 1u]); else snprintf(v, n, "-");
    }
    else if (!strcmp(key, "chord")) snprintf(v, n, "%u", chord_on());
    else if (!strcmp(key, "play")) snprintf(v, n, "%u", seq_play);
    else if (!strcmp(key, "rec")) snprintf(v, n, "%u", seq_rec);
    else if (!strcmp(key, "notes")) snprintf(v, n, "%u", sq_n);
    else if (!strcmp(key, "savemode")) snprintf(v, n, "%u", pr_save_mode);
    else if (!strcmp(key, "savepend")) snprintf(v, n, "%u", pr_save_pending);   /* a preset save waiting for silence */
    else if (!strcmp(key, "undo")) snprintf(v, n, "%u", set.undo_valid);
    else if (!strcmp(key, "undo_preset")) snprintf(v, n, "%u", set.undo_preset);   /* the undo copy's preset, index + 1 */
    else if (!strcmp(key, "dirty")) snprintf(v, n, "%u", set_pend_new);   /* a setup change waits to be saved */
    else if (!strcmp(key, "sqdirty")) snprintf(v, n, "%u", (unsigned)(sq_dirty || sq_sv_step));   /* a pattern change waits to be saved (or its save runs) */
    else if (!strcmp(key, "saving")) snprintf(v, n, "%u", set_saving);   /* the settings' save runs (settings_poll) */
    else if (!strcmp(key, "ledduty")) snprintf(v, n, "%u %u", fm1_led_duty[0], fm1_led_duty[1]);   /* DISPLAY BRIGHTNESS: the keys', the buttons' lit duty /16 */
    else if (!strcmp(key, "bars")) snprintf(v, n, "%d", eng_is_bars());
    else if (!strcmp(key, "voices")) snprintf(v, n, "%u", host_bits(eng_cur == ENG_BARS ? bar_active_bits : rh_active_bits));
    else if (!strcmp(key, "held")) snprintf(v, n, "%u", host_bits(eng_cur == ENG_BARS ? bar_held_bits : rh_held_bits));
    else if (key[0] == 'v' && key[1] == 'n' && key[2] >= '0' && key[2] <= '9') {   /* vnN: voices sounding note N
                                                           * (alive, not fading out for a steal; BUGHUNT #21) */
        uint32_t nn = (uint32_t)atoi(key + 2) & 127u;
        for (i = c = 0; i < (eng_cur == ENG_BARS ? BAR_NV : RH_NV); i++)
            c += eng_cur == ENG_BARS ? bv[i].alive && bv[i].note == nn && bv[i].fade == 32768
                                     : rv[i].alive && rv[i].note == nn && rv[i].fade == 32768;
        snprintf(v, n, "%u", c);
    }
    else if (!strcmp(key, "pitches")) { for (i = c = 0; i < 128u; i++) c += out_ref[i] != 0; snprintf(v, n, "%u", c + (arp_playing < 128u)); }   /* held by a source or the arpeggiator */
    else if (!strcmp(key, "srcs")) { for (i = c = 0; i < SRC_N; i++) c += src_active[i]; snprintf(v, n, "%u", c); }
    else if (!strcmp(key, "refs")) { for (i = c = 0; i < 128u; i++) c += out_ref[i]; snprintf(v, n, "%u", c); }
    else if (!strcmp(key, "quiet")) snprintf(v, n, "%d", eng_quiet() && fx_quiet());
    else if (!strcmp(key, "batt")) snprintf(v, n, "%u", batt_shown());
    else if (!strcmp(key, "battraw")) snprintf(v, n, "%d", batt_raw());
    else if (!strcmp(key, "fresh")) snprintf(v, n, "%u", (unsigned)(rh_h_fresh + bar_h_fresh));   /* the re-strikes
                                                         * started fresh, the voicing changed (rh_strike, bar_strike) */
    else if (!strcmp(key, "engvel")) snprintf(v, n, "%u", (unsigned)rh_host_vel);   /* the velocity of the Rhodes's
                                                         * last strike: what reached the engine (RESPONSE is a gain,
                                                         * rhodes.c rh_dyn, never a new velocity) */
    else if (!strcmp(key, "sqvel")) snprintf(v, n, "%u", sq_n ? (unsigned)sq_ev[sq_n - 1u].vel : 0u);   /* the velocity
                                                         * the sequencer recorded last */
    else if (!strcmp(key, "lastvel")) snprintf(v, n, "%u", (unsigned)kv_last_vel());   /* the last FM-1 key's velocity */
    else if (!strcmp(key, "touch")) snprintf(v, n, "%s", KV_TOUCH_NAME[kv_touch()]);   /* SETUP TOUCH */
    else if (!strcmp(key, "drops")) snprintf(v, n, "%u", (unsigned)(eq_drop + ev_drop + engq_drop));   /* events lost */
#if BOARD_SMK37
    else if (!smk_host_state(key, v, n)) {}            /* the SMK-37's own (frodhes_smk.h) */
#endif
    else return 1;
    return 0;
}
FR_COLD static void host_dump(void)
{
    static const char *const K[] = {"header", "preset", "page", "vpage", "hint", "msg", "oct", "bpm", "sus", "byp", "arp", "hold",
                                    "arpn", "arpv", "arpends", "chord", "play", "rec", "notes", "savemode", "undo", "undo_preset", "dirty", "ledduty", "bars", "voices", "held", "pitches",
                                    "srcs", "refs", "quiet", "drops", "fxdrv", "label0", "card0", "label1", "card1", "label2", "card2",
                                    "label3", "card3", "bpm10", "setbpm", "vresp", "pubs", "bpmmarks", "sqtick", "sqreads", "twinc", "lfoinc", "clklock", "sqdirty", "beatsmp", "dlysync", "twph", "cpph", "phph", "lfoph", "motph", "wavn", "engvel"};
    char key[24], v[128];                 /* (v: rowbox writes up to 72 + NUL: gcc -Wformat-truncation) */
    uint32_t i, k;
    for (i = 0; i < sizeof K / sizeof K[0]; i++) { host_state(K[i], v, sizeof v); printf("@ %u %s %s\n", fm1_ms, K[i], v); }
    for (i = 0; i < PG_N; i++)
        for (k = 0; k < 4u; k++) {
            snprintf(key, sizeof key, "label.%u.%u", i, k); host_state(key, v, sizeof v); printf("@ %u %s %s\n", fm1_ms, key, v);
            snprintf(key, sizeof key, "card.%u.%u", i, k); host_state(key, v, sizeof v); printf("@ %u %s %s\n", fm1_ms, key, v);
        }
    for (i = 0; i < vp_count(); i++) {                  /* the engine's VOICE pages */
        snprintf(key, sizeof key, "vhint.%u", i); host_state(key, v, sizeof v); printf("@ %u %s %s\n", fm1_ms, key, v);
        for (k = 0; k < 4u; k++) {
            snprintf(key, sizeof key, "vlabel.%u.%u", i, k); host_state(key, v, sizeof v); printf("@ %u %s %s\n", fm1_ms, key, v);
            snprintf(key, sizeof key, "vcard.%u.%u", i, k); host_state(key, v, sizeof v); printf("@ %u %s %s\n", fm1_ms, key, v);
        }
    }
    for (i = 0; i < P_COUNT; i++) printf("@ %u p.%u %u\n", fm1_ms, i, PV(i));
    for (i = 0; i < 41u; i++) printf("@ %u led.%u %u\n", fm1_ms, i, host_led[i]);
    for (i = 0; i < 41u; i++) printf("@ %u glow.%u %u\n", fm1_ms, i, host_glow[i]);
    for (i = 1; i <= PR_NU; i++) { snprintf(key, sizeof key, "u.%u", i); host_state(key, v, sizeof v); printf("@ %u %s %s\n", fm1_ms, key, v); }
#if BOARD_SMK37
    {                                                   /* the SMK-37's own (frodhes_smk.h smk_host_state) */
        static const char *const S[] = {"bend", "wbend", "modw", "fbank", "fader.0", "fader.1", "fader.2", "fader.3",
                                        "smksus", "pedal", "ext", "leddark", "panel", "btnleds", "mastq"};
        for (i = 0; i < sizeof S / sizeof S[0]; i++) { host_state(S[i], v, sizeof v); printf("@ %u %s %s\n", fm1_ms, S[i], v); }
    }
#endif
}
#endif
#if FR_C1 && !defined(DINGHY_HOST) && FR_LAT_TAIL
/* core 1 held for good (c1_one_core, at a block's end): the effects off from the next block (FXP_RAW: the voices to
 * the output, as CC 119). The tail still to go out (lat_tl: this block's last FR_LAT_TAIL frames, core 0's effects)
 * crossfades into the voices over its frames, so the output runs on without a step (2026-12-14). Not with a tail
 * still on core 1 (lat_pend: a fault). Placed in a padding of the hot code (firmware/c1_hot.txt): the rest keeps its place */
__attribute__((noinline)) void c1_fx_raw(uint32_t n)   /* (n: FR_LAT_TAIL) */
{
    uint32_t k;
    if (!lat_pend)
        for (k = 0; k < n; k++) {
            int32_t m = c1_mono[LAT_LB - n + k], a = (int32_t)k + 1, b = (int32_t)n - a;
            lat_tl[2u * k] = (lat_tl[2u * k] * b + m * a) / (int32_t)n;
            lat_tl[2u * k + 1u] = (lat_tl[2u * k + 1u] * b + m * a) / (int32_t)n;
        }
    fx_p[FXP_RAW] = 1;
}
#endif
#if FR_C1 && !defined(DINGHY_HOST)
__attribute__((section(".text.fx_tab_ram_p"))) void (*const fx_tab_ram_p)(void) = fx_tab_ram;   /* (APP_EARLY, above:
                                                 * last in the file, see there; the call is direct, the pointer folded
                                                 * away: its own section, so the linker drops it) */
#endif
