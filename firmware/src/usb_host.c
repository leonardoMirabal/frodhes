/* SPDX-License-Identifier: GPL-3.0-only */
/* Frodhes USB MIDI host (FR_USB_HOST, the FM-1 only; frodhes.c includes this after platform.c): the USB-C port, asked
 * to (uh_switch: OCT- and OCT+ held together for a second, ui.c), stops being the computer's device and becomes the host
 * of one class-compliant USB-MIDI device (full speed), plugged in directly or behind one hub: a keyboard or controller
 * (its notes, controllers, pitch bend, clock and transport go into the same ring as USB-MIDI and the TRS jack, cable 0:
 * they count as USB) and / or a sound module (what Frodhes sends to USB-MIDI goes to it: the keys, the sequencer, the
 * arpeggiator). Every start is a device: the choice is not saved, the update loader and the USB rescue never see this
 * file.
 *
 *   main loop (uh_task)   the switch both ways; with nothing running: waits for a device on the line (100 ms steady),
 *                         resets the bus and enumerates it with blocking control transfers (each with a timeout,
 *                         the watchdog fed; the audio ISR runs on; while it waits the keys and the incoming MIDI
 *                         are taken as the main loop takes them, frodhes.c uh_idle), then hands the endpoints to
 *                         TIMER5.
 *   TIMER5 (uh_poll)      via usb.c usb_poll (USB_HOST_POLL) while usb.up is 0: only once uh.run is set. Asks the
 *                         endpoint for a packet, takes it when it came, filters each event (usb_host_desc.h) into the
 *                         ring; leaves the packet in the endpoint while the ring is too full (the device is NAKed).
 *                         OUT: the USB-MIDI out ring, a packet at a time, its slots given back once the device took
 *                         it. Unplugged (16 idle polls), a stall or 16 errors: the notes and pedals it held are
 *                         released (CC 64 0 + CC 123 on each channel it used), uh.lost for the main loop.
 *
 * The register model is the controller's own MUSB-style byte map (usb.c S_*, the host registers below), its host
 * programming model the public MUSB one (CSR0 SetupPkt / ReqPkt / StatusPkt; RxType, RxInterval). Not supported, as
 * the reference firmware: low-speed devices (NOT SUPPORTED), nested hubs, SysEx either way. The port gives no 5 V: the
 * device needs its own power, a powered hub, or a powered OTG adapter. */
#include "usb_host_desc.h"

/* hub port status (wPortStatus | wPortChange << 16): connection, enabled, low speed, connection changed, reset done */
#define UHP_CONN 1u
#define UHP_ENABLE 2u
#define UHP_LOW (1u << 9)
#define UHP_C_CONN (1u << 16)
#define UHP_C_RESET (1u << 20)
enum { S_DEVCTL = 15, S_TXTYPE = 24, S_TXIVAL = 25, S_RXTYPE = 26, S_RXIVAL = 27 };
enum { UH_OFF, UH_LOOK, UH_RUN, UH_DONE };              /* DONE: this attach was tried: wait for the line to go */
enum { UHM_NONE, UHM_ON, UHM_OFF, UHM_PLAY, UHM_NOMIDI, UHM_SILENT, UHM_HUB, UHM_LOST, UHM_LOW };
enum { UHE_NONE, UHE_DEV8, UHE_ADDR, UHE_DEV18, UHE_CFG9, UHE_CFG, UHE_PICK, UHE_SETCFG, UHE_HUB };   /* last_err */

static uint8_t uh_cfg[256];                             /* a configuration descriptor (cut short if longer) */
static uint8_t uh_rx[64 + 4] __attribute__((aligned(32)));
static struct {
    uint8_t want, state, mps0, dev, in_ep, out_mps, steady, hub, hub_ports, hub_mps, msg, last_err, tries, strikes;
    volatile uint8_t run, stop, lost;
    uint8_t idle, err_n, clk_n, tx_n, tx_err;           /* (TIMER5) tx_n: events in the packet out, not yet taken */
    uint32_t tx_t;
    uint16_t chans;                                     /* (TIMER5) channels with a note or a pedal seen */
    uint8_t dd[18];                                     /* the last device descriptor read */
    char name[17];                                      /* its product string, ASCII */
    uint32_t t, hub_t, until, run_t;
    uint32_t connects, pkts, events, held, faults, ctl_err, tx_pkts, tx_drop;
} uh;

/* ---------------------------------------------------- main loop: control transfers --- */
static void uh_idle(void);                              /* (frodhes.c: the keys and the MIDI in while the bus is waited on) */
static void eng_bend_reset(void);                       /* (engine.c) */

static void uh_wait(uint32_t ms)
{
    uint32_t t = fm1_ms;
    while (fm1_ms - t < ms) {
        fm1_wdt_feed();
        uh_idle();
    }
}

/* CSR0 until the bits in `set` are 1 and those in `clr` 0: the CSR0, or < 0 (-1 no answer / error, -2 stall,
 * -3 timeout: the request is cleared) */
static int uh_csr0(uint32_t set, uint32_t clr)
{
    uint32_t t = fm1_ms, v;
    for (;;) {
        v = sie_rd(S_CSR0);
        if (v & 0x14u) {                                /* RxStall 0x04, Error 0x10 (three tries unanswered) */
            sie_wr(S_CSR0, 0);
            uh.ctl_err++;
            return v & 0x04u ? -2 : -1;
        }
        if ((v & set) == set && !(v & clr))
            return (int)v;
        if (fm1_ms - t > 500u) {
            sie_wr(S_CSR0, 0);
            uh.ctl_err++;
            return -3;
        }
        fm1_wdt_feed();
        uh_idle();
    }
}

/* one control transfer to `addr` (no OUT data stage: none is needed here): the bytes of the IN data stage, or < 0 */
static int uh_ctl(uint32_t addr, uint32_t rt, uint32_t rq, uint32_t val, uint32_t idx, uint32_t len, uint8_t *buf)
{
    uint32_t got = 0, n, i;
    int r;
    sie_wr(S_FADDR, addr);
    sie_wr(S_INDEX, 0);
    ep0buf[0] = (uint8_t)rt;
    ep0buf[1] = (uint8_t)rq;
    ep0buf[2] = (uint8_t)val;
    ep0buf[3] = (uint8_t)(val >> 8);
    ep0buf[4] = (uint8_t)idx;
    ep0buf[5] = (uint8_t)(idx >> 8);
    ep0buf[6] = (uint8_t)len;
    ep0buf[7] = (uint8_t)(len >> 8);
    fm1_usb_ep0_send(ep0buf, 8);
    sie_wr(S_CSR0, 0x0Au);                              /* SetupPkt | TxPktRdy */
    if ((r = uh_csr0(0, 0x02u)) < 0)
        return r;
    if (len && (rt & 0x80u)) {
        do {
            sie_wr(S_CSR0, 0x20u);                      /* ReqPkt: one IN packet into ep0buf */
            if ((r = uh_csr0(0x01u, 0)) < 0)
                return r;
            n = sie_rd(S_COUNT0);
            if (n > 64u)
                n = 64u;
            fm1_usb_rx_sync();
            for (i = 0; i < n && got < len; i++)
                buf[got++] = ep0buf[i];
            sie_wr(S_CSR0, 0);                          /* RxPktRdy cleared */
        } while (got < len && n == uh.mps0);            /* a short packet ends the stage */
        sie_wr(S_CSR0, 0x42u);                          /* status: StatusPkt | TxPktRdy, a zero-length OUT */
        r = uh_csr0(0, 0x02u);
    } else {
        sie_wr(S_CSR0, 0x60u);                          /* status: StatusPkt | ReqPkt, a zero-length IN */
        r = uh_csr0(0x01u, 0);
        sie_wr(S_CSR0, 0);
    }
    return r < 0 ? r : (int)got;
}

static void uh_name_read(uint32_t addr)                 /* the product string (iProduct), first language; may fail */
{
    uint8_t b[2u + 2u * 16u], lang[4];
    uint32_t i, n = 0;
    int r;
    uh.name[0] = 0;
    if (!uh.dd[15])
        return;
    r = uh_ctl(addr, 0x80, 6, 0x0300, 0, 4, lang);
    r = uh_ctl(addr, 0x80, 6, 0x0300u | uh.dd[15], r >= 4 ? (uint32_t)(lang[2] | lang[3] << 8) : 0x0409u, sizeof b, b);
    if (r < 4 || b[1] != 3u)
        return;
    if ((uint32_t)r > b[0])
        r = b[0];
    for (i = 2; i + 1u < (uint32_t)r && n < 16u; i += 2)
        if (b[i] >= 0x20u)
            uh.name[n++] = b[i] < 0x7Fu && !b[i + 1] ? (char)b[i] : '?';
    while (n && uh.name[n - 1u] == ' ')
        n--;
    uh.name[n] = 0;
}

/* -------------------------------------------------------------- enumeration --- */
static uint32_t uh_hub_scan(void);
static void uh_start(const uhd_midi_t *m);

/* the device at address 0 (just reset): its address, descriptors; a MIDIStreaming setting selected. A UHM_* */
static uint32_t uh_probe(uint32_t addr, uint32_t depth, uhd_midi_t *m)
{
    uint32_t total;
    int r;
    uh.mps0 = 8;
    if (uh_ctl(0, 0x80, 6, 0x0100, 0, 8, uh.dd) < 8) {  /* GET_DESCRIPTOR(device), the first 8 bytes */
        uh.last_err = UHE_DEV8;
        return UHM_SILENT;
    }
    uh.mps0 = (uint8_t)uhd_mps0(uh.dd);
    if (uh_ctl(0, 0x00, 5, addr, 0, 0, 0) < 0) {        /* SET_ADDRESS */
        uh.last_err = UHE_ADDR;
        return UHM_NOMIDI;
    }
    uh_wait(10);
    if (uh_ctl(addr, 0x80, 6, 0x0100, 0, 18, uh.dd) < 18) {
        uh.last_err = UHE_DEV18;
        return UHM_NOMIDI;
    }
    if (uh_ctl(addr, 0x80, 6, 0x0200, 0, 9, uh_cfg) < 9) {
        uh.last_err = UHE_CFG9;
        return UHM_NOMIDI;
    }
    total = (uint32_t)(uh_cfg[2] | uh_cfg[3] << 8);
    if (total > sizeof uh_cfg)
        total = sizeof uh_cfg;
    if (total > 9u && (r = uh_ctl(addr, 0x80, 6, 0x0200, 0, total, uh_cfg)) < 9) {
        uh.last_err = UHE_CFG;
        return UHM_NOMIDI;
    }
    if (uhd_is_hub(uh.dd)) {
        if (depth)
            return UHM_NOMIDI;
        if (uh_ctl(addr, 0x00, 9, uh_cfg[5], 0, 0, 0) < 0) {
            uh.last_err = UHE_HUB;
            return UHM_NOMIDI;
        }
        uh.hub = (uint8_t)addr;
        uh.hub_mps = uh.mps0;
        return uh_hub_scan();
    }
    if (!uhd_pick(uh_cfg, total, m)) {
        uh.last_err = UHE_PICK;
        return UHM_NOMIDI;
    }
    if (uh_ctl(addr, 0x00, 9, m->cfg, 0, 0, 0) < 0 ||   /* SET_CONFIGURATION, SET_INTERFACE */
        (m->alt && uh_ctl(addr, 0x01, 11, m->alt, m->iface, 0, 0) < 0)) {
        uh.last_err = UHE_SETCFG;
        return UHM_NOMIDI;
    }
    uh_name_read(addr);
    uh.dev = (uint8_t)addr;
    uh.last_err = UHE_NONE;
    return UHM_PLAY;
}

/* hub requests: port status (wPortStatus | wPortChange << 16), or 0 on failure */
static uint32_t uh_port(uint32_t p)
{
    uint8_t b[4];
    uh.mps0 = uh.hub_mps;
    if (uh_ctl(uh.hub, 0xA3, 0, 0, p, 4, b) < 4)
        return 0;
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}
static void uh_port_feature(uint32_t set, uint32_t f, uint32_t p)
{
    uh.mps0 = uh.hub_mps;
    (void)uh_ctl(uh.hub, 0x23, set ? 3u : 1u, f, p, 0, 0);
}

/* one hub port with something on it: reset it, enumerate what is there */
static uint32_t uh_hub_port(uint32_t p, uhd_midi_t *m)
{
    uint32_t s, t;
    uh_port_feature(0, 16, p);                          /* CLEAR_FEATURE(C_PORT_CONNECTION) */
    s = uh_port(p);
    if (!(s & UHP_CONN))
        return UHM_HUB;
    if (s & UHP_LOW)
        return UHM_LOW;                                 /* a low-speed device: not supported */
    uh_port_feature(1, 4, p);                           /* SET_FEATURE(PORT_RESET) */
    for (t = fm1_ms; !((s = uh_port(p)) & UHP_C_RESET); uh_wait(10))   /* C_PORT_RESET */
        if (fm1_ms - t > 500u)
            return UHM_NOMIDI;
    uh_port_feature(0, 20, p);                          /* CLEAR_FEATURE(C_PORT_RESET) */
    if (!(s & UHP_ENABLE))
        return UHM_NOMIDI;                              /* (not enabled) */
    uh_wait(20);
    return uh_probe(1u + p, 1, m);
}

/* the hub just configured: power its ports, try each that has something on it. The UHM_* of the best one */
static uint32_t uh_hub_scan(void)
{
    uint8_t b[9];
    uint32_t p, r, best = UHM_HUB, good;
    uhd_midi_t m;
    uh.mps0 = uh.hub_mps;
    if (uh_ctl(uh.hub, 0xA0, 6, 0x2900, 0, 9, b) < 7) { /* the hub descriptor */
        uh.last_err = UHE_HUB;
        return UHM_NOMIDI;
    }
    uh.hub_ports = b[2] > 7u ? 7u : b[2];
    good = 2u * b[5];                                   /* bPwrOn2PwrGood (2 ms) */
    for (p = 1; p <= uh.hub_ports; p++)
        uh_port_feature(1, 8, p);                       /* SET_FEATURE(PORT_POWER) */
    uh_wait((good < 100u ? 100u : good) + 100u);
    for (p = 1; p <= uh.hub_ports; p++) {
        if (!(uh_port(p) & UHP_CONN))
            continue;
        r = uh_hub_port(p, &m);
        if (r == UHM_PLAY) {
            uh_start(&m);
            return r;
        }
        if (r != UHM_HUB)
            best = r;
    }
    return best;
}

/* the IN endpoint to TIMER5: from here the SIE is the ISR's */
static void uh_start(const uhd_midi_t *m)
{
    sie_wr(S_FADDR, uh.dev);
    sie_wr(S_INDEX, 1);
    if (m->in_ep) {
        fm1_usb_ep_rxbuf(1, uh_rx);
        sie_wr(S_RXMAXP, (m->in_mps + 7u) >> 3);        /* the endpoint's size (8-byte units, <= 64 bytes): a longer
                                                         * packet is refused, never written past uh_rx */
        sie_wr(S_RXCSR1, 0x90);                         /* ClrDataTog | FlushFIFO */
        sie_wr(S_RXCSR2, 0);
        sie_wr(S_RXTYPE, (uint32_t)m->in_type << 4 | m->in_ep);
        sie_wr(S_RXIVAL, m->in_type == 3u ? m->in_ival : 0u);   /* interrupt: the polling interval; bulk: no NAK limit */
    }
    if (m->out_ep) {                                    /* EP1's TX half: its own DMA slot (ep1tx, usb.c) */
        fm1_usb_ep_txbuf(1, ep1tx);
        sie_wr(S_TXMAXP, 0xFF);
        sie_wr(S_TXCSR1, 0x48);                         /* ClrDataTog | FlushFIFO */
        sie_wr(S_TXCSR2, 0x20);                         /* Mode: TX */
        sie_wr(S_TXTYPE, (uint32_t)m->out_type << 4 | m->out_ep);
        sie_wr(S_TXIVAL, m->out_type == 3u ? m->out_ival : 0u);
    }
    fm1_usb_ep_enable(1u << 1);
    uh.in_ep = m->in_ep;
    uh.out_mps = m->out_mps;
    uh.idle = uh.err_n = uh.tx_n = uh.tx_err = 0;
    uh.chans = 0;
    uh.lost = uh.stop = 0;
    uh.connects++;
    mo_r = mo_w;                                        /* (nothing stale for the device; TIMER5 does not drain yet) */
    if (m->in_ep)
        sie_wr(S_RXCSR1, 0x20);                         /* ReqPkt */
    uh.run_t = fm1_ms;
    RING_PUBLISH();
    uh.run = 1;
    uh_out_on = m->out_ep != 0;                         /* (frodhes.c USB_OUT_OPEN: midi_out_event fills the ring) */
}

/* the port as a host, nothing enumerated */
static void uh_host_up(void)
{
    fm1_usb_reset();
    uh_wait(25);
    fm1_usb_host_attach(ep0buf);
    uh_wait(25);
    usb.timeouts = 0;
    sie_wr(S_INTRUSBE, 0);
    sie_wr(S_INTRTX1E, 0);
    sie_wr(S_INTRRX1E, 0);
    fm1_usb_ep_enable(0x1Fu);
    sie_wr(S_FADDR, 0);
    sie_wr(S_DEVCTL, 0x03);                             /* Session | HostReq */
    uh.hub = 0;
    uh.steady = 0;
    uh.state = UH_LOOK;
}

/* a device on the line, steady: reset the bus and enumerate. Retries with a longer recovery when it says nothing at
 * all (some devices need well over the 10 ms the specification allows) */
static void uh_connect(void)
{
    uhd_midi_t m;
    uint32_t r = UHM_SILENT, k;
    if (sie_rd(S_DEVCTL) & 0x20u) {                     /* LSDev: a low-speed device, not supported */
        uh.msg = UHM_LOW;
        uh.state = UH_DONE;
        return;
    }
    for (k = 0; k < 4u && r == UHM_SILENT; k++) {
        sie_wr(S_POWER, 0x08);                          /* Reset: SE0 on the bus */
        uh_wait(50);
        sie_wr(S_POWER, 0);
        uh_wait(20u << (2u * k));                       /* 20, 80, 320, 1280 ms */
        uh.hub = 0;
        r = uh_probe(1, 0, &m);
        if (r == UHM_PLAY && !uh.hub)
            uh_start(&m);
    }
    uh.msg = (uint8_t)r;
    uh.state = uh.run ? UH_RUN : UH_DONE;
    uh.hub_t = fm1_ms;
}

/* ---------------------------------------------------------------- the switch --- */
static void uh_switch(uint32_t on) { uh.want = on != 0; }

static void uh_task(uint32_t now)
{
    uint32_t t;
    if (uh.until && (int32_t)(now - uh.until) >= 0) {   /* (developer: a timed session, CC 116 = 34) */
        uh.until = 0;
        uh.want = 0;
    }
    if (uh.want && uh.state == UH_OFF) {                /* device -> host */
        if (usb.detached)
            return;                                     /* (an update / UBOOT on its way) */
        usb_detach();                                   /* usb.up 0: TIMER5 leaves the SIE; usb_retry stops */
        usb.config = 0;
        usb.suspended = 0;
        UAC_ONLY(uac_stream(0));
        uh_host_up();
        uh.msg = UHM_ON;
        return;
    }
    if (!uh.want && uh.state != UH_OFF) {               /* host -> device */
        if (uh.run) {
            uh.stop = 1;                                /* TIMER5 releases the notes, then clears run */
            for (t = fm1_ms; uh.run && fm1_ms - t < 20u; )
                fm1_wdt_feed();
            uh.run = 0;
        }
        fm1_usb_off();
        eng_bend_reset();                               /* (a bend the device left on) */
        uh.state = UH_OFF;
        usb.detached = 0;                               /* usb_retry makes the port the computer's again (<= 1 s) */
        uh.msg = UHM_OFF;
        return;
    }
    if (uh.state == UH_OFF)
        return;
    if (uh.lost) {                                      /* TIMER5 gave up: unplugged, a stall, errors */
        uh.lost = 0;
        uh.faults++;
        eng_bend_reset();                               /* unplugged: no bend left on (as the computer's cable) */
        uh.strikes = now - uh.run_t < 2000u ? (uint8_t)(uh.strikes + 1u) : 0u;
        uh_host_up();                                   /* (a clean controller: look again) */
        uh.msg = UHM_LOST;
        if (uh.strikes >= 3u) {                         /* lost three times within 2 s of starting: not again until
                                                         * it is unplugged (no reset loop) */
            uh.state = UH_DONE;
            uh.msg = UHM_NOMIDI;
        }
        return;
    }
    if (uh.state == UH_RUN || now - uh.t < 20u)
        return;
    uh.t = now;
    if (!fm1_usb_line()) {                              /* nothing there */
        uh.steady = 0;
        if (uh.state == UH_DONE && ++uh.tries >= 5u) {  /* 100 ms gone: a new attach is tried again */
            uh.state = UH_LOOK;
            uh.tries = 0;
            uh.hub = 0;
            uh.strikes = 0;
        }
        return;
    }
    uh.tries = 0;
    if (uh.state == UH_DONE) {                          /* tried: a hub is asked now and then for a new device */
        if (uh.hub && now - uh.hub_t >= 500u) {
            uint32_t p, s, r;
            uhd_midi_t m;
            uh.hub_t = now;
            for (p = 1; p <= uh.hub_ports && !uh.run; p++) {
                s = uh_port(p);
                if ((s & UHP_C_CONN) && (s & UHP_CONN)) {       /* C_PORT_CONNECTION, connected */
                    uh_wait(100);
                    r = uh_hub_port(p, &m);
                    if (r == UHM_PLAY)
                        uh_start(&m);
                    uh.msg = (uint8_t)r;
                } else if (s & UHP_C_CONN) {
                    uh_port_feature(0, 16, p);
                }
            }
            if (uh.run)
                uh.state = UH_RUN;
        }
        return;
    }
    if (++uh.steady < 5u)                               /* 100 ms on the line before the reset */
        return;
    uh.steady = 0;
    uh_connect();
}

/* ------------------------------------------------------------------- TIMER5 --- */
static void uh_push(uint32_t p)                         /* (TIMER5: the ring's other writers, USB and TRS, run here) */
{
    if (mi_w - mi_r < MQ) {
        midi_in_q[mi_w % MQ] = p;
        RING_PUBLISH();
        mi_w++;
    }
}

static void uh_end(void)                                /* the device is gone: what it held is let go */
{
    uint32_t c;
    for (c = 0; c < 16u; c++)
        if (uh.chans >> c & 1u) {
            uh_push(0x0Bu | (0xB0u | c) << 8 | 64u << 16);           /* CC 64 0: the pedal up */
            uh_push(0x0Bu | (0xB0u | c) << 8 | 123u << 16);          /* CC 123: all notes off */
        }
    uh.chans = 0;
    uh_out_on = 0;
    uh.run = 0;
    mo_r = mo_w;
}

/* the OUT endpoint (TIMER5, INDEX 1): the packet out taken (TxPktRdy clear, no error) gives its ring slots back;
 * a NAK keeps it going; an error retries it (16 at most) and a device that takes nothing for 500 ms loses it (the
 * input goes on); a stall ends the session. Then the next packet: whole events, up to the endpoint's size */
static void uh_tx(void)
{
    uint32_t c, n = 0, p;
    if (uh.tx_n) {
        c = sie_rd(S_TXCSR1);
        if (c & 0x20u) {                                /* RxStall */
            uh_end();
            uh.lost = 1;
            return;
        }
        if ((c & 0x04u) && ++uh.tx_err < 16u) {         /* Error: send it again */
            sie_wr(S_TXCSR1, 0x01);
            return;
        }
        if ((c & 0x03u) && !(c & 0x04u) && fm1_ms - uh.tx_t < 500u)
            return;                                     /* (TxPktRdy / FIFO not empty: not taken yet) */
        if (c & 0x07u) {                                /* given up: dropped, the FIFO flushed */
            sie_wr(S_TXCSR1, 0x08);
            uh.tx_drop++;
        } else {
            uh.tx_pkts++;
        }
        RING_PUBLISH();
        mo_r += uh.tx_n;
        uh.tx_n = uh.tx_err = 0;
    }
    while (mo_r + n / 4u != mo_w && n + 4u <= uh.out_mps) {
        p = midi_out_q[(mo_r + n / 4u) % MQ];
        ep1tx[n] = (uint8_t)p;
        ep1tx[n + 1u] = (uint8_t)(p >> 8);
        ep1tx[n + 2u] = (uint8_t)(p >> 16);
        ep1tx[n + 3u] = (uint8_t)(p >> 24);
        n += 4u;
    }
    if (!n)
        return;
    uh.tx_n = (uint8_t)(n / 4u);
    uh.tx_t = fm1_ms;
    fm1_usb_ep_send(1, ep1tx, n);
    sie_wr(S_TXCSR1, 0x01);                             /* TxPktRdy */
}

static void uh_poll(void)
{
    uint32_t c, n, i, p;
    if (!uh.run)
        return;
    if (uh.stop) {
        uh_end();
        return;
    }
    if (!fm1_usb_line()) {                              /* (a packet's end is SE0 too: 8 ms of it is a disconnect) */
        if (++uh.idle >= 16u) {
            uh_end();
            uh.lost = 1;
        }
        return;
    }
    uh.idle = 0;
    sie_wr(S_INDEX, 1);
    if (uh.out_mps)
        uh_tx();
    if (!uh.run || !uh.in_ep)
        return;
    c = sie_rd(S_RXCSR1);
    if ((c & 0x40u) || ((c & 0x04u) && ++uh.err_n >= 16u)) {   /* RxStall, or Error 16 times */
        uh_end();
        uh.lost = 1;
        return;
    }
    if (c & 0x0Cu) {                                    /* Error / DataError: clear, ask again (the toggle stays) */
        sie_wr(S_RXCSR1, 0x20);
        return;
    }
    if (c & 0x01u) {                                    /* RxPktRdy: a packet in uh_rx */
        if (MQ - (mi_w - mi_r) < 16u + 8u) {
            uh.held++;
            return;                                     /* (the ring too full: the packet waits, the device is NAKed) */
        }
        n = sie_rd(S_RXCOUNT1) | sie_rd(S_RXCOUNT2) << 8;
        if (n > 64u)
            n = 64u;
        fm1_usb_rx_sync();
        for (i = 0; i + 3u < n; i += 4u) {
            p = uhd_in((uint32_t)uh_rx[i] | (uint32_t)uh_rx[i + 1] << 8 | (uint32_t)uh_rx[i + 2] << 16 |
                       (uint32_t)uh_rx[i + 3] << 24);
            if (!p)
                continue;
            if ((p & 15u) == 0xFu) {                    /* clock / transport: stamped as usb.c stamps the computer's */
                if ((p >> 8 & 0xFFu) == 0xF8u)
                    uh.clk_n++;
                p |= ((MIDI_RX_STAMP() & 0xFFFu) | (uh.clk_n & 15u) << 12) << 16;
            } else if ((p & 15u) == 0x9u || (p & 15u) == 0xBu) {
                uh.chans |= (uint16_t)(1u << (p >> 8 & 15u));
            }
            uh_push(p);
            uh.events++;
        }
        uh.pkts++;
        uh.err_n = 0;
        sie_wr(S_RXCSR1, 0x10);                         /* the packet released (FlushFIFO, as ep1_rx) */
        sie_wr(S_RXCSR1, 0x20);                         /* the next asked for */
        return;
    }
    if (!(c & 0x20u))
        sie_wr(S_RXCSR1, 0x20);
}
