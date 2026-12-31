/* SPDX-License-Identifier: GPL-3.0-only */
/* The window's core (plugin/gui_core.c) through its platform client, headless: frui draws into a memory canvas as a platform view would,
 * and synthetic input checks the mapping every platform shares (knob drag / SHIFT fine / wheel / double-click
 * default / the right-click menu, segments, menus and their options, the keys strip, TAB + arrows, the gear, ESC,
 * hover) and that every write is inside a gesture. Prints PASS / FAIL lines; exit 0 when all pass. */
#include <math.h>
#include <stdlib.h>
#include <time.h>
#include "gui_fake_host.h"

static int fails;
#define G_SPLIT_X 480.f                /* the right panel starts past the middle (frui.c: x 488) */
#define CHECK(c, ...) do { if (c) printf("PASS "); else { printf("FAIL "); fails++; } printf(__VA_ARGS__); printf("\n"); } while (0)

static frp_gui_t *ctl;
static const frg_client *cl;
static uint32_t *px;
static frui_canvas cv;
static int ev(int kind, int button, int mods, float x, float y, float wheel, int key)
{
    frg_input e;
    memset(&e, 0, sizeof e);
    e.kind = kind; e.button = button; e.mods = mods; e.x = x; e.y = y; e.wheel = wheel; e.key = key;
    return cl->input(cl->ctx, &e);
}
/* the lamp's pixels round a logical point at 1.5x: the sum of their channels, 8 logical px square */
static uint32_t lamp_sum(float lx, float ly)
{
    uint32_t t = 0;
    int i, j;
    for (j = (int)((ly - 4.f) * 1.5f); j < (int)((ly + 4.f) * 1.5f); j++)
        for (i = (int)((lx - 4.f) * 1.5f); i < (int)((lx + 4.f) * 1.5f); i++) {
            uint32_t p = px[j * cv.w + i];
            t += (p & 255) + ((p >> 8) & 255) + ((p >> 16) & 255);
        }
    return t;
}
static void paint(void) { frui_canvas_init(&cv, px, cv.w, cv.h); cl->paint(cl->ctx, &cv, 1.f); }

/* the window's cache (frui_set_layer): the static layer, then the dynamic one over a copy of it, is pixel for pixel
 * one whole draw, for every look (A3 at 1x / 1.5x / 2x, the others at 1x), over models that open every pop-up and state */
static int layer_check(frui_font *f, frui_font *d)
{
    static const int sz[3] = {960, 1440, 1920};
    frui *u = frui_new(f, fh_text, 0);
    int look, k, sc, i, bad = 0, runs = 0;
    unsigned seed = 7;
    for (look = 0; look < 3; look++)
        for (k = 0; k < (look == FRUI_LOOK_A3 ? 3 : 1); k++)
            for (sc = 0; sc < 10; sc++) {
                int W = sz[k], H = W * FRUI_H / FRUI_W;
                uint32_t *a = calloc((size_t)W * H, 4), *b = calloc((size_t)W * H, 4);
                frui_canvas ca, cb;
                frui_model m;
                memset(&m, 0, sizeof m);
                m.focus = m.hover = m.menu = m.ctx_knob = m.learning = -1;
                for (i = 0; i < FRP_COUNT; i++) { seed = seed * 1103515245u + 12345u; m.p[i] = (uint8_t)((seed >> 16) % 128u); }
                m.p[FRP_TYPE] = (uint8_t)(sc % 6); m.tab_l = sc % 4; m.tab_r = sc % 6; m.page_rv = sc & 1;
                m.out_db[0] = -6.f; m.out_peak_db[1] = -2.f; m.gr_db = -5.f; m.notes[48] = 100; m.notes[61] = 90; m.sustain = sc & 1;
                if (sc == 1) m.settings = 1;
                if (sc == 2) m.menu = FRUI_WID(FRW_MENU, FRP_TYPE);
                if (sc == 3) m.ctx_knob = FRP_BARK;
                if (sc == 4) { m.fx_bypass = 1; m.hover = FRUI_WID(FRW_KNOB, FRP_TONE); m.focus = FRUI_WID(FRW_KNOB, FRP_BELL); }
                if (sc == 5) { m.learning = FRP_DECAY; m.pressed = FRUI_WID(FRW_BUTTON, FRB_FX) + 1; }
                if (sc == 0) m.pressed = FRUI_WID(FRW_TAB_R, m.tab_r) + 1;
                if (sc == 7) m.pressed = FRUI_WID(FRW_BUTTON, FRB_SAVE) + 1;
                if (sc == 6) { m.settings = 1; m.menu = FRUI_WID(FRW_MENU, FRS_SYNCDIV); }
                if (sc == 7) m.learn_cc[FRP_TONE] = 21;
                if (sc >= 8) {                       /* PRESETS open (two pages), SAVE's field */
                    for (i = 0; i < 90; i++) {
                        snprintf(m.pl[i].tag, sizeof m.pl[i].tag, "%c%02d", i >= 80 ? 'U' : 'F', i + 1);
                        snprintf(m.pl[i].name, sizeof m.pl[i].name, "SOUND NUMBER %d", i);
                        m.pl[i].type = (uint8_t)(i % 6); m.pl[i].user = i >= 80;
                    }
                    m.pl_n = 90; m.pl_cur = 13; m.pl_page = sc - 8; m.presets = sc == 8;
                    m.hover = FRUI_WID(FRW_PITEM, 20);
                    if (sc == 9) { m.saving = 1; m.save_sel = 0; strcpy(m.save_text, "WWWWWWWWWWWWWWWWWWWWWWWW"); }
                }
                frui_set_look(u, look, d);
                frui_canvas_init(&ca, a, W, H);
                frui_set_layer(u, FRUI_LAYER_ALL);
                frui_draw(u, &m, &ca);
                frui_canvas_init(&cb, b, W, H);
                frui_set_layer(u, FRUI_LAYER_STATIC);
                frui_draw(u, &m, &cb);
                frui_set_layer(u, FRUI_LAYER_DYNAMIC);
                frui_draw(u, &m, &cb);
                for (i = 0; i < W * H; i++) bad += a[i] != b[i];
                runs++;
                free(a); free(b);
            }
    frui_free(u);
    CHECK(bad == 0, "the cached static layer + the dynamic one = one whole draw: %d pictures, %d pixels differ", runs, bad);
    return bad;
}

/* the full repaint's time at 2x (1920 x 1200): every pixel redrawn (a switch moved: the layout changes), the static
 * layer from the cache; the median of 21 (printed, not checked: the build machine's load decides) */
static double ms_now(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return (double)t.tv_sec * 1e3 + (double)t.tv_nsec * 1e-6;
}
static int cmpd(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return (x > y) - (x < y); }
static void time_full(void)
{
    fake_host h2;
    frp_ui_host_t uh;
    frp_gui_t *g;
    double t[21], t0, first;
    int i, d[4];
    fh_init(&h2, &uh);
    if (!(g = frp_gui_new(&uh)) || frp_gui_resize(g, 1920, 1200)) { CHECK(0, "a window core at 2x"); return; }
    frp_gui_tick(g, 0.0);
    t0 = ms_now();
    frp_gui_paint(g, d);
    first = ms_now() - t0;
    for (i = 0; i < 21; i++) {
        h2.v[FRP_TYPE] = i & 1 ? 0 : 4;          /* (a Rhodes / a vibraphone: the layout changes, all of it repaints) */
        frp_gui_tick(g, 0.1 * (i + 1));
        t0 = ms_now();
        frp_gui_paint(g, d);
        t[i] = ms_now() - t0;
    }
    qsort(t, 21, sizeof t[0], cmpd);
    printf("TIME the first paint at 2x (the static layer cached): %.1f ms; a full repaint at 2x: median %.1f ms, "
           "min %.1f, max %.1f\n", first, t[10], t[0], t[20]);
    CHECK(d[2] - d[0] == 1920 && d[3] - d[1] == 1200, "the repaint was a full one (%d x %d)", d[2] - d[0], d[3] - d[1]);
    frp_gui_free(g);
}

int main(void)
{
    fake_host h;
    frp_ui_host_t ch;
    frui_font *f = frui_font_load(frp_font_text, frp_font_text_len), *d = frui_font_load(frp_font_display, frp_font_display_len);
    float x, y;
    int v, i, nonblack = 0;
    CHECK(f && d, "the embedded fonts load (%lu + %lu bytes)", frp_font_text_len, frp_font_display_len);
    if (!f || !d) return 1;
    layer_check(f, d);
    time_full();
    fh_init(&h, &ch);
    ctl = frp_gui_new(&ch);
    CHECK(ctl != 0, "the window core starts");
    if (!ctl) return 1;
    cl = frp_gui_client(ctl);
    cv.w = 1440; cv.h = 900;                       /* 1.5x */
    px = calloc((size_t)cv.w * cv.h, 4);
    paint();
    for (i = 0; i < cv.w * cv.h; i += 97) nonblack += (px[i] & 0xffffff) != 0;
    CHECK(nonblack > 1000, "the window draws at 1.5x (%d sampled pixels not black)", nonblack);

    /* a knob: drag up 100 px = half the range, SHIFT 100 px = a twentieth, the wheel, the double-click */
    CHECK(fh_find(frp_gui_frui(ctl), FRW_KNOB, FRP_BARK, &x, &y) >= 0, "the BARK knob is drawn");
    v = h.v[FRP_BARK];
    ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0);
    CHECK(h.gestures_open == 1, "a press on a knob begins a gesture");
    ev(FRG_MOVE, 0, 0, x, y - 50.f, 0, 0); ev(FRG_MOVE, 0, 0, x, y - 100.f, 0, 0);
    CHECK(h.v[FRP_BARK] == v + 64 || h.v[FRP_BARK] == 127, "drag up 100 px: %d -> %d (half the range)", v, h.v[FRP_BARK]);
    ev(FRG_UP, FRG_LEFT, 0, x, y - 100.f, 0, 0);
    CHECK(h.gestures_open == 0, "the release ends it");
    h.v[FRP_BARK] = 20;
    ev(FRG_DOWN, FRG_LEFT, FRG_SHIFT, x, y, 0, 0);
    ev(FRG_MOVE, 0, FRG_SHIFT, x, y - 100.f, 0, 0);
    ev(FRG_UP, FRG_LEFT, FRG_SHIFT, x, y - 100.f, 0, 0);
    CHECK(h.v[FRP_BARK] == 26, "SHIFT drag up 100 px: 20 -> %d (fine: 6)", h.v[FRP_BARK]);
    ev(FRG_WHEEL, 0, 0, x, y, 1.f, 0);
    CHECK(h.v[FRP_BARK] == 28, "a wheel notch up: +2 (%d)", h.v[FRP_BARK]);
    ev(FRG_WHEEL, 0, FRG_SHIFT, x, y, -1.f, 0);
    CHECK(h.v[FRP_BARK] == 27, "SHIFT + a notch down: -1 (%d)", h.v[FRP_BARK]);
    ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
    ev(FRG_DOUBLE, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
    CHECK(h.v[FRP_BARK] == 64 && h.gestures_open == 0, "double-click: the default (%d), gestures closed (%d)",
          h.v[FRP_BARK], h.gestures_open);

    {   /* the pressed look: a key, a stomp or a tab is drawn held down from the press to the release; off it while
         * held: up again; back on it: down again (its action ran on the press, once) */
        float tx, ty, sx, sy;
        int tw = FRUI_WID(FRW_TAB_R, FRT_CHORUS) + 1, fw = FRUI_WID(FRW_BUTTON, FRB_FX) + 1, byp;
        uint32_t s_down, s_up;
        paint();
        CHECK(fh_find(frp_gui_frui(ctl), FRW_TAB_R, FRT_CHORUS, &tx, &ty) >= 0, "the CHORUS tab is drawn");
        ev(FRG_DOWN, FRG_LEFT, 0, tx, ty, 0, 0);
        CHECK(frp_gui_model(ctl)->pressed == tw && frp_gui_model(ctl)->tab_r == FRT_CHORUS,
              "a press on a tab: chosen and drawn pressed (%d)", frp_gui_model(ctl)->pressed);
        ev(FRG_MOVE, 0, 0, tx, ty + 200.f, 0, 0);
        CHECK(frp_gui_model(ctl)->pressed == 0, "held, the pointer off it: up again (%d)", frp_gui_model(ctl)->pressed);
        ev(FRG_MOVE, 0, 0, tx + 2.f, ty, 0, 0);
        CHECK(frp_gui_model(ctl)->pressed == tw, "back on it: pressed again (%d)", frp_gui_model(ctl)->pressed);
        ev(FRG_UP, FRG_LEFT, 0, tx + 2.f, ty, 0, 0);
        CHECK(frp_gui_model(ctl)->pressed == 0 && frp_gui_model(ctl)->tab_r == FRT_CHORUS, "the release: up, the tab stays");
        paint();
        CHECK(fh_find(frp_gui_frui(ctl), FRW_BUTTON, FRB_FX, &sx, &sy) >= 0, "the EFFECTS stomp is drawn");
        byp = frp_gui_model(ctl)->fx_bypass;
        ev(FRG_DOWN, FRG_LEFT, 0, sx, sy, 0, 0);
        paint(); s_down = lamp_sum(sx, sy);
        CHECK(frp_gui_model(ctl)->pressed == fw && frp_gui_model(ctl)->fx_bypass != byp, "EFFECTS held: switched once, pressed");
        ev(FRG_MOVE, 0, 0, sx + 1.f, sy, 0, 0);
        CHECK(frp_gui_model(ctl)->fx_bypass != byp, "a move while held does not switch it again");
        ev(FRG_UP, FRG_LEFT, 0, sx + 1.f, sy, 0, 0);
        paint(); s_up = lamp_sum(sx, sy);
        CHECK(frp_gui_model(ctl)->pressed == 0 && s_down != s_up, "released: the window repaints it up (%u -> %u)", s_down, s_up);
        ev(FRG_DOWN, FRG_LEFT, 0, sx, sy, 0, 0);
        ev(FRG_FOCUS_LOST, 0, 0, 0, 0, 0, 0);
        CHECK(frp_gui_model(ctl)->pressed == 0 && frp_gui_model(ctl)->fx_bypass == byp, "the focus lost while held: up (%d)",
              frp_gui_model(ctl)->pressed);
        paint();
    }

    {   /* issue 72: every knob of the voice panel answers a drag (NOISE included) */
        static const int ids[] = {FRP_TONE, FRP_BARK, FRP_BELL, FRP_HAMMER, FRP_DECAY, FRP_RELEASE, FRP_NOISE};
        unsigned k;
        for (k = 0; k < sizeof ids / sizeof ids[0]; k++) {
            float kx, ky;
            int found = fh_find(frp_gui_frui(ctl), FRW_KNOB, ids[k], &kx, &ky) >= 0, v0;
            CHECK(found, "voice knob %d is drawn", ids[k]);
            if (!found) continue;
            h.v[ids[k]] = 10; cl->tick(cl->ctx); paint();
            v0 = h.v[ids[k]];
            ev(FRG_DOWN, FRG_LEFT, 0, kx, ky, 0, 0); ev(FRG_MOVE, 0, 0, kx, ky - 50.f, 0, 0);
            ev(FRG_MOVE, 0, 0, kx, ky - 100.f, 0, 0); ev(FRG_UP, FRG_LEFT, 0, kx, ky - 100.f, 0, 0);
            CHECK(h.v[ids[k]] > v0, "voice knob %d: drag up 100 px %d -> %d", ids[k], v0, h.v[ids[k]]);
        }
    }

    /* the right-click menu: DEFAULT, MIDI LEARN */
    h.v[FRP_BARK] = 3;
    ev(FRG_DOWN, FRG_RIGHT, 0, x, y, 0, 0); ev(FRG_UP, FRG_RIGHT, 0, x, y, 0, 0);
    CHECK(frp_gui_model(ctl)->ctx_knob == FRP_BARK, "right-click opens the knob's menu");
    paint();
    {
        float mx, my;
        CHECK(fh_find(frp_gui_frui(ctl), FRW_CTX, FRC_DEFAULT, &mx, &my) >= 0, "the menu's DEFAULT is drawn");
        ev(FRG_DOWN, FRG_LEFT, 0, mx, my, 0, 0); ev(FRG_UP, FRG_LEFT, 0, mx, my, 0, 0);
        CHECK(h.v[FRP_BARK] == 64 && frp_gui_model(ctl)->ctx_knob < 0, "DEFAULT sets it (%d) and closes", h.v[FRP_BARK]);
        ev(FRG_DOWN, FRG_RIGHT, 0, x, y, 0, 0); ev(FRG_UP, FRG_RIGHT, 0, x, y, 0, 0);
        paint();
        fh_find(frp_gui_frui(ctl), FRW_CTX, FRC_LEARN, &mx, &my);
        ev(FRG_DOWN, FRG_LEFT, 0, mx, my, 0, 0); ev(FRG_UP, FRG_LEFT, 0, mx, my, 0, 0);
        CHECK(h.learns == 1 && h.last_learn == FRP_UI_LEARN_START, "MIDI LEARN reaches the host");
    }
    paint();

    /* a segmented control: the last segment */
    {
        int k = fh_find(frp_gui_frui(ctl), FRW_SEG, -1, &x, &y);
        const frui_widget *g = k >= 0 ? frui_widget_get(frp_gui_frui(ctl), k) : 0;
        CHECK(g != 0, "a segmented control is drawn");
        if (g) {
            int before = h.gesture_begins;
            ev(FRG_DOWN, FRG_LEFT, 0, g->x + g->w - 2.f, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, g->x + g->w - 2.f, y, 0, 0);
            CHECK(frui_value(frp_gui_model(ctl), g->id) == frui_range(g->id) && h.gesture_begins == before + 1,
                  "a click on its last segment: %d of %d, inside one gesture", frui_value(frp_gui_model(ctl), g->id),
                  frui_range(g->id));
        }
    }
    paint();

    /* the instrument menu: open, pick the fourth option */
    CHECK(fh_find(frp_gui_frui(ctl), FRW_MENU, FRP_TYPE, &x, &y) >= 0, "the instrument menu is drawn");
    ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
    CHECK(frp_gui_model(ctl)->menu == FRUI_WID(FRW_MENU, FRP_TYPE), "a click opens it");
    paint();
    {
        float ix, iy;
        CHECK(fh_find(frp_gui_frui(ctl), FRW_ITEM, 3, &ix, &iy) >= 0, "its options are hit targets (FRW_ITEM)");
        ev(FRG_DOWN, FRG_LEFT, 0, ix, iy, 0, 0); ev(FRG_UP, FRG_LEFT, 0, ix, iy, 0, 0);
        CHECK(h.v[FRP_TYPE] == 3 && frp_gui_model(ctl)->menu < 0, "picking BELL DYNO: TYPE %d, the menu closed", h.v[FRP_TYPE]);
    }
    h.v[FRP_TYPE] = 0;
    paint();

    /* the keys strip */
    {
        int k = fh_find(frp_gui_frui(ctl), FRW_KEYS, 0, &x, &y);
        const frui_widget *g = k >= 0 ? frui_widget_get(frp_gui_frui(ctl), k) : 0;
        CHECK(g != 0, "the keys strip is drawn");
        if (g) {
            float ww = g->w / 36.f, wx = g->x + ww * 0.5f, wy = g->y + g->h * 0.9f, by = g->y + g->h * 0.2f;   /* E1, low */
            float bx, ox, oy, dx, dy;
            int lo, n, bad = 0, o;
            CHECK(frp_gui_model(ctl)->kb_oct == 0 && frui_kb_lo(0) == 28 && frui_kb_lo(0) + FRUI_KB_SPAN == 88,
                  "the default range: E1 .. E6 (MIDI %d .. %d)", frui_kb_lo(0), frui_kb_lo(0) + FRUI_KB_SPAN);
            ev(FRG_DOWN, FRG_LEFT, 0, wx, wy, 0, 0);
            CHECK(h.notes_on == 1 && h.last_note == 28, "a press on the first white key plays E1 (%d)", h.last_note);
            ev(FRG_UP, FRG_LEFT, 0, wx, wy, 0, 0);
            CHECK(h.notes_off == 1 && h.last_off == 28, "the release lets it go");
            wx = g->x + g->w - ww * 0.5f;
            ev(FRG_DOWN, FRG_LEFT, 0, wx, wy, 0, 0); ev(FRG_UP, FRG_LEFT, 0, wx, wy, 0, 0);
            CHECK(h.last_note == 88, "the last white key: E6 (%d)", h.last_note);
            bx = g->x + 2.f * ww;                                              /* the F#1 black key, high */
            ev(FRG_DOWN, FRG_LEFT, 0, bx, by, 0, 0); ev(FRG_UP, FRG_LEFT, 0, bx, by, 0, 0);
            CHECK(h.last_note == 30, "between the second and third white keys, high: F#1 (%d)", h.last_note);
            wx = g->x + ww * 5.5f;                                             /* C2 keeps its label's note */
            ev(FRG_DOWN, FRG_LEFT, 0, wx, wy, 0, 0); ev(FRG_UP, FRG_LEFT, 0, wx, wy, 0, 0);
            CHECK(h.last_note == 36, "the sixth white key: C2 (%d)", h.last_note);

            /* the geometry at every octave: each key's span hit at its middle (white low, black high) gives that key;
             * across the strip every point gives a key inside the range, and the white keys tile it */
            CHECK(frui_kb_lo(FRUI_OCT_MIN) == 4 && frui_kb_lo(FRUI_OCT_MAX) == 64 && frui_kb_lo(-9) == 4 && frui_kb_lo(9) == 64 &&
                  frui_kb_lo(FRUI_OCT_MAX) + FRUI_KB_SPAN <= 127, "the range's ends: E-1 (4) .. E4 (64) lowest, the top key %d, "
                  "an octave out of range clamped", frui_kb_lo(FRUI_OCT_MAX) + FRUI_KB_SPAN);
            for (o = FRUI_OCT_MIN; o <= FRUI_OCT_MAX; o++) {
                float x0, x1, last = g->x;
                lo = frui_kb_lo(o);
                for (n = lo; n <= lo + FRUI_KB_SPAN; n++) {
                    int black = (0x54A >> (n % 12)) & 1;
                    frui_key_span(lo, n, &x0, &x1);
                    if (frui_key_at(lo, (x0 + x1) * 0.5f, black ? by : wy) != n) bad++;
                    if (!black) { if (fabsf(x0 - last) > 0.01f) bad++; last = x1; }
                }
                if (fabsf(last - (g->x + g->w)) > 0.01f) bad++;
                for (x0 = g->x; x0 < g->x + g->w; x0 += 0.5f) {
                    int a = frui_key_at(lo, x0, wy), c = frui_key_at(lo, x0, by);
                    if (a < lo || a > lo + FRUI_KB_SPAN || c < lo || c > lo + FRUI_KB_SPAN) bad++;
                }
                if (frui_key_at(lo, g->x - 1.f, wy) != -1 || frui_key_at(lo, g->x + g->w, wy) != -1) bad++;
            }
            CHECK(bad == 0, "frui_key_at and frui_key_span agree at every octave, every key, the strip tiled (%d bad)", bad);

            /* one velocity for every key, wherever it is struck (a black key's middle, a white key's front or top) */
            {
                float x0, x1, y0 = g->y, kh = g->h;
                int v[4], i2;
                lo = frui_kb_lo(0);
                frui_key_span(lo, lo + 1, &x0, &x1);
                ev(FRG_DOWN, FRG_LEFT, 0, (x0 + x1) * 0.5f, y0 + kh - 0.5f, 0, 0); v[0] = h.last_vel; ev(FRG_UP, FRG_LEFT, 0, (x0 + x1) * 0.5f, y0 + kh - 0.5f, 0, 0);
                ev(FRG_DOWN, FRG_LEFT, 0, (x0 + x1) * 0.5f, y0 + 0.5f, 0, 0); v[1] = h.last_vel; ev(FRG_UP, FRG_LEFT, 0, (x0 + x1) * 0.5f, y0 + 0.5f, 0, 0);
                frui_key_span(lo, lo + 2, &x0, &x1);
                ev(FRG_DOWN, FRG_LEFT, 0, (x0 + x1) * 0.5f, y0 + kh * 0.3f, 0, 0); v[2] = h.last_vel; ev(FRG_UP, FRG_LEFT, 0, (x0 + x1) * 0.5f, y0 + kh * 0.3f, 0, 0);
                ev(FRG_DOWN, FRG_LEFT, 0, (x0 + x1) * 0.5f, y0 + kh * 0.6f - 0.5f, 0, 0); v[3] = h.last_vel; ev(FRG_UP, FRG_LEFT, 0, (x0 + x1) * 0.5f, y0 + kh * 0.6f - 0.5f, 0, 0);
                for (i2 = 0; i2 < 4; i2++) if (v[i2] != 100) bad++;
                CHECK(bad == 0, "every key plays velocity 100 wherever it is struck (%d %d %d %d)", v[0], v[1], v[2], v[3]);
            }

            /* OCT + / OCT -: an octave a click, kept by the instance, clamped at -2 .. +3 */
            CHECK(fh_find(frp_gui_frui(ctl), FRW_BUTTON, FRB_OCT_UP, &ox, &oy) >= 0 &&
                  fh_find(frp_gui_frui(ctl), FRW_BUTTON, FRB_OCT_DOWN, &dx, &dy) >= 0, "OCT + and OCT - are drawn");
            ev(FRG_DOWN, FRG_LEFT, 0, ox, oy, 0, 0); ev(FRG_UP, FRG_LEFT, 0, ox, oy, 0, 0);
            CHECK(h.oct == 1 && frp_gui_model(ctl)->kb_oct == 1, "OCT +: one octave up (%d)", h.oct);
            paint();
            wx = g->x + ww * 0.5f;
            ev(FRG_DOWN, FRG_LEFT, 0, wx, wy, 0, 0); ev(FRG_UP, FRG_LEFT, 0, wx, wy, 0, 0);
            CHECK(h.last_note == 40, "the first white key now plays E2 (%d)", h.last_note);
            for (n = 0; n < 6; n++) { ev(FRG_DOWN, FRG_LEFT, 0, ox, oy, 0, 0); ev(FRG_UP, FRG_LEFT, 0, ox, oy, 0, 0); }
            CHECK(h.oct == FRUI_OCT_MAX, "OCT + stops at +3 (%d)", h.oct);
            paint();
            wx = g->x + g->w - ww * 0.5f;
            ev(FRG_DOWN, FRG_LEFT, 0, wx, wy, 0, 0); ev(FRG_UP, FRG_LEFT, 0, wx, wy, 0, 0);
            CHECK(h.last_note == 124, "there the last key plays E9 (%d)", h.last_note);
            for (n = 0; n < 9; n++) { ev(FRG_DOWN, FRG_LEFT, 0, dx, dy, 0, 0); ev(FRG_UP, FRG_LEFT, 0, dx, dy, 0, 0); }
            CHECK(h.oct == FRUI_OCT_MIN, "OCT - stops at -2 (%d)", h.oct);
            paint();
            wx = g->x + ww * 0.5f;
            ev(FRG_DOWN, FRG_LEFT, 0, wx, wy, 0, 0); ev(FRG_UP, FRG_LEFT, 0, wx, wy, 0, 0);
            CHECK(h.last_note == 4 && h.gestures_open == 0, "there the first key plays E-1 (%d), no gesture open", h.last_note);

            /* a key held while the octave changes: its note-off goes to the note it played */
            h.oct = 0; cl->tick(cl->ctx); paint();
            n = h.notes_on - h.notes_off;
            ev(FRG_DOWN, FRG_LEFT, 0, wx, wy, 0, 0);
            h.oct = 1; cl->tick(cl->ctx); paint();          /* (another window of the instance, a project reload) */
            ev(FRG_UP, FRG_LEFT, 0, wx, wy, 0, 0);
            CHECK(h.last_note == 28 && h.last_off == 28 && h.notes_on - h.notes_off == n,
                  "held E1, the octave changed, released: the note-off goes to E1 (%d), none left on", h.last_off);
            ev(FRG_DOWN, FRG_LEFT, 0, wx, wy, 0, 0);       /* (E2 now) */
            h.oct = 0; cl->tick(cl->ctx); paint();
            ev(FRG_MOVE, 0, 0, wx + 1.f, wy, 0, 0);         /* the same place, a different key: the old one let go */
            CHECK(h.last_off == 40 && h.last_note == 28, "a drag after the change: E2 let go (%d), E1 played (%d)", h.last_off,
                  h.last_note);
            ev(FRG_UP, FRG_LEFT, 0, wx + 1.f, wy, 0, 0);
            CHECK(h.last_off == 28 && h.notes_on - h.notes_off == n, "released: E1 off, none left on");
            ev(FRG_DOWN, FRG_LEFT, 0, wx, wy, 0, 0);       /* held, then OCT + clicked (a second press, no release) */
            ev(FRG_DOWN, FRG_LEFT, 0, ox, oy, 0, 0); ev(FRG_UP, FRG_LEFT, 0, ox, oy, 0, 0);
            CHECK(h.oct == 1 && h.last_off == 28 && h.notes_on - h.notes_off == n,
                  "held E1 while OCT + is clicked: E1 let go first (%d), the octave up (%d)", h.last_off, h.oct);
            {   /* the octave is the instance's: a window closed and reopened shows it */
                frp_gui_t *c0 = ctl;
                const frg_client *l0 = cl;
                ctl = frp_gui_new(&ch); cl = frp_gui_client(ctl);
                paint();
                CHECK(frp_gui_model(ctl)->kb_oct == 1, "a reopened window keeps the octave (%d)", frp_gui_model(ctl)->kb_oct);
                frp_gui_free(ctl);
                ctl = c0; cl = l0;
            }
            h.oct = 0; cl->tick(cl->ctx); paint();
        }
    }

    /* the keyboard: TAB to the first control, arrows, ESC */
    i = ev(FRG_KEY, 0, 0, 0, 0, 0, FRK_TAB);
    CHECK((i & 2) && frp_gui_model(ctl)->focus >= 0, "TAB takes the focus (%04x)", frp_gui_model(ctl)->focus);
    {
        int id = frp_gui_model(ctl)->focus & 0xff;
        int was = frui_value(frp_gui_model(ctl), id);
        ev(FRG_KEY, 0, 0, 0, 0, 0, was < frui_range(id) ? FRK_UP : FRK_DOWN);
        CHECK(frui_value(frp_gui_model(ctl), id) != was, "an arrow moves the focused value (%d: %d -> %d)", id, was,
              frui_value(frp_gui_model(ctl), id));
    }
    i = ev(FRG_KEY, 0, 0, 0, 0, 0, FRK_ESCAPE);
    CHECK((i & 2) && frp_gui_model(ctl)->focus < 0, "ESC drops the focus");
    CHECK(ev(FRG_KEY, 0, 0, 0, 0, 0, ' ') == 0, "a key the window does not use is left to the host");

    /* the gear opens the settings, ESC closes */
    paint();
    CHECK(fh_find(frp_gui_frui(ctl), FRW_BUTTON, FRB_GEAR, &x, &y) >= 0, "the gear is drawn");
    ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
    CHECK(frp_gui_model(ctl)->settings == 1, "the gear opens the settings");
    paint();
    /* BPM - / +: 0.1 BPM steps, so a tempo with tenths (a tap or a host tempo) reaches the whole BPM */
    {
        static const int from[4] = {1201, 1201, 1209, 1200}, key[4] = {FRB_BPM_DOWN, FRB_BPM_UP, FRB_BPM_UP, FRB_BPM_DOWN},
                         want[4] = {1200, 1202, 1210, 1199};
        int t, tsrc = h.v[FRS_TEMPO], bpm = h.v[FRS_BPM];
        for (t = 0; t < 4; t++) {
            h.v[FRS_TEMPO] = 1; h.v[FRS_BPM] = from[t];
            cl->tick(cl->ctx); paint();
            fh_find(frp_gui_frui(ctl), FRW_BUTTON, key[t], &x, &y);
            ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
            CHECK(h.v[FRS_BPM] == want[t], "BPM %s from %d: %d (want %d)", key[t] == FRB_BPM_UP ? "+" : "-", from[t],
                  h.v[FRS_BPM], want[t]);
        }
        /* the ends: + at 240 and - at 40 stay in the setting's range (40..240) */
        {
            static const int end[2] = {2400, 400}, ekey[2] = {FRB_BPM_UP, FRB_BPM_DOWN};
            for (t = 0; t < 2; t++) {
                h.v[FRS_TEMPO] = 1; h.v[FRS_BPM] = end[t];
                cl->tick(cl->ctx); paint();
                fh_find(frp_gui_frui(ctl), FRW_BUTTON, ekey[t], &x, &y);
                ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
                CHECK(h.v[FRS_BPM] == end[t], "BPM %s at %d stays (is %d)", t ? "-" : "+", end[t], h.v[FRS_BPM]);
            }
        }
        /* the drag: past 240 it stops at 240 and moves back at once (no dead travel); past 40 the same */
        {
            float fx, fy;
            h.v[FRS_TEMPO] = 1; h.v[FRS_BPM] = 2300;
            cl->tick(cl->ctx); paint();
            CHECK(fh_find(frp_gui_frui(ctl), FRW_FADER, FRS_BPM, &fx, &fy) >= 0, "the BPM control is drawn");
            ev(FRG_DOWN, FRG_LEFT, 0, fx, fy, 0, 0);
            ev(FRG_MOVE, 0, 0, fx, fy - 400.f, 0, 0);
            CHECK(h.v[FRS_BPM] == 2400, "BPM dragged far up: %d (want 2400)", h.v[FRS_BPM]);
            ev(FRG_MOVE, 0, 0, fx, fy - 399.f, 0, 0);
            CHECK(h.v[FRS_BPM] == 2390, "BPM 1 px back down from the top: %d (want 2390)", h.v[FRS_BPM]);
            ev(FRG_MOVE, 0, 0, fx, fy + 400.f, 0, 0);
            CHECK(h.v[FRS_BPM] == 400, "BPM dragged far down: %d (want 400)", h.v[FRS_BPM]);
            ev(FRG_MOVE, 0, 0, fx, fy + 399.f, 0, 0);
            CHECK(h.v[FRS_BPM] == 410, "BPM 1 px back up from the bottom: %d (want 410)", h.v[FRS_BPM]);
            ev(FRG_UP, FRG_LEFT, 0, fx, fy + 399.f, 0, 0);
        }
        h.v[FRS_TEMPO] = tsrc; h.v[FRS_BPM] = bpm;
        cl->tick(cl->ctx); paint();
    }
    ev(FRG_KEY, 0, 0, 0, 0, 0, FRK_ESCAPE);
    CHECK(frp_gui_model(ctl)->settings == 0, "ESC closes them");
    paint();

    /* CHECK FOR UPDATES: none known, no key; a newer release: the rail's UPDATE key (in the meter's place) and
     * SETTINGS' UPDATE key, both open the download; the package downloaded: INSTALL on both; UPDATES OFF (saved through
     * the host) hides them */
    {
        float r[4];
        CHECK(!frp_gui_model(ctl)->upd_ver[0] && frp_gui_model(ctl)->upd_check == 1 && !frp_gui_model(ctl)->upd_state,
              "no newer release: no notice, UPDATES ON");
        CHECK(fh_find(frp_gui_frui(ctl), FRW_BUTTON, FRB_UPDATE_RAIL, &x, &y) < 0, "no newer release: no rail key");
        snprintf(h.upd, sizeof h.upd, "%s", "0.9.13");
        paint();
        CHECK(!strcmp(frp_gui_model(ctl)->upd_ver, "0.9.13") && frp_gui_model(ctl)->upd_state == 1,
              "a newer release reaches the window (%s)", frp_gui_model(ctl)->upd_ver);
        CHECK(!frp_gui_find(ctl, FRW_BUTTON, FRB_UPDATE, r), "the band's UPDATE key is on the SETTINGS sheet only");
        CHECK(fh_find(frp_gui_frui(ctl), FRW_BUTTON, FRB_UPDATE_RAIL, &x, &y) >= 0, "the rail: the UPDATE key is drawn");
        ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
        CHECK(h.upd_opens == 1 && frp_gui_model(ctl)->settings == 0, "the rail's key opens the download (%d)", h.upd_opens);
        h.upd_ready = 1;
        paint();
        CHECK(frp_gui_model(ctl)->upd_state == 2 && fh_find(frp_gui_frui(ctl), FRW_BUTTON, FRB_UPDATE_RAIL, &x, &y) >= 0,
              "downloaded: INSTALL on the rail");
        ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
        CHECK(h.upd_opens == 2, "INSTALL opens the package (%d)", h.upd_opens);
        h.upd_ready = 0;
        paint();
        h.upd_opens = 0;
        fh_find(frp_gui_frui(ctl), FRW_BUTTON, FRB_GEAR, &x, &y);
        ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
        paint();
        CHECK(fh_find(frp_gui_frui(ctl), FRW_BUTTON, FRB_UPDATE, &x, &y) >= 0, "SETTINGS: the UPDATE key is drawn");
        ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
        CHECK(h.upd_opens == 1 && frp_gui_model(ctl)->settings == 1, "a click opens the release page (%d)", h.upd_opens);
        CHECK(frp_gui_find(ctl, FRW_SEG, FRS_UPDCHK, r), "SETTINGS: the UPDATES switch is drawn");
        ev(FRG_DOWN, FRG_LEFT, 0, r[0] + r[2] * 0.25f, r[1] + r[3] * 0.5f, 0, 0);
        ev(FRG_UP, FRG_LEFT, 0, r[0] + r[2] * 0.25f, r[1] + r[3] * 0.5f, 0, 0);
        paint();
        CHECK(h.v[FRS_UPDCHK] == 0 && frp_gui_model(ctl)->upd_check == 0 && !frp_gui_model(ctl)->upd_ver[0] &&
              !frp_gui_model(ctl)->upd_state && fh_find(frp_gui_frui(ctl), FRW_BUTTON, FRB_UPDATE, &x, &y) < 0,
              "UPDATES OFF: saved, no notice");
        ev(FRG_KEY, 0, 0, 0, 0, 0, FRK_ESCAPE);
        paint();
        CHECK(fh_find(frp_gui_frui(ctl), FRW_BUTTON, FRB_UPDATE_RAIL, &x, &y) < 0, "UPDATES OFF: no rail key");
        fh_find(frp_gui_frui(ctl), FRW_BUTTON, FRB_GEAR, &x, &y);
        ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
        paint();
        CHECK(frp_gui_find(ctl, FRW_SEG, FRS_UPDCHK, r), "SETTINGS again");
        ev(FRG_DOWN, FRG_LEFT, 0, r[0] + r[2] * 0.75f, r[1] + r[3] * 0.5f, 0, 0);
        ev(FRG_UP, FRG_LEFT, 0, r[0] + r[2] * 0.75f, r[1] + r[3] * 0.5f, 0, 0);
        paint();
        CHECK(h.v[FRS_UPDCHK] == 1 && !strcmp(frp_gui_model(ctl)->upd_ver, "0.9.13"), "UPDATES ON again: the notice is back");
        ev(FRG_KEY, 0, 0, 0, 0, 0, FRK_ESCAPE);
        h.upd[0] = 0;
        paint();
    }

    /* typing a value: a double-click on the value text, digits, RETURN (one gesture); ESC leaves it */
    paint();
    {
        int k, n = frui_anchor_count(frp_gui_frui(ctl)), b0 = h.gesture_begins;
        float vx = -1.f, vy = -1.f;
        for (k = 0; k < n; k++) {
            const frui_anchor *a = frui_anchor_get(frp_gui_frui(ctl), k);
            if (a->what == FRA_VALUE && a->id == FRP_BARK) { vx = a->x; vy = a->y - 6.f; }
        }
        CHECK(vx > 0.f, "BARK's value text is drawn (%.0f, %.0f)", vx, vy);
        ev(FRG_DOWN, FRG_LEFT, 0, vx, vy, 0, 0); ev(FRG_UP, FRG_LEFT, 0, vx, vy, 0, 0);
        ev(FRG_DOUBLE, FRG_LEFT, 0, vx, vy, 0, 0); ev(FRG_UP, FRG_LEFT, 0, vx, vy, 0, 0);
        CHECK(frp_gui_model(ctl)->editing == FRP_BARK + 1, "a double-click on the value opens the field");
        b0 = h.gesture_begins;
        ev(FRG_KEY, 0, 0, 0, 0, 0, '1'); ev(FRG_KEY, 0, 0, 0, 0, 0, '0'); ev(FRG_KEY, 0, 0, 0, 0, 0, 'x');
        ev(FRG_KEY, 0, 0, 0, 0, 0, '0');
        CHECK(!strcmp(frp_gui_model(ctl)->edit_text, "100"), "digits go into it, other keys not (\"%s\")",
              frp_gui_model(ctl)->edit_text);
        CHECK(ev(FRG_KEY, 0, 0, 0, 0, 0, ' ') & 2, "while it is open the window keeps every key");
        paint();
        ev(FRG_KEY, 0, 0, 0, 0, 0, FRK_RETURN);
        CHECK(h.v[FRP_BARK] == 100 && h.gesture_begins == b0 + 1 && h.gestures_open == 0 && !frp_gui_model(ctl)->editing,
              "RETURN sets 100 in one gesture and closes the field (BARK %d)", h.v[FRP_BARK]);
        paint();
        ev(FRG_DOUBLE, FRG_LEFT, 0, vx, vy, 0, 0); ev(FRG_UP, FRG_LEFT, 0, vx, vy, 0, 0);
        ev(FRG_KEY, 0, 0, 0, 0, 0, '5');
        ev(FRG_KEY, 0, 0, 0, 0, 0, FRK_ESCAPE);
        CHECK(h.v[FRP_BARK] == 100 && !frp_gui_model(ctl)->editing, "ESC leaves it, the value unchanged");
        h.v[FRP_BARK] = 64;
    }
    paint();

    /* PRESETS: a click on the preset's name opens the sheet (every preset, grouped by instrument: the factory ones,
     * then the user's); a click loads one and leaves it open; the keys still play; ESC closes */
    {
        static const int want[14] = {0, 6, 7, 11, 12, 1, 2, 8, 3, 4, 9, 13, 5, 10};
        int k, n, got[64], ng = 0, ok = 1, l0 = h.loads, on0;
        float px0, py0;
        paint();
        CHECK(fh_find(frp_gui_frui(ctl), FRW_PRESET, 0, &x, &y) >= 0, "the preset box is drawn");
        ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
        CHECK(frp_gui_model(ctl)->presets == 1 && frp_gui_model(ctl)->pl_n == 14 && frp_gui_model(ctl)->pl_cur == 0,
              "a click on the preset opens PRESETS (%d entries, playing %d)", frp_gui_model(ctl)->pl_n, frp_gui_model(ctl)->pl_cur);
        paint();
        n = frui_widget_count(frp_gui_frui(ctl));
        for (k = 0; k < n; k++) { const frui_widget *g = frui_widget_get(frp_gui_frui(ctl), k); if (g->kind == FRW_PITEM && ng < 64) got[ng++] = g->id; }
        for (k = 0; k < 14; k++) ok &= ng == 14 && got[k] == want[k];
        CHECK(ok, "the entries are grouped by instrument, factory before user (%d drawn)", ng);
        CHECK(fh_find(frp_gui_frui(ctl), FRW_KNOB, FRP_BARK, &x, &y) < 0, "the knobs under the sheet do not answer");
        fh_find(frp_gui_frui(ctl), FRW_PITEM, 7, &x, &y);
        ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
        CHECK(h.loads == l0 + 1 && h.pcur == 7 && frp_gui_model(ctl)->presets == 1 && frp_gui_model(ctl)->pl_cur == 7,
              "a click loads PHASER (%d) and the sheet stays open", h.pcur);
        paint();
        on0 = h.notes_on;
        CHECK(fh_find(frp_gui_frui(ctl), FRW_KEYS, 0, &px0, &py0) >= 0, "the keys answer under PRESETS");
        ev(FRG_DOWN, FRG_LEFT, 0, px0, py0 + 30.f, 0, 0); ev(FRG_UP, FRG_LEFT, 0, px0, py0 + 30.f, 0, 0);
        CHECK(h.notes_on == on0 + 1, "a key plays while the sheet is open");
        h.pcur = 3;
        cl->tick(cl->ctx);
        CHECK(frp_gui_model(ctl)->pl_cur == 3, "a preset loaded elsewhere (the arrows, a program change) is marked (%d)",
              frp_gui_model(ctl)->pl_cur);
        ev(FRG_KEY, 0, 0, 0, 0, 0, FRK_ESCAPE);
        CHECK(frp_gui_model(ctl)->presets == 0, "ESC closes PRESETS");
        h.pcur = 7;
        paint();
    }
    /* SAVE: a name field (the playing preset's name, selected); typing replaces it, capitals, at most 24; RETURN saves
     * a user preset under the name; ESC leaves it */
    {
        const char *t = "my sound";
        int s0 = h.saves, k;
        paint();
        fh_find(frp_gui_frui(ctl), FRW_BUTTON, FRB_SAVE, &x, &y);
        ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
        CHECK(frp_gui_model(ctl)->saving && frp_gui_model(ctl)->save_sel && !strcmp(frp_gui_model(ctl)->save_text, "PHASER"),
              "SAVE opens the name field with the preset's name selected (\"%s\")", frp_gui_model(ctl)->save_text);
        paint();
        for (; *t; t++) CHECK(ev(FRG_KEY, 0, 0, 0, 0, 0, *t) & 2, "the field keeps the key '%c'", *t);
        ev(FRG_KEY, 0, 0, 0, 0, 0, '"');
        CHECK(!strcmp(frp_gui_model(ctl)->save_text, "MY SOUND"), "typing replaces the name, in capitals, no quote (\"%s\")",
              frp_gui_model(ctl)->save_text);
        paint();
        ev(FRG_KEY, 0, 0, 0, 0, 0, FRK_RETURN);
        CHECK(h.saves == s0 + 1 && h.np == 15 && !strcmp(h.pname[14], "MY SOUND") && h.puser[14] && !frp_gui_model(ctl)->saving,
              "RETURN saves the user preset MY SOUND and closes the field");
        paint();
        ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
        ev(FRG_KEY, 0, 0, 0, 0, 0, FRK_BACKSPACE);
        for (k = 0; k < 30; k++) ev(FRG_KEY, 0, 0, 0, 0, 0, 'a' + k % 26);
        CHECK(strlen(frp_gui_model(ctl)->save_text) == 24, "at most 24 characters (%zu)", strlen(frp_gui_model(ctl)->save_text));
        ev(FRG_KEY, 0, 0, 0, 0, 0, FRK_ESCAPE);
        CHECK(h.saves == s0 + 1 && !frp_gui_model(ctl)->saving, "ESC leaves the field, nothing saved");
        paint();
        ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
        fh_find(frp_gui_frui(ctl), FRW_KNOB, FRP_BARK, &x, &y);
        ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
        CHECK(h.saves == s0 + 1 && !frp_gui_model(ctl)->saving, "a click elsewhere leaves it too");
        CHECK(ev(FRG_KEY, 0, 0, 0, 0, 0, 'q') == 0, "with the field closed, letters go to the host");
        paint();
    }

    /* an effect's lamp (the right panel's tabs): a click switches the effect off, the next one back on with the setting
     * it had (REVERB's PLATE, TREM/WAH's WAH), or the page's first one when it had none (FILTER: LP12); one gesture
     * each; the page shown stays; a click on the tab's name only selects the page; the lamp lights up under the mouse */
    {
        const frui *u = frp_gui_frui(ctl);
        float lx, ly, nx = 0.f;
        int k, b0, tr, na, j;
        uint32_t lit0, lit1;
        h.v[FRP_RV_TYPE] = 2; h.v[FRP_TW_SW] = 2; h.v[FRP_FL_TYPE] = 0;
        cl->tick(cl->ctx); paint();
        k = fh_find(u, FRW_LAMP, FRT_REVERB, &lx, &ly);
        CHECK(k >= 0 && frui_widget_get(u, k)->w >= 20.f && frui_widget_get(u, k)->h >= 20.f,
              "REVERB's lamp is a hit target of 20 px square or more");
        for (j = 0, na = 0; j < frui_widget_count(u); j++) na += frui_widget_get(u, j)->kind == FRW_LAMP;
        CHECK(na == FRT_NR + 2, "the right panel's six tabs have one, the left panel's COMP and DRIVE (no MOTOR on "
              "this TYPE, EQ has no switch) (%d)", na);
        CHECK(fh_find(u, FRW_LAMP, FRUI_LAMP_ID(0, FRT_EQ), &x, &y) < 0, "EQ's lamp is no switch");
        {   /* #73: the left panel's lamps switch too, the page shown stays */
            int tl = frp_gui_model(ctl)->tab_l;
            h.v[FRP_CMP_SW] = 1; h.v[FRP_DRV_SW] = 3; h.v[FRP_DRIVE] = 50; cl->tick(cl->ctx); paint();
            fh_find(u, FRW_LAMP, FRUI_LAMP_ID(0, FRT_COMP), &x, &y);
            ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
            CHECK(h.v[FRP_CMP_SW] == 0 && frp_gui_model(ctl)->tab_l == tl && h.gestures_open == 0,
                  "COMP's lamp: off (%d), the page unchanged", h.v[FRP_CMP_SW]);
            cl->tick(cl->ctx); paint();
            ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
            CHECK(h.v[FRP_CMP_SW] == 1, "and on again (%d)", h.v[FRP_CMP_SW]);
            cl->tick(cl->ctx); paint();
            fh_find(u, FRW_LAMP, FRUI_LAMP_ID(0, FRT_DRIVE), &x, &y);
            ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
            CHECK(h.v[FRP_DRV_SW] == 0, "DRIVE's lamp: off (%d)", h.v[FRP_DRV_SW]);
            cl->tick(cl->ctx); paint();
            ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
            CHECK(h.v[FRP_DRV_SW] == 3 && h.v[FRP_DRIVE] == 50, "and on: its TYPE restored (%d), the amount kept (%d)",
                  h.v[FRP_DRV_SW], h.v[FRP_DRIVE]);
            h.v[FRP_DRIVE] = 0; cl->tick(cl->ctx); paint();   /* (its TYPE on, the amount 0: the lamp is out) */
            ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
            CHECK(h.v[FRP_DRV_SW] == 3 && h.v[FRP_DRIVE] == 40, "DRIVE at amount 0: on with the panel's starting amount "
                  "(TYPE %d, amount %d)", h.v[FRP_DRV_SW], h.v[FRP_DRIVE]);
            h.v[FRP_TYPE] = FRN_T_VIBES; h.v[FRP_MOT_ON] = 1; cl->tick(cl->ctx); paint();
            CHECK(fh_find(u, FRW_LAMP, FRUI_LAMP_ID(0, FRT_MOTOR), &x, &y) >= 0, "VIBES: MOTOR's lamp is a switch");
            ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
            CHECK(h.v[FRP_MOT_ON] == 0, "MOTOR's lamp: off (%d)", h.v[FRP_MOT_ON]);
            h.v[FRP_TYPE] = 0; h.v[FRP_CMP_SW] = 0; h.v[FRP_DRV_SW] = 0; h.v[FRP_DRIVE] = 0; h.v[FRP_MOT_ON] = 0;
            cl->tick(cl->ctx); paint();
        }
        tr = frp_gui_model(ctl)->tab_r; b0 = h.gesture_begins;
        ev(FRG_DOWN, FRG_LEFT, 0, lx, ly, 0, 0); ev(FRG_UP, FRG_LEFT, 0, lx, ly, 0, 0);
        CHECK(h.v[FRP_RV_TYPE] == 0 && h.gesture_begins == b0 + 1 && h.gestures_open == 0 && frp_gui_model(ctl)->tab_r == tr,
              "a click on the lamp: REVERB OFF (%d), one gesture (%d), the page unchanged (%d)", h.v[FRP_RV_TYPE],
              h.gesture_begins - b0, frp_gui_model(ctl)->tab_r);
        cl->tick(cl->ctx); paint();
        ev(FRG_DOWN, FRG_LEFT, 0, lx, ly, 0, 0); ev(FRG_UP, FRG_LEFT, 0, lx, ly, 0, 0);
        CHECK(h.v[FRP_RV_TYPE] == 2 && h.gesture_begins == b0 + 2 && h.gestures_open == 0,
              "the next click: back on, PLATE restored (%d)", h.v[FRP_RV_TYPE]);
        cl->tick(cl->ctx);                             /* (the host has it) */
        h.v[FRP_RV_TYPE] = 0; cl->tick(cl->ctx);       /* OFF from the page (or the host): the lamp still restores */
        ev(FRG_DOWN, FRG_LEFT, 0, lx, ly, 0, 0); ev(FRG_UP, FRG_LEFT, 0, lx, ly, 0, 0);
        CHECK(h.v[FRP_RV_TYPE] == 2, "OFF set elsewhere, then the lamp: PLATE again (%d)", h.v[FRP_RV_TYPE]);
        paint();
        fh_find(u, FRW_LAMP, FRT_TREM, &x, &y);
        ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
        cl->tick(cl->ctx); paint();
        ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
        CHECK(h.v[FRP_TW_SW] == 2, "TREM/WAH: off and on, WAH restored (%d)", h.v[FRP_TW_SW]);
        cl->tick(cl->ctx); paint();
        {   /* the memory is the instance's: REVERB off with the lamp, the window closed, a new one opened while it is OFF
             * (it never saw PLATE): its lamp turns PLATE back on, not the page's first type */
            frp_gui_t *c0 = ctl;
            const frg_client *l0 = cl;
            fh_find(u, FRW_LAMP, FRT_REVERB, &x, &y);
            ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
            CHECK(h.v[FRP_RV_TYPE] == 0 && h.fxl[FRT_REVERB] == 2, "REVERB off by the lamp, PLATE kept by the instance (%d)",
                  h.fxl[FRT_REVERB]);
            ctl = frp_gui_new(&ch); cl = frp_gui_client(ctl);
            paint();
            fh_find(frp_gui_frui(ctl), FRW_LAMP, FRT_REVERB, &x, &y);
            ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
            CHECK(h.v[FRP_RV_TYPE] == 2 && h.gestures_open == 0, "a reopened window: the lamp turns PLATE back on (%d)",
                  h.v[FRP_RV_TYPE]);
            frp_gui_free(ctl);
            ctl = c0; cl = l0;
            cl->tick(cl->ctx); paint();
        }
        {                                              /* a new instance and window that never saw FILTER on */
            frp_gui_t *c0 = ctl;
            const frg_client *l0 = cl;
            h.v[FRP_FL_TYPE] = 0; h.fxl[FRT_FILTER] = 0;
            ctl = frp_gui_new(&ch); cl = frp_gui_client(ctl);
            paint();
            fh_find(frp_gui_frui(ctl), FRW_LAMP, FRT_FILTER, &x, &y);
            ev(FRG_DOWN, FRG_LEFT, 0, x, y, 0, 0); ev(FRG_UP, FRG_LEFT, 0, x, y, 0, 0);
            CHECK(h.v[FRP_FL_TYPE] == 1 && h.gestures_open == 0,
                  "FILTER, never on: the lamp picks the page's first type, LP12 (%d)", h.v[FRP_FL_TYPE]);
            frp_gui_free(ctl);
            ctl = c0; cl = l0;
        }
        cl->tick(cl->ctx); paint();
        /* the name: a click on it selects the page and switches nothing */
        na = frui_anchor_count(u);
        for (j = 0; j < na; j++) {
            const frui_anchor *a = frui_anchor_get(u, j);
            if (a->what == FRA_TAB && a->id == FRT_REVERB && a->x > G_SPLIT_X) nx = a->x + 11.f + 8.f;   /* into the name */
        }
        b0 = h.sets;
        CHECK(nx > 0.f && frui_hit(u, nx, ly, 0) >= 0, "REVERB's name is drawn");
        ev(FRG_DOWN, FRG_LEFT, 0, nx, ly, 0, 0); ev(FRG_UP, FRG_LEFT, 0, nx, ly, 0, 0);
        CHECK(frp_gui_model(ctl)->tab_r == FRT_REVERB && h.sets == b0 && h.v[FRP_RV_TYPE] == 2,
              "a click on the name: the REVERB page (%d), nothing switched (%d writes)", frp_gui_model(ctl)->tab_r, h.sets - b0);
        paint();
        /* hover: the lamp is marked and drawn lighter (lit: a wider glow; out: a lighter glass) */
        lit0 = lamp_sum(lx + 1.5f, ly);
        CHECK(ev(FRG_MOVE, 0, 0, lx, ly, 0, 0) & 1, "moving onto a lamp asks for a repaint");
        CHECK(frp_gui_model(ctl)->hover == FRUI_WID(FRW_LAMP, FRT_REVERB), "and marks it");
        paint();
        lit1 = lamp_sum(lx + 1.5f, ly);
        CHECK(lit0 != lit1, "the lamp under the mouse is drawn differently (%u -> %u)", lit0, lit1);
        ev(FRG_MOVE, 0, 0, lx, ly + 200.f, 0, 0);
        h.v[FRP_RV_TYPE] = 0; cl->tick(cl->ctx); paint();
        lit0 = lamp_sum(lx + 1.5f, ly);
        ev(FRG_MOVE, 0, 0, lx, ly, 0, 0); paint();
        lit1 = lamp_sum(lx + 1.5f, ly);
        CHECK(lit1 > lit0, "an unlit lamp under the mouse is drawn lighter (%u -> %u)", lit0, lit1);
        ev(FRG_MOVE, 0, 0, lx, ly + 200.f, 0, 0);
        h.v[FRP_RV_TYPE] = 2; cl->tick(cl->ctx); paint();
    }

    /* hover */
    fh_find(frp_gui_frui(ctl), FRW_KNOB, FRP_BARK, &x, &y);
    CHECK(ev(FRG_MOVE, 0, 0, x, y, 0, 0) & 1, "moving onto a knob asks for a repaint (hover)");
    CHECK(frp_gui_model(ctl)->hover == FRUI_WID(FRW_KNOB, FRP_BARK), "and marks it");
    CHECK(ev(FRG_MOVE, 0, 0, x + 1.f, y, 0, 0) == 0, "moving within it does not");
    CHECK(h.gestures_open == 0, "every gesture was closed");
    paint();
    CHECK(cl->tick(cl->ctx) == 0, "the tick sees nothing new");
    h.v[FRP_DECAY] = 7;
    CHECK(cl->tick(cl->ctx) == 1, "a value the host moved: the tick asks for a repaint");

    frp_gui_free(ctl);
    frui_font_free(f); frui_font_free(d);
    free(px);
    printf("%s: %d failed\n", fails ? "FAIL" : "PASS", fails);
    return fails != 0;
}
