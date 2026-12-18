/* RADIO (maintainer 2026-12-05): hold RADIO NEXT's button in a car (a tap is still the next station) and a car radio
 * comes up - no wheel: "das TUNE-Rädchen dreht sich, als ob man ein echtes Radio hätte". Turning the right stick round
 * turns the TUNE knob, the dial runs through 87.5 .. 108.0 without steps; between the stations the display shows the
 * frequency, on one it locks and shows the name (orange). Turned past 108 the tape: MIXTAPE. Letting go takes the
 * station locked (else the nearest). Single player runs in slow motion meanwhile (as the WEAPON WHEEL).
 *
 * The stations are the level's transmitter slots the player can receive here (docs/re/radio.md: slots 0..4, the
 * game's signal sub_004B2180 > 0x41 full or mono), in the game's cycle order, MIXTAPE after them. The frequencies are
 * the port's own (the game names none; KING 130.7's number is its name). The change reaches the game as the RADIO
 * NEXT / PREVIOUS key does (a request per radio tick, gta2_radio_request), so MIXTAPE, a car's memory and the
 * static stay the game's / gta2_mixtape.c's.
 *
 * REMEMBER RADIO STATION (SOUND, maintainer 2026-12-05): on, getting into a car tunes the station heard last
 * (MIXTAPE too) instead of the car's own. */
#include "wr.h"
#include "platform/wr_platform.h"
#include "gta2_state.h"
#include "gta2_menu.h"
#include "gta2_input.h"
#include "gta2_options.h"
#include "gta2_mixtape.h"
#include "gta2_wheel.h"
#include "gta2_radio.h"
#include "render/gta2_render.h"
#include "gta2_uipics.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint32_t gta2_game_ticks(void);   /* gta2_framerate.c */
void gta2_ui_text(int bold, float size, float x, float y, const char *s, uint32_t col, int align);   /* gta2_mpui.c */
float gta2_ui_text_w(int bold, float size, const char *s);

#define MGR 0x005DCBC8u
#define HOLD_MS 250u       /* a shorter press is RADIO NEXT as before */
#define F_LO 87.5f
#define F_HI 108.0f
#define F_TAPE 108.8f      /* past the band: the tape */
#define LOCK 0.3f          /* MHz either side of a station: locked */
#define MHZ_TURN 12.0f     /* one turn of the stick (maintainer: shorter turns; was 6) */
#define TAU 6.2831853f
#define SLOT_MIX 5
#define SLOT_OFF 6         /* RADIO OFF (issue #27): the knob turned down to its stop, the list's first line */
#define F_OFF 86.6f

/* the port's frequencies per station number (1..11) */
static const float k_freq[12] = { 0, 98.1f, 96.3f, 93.1f, 88.3f, 102.5f, 91.5f, 94.7f, 106.9f, 100.3f, 89.9f, 104.7f };

static int g_open, g_nst, g_lock = -1;
static int g_st_slot[7];   /* OFF, 5 stations, MIXTAPE */
static float g_st_f[7];
static float g_freq;
static int g_have_angle;
static float g_last_angle;
static int g_btn_down, g_tap;
static int g_switching, g_target, g_dir, g_tries;
static int g_remember;   /* the station heard last: its number, 100 = MIXTAPE, 200 = OFF, 0 none */

static int net_game(void) { return wr_rd32(0x00673E2Cu) != 0; }
int gta2_radio_open(void) { return g_open; }
int gta2_radio_slow(void) { return g_open && !net_game(); }
/* the game's own radio static wanted (maintainer: live while turning): between stations, and while the change to the
 * station locked runs */
int gta2_radio_static(void) { return g_open && (g_lock < 0 || g_switching); }

static int usable(void)
{
    return gta2_player_ped() && gta2_player_driving() && !gta2_pause_open() && !gta2_pause_map_open() &&
           gta2_radio_live();
}

static int signal_of(X86Ctx *ctx, int k, int mode)
{
    uint32_t a[2] = { (uint32_t)k, (uint32_t)mode }, ecx = ctx->r_ecx;
    ctx->r_ecx = MGR;
    uint32_t s = wr_call_guest(ctx, 0x004B2180u, 2, a);
    ctx->r_ecx = ecx;
    return (int)(s & 0xFFu);
}

/* the stations receivable here, in the cycle order, MIXTAPE last */
static void collect(X86Ctx *ctx)
{
    g_nst = 0;
    if (opt_get(OPT_RADIO_OFF)) {   /* OFF first: in the cycle it follows MIXTAPE, so the list wraps the same way */
        g_st_slot[g_nst] = SLOT_OFF;
        g_st_f[g_nst++] = F_OFF;
    }
    for (int k = 0; k < 5; k++) {
        uint32_t n = gta2_radio_slot_station(k);
        if (n && (signal_of(ctx, k, 1) > 0x41 || signal_of(ctx, k, 0) > 0x41)) {
            g_st_slot[g_nst] = k;
            g_st_f[g_nst++] = k_freq[n];
        }
    }
    if (gta2_radio_have_mixtape()) {
        g_st_slot[g_nst] = SLOT_MIX;
        g_st_f[g_nst++] = F_TAPE;
    }
}

static int index_of_slot(int slot)
{
    for (int i = 0; i < g_nst; i++)
        if (g_st_slot[i] == slot)
            return i;
    return -1;
}

static void start_switch(int slot)
{
    int now = gta2_radio_now();
    if (slot == now)
        return;
    if (slot == SLOT_OFF) {   /* OFF at once: no stepping through the stations */
        g_switching = 0;
        gta2_radio_set_off(1);
        return;
    }
    if (now == SLOT_OFF) {   /* from OFF: the muted station comes back, then on from there */
        gta2_radio_set_off(0);
        now = gta2_radio_now();
        if (slot == now)
            return;
    }
    int ci = index_of_slot(now), ti = index_of_slot(slot);
    if (ti < 0 || ci < 0 || g_nst < 2)
        return;
    int fwd = (ti - ci + g_nst) % g_nst;
    g_dir = fwd <= g_nst - fwd ? 1 : 2;
    g_target = slot;
    g_tries = 0;
    g_switching = 1;
    wr_log("radio: tune to %s (slot %d, %s)", slot == SLOT_MIX ? "MIXTAPE" :   /* never OFF: that is at once */
           gta2_radio_station_name(gta2_radio_slot_station(slot)), slot, g_dir == 1 ? "next" : "previous");
}

static float top_freq(void) { return gta2_radio_have_mixtape() ? F_TAPE + 0.4f : F_HI; }
static float bottom_freq(void) { return opt_get(OPT_RADIO_OFF) ? F_OFF - 0.4f : F_LO; }

static void find_lock(void)
{
    g_lock = -1;
    for (int i = 0; i < g_nst; i++) {
        float d = fabsf(g_freq - g_st_f[i]);
        if (g_st_slot[i] == SLOT_MIX ? g_freq >= F_TAPE - LOCK : g_st_slot[i] == SLOT_OFF ? g_freq <= F_OFF + LOCK : d < LOCK)
            g_lock = i;
    }
}

static int nearest(void)
{
    int best = -1;
    float bd = 1e9f;
    for (int i = 0; i < g_nst; i++) {
        float d = fabsf(g_freq - g_st_f[i]);
        if (d < bd)
            bd = d, best = i;
    }
    return best;
}

static void update(X86Ctx *ctx)
{
    int shared = 1, btn = gta2_radio_button(&shared);
    static int was, was_shared;
    static uint32_t since;
    uint32_t now = wr_time_ms();
    /* DOUBLE PRESS NEXT STATION (ENHANCEMENTS > RADIO, maintainer 2026-12-05): RADIO WHEEL on a button of its own -
     * a second press soon after a short one is the next station; the radio then only comes up when held (HOLD_MS),
     * not for the presses of a double press */
    int dp = !shared && opt_get(OPT_RADIO_DOUBLE);
    static int short_press, dbl;
    static uint32_t rel_at;
    if (btn && !was) {
        since = now;
        dbl = dp && short_press && now - rel_at < 350u;
    }
    if (!btn && was) {
        if (dbl && usable())
            g_tap = 1;
        short_press = !dbl && !was_shared && !g_open && now - since < HOLD_MS;
        rel_at = now;
        dbl = 0;
    }
    if (!btn && was && was_shared && !g_open && now - since < HOLD_MS && usable())
        g_tap = 1;   /* RADIO WHEEL on RADIO NEXT's button: a tap is the next station */
    was = btn;
    if (btn)
        was_shared = shared;
    g_btn_down = btn && shared;   /* only then RADIO NEXT is held back */
    /* its own button: up at once; shared with RADIO NEXT: after HOLD_MS */
    int held = btn && !dbl && (g_open || (!shared && !dp) || now - since >= HOLD_MS) && usable() && !gta2_wheel_open();
    if (held && !g_open) {
        collect(ctx);
        if (g_nst <= 0)
            return;
        g_open = 1;
        g_switching = 0;
        int ci = index_of_slot(gta2_radio_now());
        g_freq = ci >= 0 ? g_st_f[ci] : g_st_f[0];
        g_have_angle = 0;
        find_lock();
        return;
    }
    if (!g_open)
        return;
    if (!held) {
        g_open = 0;
        int pick = g_lock >= 0 ? g_lock : nearest();
        if (pick >= 0 && usable())
            start_switch(g_st_slot[pick]);
        return;
    }
    float x = 0, y = 0;
    wr_pad_stick_right(&x, &y);
    if (opt_get(OPT_RADIO_STYLE) == 1) {   /* LIST: a stick (either) or Up / Down steps through the stations */
        float lx = 0, ly = 0;
        wr_pad_stick(&lx, &ly);
        if (fabsf(ly) > fabsf(y))
            y = ly;
        uint8_t kb[256];
        wr_keys_keyboard_dik(kb);
        int dir = y < -0.55f || (kb[0xC8] & 0x80) ? -1 : y > 0.55f || (kb[0xD0] & 0x80) ? 1 : 0;
        static int ldir;
        static uint32_t lms;
        int cur = g_lock >= 0 ? g_lock : nearest();
        if (dir && (dir != ldir || now - lms > 260u) && cur >= 0) {
            cur = (cur + dir + g_nst) % g_nst;
            g_freq = g_st_f[cur];
            lms = now;
        }
        ldir = dir;
        int was_lock = g_lock;
        find_lock();
        if (g_lock >= 0 && g_lock != was_lock && usable())
            start_switch(g_st_slot[g_lock]);
        return;
    }
    /* the right stick round = the knob: the angle's change turns the dial (clockwise = up) */
    if (x * x + y * y > 0.5f * 0.5f) {
        float a = atan2f(x, -y);
        if (g_have_angle) {
            float d = a - g_last_angle;
            if (d > TAU / 2)
                d -= TAU;
            else if (d < -TAU / 2)
                d += TAU;
            g_freq += d / TAU * MHZ_TURN;
        }
        g_last_angle = a;
        g_have_angle = 1;
    } else {
        g_have_angle = 0;
    }
    /* the keyboard: Left / Right step to the station before / after */
    {
        uint8_t kb[256];
        static int lw, rw;
        wr_keys_keyboard_dik(kb);
        int l = (kb[0xCB] & 0x80) != 0, r = (kb[0xCD] & 0x80) != 0;
        if ((l && !lw) || (r && !rw)) {
            int best = -1;
            for (int i = 0; i < g_nst; i++) {
                if (r && !rw ? g_st_f[i] > g_freq + 0.05f && (best < 0 || g_st_f[i] < g_st_f[best])
                             : g_st_f[i] < g_freq - 0.05f && (best < 0 || g_st_f[i] > g_st_f[best]))
                    best = i;
            }
            if (best >= 0)
                g_freq = g_st_f[best];
        }
        lw = l, rw = r;
    }
    if (g_freq < bottom_freq())
        g_freq = bottom_freq();
    if (g_freq > top_freq())
        g_freq = top_freq();
    int was_lock = g_lock;
    find_lock();
    /* locked on a station: it plays at once (maintainer: "direkt der Radiosender gewählt, nicht erst beim Loslassen") */
    if (g_lock >= 0 && g_lock != was_lock && usable())
        start_switch(g_st_slot[g_lock]);
}

void gta2_radio_tick(X86Ctx *ctx)
{
    uint8_t was = wr_rd8(MGR + 0x54F4), in = wr_rd8(MGR + 0x54F5);
    /* REMEMBER RADIO STATION: got in - back to the station heard last */
    if (was != 1 && in == 1 && opt_get(OPT_RADIO_REMEMBER) && g_remember && gta2_radio_live()) {
        collect(ctx);
        int want = -1;
        for (int i = 0; i < g_nst; i++)
            if (g_remember == 200 ? g_st_slot[i] == SLOT_OFF
                : g_remember == 100 ? g_st_slot[i] == SLOT_MIX
                                    : g_st_slot[i] < 5 && (int)gta2_radio_slot_station(g_st_slot[i]) == g_remember)
                want = g_st_slot[i];
        /* REMEMBER beats the car's own memory - also its OFF: only ever one, the one heard last */
        if (want < 0 && gta2_radio_now() == SLOT_OFF && g_remember != 200)
            gta2_radio_set_off(0);
        if (want >= 0)
            start_switch(want);
    }
    if (g_switching) {
        int now = gta2_radio_now();
        if (now < 0) {
            g_switching = 0;
        } else if (now == g_target) {
            g_switching = 0;
            wr_wr8(MGR + 0x5506, 0);   /* no static after the change: the station at once */
            wr_log("radio: tuned after %d step(s)", g_tries);
        } else if (!wr_rd8(MGR + 0x5504)) {
            if (++g_tries > 8) {
                g_switching = 0;
                wr_log("radio: tuning given up (slot %d, wanted %d)", now, g_target);
            } else {
                gta2_radio_request(g_dir);
            }
        }
    }
    if (!g_switching && in == 1) {
        int now = gta2_radio_now();
        if (now == SLOT_OFF)
            g_remember = 200;
        else if (now == SLOT_MIX)
            g_remember = 100;
        else if (now >= 0)
            g_remember = (int)gta2_radio_slot_station(now);
    }
}

/* the input step (dik hook): RADIO NEXT (F2) is held back while its button is down - a tap gives it on letting go
 * (two game ticks, one press); while the radio is up the game sees neither radio key nor attack */
void gta2_radio_keys(uint8_t st[256], uint8_t katt)
{
    if (g_btn_down || g_open) {
        st[0x3C] = 0;
        st[0x3B] = 0;
    }
    if (g_open && katt)
        st[katt] = 0;
    if (g_tap) {
        static uint32_t t0;
        uint32_t t = gta2_game_ticks();
        if (g_tap == 1)
            t0 = t, g_tap = 2;
        if (t - t0 < 2)
            st[0x3C] = 0x80;
        else
            g_tap = 0;
    }
}

/* ---- the picture ---- */
static void *g_tex;
static int g_tex_failed;

static int tex_ready(void)
{
    if (g_tex)
        return 1;
    if (g_tex_failed)
        return 0;
    SDL_IOStream *io = SDL_IOFromConstMem(k_radio_png, sizeof k_radio_png);
    SDL_Surface *s = io ? SDL_LoadPNG_IO(io, true) : NULL;
    SDL_Surface *c = s ? SDL_ConvertSurface(s, SDL_PIXELFORMAT_RGBA32) : NULL;
    if (s)
        SDL_DestroySurface(s);
    uint32_t *img = c ? malloc((size_t)c->w * (size_t)c->h * 4) : NULL;
    if (img) {
        for (int y = 0; y < c->h; y++)
            memcpy(img + (size_t)y * (size_t)c->w, (const uint8_t *)c->pixels + (size_t)y * (size_t)c->pitch,
                   (size_t)c->w * 4);
        g_tex = gbh_port_atlas_create(img, (uint32_t)c->w, (uint32_t)c->h);
        free(img);
    }
    if (c)
        SDL_DestroySurface(c);
    if (!g_tex) {
        g_tex_failed = 1;
        wr_log("radio: the picture did not load (%s)", SDL_GetError());
        return 0;
    }
    return 1;
}

void gta2_radio_draw(X86Ctx *ctx)
{
    update(ctx);
    if (!g_open || !g_gfx.h || !tex_ready())
        return;
    float sw = (float)g_gfx.w, sh = (float)g_gfx.h, p = sh / 480.0f;
    float W = 340.0f * p, u = W / 360.0f, H = 110.0f * u;
    float x0 = (sw - W) * 0.5f, y0 = sh - H - 36.0f * p;
    gbh_port_rect(0, 0, sw, sh, 0x38000000u);
    gbh_port_atlas_quad(g_tex, x0, y0, W, H, 0, 0, 1, 1, 0xFFFFFFFFu, 0);
    /* the display: the name when locked, else the frequency */
    char t[40];
    const char *s;
    int mix = g_lock >= 0 && g_st_slot[g_lock] == SLOT_MIX;
    if (g_lock >= 0 && g_st_slot[g_lock] == SLOT_OFF)
        s = "OFF";
    else if (g_lock >= 0)
        s = mix ? "MIXTAPE" : gta2_radio_station_name(gta2_radio_slot_station(g_st_slot[g_lock]));
    else if (g_freq > F_HI || g_freq < F_LO)
        s = "- - -";
    else {
        snprintf(t, sizeof t, "%.1f", (double)g_freq);
        s = t;
    }
    float ts = 15.0f * u, tw = gta2_ui_text_w(1, ts, s);
    if (tw > 128.0f * u)
        ts *= 128.0f * u / tw;
    gta2_ui_text(1, ts, x0 + 140.0f * u, y0 + 29.0f * u - ts * 0.62f, s, 0xFF1F5AFFu, 2);
    if (g_lock < 0 && g_freq <= F_HI && g_freq >= F_LO)
        gta2_ui_text(1, 5.5f * u, x0 + 196.0f * u, y0 + 33.0f * u, "MHz", 0xFF143AA8u, 0);
    /* the tape in the slot when MIXTAPE is tuned */
    if (mix) {
        gbh_port_rect(x0 + 232.0f * u, y0 + 18.0f * u, 54.0f * u, 18.0f * u, 0xFFC8C8C8u);
        gbh_port_rect(x0 + 240.0f * u, y0 + 22.0f * u, 38.0f * u, 7.0f * u, 0xFF303030u);
    }
    /* the TUNE knob's mark, turned with the dial */
    float ang = (g_freq - F_LO) / MHZ_TURN * TAU, cx = x0 + 326.0f * u, cy = y0 + 38.0f * u;
    float sx = sinf(ang), cyy = -cosf(ang), nx = -cyy, ny = sx, hw = 1.1f * u;
    float r0 = 5.0f * u, r1 = 13.0f * u;
    float xy[8] = { cx + sx * r0 - nx * hw, cy + cyy * r0 - ny * hw, cx + sx * r1 - nx * hw, cy + cyy * r1 - ny * hw,
                    cx + sx * r1 + nx * hw, cy + cyy * r1 + ny * hw, cx + sx * r0 + nx * hw, cy + cyy * r0 + ny * hw };
    gbh_port_atlas_quad4(NULL, xy, 0, 0, 0, 0, 0xFFD8D8D8u);
    if (opt_get(OPT_RADIO_STYLE) == 1) {   /* LIST: the stations above the radio, the one playing orange */
        float rh = 17.0f * p, lw = 220.0f * p, lx = (sw - lw) * 0.5f, ly = y0 - 10.0f * p - rh * (float)g_nst;
        gbh_port_rect(lx - 6.0f * p, ly - 6.0f * p, lw + 12.0f * p, rh * (float)g_nst + 12.0f * p, 0xD0101010u);
        for (int i = 0; i < g_nst; i++) {
            float ry = ly + rh * (float)i;
            int on = i == g_lock;
            if (on)
                gbh_port_rect(lx - 2.0f * p, ry, lw + 4.0f * p, rh, 0xFF303030u);
            uint32_t col = on ? 0xFF1F5AFFu : 0xFFC8C8C8u;
            char f[16];
            const char *nm = g_st_slot[i] == SLOT_OFF ? "RADIO OFF"
                             : g_st_slot[i] == SLOT_MIX ? "MIXTAPE"
                                                        : gta2_radio_station_name(gta2_radio_slot_station(g_st_slot[i]));
            if (g_st_slot[i] == SLOT_OFF)
                snprintf(f, sizeof f, "-");
            else if (g_st_slot[i] == SLOT_MIX)
                snprintf(f, sizeof f, "TAPE");
            else
                snprintf(f, sizeof f, "%.1f", (double)g_st_f[i]);
            gta2_ui_text(1, 10.0f * p, lx + 4.0f * p, ry + 3.0f * p, f, col, 0);
            gta2_ui_text(1, 10.0f * p, lx + 58.0f * p, ry + 3.0f * p, nm, col, 0);
        }
        return;
    }
    /* the dial under the radio: the band, the stations' marks, the needle */
    float bx = x0 + 70.0f * u, bw = 226.0f * u, by = y0 + H + 6.0f * p;
    float lo = bottom_freq(), span = top_freq() - lo;
    gbh_port_rect(bx, by, bw, 1.5f * p, 0xC0A0A0A0u);
    for (int i = 0; i < g_nst; i++) {
        float fx = bx + (g_st_f[i] - lo) / span * bw;
        gbh_port_rect(fx - 1.0f * p, by - 4.0f * p, 2.0f * p, 9.5f * p, i == g_lock ? 0xFF1F5AFFu : 0xC0C8C8C8u);
    }
    float nxp = bx + (g_freq - lo) / span * bw;
    gbh_port_rect(nxp - 1.0f * p, by - 7.0f * p, 2.0f * p, 15.0f * p, 0xFF1F5AFFu);
    (void)ctx;
}
