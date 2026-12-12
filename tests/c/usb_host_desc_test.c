/* SPDX-License-Identifier: GPL-3.0-only */
/* The USB host's descriptor parser and input filter (firmware/src/usb_host_desc.h) on the computer: the configurations
 * of class-compliant USB-MIDI devices as the USB-MIDI 1.0 specification lays them out (bulk and interrupt endpoints,
 * alternate settings, composite devices with audio streaming before MIDI, a high-speed 512 described to a full-speed
 * host, an output-only sound module), what must not be taken (HID, isochronous, malformed or cut short),
 * the event filter (no SysEx ever; the cable dropped), and random bytes under the sanitizers. tests/py/test_usb_host.py
 * builds and runs it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../firmware/src/usb_host_desc.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static uint8_t cfg[512];
static uint32_t n;
static void put(const uint8_t *b, uint32_t l) { memcpy(cfg + n, b, l); n += l; }
static void c_cfg(uint8_t val) { uint8_t b[9] = {9, 2, 0, 0, 2, val, 0, 0x80, 50}; put(b, 9); }
static void c_if(uint8_t num, uint8_t alt, uint8_t neps, uint8_t cls, uint8_t sub)
{
    uint8_t b[9] = {9, 4, num, alt, neps, cls, sub, 0, 0};
    put(b, 9);
}
static void c_ep(uint8_t addr, uint8_t attr, uint16_t mps, uint8_t ival)
{
    uint8_t b[9] = {9, 5, addr, attr, (uint8_t)mps, (uint8_t)(mps >> 8), ival, 0, 0};   /* (audio class: 9 bytes) */
    put(b, 9);
}
static void c_cs(void) { uint8_t b[7] = {7, 0x24, 1, 0, 1, 0x41, 0}; put(b, 7); }      /* MS header (class specific) */
static void c_csep(void) { uint8_t b[5] = {5, 0x25, 1, 1, 1}; put(b, 5); }              /* MS bulk data endpoint */
static void fix(void) { cfg[2] = (uint8_t)n; cfg[3] = (uint8_t)(n >> 8); }

static void keyboard(uint8_t in_attr, uint16_t in_mps, uint8_t ival)   /* audio control + MIDI streaming */
{
    n = 0;
    c_cfg(1);
    c_if(0, 0, 0, 1, 1);
    c_if(1, 0, 2, 1, 3);
    c_cs();
    c_ep(0x02, 2, 64, 0);
    c_csep();
    c_ep(0x81, in_attr, in_mps, ival);
    c_csep();
    fix();
}

int main(void)
{
    uhd_midi_t m;
    uint32_t i, k;

    keyboard(2, 64, 0);                                 /* the usual: bulk OUT 2, bulk IN 1 */
    CHECK(uhd_pick(cfg, n, &m) == 1);
    CHECK(m.cfg == 1 && m.iface == 1 && m.alt == 0);
    CHECK(m.in_ep == 1 && m.in_type == 2 && m.in_mps == 64);
    CHECK(m.out_ep == 2 && m.out_type == 2 && m.out_mps == 64);

    keyboard(3, 32, 4);                                 /* an interrupt IN endpoint */
    CHECK(uhd_pick(cfg, n, &m) == 1 && m.in_type == 3 && m.in_ival == 4 && m.in_mps == 32);
    keyboard(3, 32, 0);                                 /* interrupt with bInterval 0: not usable */
    CHECK(uhd_pick(cfg, n, &m) == 1 && m.in_ep == 0);   /* (the OUT alone) */
    keyboard(3, 128, 1);                                /* interrupt above 64 at full speed: not usable */
    CHECK(uhd_pick(cfg, n, &m) == 1 && m.in_ep == 0);   /* (the OUT alone) */

    keyboard(2, 512, 0);                                /* a high-speed size described to a full-speed host */
    CHECK(uhd_pick(cfg, n, &m) == 1 && m.in_mps == 64);
    keyboard(2, 100, 0);                                /* not a bulk size */
    CHECK(uhd_pick(cfg, n, &m) == 1 && m.in_ep == 0);   /* (the OUT alone) */
    keyboard(1, 64, 1);                                 /* isochronous: not MIDI */
    CHECK(uhd_pick(cfg, n, &m) == 1 && m.in_ep == 0);   /* (the OUT alone) */

    n = 0;                                              /* output only (a sound module): its OUT alone */
    c_cfg(1); c_if(0, 0, 0, 1, 1); c_if(1, 0, 1, 1, 3); c_ep(0x01, 2, 64, 0); fix();
    CHECK(uhd_pick(cfg, n, &m) == 1 && m.in_ep == 0 && m.out_ep == 1 && m.out_mps == 64);

    n = 0;                                              /* HID: interrupt IN on another class */
    c_cfg(1); c_if(0, 0, 1, 3, 1); c_ep(0x81, 3, 8, 10); fix();
    CHECK(uhd_pick(cfg, n, &m) == 0);

    n = 0;                                              /* composite: audio streaming (iso) first, MIDI on 3 alt 1 */
    c_cfg(2); c_if(0, 0, 0, 1, 1); c_if(1, 0, 0, 1, 2); c_if(1, 1, 1, 1, 2); c_ep(0x83, 5, 192, 1);
    c_if(3, 0, 0, 1, 3); c_if(3, 1, 2, 1, 3); c_cs(); c_ep(0x84, 2, 64, 0); c_csep(); c_ep(0x05, 2, 32, 0); fix();
    CHECK(uhd_pick(cfg, n, &m) == 1);
    CHECK(m.cfg == 2 && m.iface == 3 && m.alt == 1 && m.in_ep == 4 && m.out_ep == 5 && m.out_mps == 32);

    n = 0;                                              /* two MIDI interfaces: the first usable one, not mixed */
    c_cfg(1); c_if(1, 0, 1, 1, 3); c_ep(0x81, 2, 64, 0); c_if(2, 0, 2, 1, 3); c_ep(0x82, 2, 64, 0);
    c_ep(0x03, 2, 64, 0); fix();
    CHECK(uhd_pick(cfg, n, &m) == 1 && m.iface == 1 && m.in_ep == 1 && m.out_ep == 0);

    keyboard(2, 64, 0);                                 /* cut short: the OUT once it is whole (byte 43), the IN once
                                                         * it is (57); never a read past the end */
    for (k = 0; k < n; k++) {                           /*  past the end (asan) */
        uint8_t *c = malloc(k ? k : 1);
        memcpy(c, cfg, k);
        i = (uint32_t)uhd_pick(c, k, &m);
        CHECK(i == (k >= 43u ? 1u : 0u) && m.in_ep == (k >= 57u ? 1u : 0u));
        free(c);
    }
    keyboard(2, 64, 0);
    cfg[18] = 0;                                        /* bLength 0: stops */
    CHECK(uhd_pick(cfg, n, &m) == 0);
    cfg[18] = 255;                                      /* longer than what is there: stops */
    CHECK(uhd_pick(cfg, n, &m) == 0);
    keyboard(2, 64, 0);
    cfg[50] = 0x80;                                     /* the IN endpoint's address 0: not an endpoint to use */
    CHECK(uhd_pick(cfg, n, &m) == 1 && m.in_ep == 0 && m.out_ep == 2);
    cfg[50] = 0xC1;                                     /* reserved address bits */
    CHECK(uhd_pick(cfg, n, &m) == 1 && m.in_ep == 0);
    cfg[36] = 0x00;                                     /* and the OUT's address 0 too: nothing usable */
    CHECK(uhd_pick(cfg, n, &m) == 0);

    srand(1);                                           /* random bytes: never past the end, always returns */
    for (k = 0; k < 200000u; k++) {
        uint32_t l = (uint32_t)rand() % 80u, j;
        uint8_t *c = malloc(l ? l : 1);
        for (j = 0; j < l; j++) c[j] = (uint8_t)(j % 9u == 0 ? rand() % 12 : j % 9u == 1 ? 2 + rand() % 4 : rand());
        (void)uhd_pick(c, l, &m);
        if (m.in_ep) CHECK(m.in_mps >= 4 && m.in_mps <= 64 && (m.in_type == 2 || m.in_type == 3));
        if (m.out_ep) CHECK(m.out_mps >= 4 && m.out_mps <= 64 && !(m.out_mps & 3u));
        free(c);
    }

    /* the input filter: cable / CIN, status, data */
    CHECK(uhd_in(0x403C9009u) == 0x403C9009u);          /* note on C4 v64 (bytes: CIN, status, d1, d2) */
    CHECK(uhd_in(0x403C9039u) == 0x403C9009u);          /* cable 3 -> 0 */
    CHECK(uhd_in(0x403C9089u) == 0x403C9009u);          /* cable 8 -> 0 */
    CHECK(uhd_in(0x003C8008u) == 0x003C8008u);          /* note off */
    CHECK(uhd_in(0x7F40B00Bu) == 0x7F40B00Bu);          /* sustain */
    CHECK(uhd_in(0x4000E00Eu) == 0x4000E00Eu);          /* pitch bend */
    CHECK(uhd_in(0x5505C00Cu) == 0x0005C00Cu);          /* program change: the unused byte cleared */
    CHECK(uhd_in(0x403C9008u) == 0);                    /* CIN not matching the status */
    CHECK(uhd_in(0x40BC9009u) == 0);                    /* a data byte with bit 7 */
    CHECK(uhd_in(0xC03C9009u) == 0);
    CHECK(uhd_in(0x000000F8u << 8 | 0xFu) == (0xFu | 0xF8u << 8));   /* clock */
    CHECK(uhd_in(0x0000FA05u | 0x30u) == (0xFu | 0xFAu << 8));       /* start as CIN 5, cable 3 */
    CHECK(uhd_in(0x0000FE0Fu) == 0);                    /* active sensing: dropped */
    CHECK(uhd_in(0x0000FF0Fu) == 0);                    /* reset: dropped */
    CHECK(uhd_in(0x22247E04u) == 0 && uhd_in(0x7E22F004u) == 0);                /* SysEx start: never */
    CHECK(uhd_in(0x00F7F006u) == 0);                    /* SysEx end */
    CHECK(uhd_in(0x0000F705u) == 0);
    CHECK(uhd_in(0x00000000u) == 0);                    /* padding */
    CHECK(uhd_in(0x2010F203u) == 0x2010F203u);          /* song position */

    {
        uint8_t dd[18] = {18, 1, 0, 2, 0, 0, 0, 64};
        CHECK(uhd_mps0(dd) == 64 && !uhd_is_hub(dd));
        dd[7] = 9; dd[4] = 9;
        CHECK(uhd_mps0(dd) == 8 && uhd_is_hub(dd));
    }
    if (fails) { printf("usb host desc: %d failed\n", fails); return 1; }
    printf("usb host desc: all ok\n");
    return 0;
}
