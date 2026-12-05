/* WEAPON WHEEL (maintainer 2026-12-05: "Weapon wheel weapon selection"): while its own button is held (CUSTOM
 * MAPPING > WEAPON WHEEL, beside NEXT / PREVIOUS WEAPON; on foot and in a car) the player's weapons make a closed
 * pie around the screen's centre: a piece per weapon the player has, every one shown at once (maintainer: no
 * categories, "mehr Tortenstücke, die Waffen werden daran angepasst, so dass alle Waffen angezeigt werden können" -
 * the pie keeps its size, the pictures shrink to their pieces; nothing about weapons not found yet). The right
 * stick points at a piece, NEXT / PREVIOUS WEAPON step through them (the keyboard's way), letting go of the button
 * takes it. While the wheel is up single player runs in slow motion (a quarter of the speed, "Zeitlupe
 * (Empfohlen)"); a network game keeps its speed. The choice reaches the game as NEXT / PREVIOUS WEAPON presses, as
 * the player's own would: lockstep-safe.
 *
 * The weapons: player+0x718 is a slot per weapon type (0..14 on foot, 15..27 a car's), each a weapon object or 0,
 * its ammo the u16 at +0 (0 = empty, skipped by the game's NEXT, sub_004A5460 / sub_004A4F80; shown / 10 as the
 * HUD); player+0x788 the current one, 0xFFFF none (fists). The HUD's weapon picture is sprite type 6 frame
 * 85 + type (measured: WR_ICON_LOG run with every weapon, 2026-12-05); fists have none: the port's own (k_fist). */
#include "wr.h"
#include "platform/wr_platform.h"
#include "gta2_state.h"
#include "gta2_menu.h"
#include "gta2_input.h"
#include "gta2_wheel.h"
#include "gta2_radio.h"
uint32_t gta2_game_ticks(void);   /* gta2_framerate.c: logic ticks so far */
#include "render/gta2_render.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define W_NONE 0xFFFF
#define W_TOGGLE 0xFFFE   /* in a car: the piece that switches between the car's weapons and the normal ones */
#define TOGGLE_MS 350u     /* pointed this long, the toggle switches */
#define SLOW 4u     /* the slow motion: a tick lasts four times as long */
#define HOLD_MS 250u   /* a button shared with PREVIOUS WEAPON: held this long it is the wheel, shorter a tap */
#define NI_MAX 32

/* the pie's order on foot, alike ones side by side: fists, electro baton, pistol, dual pistol, machine gun,
 * silenced machine gun, shotgun, rocket launcher, electrogun, flamethrower, molotov cocktail, grenade, the rest */
static const uint16_t k_order[] = { W_NONE, 7, 0, 10, 1, 9, 6, 2, 3, 8, 4, 5, 11, 12, 13, 14 };

static int g_driving;
static int g_view_foot;   /* in a car: the normal weapons shown (maintainer: on top the way to the normal weapon
                           * menu, the car's weapon below) */
static uint32_t g_sel_ms;  /* when the pointed piece last changed (the toggle's wait) */
static int g_toggle_armed; /* the toggle may switch: the pointer has been elsewhere since the last switch */

static const char *weapon_name(uint16_t w)
{
    /* the names of GTA 2's manual */
    static const char *const n[15] = { "PISTOL", "MACHINE GUN", "ROCKET LAUNCHER", "ELECTROGUN", "MOLOTOV COCKTAIL",
                                       "GRENADE", "SHOTGUN", "ELECTRO BATON", "FLAMETHROWER", "SILENCED MACHINE GUN",
                                       "DUAL PISTOL" };
    if (w == W_TOGGLE)
        return g_view_foot ? "VEHICLE WEAPONS" : "WEAPONS";
    if (w == W_NONE)
        return "FISTS";
    return w < 15 && n[w] ? n[w] : "VEHICLE WEAPON";
}

static uint16_t g_item[NI_MAX];   /* the pieces: the weapons the player has, in k_order (in a car: none + the car's) */
static int g_nitem;
static int g_open;          /* the wheel is up */
static int g_sel = -1;      /* the pointed piece, -1 none */
static int g_step_next, g_step_prev;   /* NEXT / PREVIOUS held last frame (edges step) */
/* after letting go: the weapon wanted, reached by NEXT / PREVIOUS presses */
static int g_switching;
static uint16_t g_target;
static int g_dir;           /* +1 NEXT, -1 PREVIOUS */
static int g_phase, g_steps;
static int g_pad_shared_down;   /* the shared button is down (PREVIOUS WEAPON kept from the game meanwhile) */
static int g_prev_tap;          /* a tap of it: one PREVIOUS WEAPON press to give the game */

static int net_game(void) { return wr_rd32(0x00673E2Cu) != 0; }

int gta2_wheel_open(void) { return g_open; }
int gta2_wheel_slow(void) { return (g_open || gta2_radio_open()) && !net_game(); }   /* + the RADIO's */
/* a network game's switch under way: the HUD shows the weapon wanted, not the ones passed (gta2_manual.c) */
int gta2_wheel_hud_frame(uint32_t frame)
{
    if (!g_switching || frame < 85u || frame >= 85u + 0x1Cu)
        return (int)frame;
    return g_target == W_NONE ? -1 : (int)(85u + g_target);
}

uint32_t gta2_wheel_tick_ms(uint32_t ms)
{
    return gta2_wheel_slow() ? ms * SLOW : ms;
}

static uint16_t cur_weapon(uint32_t pl) { return wr_rd16(pl + 0x788); }

static int has_weapon(uint32_t pl, uint16_t w)
{
    if (w == W_NONE)
        return 1;
    if (w >= 0x1C)
        return 0;
    uint32_t wo = wr_rd32(pl + 0x718 + 4u * w);
    return wo && wr_mem_valid(wo, 4) && wr_rd16(wo) != 0;
}

static unsigned ammo(uint32_t pl, uint16_t w)
{
    uint32_t wo = w < 0x1C ? wr_rd32(pl + 0x718 + 4u * w) : 0;
    return wo && wr_mem_valid(wo, 4) ? (wr_rd16(wo) + 9u) / 10u : 0;
}

/* the pieces again (ammo can run out meanwhile); the pointed weapon stays pointed where it still is */
static void collect(uint32_t pl)
{
    uint16_t was = g_sel >= 0 && g_sel < g_nitem ? g_item[g_sel] : W_NONE;
    int had = g_sel >= 0;
    g_nitem = 0;
    int car_any = 0;
    for (int w = 0x0F; w < 0x1C; w++)
        car_any |= has_weapon(pl, (uint16_t)w);
    if (g_driving && car_any)
        g_item[g_nitem++] = W_TOGGLE;   /* on top */
    if (!g_driving || !car_any || g_view_foot) {
        for (int i = 0; i < (int)(sizeof k_order / sizeof k_order[0]); i++)
            if (has_weapon(pl, k_order[i]))
                g_item[g_nitem++] = k_order[i];
    } else {
        for (int w = 0x0F; w < 0x1C; w++)
            if (has_weapon(pl, (uint16_t)w))
                g_item[g_nitem++] = (uint16_t)w;
    }
    g_sel = -1;
    if (had)
        for (int i = 0; i < g_nitem; i++)
            if (g_item[i] == was)
                g_sel = i;
}

static int item_of(uint16_t w)
{
    for (int i = 0; i < g_nitem; i++)
        if (g_item[i] == w)
            return i;
    return -1;
}

static int usable(void)
{
    return gta2_player_ped() && !gta2_pause_open() && !gta2_pause_map_open();
}

/* the game's NEXT order (sub_004A5460): none, then the slots upward - on foot 0..14, in a car ALL of 0..27 (the
 * on-foot ones too: going forward from none in a car passed the pistol first, maintainer 2026-12-05); the shorter
 * way round decides NEXT or PREVIOUS (a car weapon: back from none) */
static void start_switch(uint32_t pl, uint16_t want)
{
    uint16_t order[0x1D];
    int n = 0, from = -1, to = -1;
    order[n++] = W_NONE;
    for (int w = 0; w < (g_driving ? 0x1C : 0x0F); w++)
        if (has_weapon(pl, (uint16_t)w))
            order[n++] = (uint16_t)w;
    for (int i = 0; i < n; i++) {
        if (order[i] == cur_weapon(pl))
            from = i;
        if (order[i] == want)
            to = i;
    }
    if (to < 0)
        return;
    int fwd = from < 0 ? 1 : (to - from + n) % n;
    g_target = want;
    g_dir = from < 0 || fwd <= n - fwd ? 1 : -1;
    wr_log("wheel: switch from %d to %d, %s", (int16_t)cur_weapon(pl), (int16_t)want, g_dir > 0 ? "next" : "previous");
    g_switching = 1;
    g_phase = g_steps = 0;
}

/* once a frame in play, before the wheel is drawn */
static void update(void)
{
    uint32_t pl = gta2_player();
    /* the button: with PREVIOUS WEAPON on it too (LB by default) a hold of HOLD_MS opens the wheel, a shorter tap is
     * the previous weapon (maintainer 2026-12-05) */
    int shared, pad = gta2_wheel_button(&shared);
    static int pad_was;
    static uint32_t pad_since;
    uint32_t now = wr_time_ms();
    if (pad && !pad_was)
        pad_since = now;
    if (!pad && pad_was && shared && !g_open && now - pad_since < HOLD_MS && usable())
        g_prev_tap = 1;
    pad_was = pad;
    g_pad_shared_down = pad && shared;
    int pad_held = pad && (!shared || g_open || now - pad_since >= HOLD_MS);
    int held = pl && wr_mem_valid(pl, 0x790) && usable() && (pad_held || gta2_wheel_key_held());
    if (held && !g_open) {
        g_open = 1;
        g_switching = 0;
        g_driving = gta2_player_driving();
        g_view_foot = g_driving && (cur_weapon(pl) < 0x0F || cur_weapon(pl) == W_NONE);
        g_sel = -1;
        collect(pl);
        g_sel = item_of(cur_weapon(pl));
        g_sel_ms = wr_time_ms();
        g_toggle_armed = 1;
        gta2_wheel_step_keys(&g_step_next, &g_step_prev);
        return;
    }
    if (!g_open)
        return;
    if (!held) {
        g_open = 0;
        if (pl && g_sel >= 0 && g_sel < g_nitem && g_item[g_sel] != W_TOGGLE && g_item[g_sel] != cur_weapon(pl))
            start_switch(pl, g_item[g_sel]);
        return;
    }
    if (gta2_player_driving() != g_driving) {
        g_driving = !g_driving;
        g_view_foot = 0;
        g_sel = -1;
        collect(pl);
        g_sel = item_of(cur_weapon(pl));
    }
    collect(pl);
    /* the right stick points at a piece (piece 0 at the top, then clockwise) */
    float x = 0, y = 0;
    wr_pad_stick_right(&x, &y);
    if (x * x + y * y > 0.45f * 0.45f && g_nitem > 0) {
        float a = atan2f(x, -y);
        if (a < 0)
            a += 6.2831853f;
        g_sel = (int)floorf(a / (6.2831853f / (float)g_nitem) + 0.5f) % g_nitem;
    }
    /* NEXT / PREVIOUS step round the pie */
    int nx, pv;
    gta2_wheel_step_keys(&nx, &pv);
    if (g_nitem > 0) {
        if (g_sel < 0)
            g_sel = 0;
        else if (nx && !g_step_next)
            g_sel = (g_sel + 1) % g_nitem;
        else if (pv && !g_step_prev)
            g_sel = (g_sel + g_nitem - 1) % g_nitem;
    }
    g_step_next = nx;
    g_step_prev = pv;
    /* the toggle: pointed for a moment, the other weapons; again only once the pointer has left it */
    static int last_sel = -2;
    if (g_sel != last_sel) {
        last_sel = g_sel;
        g_sel_ms = wr_time_ms();
        if (g_sel < 0 || g_sel >= g_nitem || g_item[g_sel] != W_TOGGLE)
            g_toggle_armed = 1;
    }
    if (g_toggle_armed && g_sel >= 0 && g_sel < g_nitem && g_item[g_sel] == W_TOGGLE &&
        wr_time_ms() - g_sel_ms >= TOGGLE_MS) {
        g_view_foot = !g_view_foot;
        g_toggle_armed = 0;
        g_sel = -1;
        collect(pl);
        g_sel = 0;   /* still on the (new) toggle, which waits for the pointer to leave */
        last_sel = 0;
    }
}

/* the input step (dik hook: called several times a tick - every read of the keyboard): while open the game sees
 * neither weapon key nor attack; after letting go the presses that reach the chosen weapon, timed by GAME TICKS (the
 * game takes one change per press it sees in a tick's input; counted per call the 30 tries were gone in 0.1 s and
 * the game had moved one weapon at most - "always the weapon before", maintainer 2026-12-05): a tick held, a tick
 * free, then look again */
void gta2_wheel_keys(uint8_t st[256], uint8_t knext, uint8_t kprev, uint8_t katt)
{
    if (g_open) {
        if (knext) st[knext] = 0;
        if (kprev) st[kprev] = 0;
        if (katt) st[katt] = 0;
        return;
    }
    if (g_pad_shared_down && kprev)
        st[kprev] = 0;   /* tap or hold is decided on letting go / after HOLD_MS */
    if (g_prev_tap) {   /* the tap: PREVIOUS WEAPON held two ticks (one press for the game) */
        static uint32_t tap_tick;
        uint32_t t = gta2_game_ticks();
        if (g_prev_tap == 1)
            tap_tick = t, g_prev_tap = 2;
        if (t - tap_tick < 2) {
            if (kprev)
                st[kprev] = 0x80;
        } else {
            g_prev_tap = 0;
        }
    }
    if (!g_switching)
        return;
    uint32_t pl = gta2_player();
    if (!pl || !wr_mem_valid(pl, 0x790) || !gta2_player_ped() || g_steps > 0x1D) {
        wr_log("wheel: switch given up (steps %d, now %d)", g_steps, pl ? (int16_t)cur_weapon(pl) : -2);
        g_switching = 0;
        return;
    }
    /* single player: the weapon set at once, as PUNCH puts it away and back (gta2_state.c) - no weapons flicking
     * by on the HUD (maintainer 2026-12-05); a network game must go by the presses every player sees */
    if (!net_game()) {
        wr_wr16(pl + 0x788, g_target);
        wr_log("wheel: set %d", (int16_t)g_target);
        g_switching = 0;
        if (knext) st[knext] = 0;
        if (kprev) st[kprev] = 0;
        return;
    }
    static uint32_t last_tick;
    uint32_t t = gta2_game_ticks();
    if (t != last_tick) {   /* a new tick: the next phase */
        last_tick = t;
        if (g_phase == 0 && cur_weapon(pl) == g_target) {
            wr_log("wheel: reached %d after %d steps", (int16_t)g_target, g_steps);
            g_switching = 0;
            if (knext) st[knext] = 0;
            if (kprev) st[kprev] = 0;
            return;
        }
        g_phase = g_phase ? 0 : 1;   /* 1 = held this tick, 0 = free */
        if (g_phase == 1)
            g_steps++;
    }
    uint8_t k = g_dir > 0 ? knext : kprev;
    if (knext) st[knext] = 0;
    if (kprev) st[kprev] = 0;
    if (g_phase == 1 && k)
        st[k] = 0x80;
}

/* ---- drawing ---- */

/* the fists' picture (the HUD has none): a fist in skin tones, no dark rim (maintainer 2026-12-05: "hautfarben ohne
 * schwarzen Rand"); 'k' a darker skin line (fingers, edge), 'g' skin, 'h' light skin, '.' clear */
static const char *const k_fist[] = {
    "....................",
    ".....kkkkkkkkkk.....",
    "....khhhhhhhhhhkk...",
    "...khhghhghhghhgkk..",
    "...khgkhgkhgkhgkgk..",
    "...kggkggkggkggkgk..",
    "...kkkkkkkkkkkkgkk..",
    "..khhhhhhkgggggggk..",
    "..khgggggggkggggggk.",
    "..kggggggggkgggggk..",
    "..kkkkkkkkgggggggk..",
    "....kggggggggggk....",
    "....kkgggggggggk....",
    ".....kkkkkkkkkk.....",
    "....................",
};
#define FIST_W 20
#define FIST_H 15

static const uint32_t *fist_rgba(void)
{
    static uint32_t px[FIST_W * FIST_H];
    static int made;
    if (!made) {
        made = 1;
        for (int y = 0; y < FIST_H; y++)
            for (int x = 0; x < FIST_W; x++) {
                char c = k_fist[y][x];
                /* R in the low byte */
                px[y * FIST_W + x] = c == 'k' ? 0xFF4A70A8u : c == 'g' ? 0xFF6C9CD8u : c == 'h' ? 0xFF9CC8F0u : 0;
            }
        /* a green rim around it as the HUD's weapon pictures have (maintainer 2026-12-05): every clear pixel
         * touching the fist */
        static uint32_t rim[FIST_W * FIST_H];
        for (int y = 0; y < FIST_H; y++)
            for (int x = 0; x < FIST_W; x++) {
                if (px[y * FIST_W + x])
                    continue;
                for (int dy = -1; dy <= 1 && !rim[y * FIST_W + x]; dy++)
                    for (int dx = -1; dx <= 1; dx++) {
                        int nx = x + dx, ny = y + dy;
                        if (nx >= 0 && ny >= 0 && nx < FIST_W && ny < FIST_H && px[ny * FIST_W + nx] &&
                            (px[ny * FIST_W + nx] >> 24) == 0xFF) {
                            rim[y * FIST_W + x] = 0xFE3CE03Cu;   /* alpha FE: a rim pixel, not a fist one */
                            break;
                        }
                    }
            }
        for (int i = 0; i < FIST_W * FIST_H; i++)
            if (rim[i])
                px[i] = rim[i];
    }
    return px;
}

#define TAU 6.2831853f

/* a ring piece: radius r0..r1, angles a0..a1 (0 at the top, clockwise), its centre moved by (ox, oy) */
static void sector(float cx, float cy, float r0, float r1, float a0, float a1, uint32_t rgba)
{
    int n = (int)ceilf((a1 - a0) / (TAU / 96.0f));
    if (n < 1)
        n = 1;
    for (int k = 0; k < n; k++) {
        float b0 = a0 + (a1 - a0) * (float)k / (float)n, b1 = a0 + (a1 - a0) * (float)(k + 1) / (float)n;
        float s0 = sinf(b0), c0 = cosf(b0), s1 = sinf(b1), c1 = cosf(b1);
        float xy[8] = { cx + s0 * r0, cy - c0 * r0, cx + s0 * r1, cy - c0 * r1,
                        cx + s1 * r1, cy - c1 * r1, cx + s1 * r0, cy - c1 * r0 };
        if (!gbh_port_atlas_quad4(NULL, xy, 0, 0, 0, 0, rgba))
            return;   /* a renderer mod: no pie (the pictures and names still show) */
    }
}

void gta2_wheel_draw(X86Ctx *ctx)
{
    update();
    if (!g_open || !g_gfx.h || g_nitem <= 0)
        return;
    uint32_t pl = gta2_player();
    float sw = (float)g_gfx.w, sh = (float)g_gfx.h, p = sh / 480.0f;
    float cx = sw * 0.5f, cy = sh * 0.5f;
    gbh_port_rect(0, 0, sw, sh, 0x60000000u);   /* the picture dimmed */
    /* a closed pie (maintainer 2026-12-05: "eine Torte", no gaps): a piece per weapon; the pointed one lighter, a
     * little larger, with a yellow edge; a plate in the middle for the name. More pieces: the same pie, the
     * pictures smaller (they fit their piece's width where they sit) */
    float R = 150.0f * p, hub = 40.0f * p, half = TAU / (float)g_nitem / 2.0f;
    float rm = hub + (R - hub) * 0.52f;   /* where the pictures sit */
    float chord = g_nitem > 1 ? 2.0f * rm * sinf(half) : 2.0f * R;
    /* a weapon picture is about 160 game pixels wide at scale 1 (the rocket launcher): 80 % of its piece (maintainer: a little smaller); any count fits, few weapons = big pieces and pictures */
    float k = fminf(0.50f, chord * 0.8f / (160.0f * p));
    /* the sprite call's own scale has no effect on the HUD pictures' size: the renderer's per-sprite factor does it */
    uint32_t isc = (uint32_t)((float)wr_rd16(0x00672F98u) * 0.55f);
    uint32_t tsc = (uint32_t)(0x2200 * fminf(1.0f, fmaxf(0.6f, k / 0.45f)));
    for (int i = 0; i < g_nitem; i++) {
        float a = TAU * (float)i / (float)g_nitem;
        int on = i == g_sel;
        float r1 = on ? R + 6.0f * p : R;
        sector(cx, cy, 0, r1, a - half, a + half, on ? 0xE8383838u : 0xD0141414u);
        if (on)
            sector(cx, cy, r1, r1 + 4.0f * p, a - half, a + half, 0xF015CCFAu);
    }
    for (int i = 0; i < g_nitem; i++) {
        float a = TAU * (float)i / (float)g_nitem, x = cx + sinf(a) * rm, y = cy - cosf(a) * rm;
        uint16_t w = g_item[i];
        if (w == W_TOGGLE) {   /* the way to the other weapons: its word in the piece */
            const char *t = g_view_foot ? "VEHICLE" : "WEAPONS";
            gta2_menu_put_text(ctx, t, (int)(x - (float)gta2_menu_text_w(ctx, t, 0, 0x2400u) / 2), (int)(y - 6 * p),
                               0, 0x2400u);
            continue;
        }
        if (w == W_NONE) {
            float fw = FIST_W * 1.5f * p * k / 0.55f, fh = FIST_H * 1.5f * p * k / 0.55f;
            const uint32_t *px = fist_rgba();
            float cw = fw / FIST_W, ch = fh / FIST_H, x0 = x - fw / 2, y0 = y - fh / 2;
            for (int fy = 0; fy < FIST_H; fy++)
                for (int fx = 0; fx < FIST_W; fx++)
                    if (px[fy * FIST_W + fx])
                        gbh_port_rect(x0 + (float)fx * cw, y0 + (float)fy * ch, cw + 0.5f, ch + 0.5f,
                                      px[fy * FIST_W + fx]);
            continue;
        }
        g_port_quad_scale = k / 0.55f;
        gta2_hud_sprite(ctx, 6, 85u + w, x, y - 4 * p * k / 0.55f, isc);
        g_port_quad_scale = 1.0f;
        char t[16];
        snprintf(t, sizeof t, "%u", ammo(pl, w));
        gta2_menu_put_text(ctx, t, (int)(x - (float)gta2_menu_text_w(ctx, t, 0, tsc) / 2),
                           (int)(y + 22.0f * p * k / 0.55f), 0, tsc);
    }
    gbh_port_atlas_disc(NULL, cx, cy, hub, 0, 0, 0, 0xF0101010u);   /* the plate */
    if (g_sel >= 0 && g_sel < g_nitem) {
        const char *t = weapon_name(g_item[g_sel]);
        uint32_t sc = 0x2400u;
        int tw = gta2_menu_text_w(ctx, t, 0, sc);
        if ((float)tw > hub * 1.85f)
            sc = (uint32_t)((float)sc * hub * 1.85f / (float)tw), tw = gta2_menu_text_w(ctx, t, 0, sc);
        gta2_menu_put_text(ctx, t, (int)(cx - (float)tw / 2), (int)(cy - 6 * p), 0, sc);
    }
}
