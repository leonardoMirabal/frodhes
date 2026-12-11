/* SPDX-License-Identifier: GPL-3.0-only */
/* Frodhes USB host: what is read from an attached device, no registers (usb_host.c uses it; tests/usb_host_desc_test.c
 * runs it on the computer). Descriptor layouts are the USB 2.0 specification's (chapter 9) and the USB Device Class
 * Definition for MIDI Devices 1.0 (an Audio class interface, subclass 3 MIDIStreaming, 4-byte event packets).
 *
 *   uhd_pick(cfg, len, speed, m)   a configuration descriptor (possibly cut short) -> the first MIDIStreaming interface
 *                                  setting with a usable IN endpoint (bulk or interrupt; on a low-speed device interrupt
 *                                  only), and its OUT endpoint if it has one. 1 found, 0 not.
 *   uhd_in(pkt)                    one USB-MIDI event packet from the device -> the packet for the MIDI ring (cable 0),
 *                                  or 0: channel messages, song position, clock / start / continue / stop only. SysEx
 *                                  never passes (the ring's SysEx path is the update's: a keyboard must not reach it). */
#pragma once
#include <stdint.h>

typedef struct {
    uint8_t cfg;                 /* bConfigurationValue */
    uint8_t iface, alt;          /* the interface and its alternate setting */
    uint8_t in_ep, in_type;      /* endpoint number (no direction bit); 2 bulk, 3 interrupt */
    uint8_t in_ival;             /* bInterval (interrupt: frames) */
    uint8_t in_mps;              /* the packet size used (<= 64) */
    uint8_t out_ep, out_type, out_ival, out_mps;   /* 0 = no OUT endpoint */
} uhd_midi_t;

enum { UHD_FULL = 0, UHD_LOW = 1 };

/* an endpoint's packet size as the host will use it, or 0: not usable. A bulk endpoint may only be 8..64 at full speed;
 * some devices describe their high-speed 512 to a full-speed host: that is taken as 64 (what full speed carries) */
static uint32_t uhd_mps(uint32_t type, uint32_t mps, uint32_t speed)
{
    mps &= 0x7FFu;
    if (type == 2u) {
        if (speed == UHD_LOW)
            return 0;                                   /* (no bulk at low speed) */
        if (mps > 64u && (mps == 128u || mps == 256u || mps == 512u))
            return 64u;
        return mps == 8u || mps == 16u || mps == 32u || mps == 64u ? mps : 0u;
    }
    if (type == 3u) {
        if (mps > (speed == UHD_LOW ? 8u : 64u))
            return 0;
        return mps >= 4u ? mps : 0u;                    /* (one event packet at least) */
    }
    return 0;                                           /* (control, isochronous) */
}

static int uhd_pick(const uint8_t *d, uint32_t len, uint32_t speed, uhd_midi_t *m)
{
    uint32_t i = 0, l, ms = 0, ty, mp;
    uint8_t cfg = 0;
    uhd_midi_t c = {0};
    *m = c;
    while (i + 2u <= len) {
        l = d[i];
        if (l < 2u || l > len - i)
            break;                                      /* (malformed, or cut short here) */
        if (d[i + 1] == 2u && l >= 9u) {                /* CONFIGURATION */
            cfg = d[i + 5];
        } else if (d[i + 1] == 4u && l >= 9u) {         /* INTERFACE: a new setting; the last one, if it was usable */
            if (c.in_ep)
                break;
            c = (uhd_midi_t){0};
            c.cfg = cfg;
            c.iface = d[i + 2];
            c.alt = d[i + 3];
            ms = d[i + 5] == 1u && d[i + 6] == 3u;      /* Audio, MIDIStreaming */
        } else if (d[i + 1] == 5u && l >= 7u && ms) {   /* ENDPOINT of a MIDIStreaming setting */
            ty = d[i + 3] & 3u;
            mp = uhd_mps(ty, (uint32_t)d[i + 4] | (uint32_t)d[i + 5] << 8, speed);
            if (mp && (d[i + 2] & 15u) && !(d[i + 2] & 0x70u) && (ty == 2u || d[i + 6])) {
                if ((d[i + 2] & 0x80u) && !c.in_ep) {
                    c.in_ep = d[i + 2] & 15u;
                    c.in_type = (uint8_t)ty;
                    c.in_ival = d[i + 6];
                    c.in_mps = (uint8_t)mp;
                } else if (!(d[i + 2] & 0x80u) && !c.out_ep) {
                    c.out_ep = d[i + 2] & 15u;
                    c.out_type = (uint8_t)ty;
                    c.out_ival = d[i + 6];
                    c.out_mps = (uint8_t)(mp & ~3u);    /* (whole event packets) */
                }
            }
        }
        i += l;
    }
    if (!c.in_ep)
        return 0;
    *m = c;
    return 1;
}

static uint32_t uhd_in(uint32_t p)
{
    uint32_t cin = p & 15u, st = (p >> 8) & 0xFFu, d1 = (p >> 16) & 0xFFu, d2 = p >> 24;
    p &= 0xFFFFFF0Fu;                                   /* cable 0 */
    if ((cin == 0xFu || cin == 0x5u) && (st == 0xF8u || st == 0xFAu || st == 0xFBu || st == 0xFCu))
        return 0xFu | st << 8;
    if (cin == 0x3u && st == 0xF2u && !(d1 & 0x80u) && !(d2 & 0x80u))
        return p;
    if (cin >= 8u && cin <= 0xEu && (st >> 4) == cin && !(d1 & 0x80u) &&
        (cin == 0xCu || cin == 0xDu || !(d2 & 0x80u)))
        return cin == 0xCu || cin == 0xDu ? p & 0x00FFFFFFu : p;
    return 0;
}

/* a device descriptor (18 bytes): bMaxPacketSize0 as the host uses it (8 unless 16 / 32 / 64), and whether it is a hub */
static uint32_t uhd_mps0(const uint8_t *dd)
{
    return dd[7] == 16u || dd[7] == 32u || dd[7] == 64u ? dd[7] : 8u;
}
static int uhd_is_hub(const uint8_t *dd) { return dd[4] == 9u; }
