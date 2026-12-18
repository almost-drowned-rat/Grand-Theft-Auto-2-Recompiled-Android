/*
 * GTA 2 Recompiled - native replacements for individual guest functions.
 *
 * A `void sub_XXXXXXXX(RECOMP_PARAMS)` defined here is left out of the
 * generated code (game.toml [recomp] exclude_manual names this file), so
 * direct calls bind to it; wr_manual_register covers indirect calls.
 */
#include "wr.h"
#include "vk/wr_vk.h"
#include "gta2_menu.h"
#include "gta2_gameplay.h"
#include "gta2_framerate.h"
#include "gta2_mixtape.h"
#include "gta2_text.h"
#include "gta2_radar.h"
#include "gta2_input.h"
#include "gta2_wheel.h"
#include "gta2_radio.h"
#include "gta2_daynight.h"
#include "gta2_state.h"
#include "gta2_options.h"
#include "gta2_saveany.h"
#include "gta2_rumble.h"
#include "mods/gta2_mods.h"
#include "platform/wr_platform.h"
#include <stdio.h>

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <SDL3/SDL.h>


/* 0x004031C0 GetDXVersion(DWORD *version, DWORD *platform), stdcall: the DX
 * SDK's detection that creates DirectDraw/DirectInput objects to tell the
 * installed DirectX apart. The runtime replaces DirectX, so answer what the
 * game needs (>= 0x601): DirectX 8.1 on the NT platform. */
void sub_004031C0(RECOMP_PARAMS)
{
    (void)base;
    uint32_t ver = WR_ARG(0), plat = WR_ARG(1);
    if (ver)
        wr_wr32(ver, 0x801);
    if (plat)
        wr_wr32(plat, 2);
    WR_RET(0, 2);
}

/* 0x004089C0 the network dialog (thiscall ui, hInstance; ret 4): registers the UI's event callbacks and shows the
 * Win32 dialog (browser / lobby) before the game window exists; 1 = OK. The port's MULTIPLAYER lobby in the main
 * menu replaces it: gta2_mp_netui connects with the session the lobby wrote (docs/re/multiplayer.md). */
#include "gta2_mp.h"
void sub_004089C0(RECOMP_PARAMS)
{
    (void)base;
    gta2_mp_netui(ctx, ctx->r_ecx);
    uint32_t r = ctx->r_eax;
    WR_RET(r, 1);
}

/* Sleep until the clock reaches until. The clock is read ONCE per pass: with a second read for the
 * rest, a step past until in between made until - now wrap to ~2^64 ns and the thread slept for good
 * (Android 0.4.1: the picture stood, the music went on; rare, only when preempted right there). */
static void sleep_until(uint64_t until)
{
    for (;;) {
        uint64_t now = wr_time_ns();
        if (now >= until)
            return;
        uint64_t rest = until - now;
        wr_sleep_ns(rest > 900000 ? rest - 200000 : rest);
    }
}

/* 0x00462A30 the main loop's per-iteration step: one 33 ms logic tick, one
 * draw, or reading input - and otherwise nothing, so the original spins at
 * 100 % of a core until the next tick is due (docs/re/framerate.md). Wrapped:
 * an iteration that neither ticked nor drew sleeps until shortly before the
 * deadline [0x00662748] (timeGetTime ms). Game logic and timing unchanged. */
extern void sub_00462A30_gen(RECOMP_PARAMS);
extern uint64_t gta2_frames_presented(void);
static int g_fps_set_catchup;   /* FRAME RATE turned the game's catch-up pacing on */
static int g_fps_own_draw;      /* the port's own frame (FRAME RATE 60 / 120) is being drawn */
static uint32_t g_pause_ticks;  /* logic ticks while the pause menu was open */
int gta2_pause_open(void);      /* gta2_menu.c */
uint32_t gta2_pause_ticks(void) { return g_pause_ticks; }
void sub_00462A30(RECOMP_PARAMS)
{
    {   /* the pause menu (gta2_menu.c) between two loop steps */
        uint32_t ecx = ctx->r_ecx, eax = ctx->r_eax;
        gta2_pause_tick(ctx);
        gta2_punch_hold();   /* ANALOGUE: the punch button keeps the weapon from firing */
        ctx->r_ecx = ecx;
        ctx->r_eax = eax;
    }
    uint32_t next0 = MEM32(0x00662748u);
    uint64_t f0 = gta2_frames_presented();
    gta2_pan_pre();
    sub_00462A30_gen(ctx, base);
    uint32_t next = MEM32(0x00662748u);
    if (next != next0)
        gta2_pan_post();   /* ANALOGUE: the look-around made snappier */
    if (next != next0) {
        if (gta2_pause_open())
            g_pause_ticks++;      /* DAY / NIGHT: the clock stands in the pause menu (Android #3) */
        gta2_fps_after_tick();    /* FRAME RATE: the tick's positions for interpolation */
        wr_overlay_game_tick();   /* GAME SPEED */
        gta2_traffic_tick();      /* TRAFFIC: more spawn credit */
    }
    if (next != next0 && getenv("WR_TICK_LOG")) {
        static uint64_t last;
        uint64_t t = wr_time_ns();
        static int n;
        if (last && n++ < 200)
            wr_log("tick +%.3f ms (next %u, now %u)", (double)(t - last) / 1e6, next, wr_time_ms());
        last = t;
    }
    {   /* stall report: no tick and no picture for over a second (the picture stands) */
        static uint64_t last_progress;
        static int stalled, n_stall;
        uint64_t tn = wr_time_ns();
        if (next != next0 || gta2_frames_presented() != f0 || !last_progress) {
            if (stalled)
                wr_log("pacing: going again after %.1f s", (double)(tn - last_progress) / 1e9);
            last_progress = tn;
            stalled = 0;
        } else if (!stalled && tn - last_progress > 1000000000ull) {
            stalled = 1;
            if (n_stall++ < 20)
                wr_log("pacing: no tick, no picture for 1 s (next %u, now %u, limiter %u, fps %d, catch-up %u, "
                       "game %08X, flag 662740 %u)", next, wr_time_ms(), MEM8(0x00595010u), gta2_fps_target(),
                       MEM8(0x00673598u), MEM32(0x005EB4FCu), MEM8(0x00662740u));
        }
    }
    if (gta2_fps_owned()) {
        /* FRAME RATE 60 / 120: the port draws the game on its own even grid (gta2_framerate.c);
         * the game's tick draw is skipped (sub_00461960). The schedule keeps its pace
         * (accumulated, the game's catch-up mode) so a frame that runs late never slows the game. */
        if (!MEM8(0x00673598u)) {
            MEM8(0x00673598u) = 1;
            g_fps_set_catchup = 1;
        }
        {   /* catch-up only for short delays: after a long stall (Android: the app in the background, the
             * game thread stood; a PC window held by the system) the schedule lies seconds behind, and the
             * catch-up mode would run every missed tick back to back - the game at 170-180 % until it has
             * caught up (GTA 2 Android issue #3). More than 250 ms behind: the schedule starts again now. */
            uint32_t now_ms = wr_time_ms();
            int32_t behind = (int32_t)(now_ms - next);
            if (behind > 250) {
                static int n_rebase;
                if (n_rebase++ < 20)
                    wr_log("pacing: %d ms behind (a stall), the schedule starts again now", behind);
                MEM32(0x00662748u) = now_ms;
                next = now_ms;
            }
        }
        uint64_t wait;
        if (gta2_fps_frame_due(&wait)) {
            uint32_t r[6] = { ctx->r_eax, ctx->r_ecx, ctx->r_edx, ctx->r_ebx, ctx->r_esi, ctx->r_edi };
            g_fps_own_draw = 1;
            wr_call_guest(ctx, 0x00461960u, 0, NULL);
            g_fps_own_draw = 0;
            ctx->r_eax = r[0]; ctx->r_ecx = r[1]; ctx->r_edx = r[2];
            ctx->r_ebx = r[3]; ctx->r_esi = r[4]; ctx->r_edi = r[5];
            return;
        }
        if (next != next0)
            return;   /* ticked: the next may be due too (catch-up) */
        /* sleep to the next frame or the next tick, whichever comes first */
        uint64_t now = wr_time_ns(), until = now + wait;
        int64_t tick = (int64_t)(int32_t)(next - 60000u) * 1000000ll;   /* wr_time_ms = 60000 + ns / 1e6 */
        if (tick > 0 && (uint64_t)tick < until)
            until = (uint64_t)tick;
        if (until > now + 300000ull) {
            if (until - now > 100000000ull)
                until = now + 100000000ull;   /* never more than 100 ms per step (see below) */
            sleep_until(until - 200000ull);
        }
        return;
    }
    if (next != next0 || gta2_frames_presented() != f0 || !MEM8(0x00595010u))
        return;   /* ticked, drew, or the limiter is off: no waiting */
    if (g_fps_set_catchup) {
        MEM8(0x00673598u) = 0;   /* back at 30: the original re-base pacing */
        g_fps_set_catchup = 0;
    }
    int32_t left = (int32_t)(next - wr_time_ms());
    if (left > 100) {
        /* a tick is 33 ms: a deadline further out is not the game's pacing (seen on Android: the
         * picture stood for seconds, the main thread asleep here) - wait at most 100 ms per step */
        static int n_far;
        if (n_far++ < 20)
            wr_log("pacing: deadline %d ms ahead (next %u, before the step %u, now %u, fps %d, catch-up %u)",
                   left, next, next0, wr_time_ms(), gta2_fps_target(), MEM8(0x00673598u));
        left = 100;
    }
    if (left > 2) {
        sleep_until(wr_time_ns() + (uint64_t)(left - 1) * 1000000u);
    }
}

/* 0x00461960 one in-game frame: render (sub_0045A5A0) + Vid_FlipBuffers. With
 * FRAME RATE 60 / 120 the camera and the sprites are blended between the last
 * two ticks for this frame only (gta2_framerate.c). */
extern void sub_00461960_gen(RECOMP_PARAMS);
void sub_00461960(RECOMP_PARAMS)
{
    if (!g_fps_own_draw && gta2_fps_owned() && !MEM32(0x00673E2Cu)) {
        ctx->r_esp += 4;   /* ret: the port draws the game on its own grid (FRAME RATE 60 / 120) */
        return;
    }
    gta2_fps_draw_begin(ctx);
    sub_00461960_gen(ctx, base);
    gta2_fps_draw_end();
    static int log = -1;
    if (log < 0)
        log = getenv("GTA2_FPS_LOG") != NULL;
    if (log) {
        static uint64_t t0;
        static int n;
        uint64_t t = wr_time_ns();
        if (!t0) t0 = t;
        n++;
        if (t - t0 >= 1000000000ull) {
            wr_log("frame rate: %d draws in %.2f s", n, (double)(t - t0) / 1e9);
            n = 0;
            t0 = t;
        }
    }
}

/* 0x0045A320 the frontend (menus) loop step: a frame when timeGetTime
 * reaches [this+0xC9C8], else it returns at once and WinMain calls it again
 * - a spin at 100 % of a core. Same wrapper: sleep up to the deadline. */
/* The on-screen keyboard (Android name entry, GTA 2 Android issue #4) sends every key as a press and a release at
 * once - the menu reads the key state once a frame and missed them. Its keys queue here and each is held down
 * for 70 ms, then 50 ms up, one after the other (read through the port's key hook, gta2_input.c dik_hook). */
#if defined(__ANDROID__)
static SDL_AtomicInt g_typing_on;
#endif
#define TYPED_N 64
static uint8_t g_typed[TYPED_N];
static SDL_AtomicInt g_typed_w, g_typed_r;

#if defined(__ANDROID__)
static bool SDLCALL typed_watch(void *u, SDL_Event *e)
{
    (void)u;
    if (e->type != SDL_EVENT_KEY_DOWN || e->key.repeat || !SDL_GetAtomicInt(&g_typing_on))
        return true;
    uint8_t vk, dik;
    if (!wr_key_from_sdl((int)e->key.scancode, &vk, &dik) || !dik)
        return true;
    int w = SDL_GetAtomicInt(&g_typed_w);
    if (w - SDL_GetAtomicInt(&g_typed_r) < TYPED_N) {
        g_typed[w % TYPED_N] = dik;
        SDL_SetAtomicInt(&g_typed_w, w + 1);
    }
    return true;
}
#endif

void gta2_typed_keys(uint8_t st[256])
{
    static uint8_t cur;
    static uint32_t t0;
    uint32_t now = wr_time_ms();
    if (cur) {
        uint32_t el = now - t0;
        if (el < 70) { st[cur] = 0x80; return; }
        if (el < 120) return;
        cur = 0;
    }
    int r = SDL_GetAtomicInt(&g_typed_r);
    if (r != SDL_GetAtomicInt(&g_typed_w)) {
        cur = g_typed[r % TYPED_N];
        SDL_SetAtomicInt(&g_typed_r, r + 1);
        t0 = now;
        st[cur] = 0x80;
    }
}

extern void sub_0045A320_gen(RECOMP_PARAMS);
uint32_t g_gta2_frontend_ms;   /* last frontend step: the menus are on screen */

void sub_0045A320(RECOMP_PARAMS)
{
    g_gta2_frontend_ms = wr_time_ms();
    /* in the menus Esc belongs to the game again (play keeps it for the pause menu;
     * the game loop that sets it does not run here) */
    g_wr_key_hidden[0x01] = 0;
    g_wr_input_captured = 0;
    uint32_t self = ctx->r_ecx;
    uint64_t f0 = gta2_frames_presented();
    sub_0045A320_gen(ctx, base);
    /* name entry (mode 3) / parental code (mode 5, docs/re/frontend.md) */
    if (wr_mem_valid(self + 0x110u, 4)) {
        uint32_t mode = MEM32(self + 0x110u);
        int want = mode == 3 || mode == 5;
        static int typing, hold_ret;
        uint8_t k[256];
        /* the key that opened it (Return, or a pad's A held a little longer) repeats in the entry after ~0.2 s and
         * so confirmed the empty name at once (GTA 2 Android issue #4): Return stays away from the game until it
         * is released */
        if (want && !typing) {
            wr_keys_dik_state(k);
            if (k[0x1C] & 0x80) { g_wr_key_hidden[0x1C] = 1; hold_ret = 1; }
        }
        if (hold_ret) {
            wr_keys_dik_state(k);
            if (!(k[0x1C] & 0x80) || !want) { g_wr_key_hidden[0x1C] = 0; hold_ret = 0; }
        }
#if defined(__ANDROID__)
        /* Android: the game reads typed keys only - the on-screen keyboard shows while it waits for them; SDL
         * turns the typed text into key presses, Enter confirms (the name is shown above the keyboard:
         * gta2_menu.c name_entry_panel) */
        if (want != typing) {
            SDL_Window *w = SDL_GetKeyboardFocus();
            if (!w) {
                int n = 0;
                SDL_Window **ws = SDL_GetWindows(&n);
                if (ws && n > 0) w = ws[0];
                SDL_free(ws);
            }
            if (w) {
                static int watching;
                if (!watching) { SDL_AddEventWatch(typed_watch, NULL); watching = 1; }
                SDL_SetAtomicInt(&g_typing_on, want);
                if (!want) SDL_SetAtomicInt(&g_typed_r, SDL_GetAtomicInt(&g_typed_w));   /* drop what is left */
                if (want) {
                    /* every key straight to the game: no suggestions / composing (they held the letters back),
                     * capitals (the game's names are upper case) - Android input type: text, visible password,
                     * no suggestions, all caps */
                    SDL_PropertiesID p = SDL_CreateProperties();
                    SDL_SetNumberProperty(p, SDL_PROP_TEXTINPUT_ANDROID_INPUTTYPE_NUMBER, 0x1 | 0x90 | 0x80000 | 0x1000);
                    SDL_SetBooleanProperty(p, SDL_PROP_TEXTINPUT_AUTOCORRECT_BOOLEAN, false);
                    SDL_StartTextInputWithProperties(w, p);
                    SDL_DestroyProperties(p);
                } else {
                    SDL_StopTextInput(w);
                }
                wr_log("name entry: on-screen keyboard %s (frontend mode %u)", want ? "shown" : "hidden", mode);
                typing = want;
            }
        }
#else
        typing = want;
#endif
    }
    if (gta2_frames_presented() != f0 || !wr_mem_valid(self + 0xC9C8u, 8))
        return;
    if (MEM8(self + 0xC9CCu))
        return;   /* an update just ran: its frame is drawn by the next call */
    int32_t left = (int32_t)(MEM32(self + 0xC9C8u) - wr_time_ms());
    if (left > 2 && left < 1000) {
        sleep_until(wr_time_ns() + (uint64_t)(left - 1) * 1000000u);
    }
}

/* ==== Widescreen: a real wider view (docs/re/widescreen.md) ====================
 * Hor+: at W/H > 4:3 the city is shown at the 4:3 zoom for that height with
 * more of it left and right; the HUD is laid out in the game's virtual
 * 640x480 scaled by H/480 and anchored to the real edges. All changes are
 * gated on the aspect: at exactly 4:3 the original code runs unchanged.
 * All cameras (render, logic, aux) are widened, so nothing pops in at the
 * sides; the game's spawn/despawn ring follows the wider view. */

static inline int32_t fxmul(int32_t a, int32_t b) { return (int32_t)(((int64_t)a * b) >> 14); }
static inline int32_t fxdiv(int32_t a, int32_t b) { return b ? (int32_t)(((int64_t)a << 14) / b) : 0; }

/* A = (W/H) / (4/3) in Q14 for a camera, 0x4000 at 4:3 (or anything unset) */
static int32_t cam_aspect(uint32_t cam)
{
    if (!cam || !wr_mem_valid(cam + 0x68, 8))
        return 0x4000;
    int32_t W = (int32_t)MEM32(cam + 0x68), H = (int32_t)MEM32(cam + 0x6C);
    if (W <= 0 || H <= 0 || (int64_t)W * 3 <= (int64_t)H * 4)
        return 0x4000;
    return (int32_t)(((int64_t)W * 3 << 14) / ((int64_t)4 * H));
}

static int32_t render_aspect(void) { return cam_aspect(MEM32(0x005E3CC4u)); }

/* 0x004CB150: refresh the cameras' viewport after a mode change. The original
 * keys the fullscreen test on the height only, so 640x480 -> 854x480 never
 * reached the cameras. Same logic, keyed on width and height. */
static uint32_t g_ws_last_w;
void sub_004CB150(RECOMP_PARAMS)
{
    uint32_t game = MEM32(0x005EB4FCu);
    if (!game) {
        g_esp += 4;
        return;
    }
    uint32_t vs = MEM32(0x00673D20u);
    uint32_t W, H, keep;
    int windowed = MEM32(vs + 0x40) == 0xFFFFFFFEu;
    if (windowed) {
        W = MEM32(0x00673578u);
        H = MEM32(0x006732E8u);
        keep = W;
    } else {
        W = MEM32(vs + 0x48);
        H = MEM32(vs + 0x4C);
        keep = H;
    }
    uint32_t last = MEM32(0x006735A0u);
    int changed = windowed ? last != W : (last != H || W != g_ws_last_w);
    if (changed) {
        uint32_t args[2] = { W, H };
        ctx->r_ecx = game;
        wr_call_guest(ctx, 0x0045A4F0u, 2, args);
    }
    g_ws_last_w = W;
    MEM32(0x006735A0u) = keep;
    wr_call_guest(ctx, 0x004619D0u, 0, NULL);
    wr_call_guest(ctx, 0x004619E0u, 0, NULL);
    g_esp += 4;
}

/* 0x0041EB70 set viewport (W, H): HUD scale +0xA8 = H/480 instead of W/640 */
extern void sub_0041EB70_gen(RECOMP_PARAMS);
void sub_0041EB70(RECOMP_PARAMS)
{
    uint32_t cam = ctx->r_ecx, W = MEM32(g_esp + 4), H = MEM32(g_esp + 8);
    sub_0041EB70_gen(ctx, base);
    if (H && (uint64_t)W * 3 > (uint64_t)H * 4)
        MEM32(cam + 0xA8) = (uint32_t)(((int64_t)H << 14) / 480);
}

/* 0x0041E7A0 per-frame projection scale + view rect: at W/H > 4:3 the scale
 * comes from the 4:3 width for this height, and the rect widens by A. */
extern void sub_0041E7A0_gen(RECOMP_PARAMS);
void sub_0041E7A0(RECOMP_PARAMS)
{
    uint32_t cam = ctx->r_ecx;
    sub_0041E7A0_gen(ctx, base);
    int32_t A = cam_aspect(cam);
    if (A == 0x4000)
        return;
    int32_t H = (int32_t)MEM32(cam + 0x6C);
    int32_t zoom = (int32_t)MEM32(cam + 0xA4);
    int32_t weff = (int32_t)(((int64_t)H * 640 / 480) << 14);
    MEM32(cam + 0x60) = (uint32_t)fxmul(weff, zoom);
    int32_t E = fxmul(fxmul(0x1C000 + (int32_t)MEM32(cam + 0xA0), fxdiv(0x4000, zoom)), 0x2000);
    int32_t Ex = fxmul(E, A);
    int32_t x = (int32_t)MEM32(cam + 0x98);
    int32_t x0 = x - Ex, x1 = x + Ex;
    if (x0 < 0) x0 = 0;
    if (x0 > 0x3FFFFF) x0 = 0x3FFFFF;
    if (x1 < 0) x1 = 0;
    if (x1 > 0x3FFFFF) x1 = 0x3FFFFF;
    MEM32(cam + 0x78) = (uint32_t)x0;
    MEM32(cam + 0x7C) = (uint32_t)x1;
    MEM32(cam + 0x20) = (uint32_t)(x0 - 0x3000);
    MEM32(cam + 0x24) = (uint32_t)(x1 + 0x3000);
}

/* hook 0x004721C2 (block renderer): tile x half-span [esp+0x18] *= A */
void gta2_ws_tile_span(RECOMP_PARAMS)
{
    int32_t A = render_aspect();
    if (A != 0x4000)
        MEM32(g_esp + 0x18) = (uint32_t)fxmul((int32_t)MEM32(g_esp + 0x18), A);
}

/* hook 0x0046BB9A: the per-layer tile list has 1500 slots and no bound */
static uint32_t g_ws_tile_peak;
int gta2_ws_tile_guard(RECOMP_PARAMS)
{
    uint32_t n = MEM32(ctx->r_edi + 0x2EFC);
    if (n > g_ws_tile_peak) {
        g_ws_tile_peak = n;
        if (n >= 1000)
            wr_log("widescreen: tile list peak %u of 1500", n);
    }
    return n >= 1500;   /* full: drop the tile (on_true -> the function's epilogue) */
}

/* hooks after `push 0x280` / `push 0x1E0` / `push &zero`: 640x480 bounds */
static uint32_t g_ws_lowbound;   /* guest Q14 for sub_0041E710's lower x bound */
void gta2_ws_vis_lo(RECOMP_PARAMS)       /* 0x0041E72E: x >= 320 - 320*A */
{
    int32_t A = render_aspect();
    if (A == 0x4000)
        return;
    if (!g_ws_lowbound)
        g_ws_lowbound = wr_galloc(4);
    MEM32(g_ws_lowbound) = (uint32_t)((320 << 14) - fxmul(320 << 14, A));
    MEM32(g_esp) = g_ws_lowbound;
}
void gta2_ws_vis_hi(RECOMP_PARAMS)       /* 0x0041E740: x < 320 + 320*A */
{
    int32_t A = render_aspect();
    if (A != 0x4000)
        MEM32(g_esp) = (uint32_t)(320 + ((320 * (int64_t)A) >> 14));
}
void gta2_ws_cull_w(RECOMP_PARAMS)       /* 0x004B9392: real width */
{
    uint32_t cam = MEM32(0x005E3CC4u);
    if (render_aspect() != 0x4000)
        MEM32(g_esp) = MEM32(cam + 0x68);
}
void gta2_ws_cull_h(RECOMP_PARAMS)       /* 0x004B93C0: real height */
{
    uint32_t cam = MEM32(0x005E3CC4u);
    if (render_aspect() != 0x4000)
        MEM32(g_esp) = MEM32(cam + 0x6C);
}

/* main menu: the game's version line "GTA2 V9.6" (sub_00457920, fixed x 300 y 460 in the 640x480 frontend) under
 * the DMA logo in the bottom left corner (maintainer 2026-12-05). Hooks after its two pushes: 0x457986 push 0x1CC (y),
 * 0x457993 push 0x12C (x) */
void gta2_fe_version_y(RECOMP_PARAMS) { MEM32(g_esp) = 466; }
void gta2_fe_version_x(RECOMP_PARAMS) { MEM32(g_esp) = 4; }   /* under the logo, a little off the edge */

/* 0x004653C0 the map's block lookup (thiscall map, x, y, z; ret 0xC; docs/re/minimap.md 1.2): the original never
 * checks x / y, and base[y*256 + x] outside 0..255 reads a column index from beyond the map - a wild pointer.
 * Reached with a sweep rectangle past the map's edge (issue #15: x 514 at y 254, the moment the camera zoomed out
 * on entering a car, 4 stars, the map's edge). Outside the map is air (NULL), as above the highest block. */
extern void sub_004653C0_gen(RECOMP_PARAMS);
void sub_004653C0(RECOMP_PARAMS)
{
    uint32_t x = MEM32(g_esp + 4), y = MEM32(g_esp + 8);
    if (x > 255 || y > 255) {   /* unsigned: negatives too */
        static int logged;
        if (logged++ < 5)
            wr_log("map: block lookup outside the map (%d, %d, %d) from 0x%08X - air", (int32_t)x, (int32_t)y,
                   (int32_t)MEM32(g_esp + 12), MEM32(g_esp));
        ctx->r_eax = 0;
        g_esp += 4 + 0xC;
        return;
    }
    sub_004653C0_gen(ctx, base);
}

/* HUD primitives: anchor the virtual-640 x to the real left/centre/right */
enum { ANC_LEFT, ANC_CENTRE, ANC_RIGHT, ANC_BYX };
static const struct { uint32_t ret; uint8_t anc; } k_hud_anchor[] = {
    { 0x4C758F, ANC_LEFT }, { 0x4C75C4, ANC_LEFT }, { 0x4C75F9, ANC_LEFT }, { 0x4C7650, ANC_LEFT },
    { 0x4C76B1, ANC_LEFT }, { 0x4C7757, ANC_LEFT }, { 0x4C7791, ANC_LEFT }, { 0x4C77D2, ANC_LEFT },
    { 0x4C7813, ANC_LEFT }, { 0x4C787C, ANC_LEFT }, { 0x4C9492, ANC_LEFT }, { 0x4C94E2, ANC_LEFT },
    { 0x4C7BFB, ANC_RIGHT }, { 0x4C7C51, ANC_RIGHT }, { 0x4C7CA9, ANC_RIGHT }, { 0x4C89F9, ANC_RIGHT },
    { 0x4C9AAC, ANC_RIGHT }, { 0x4C9B3B, ANC_RIGHT },
    /* sub_004C9C20's icons ($, x, ...) take their x from the rolling counter
     * they belong to, which sub_0044B500 already anchored: no second shift */
    { 0x4C9D16, ANC_LEFT }, { 0x4C9E3D, ANC_LEFT }, { 0x4C9F42, ANC_LEFT }, { 0x4C9F8C, ANC_LEFT },
    { 0x4C9DA9, ANC_LEFT }, { 0x4C9EBD, ANC_LEFT },
    { 0x4C9BAB, ANC_RIGHT }, { 0x4C9C16, ANC_RIGHT },
    { 0x4C7AEF, ANC_CENTRE }, { 0x4C87B0, ANC_CENTRE }, { 0x4C8810, ANC_CENTRE }, { 0x4C8872, ANC_CENTRE },
    { 0x4C8A8E, ANC_CENTRE }, { 0x4C8BDE, ANC_CENTRE }, { 0x4C9557, ANC_CENTRE }, { 0x4C9590, ANC_CENTRE },
    { 0x4C95FD, ANC_CENTRE }, { 0x4C9638, ANC_CENTRE }, { 0x4C967C, ANC_CENTRE }, { 0x4C96E2, ANC_CENTRE },
    { 0x4C9742, ANC_CENTRE }, { 0x4C9901, ANC_CENTRE }, { 0x4C9944, ANC_CENTRE }, { 0x4C998F, ANC_CENTRE },
    { 0x4C99D5, ANC_CENTRE }, { 0x4C9A36, ANC_CENTRE }, { 0x4CA012, ANC_CENTRE }, { 0x4CA04C, ANC_CENTRE },
    { 0x4CA085, ANC_CENTRE }, { 0x4CA0E2, ANC_CENTRE }, { 0x4CA1C8, ANC_CENTRE }, { 0x4CA41B, ANC_CENTRE },
    { 0x4C79B3, ANC_CENTRE },
};

static void hud_anchor(X86Ctx *ctx, uint32_t xoff)
{
    int32_t A = render_aspect();
    if (A == 0x4000)
        return;
    uint32_t ret = MEM32(g_esp);
    int anc = ANC_BYX;
    for (size_t i = 0; i < sizeof k_hud_anchor / sizeof k_hud_anchor[0]; i++)
        if (k_hud_anchor[i].ret == ret) {
            anc = k_hud_anchor[i].anc;
            break;
        }
    int32_t x = (int32_t)MEM32(g_esp + xoff);
    if (anc == ANC_BYX)   /* data-placed counters, unlisted callers: by position */
        anc = x >= (427 << 14) ? ANC_RIGHT : x >= (213 << 14) ? ANC_CENTRE : ANC_LEFT;
    if (getenv("WR_HUD_LOG") && gta2_frames_presented() == (uint64_t)atoi(getenv("WR_HUD_LOG")))
        wr_log("hud: ret 0x%08X x %.1f anchor %d", ret, x / 16384.0, anc);
    int32_t extra = fxmul(640 << 14, A) - (640 << 14);   /* virtual width beyond 640 */
    if (anc == ANC_RIGHT)
        x += extra;
    else if (anc == ANC_CENTRE)
        x += extra / 2;
    MEM32(g_esp + xoff) = (uint32_t)x;
}

/* MAP open (pause menu): the HUD hides, only the money stays (maintainer 2026-12-05). ret = the caller's return
 * address, kind 0 sprite / 1 text / 2 counter. WR_HUD_DUMP=1 logs every call once while the map is up. */
static int hud_hidden_by_map(X86Ctx *ctx, uint32_t ret, int kind)
{
    if (!gta2_pause_map_open())
        return 0;
    static int dumped;
    static uint64_t dump_frame;
    if (getenv("WR_HUD_DUMP")) {
        uint64_t fr = gta2_frames_presented();
        if (!dumped) {
            dumped = 1;
            dump_frame = fr + 30;
        }
        if (fr == dump_frame)
            wr_log("hud dump: kind %d ret 0x%08X a0 0x%X a1 0x%X a2 %.1f a3 %.1f", kind, ret, MEM32(g_esp + 4),
                   MEM32(g_esp + 8), (int32_t)MEM32(g_esp + 12) / 16384.0, (int32_t)MEM32(g_esp + 16) / 16384.0);
    }
    /* the money: its rolling counter (sub_004C9C20 -> sub_0044B500, x 639 y 4) and its $ sign */
    return ret != 0x004C9C99u && ret != 0x004C9D16u;
}

extern void sub_004C71B0_gen(RECOMP_PARAMS);
void sub_004C71B0(RECOMP_PARAMS)   /* (type, frame, x, ...) */
{
    if (hud_hidden_by_map(ctx, MEM32(g_esp), 0)) {
        g_esp += 4 + 0x24;
        return;
    }
    if (MEM32(g_esp) == 0x004C9AACu && MEM32(g_esp + 4) == 6) {   /* the HUD's weapon picture */
        int f = gta2_wheel_hud_frame(MEM32(g_esp + 8));
        if (f < 0) {
            g_esp += 4 + 0x24;
            return;
        }
        MEM32(g_esp + 8) = (uint32_t)f;
    }
    hud_anchor(ctx, 12);
    sub_004C71B0_gen(ctx, base);
}
extern void sub_004C7280_gen(RECOMP_PARAMS);
void sub_004C7280(RECOMP_PARAMS)   /* (str, x, y, font, ...) */
{
    uint32_t ret = MEM32(g_esp);
    if (ret == 0x004C8810u || ret == 0x004C8872u)   /* the network quit prompt's ENTER / ESC lines: the port draws them */
        MEM32(g_esp + 4) = gta2_quit_prompt_line(ret == 0x004C8872u, MEM32(g_esp + 4), (int32_t)MEM32(g_esp + 12),
                                                 (uint16_t)MEM32(g_esp + 16));
    if (hud_hidden_by_map(ctx, ret, 1)) {
        g_esp += 4 + 0x20;
        return;
    }
    hud_anchor(ctx, 8);
    sub_004C7280_gen(ctx, base);
}
extern void sub_004BA2C0_gen(RECOMP_PARAMS);
void sub_004BA2C0(RECOMP_PARAMS)   /* (str, x, y, font) */
{
    if (hud_hidden_by_map(ctx, MEM32(g_esp), 3)) {
        g_esp += 4 + 0x10;
        return;
    }
    hud_anchor(ctx, 8);
    sub_004BA2C0_gen(ctx, base);
}

/* 0x0044B500 rolling counter draw (thiscall, x, y as virtual ints): all four
 * callers (0x004C9C94, 0x004C9DBB, 0x004C9F01, 0x004C9F4F) are the right-hand
 * HUD group (money, multiplier, lives counters) - anchor right. */
extern void sub_0044B500_gen(RECOMP_PARAMS);
void sub_0044B500(RECOMP_PARAMS)
{
    if (hud_hidden_by_map(ctx, MEM32(g_esp), 2)) {
        g_esp += 4 + 8;
        return;
    }
    int32_t A = render_aspect();
    if (A != 0x4000)
        MEM32(g_esp + 4) += (uint32_t)((fxmul(640 << 14, A) - (640 << 14)) >> 14);
    sub_0044B500_gen(ctx, base);
}

void gta2_manual_register(void)
{
    wr_manual_register(0x004031C0u, sub_004031C0);
    wr_manual_register(0x004CB150u, sub_004CB150);
}

/* ---- OPTIONS menu in the frontend (gta2_menu.c, docs/re/frontend.md) ---------------------- */

extern void sub_00453E20_gen(RECOMP_PARAMS);
void sub_00453E20(RECOMP_PARAMS)   /* builds every frontend page */
{
    uint32_t self = ctx->r_ecx;
    sub_00453E20_gen(ctx, base);
    uint32_t eax = ctx->r_eax;
    gta2_menu_frontend_built(self);
    ctx->r_eax = eax;
}

extern void sub_00455F90_gen(RECOMP_PARAMS);
void sub_00455F90(RECOMP_PARAMS)   /* picks the background picture */
{
    sub_00455F90_gen(ctx, base);
    gta2_menu_background();
}

extern void sub_004597C0_gen(RECOMP_PARAMS);
void sub_004597C0(RECOMP_PARAMS)   /* menu input step (thiscall fe) */
{
    uint32_t self = ctx->r_ecx;
    gta2_menu_input(ctx);          /* page 12: takes and clears the edge flags */
    ctx->r_ecx = self;
    sub_004597C0_gen(ctx, base);
    gta2_menu_after_input();
}

extern void sub_00457920_gen(RECOMP_PARAMS);
void sub_00457920(RECOMP_PARAMS)   /* draws the page's lines (inside Begin/EndScene) */
{
    sub_00457920_gen(ctx, base);
    uint32_t eax = ctx->r_eax;
    gta2_menu_draw(ctx);
    ctx->r_eax = eax;
}

extern void sub_00451930_gen(RECOMP_PARAMS);
void sub_00451930(RECOMP_PARAMS)   /* reads the registry Debug flags at start */
{
    sub_00451930_gen(ctx, base);
    uint32_t eax = ctx->r_eax;
    gta2_menu_apply_cheats();
    ctx->r_eax = eax;
}

/* ---- MODERN controls on foot (gta2_state.c) ----------------------------------------------- */
void gta2_modern_on_foot(uint32_t player, uint32_t ped);

extern void sub_004A5C50_gen(RECOMP_PARAMS);
void sub_004A5C50(RECOMP_PARAMS)   /* on-foot control step (thiscall player, ped; ret 4) */
{
    uint32_t player = ctx->r_ecx, ped = MEM32(ctx->r_esp + 4);
    sub_004A5C50_gen(ctx, base);
    uint32_t eax = ctx->r_eax;
    gta2_modern_on_foot(player, ped);
    ctx->r_eax = eax;
}

/* ---- the ANALOGUE feel: analog car steering (gta2_feel.c) --------------------------------------- */
void gta2_feel_car_step(void);
void gta2_feel_car_pre(void);
void gta2_feel_car_top(uint32_t car, uint32_t top);

/* ANALOGUE: in one of the three turret vehicles the right stick points the turret. The game only turns it one fixed step a
 * tick, left or right (sub_00423720: Special 1 held + left / right; the step is a u16 at 0x5E4D34 / 0x5E4D60 / 0x5E501C, left
 * adds it to the turret's Ang16 at (component + 0x10), right subtracts it; the component is found in the car's list by type id
 * 0x72 / 0x94 / 0xF8 with sub_004BE980). So each tick the angle left to the stick's direction decides left, right or nothing.
 * The stick's angle is a direction on the screen; the car's heading u16 [[car+0x50]+0] is subtracted because the turret's
 * angle is assumed relative to the body (not checked: settings.ini turret_world = 1 if it is the world's). The horn
 * edge byte is never touched. A push past the dead zone also fires. */
static int turret_type(X86Ctx *ctx, uint32_t car)   /* 0 = no turret, else 1..3 */
{
    uint32_t ecx = ctx->r_ecx, eax = ctx->r_eax;
    static const uint32_t fn[3] = { 0x004118F0u, 0x00411900u, 0x00411910u };
    int r = 0;
    for (int i = 0; i < 3 && !r; i++) {
        ctx->r_ecx = car;
        if (wr_call_guest(ctx, fn[i], 0, NULL) & 0xFF)
            r = i + 1;
    }
    ctx->r_ecx = ecx;
    ctx->r_eax = eax;
    return r;
}

static uint32_t turret_node(X86Ctx *ctx, uint32_t car, int type)
{
    static const uint32_t id[3] = { 0x72, 0x94, 0xF8 };
    uint32_t ecx = ctx->r_ecx, eax = ctx->r_eax;
    ctx->r_ecx = car;
    uint32_t arg = id[type - 1];
    uint32_t node = wr_call_guest(ctx, 0x004BE980u, 1, &arg);
    ctx->r_ecx = ecx;
    ctx->r_eax = eax;
    return node;
}

static int g_turret_on;
int gta2_turret_active(void) { return g_turret_on; }

static void gta2_turret_pre(X86Ctx *ctx)
{
    g_turret_on = 0;
    /* TURRET AIM (PR #7; always on since v0.9.1, maintainer 2026-11-28: no switch), single player only */
    if (wr_rd32(0x00673E2Cu) || gta2_pause_open() || gta2_pan_held() ||
        !gta2_player_driving())
        return;
    uint32_t ped = gta2_player_ped();
    if (!ped || !wr_mem_valid(ped, 0x170))
        return;
    uint32_t player = wr_rd32(ped + 0x15C), car = wr_rd32(ped + 0x16C);
    if (!player || !car || !wr_mem_valid(player, 0x90) || !wr_mem_valid(car, 0x90))
        return;
    uint32_t spr = wr_rd32(car + 0x50);
    if (!spr || !wr_mem_valid(spr, 4))
        return;
    int type = turret_type(ctx, car);
    if (!type)
        return;
    uint32_t node = turret_node(ctx, car, type);
    if (!node || !wr_mem_valid(node, 0x14))
        return;
    g_turret_on = 1;   /* the right stick's left / right now also press the game's own ATTACK (gta2_input.c) */
    static const uint32_t step_at[3] = { 0x005E4D34u, 0x005E4D60u, 0x005E501Cu };
    int step = (int)(wr_rd16(step_at[type - 1]) % 1440);
    if (step <= 0 || step > 200)
        step = 20;
    int turret = wr_rd16(node + 0x10) % 1440, heading = wr_rd16(spr) % 1440;

    static int world = -1;   /* settings.ini turret_world = 1 if the turret's angle is the world's, not the body's */
    if (world < 0)
        world = wr_settings_get_int("turret_world", 0) ? 1 : 0;

    float rx = 0, ry = 0;
    gta2_rstick(&rx, &ry);
    float mag = sqrtf(rx * rx + ry * ry);
    if (mag < 0.3f)   /* the dead zone: it stays, nothing fires */
        return;
    wr_wr8(player + 0x7C, 1);   /* fires while the stick is out */
    int aim = ((int)lroundf(atan2f(rx, ry) * (720.0f / 3.14159265f)) % 1440 + 1440) % 1440;   /* the screen direction */
    int want = ((world ? aim + 720 : aim - heading + 720) % 1440 + 1440) % 1440;   /* + 720: the turret's zero is the other way round */
    int d = ((want - turret + 2160) % 1440) - 720;   /* + = turn left (the game adds the step), - = right */
    static int n;
    if (n++ < 12)   /* the first aims only (review 2026-11-28: every 60 ticks for ever was log spam in a hot path) */
        wr_log("turret: type %d stick aim %d heading %d turret %d want %d diff %d step %d (%s)", type, aim, heading, turret,
               want, d, step, world ? "world" : "relative");
    if (d > -step / 2 && d < step / 2)
        return;   /* close enough: no jitter */
    wr_wr8(player + 0x81, 1);                 /* Special 1 held */
    wr_wr8(player + (d > 0 ? 0x7A : 0x7B), 1);
}

/* v0.9.1: the top speed of the player's car from the game's own car data (docs/re/gameplay_input_pause.md 3.4): the
 * limiter sub_004A1B20 clamps |phys+0x40, +0x44| to [info+0x28]; info = [[0x5E5488] + 0x404 + model * 4]
 * (sub_004327E0), model = sub_004220A0(car) (as sub_0049EC80 does). 0 = not known. */
static uint32_t car_top_speed(X86Ctx *ctx, uint32_t car)
{
    static uint32_t last_car, last_top;
    if (!car)   /* out of the car: asked again at the next one (a car's slot may hold another model later) */
        return last_car = last_top = 0;
    if (car == last_car)
        return last_top;
    uint32_t ecx = ctx->r_ecx, eax = ctx->r_eax, top = 0;
    ctx->r_ecx = car;
    uint32_t model = wr_call_guest(ctx, 0x004220A0u, 0, NULL) & 0xFF;
    ctx->r_ecx = ecx;
    ctx->r_eax = eax;
    uint32_t tab = wr_rd32(0x005E5488u);
    if (tab && wr_mem_valid(tab + 0x404 + model * 4, 4)) {
        uint32_t info = wr_rd32(tab + 0x404 + model * 4);
        if (info && wr_mem_valid(info + 0x28, 4))
            top = wr_rd32(info + 0x28);
    }
    wr_log("feel: car %08x model %u top speed %u", car, model, top);
    last_car = car;
    last_top = top;
    return top;
}

extern void sub_004A4C40_gen(RECOMP_PARAMS);
void sub_004A4C40(RECOMP_PARAMS)   /* the player's car control step (docs/re/gameplay_input_pause.md 3.3) */
{
    uint32_t ped = gta2_control_ped();
    uint32_t car = ped && wr_mem_valid(ped, 0x170) && gta2_player_driving() ? wr_rd32(ped + 0x16C) : 0;
    gta2_feel_car_top(car, car_top_speed(ctx, car));   /* the analogue gas's target speed */
    gta2_feel_car_pre();   /* ANALOGUE: the trigger pulls become the held forward / back bytes first */
    gta2_turret_pre(ctx);  /* ANALOGUE: right stick left / right = the turret (Special 1 held + left / right) */
    sub_004A4C40_gen(ctx, base);
    uint32_t eax = ctx->r_eax;
    gta2_feel_car_step();   /* after the game set the steering byte; nothing happens with the ANALOGUE feel = DEFAULT */
    ctx->r_eax = eax;
}

/* ---- ANALOGUE car physics: reverse, brake, wheel angle (issue #12; maverick-hunter's analog-physics-v2) ------------------
 * The game only knows pedal down / up and steering left / right. These wrappers run the game's own function, then hold its
 * result to the share the trigger / stick is pushed (gta2_feel.c): the reverse pedal (phys+0x60 while phys+0x94), the brake
 * pressure (phys+0x64) with the brake force derived from it, and the wheel angle (phys+0x78). Thiscall on the physics
 * object, no stack arguments. The player's own car only; 1.0 (nothing analogue pressed) leaves the game's value. */
float gta2_feel_pedal_cap(int kind);
float gta2_feel_steer_scale(void);

static int analog_phys(uint32_t phys)
{
    if (!phys || !gta2_player_driving())
        return 0;
    uint32_t ped = gta2_control_ped(), car = ped && wr_mem_valid(ped, 0x170) ? wr_rd32(ped + 0x16C) : 0;
    return car && wr_mem_valid(car, 0x60) && wr_rd32(car + 0x58) == phys && wr_mem_valid(phys, 0xB0);
}

extern void sub_0049E950_gen(RECOMP_PARAMS);
void sub_0049E950(RECOMP_PARAMS)   /* the pedal ramp: forward 0049E790, reverse 0049E7C0 (phys+0x94), off 0049E7F0 */
{
    uint32_t phys = ctx->r_ecx;
    sub_0049E950_gen(ctx, base);
    uint32_t eax = ctx->r_eax;
    if (analog_phys(phys) && wr_rd8(phys + 0x94) && !wr_rd8(phys + 0x93)) {   /* reverse only: forward = target speed */
        float cap = gta2_feel_pedal_cap(1);
        int32_t full = (int32_t)wr_rd32(0x66ABB0u), pedal = (int32_t)wr_rd32(phys + 0x60);
        int32_t lim = (int32_t)((float)full * cap);
        int32_t vx = (int32_t)wr_rd32(phys + 0x40), vy = (int32_t)wr_rd32(phys + 0x44);
        if (cap < 1.0f && full > 0 && (vx || vy) && pedal > lim)   /* standing still it may pull away */
            wr_wr32(phys + 0x60, (uint32_t)lim);
    }
    ctx->r_eax = eax;
}

extern void sub_0049E980_gen(RECOMP_PARAMS);
void sub_0049E980(RECOMP_PARAMS)   /* the brake: pressure phys+0x64 (up to [0x66AD88]), force [0x66AC28] from it */
{
    uint32_t phys = ctx->r_ecx;
    sub_0049E980_gen(ctx, base);
    uint32_t eax = ctx->r_eax;
    uint32_t st = analog_phys(phys) ? wr_rd32(phys + 0x98) : 0;
    if (analog_phys(phys) && wr_rd8(phys + 0x91) && st != 7 && st != 8) {   /* (7 / 8: the game's other branch) */
        float cap = gta2_feel_pedal_cap(2);
        int32_t lim = (int32_t)((float)(int32_t)wr_rd32(0x66AD88u) * cap), pr = (int32_t)wr_rd32(phys + 0x64);
        if (cap < 1.0f && pr > lim) {
            wr_wr32(phys + 0x64, (uint32_t)lim);
            uint32_t tbl = wr_rd32(0x66AB70u);   /* force = pressure x [[0x66AB70]+0x10], Q14 (0x0049E9C2) */
            if (tbl && wr_mem_valid(tbl + 0x10, 4))
                wr_wr32(0x66AC28u, (uint32_t)(int32_t)(((int64_t)lim * (int32_t)wr_rd32(tbl + 0x10)) >> 14));
        }
    }
    ctx->r_eax = eax;
}

extern void sub_004A16B0_gen(RECOMP_PARAMS);
void sub_004A16B0(RECOMP_PARAMS)   /* the wheel angle phys+0x78 from the direction byte phys+0xAD */
{
    uint32_t phys = ctx->r_ecx;
    sub_004A16B0_gen(ctx, base);
    uint32_t eax = ctx->r_eax;
    float sc = gta2_feel_steer_scale();
    if (sc < 1.0f && analog_phys(phys)) {
        int32_t a = (int32_t)wr_rd32(phys + 0x78);
        wr_wr32(phys + 0x78, (uint32_t)(int32_t)(((int64_t)a * (int32_t)(sc * 16384.0f)) >> 14));
    }
    ctx->r_eax = eax;
}

/* ---- issue #15: a ped's sprite with neither car nor body (thiscall ped, plain ret) ------------------------------
 * sub_00434B80 returns the car's sprite (ped+0x16C -> +0x50) or the body's (ped+0x168 -> +0x80). A mission script
 * (sub_0047A620, "is this ped in that area", 0x47A6ED / 0x47A6F9) asked for a ped that had neither - just died,
 * removed or getting in / out - and the game read guest 0x80 (play log of #15, v0.9.2, on a job). 0 is no answer:
 * the caller hands the sprite on to sub_0045BB50 -> sub_0041F180 (reads sprite+0x1C). So a blank sprite instead, at
 * 0,0,0, outside any area: the script's test says "not there" and goes on. Logged (a few times) with the caller. */
extern void sub_00434B80_gen(RECOMP_PARAMS);
void sub_00434B80(RECOMP_PARAMS)
{
    uint32_t ped = ctx->r_ecx;
    if (ped && !wr_rd32(ped + 0x16C) && !wr_rd32(ped + 0x168)) {
        static uint32_t blank;
        static int logged;
        if (!blank) {
            /* Issue #16 (Android 0.9.3, "Power Station"): sub_0041F180 (the on-screen test) reads the rect of the
             * sprite's second corner cache, [spr+0xC] +0x30..+0x44, with no test - a sprite with no caches sent it
             * to guest 0x30. So both caches ([spr+4], [spr+0xC]) point to one valid, empty cache: corners and rect
             * all 0 at the map's corner (not on screen, in no area), valid byte +0x48 = 1. */
            uint32_t cache = wr_galloc(0x50);
            blank = cache ? wr_galloc(0x100) : 0;   /* position 0,0,0 */
            for (uint32_t i = 0; blank && i < 0x100; i += 4)
                wr_wr32(blank + i, 0);
            for (uint32_t i = 0; blank && i < 0x50; i += 4)
                wr_wr32(cache + i, 0);
            if (blank) {
                wr_wr8(cache + 0x48, 1);
                wr_wr32(blank + 0x4, cache);
                wr_wr32(blank + 0xC, cache);
            }
        }
        if (blank) {
            if (logged < 5) {
                logged++;
                wr_log("ped sprite: ped %08X has no car and no body (caller %08X) - blank sprite (issue #15)", ped,
                       wr_rd32(ctx->r_esp));
            }
            ctx->r_eax = blank;
            ctx->r_esp += 4;   /* ret */
            return;
        }
    }
    sub_00434B80_gen(ctx, base);
}

/* ---- the same for a ped's x, y (thiscall ped, (int *out), ret 4) ------------------------------------------------
 * sub_00435C20 copies the body's x, y ([ped+0x168] +0x98 / +0x9C) without a test. sub_00490130 (0x004902DE) asked
 * for a ped that had no body - in a car, or getting in / out - and the game read guest 0x98 (play test 2026-12-03,
 * twice, with and without RTX). Without a body: the car sprite's x, y ([car+0x50] +0x14 / +0x18, the same Q14 world
 * units) if it has one, else 0, 0. Logged (a few times) with the caller. */
extern void sub_00435C20_gen(RECOMP_PARAMS);
void sub_00435C20(RECOMP_PARAMS)
{
    uint32_t ped = ctx->r_ecx;
    if (ped && !wr_rd32(ped + 0x168)) {
        uint32_t out = wr_rd32(ctx->r_esp + 4), car = wr_rd32(ped + 0x16C), spr = car ? wr_rd32(car + 0x50) : 0;
        static int logged;
        if (logged < 5) {
            logged++;
            wr_log("ped place: ped %08X has no body (car %08X, caller %08X) - %s", ped, car, wr_rd32(ctx->r_esp),
                   spr ? "the car's place" : "0, 0");
        }
        wr_wr32(out, spr ? wr_rd32(spr + 0x14) : 0);
        wr_wr32(out + 4, spr ? wr_rd32(spr + 0x18) : 0);
        ctx->r_eax = out;
        ctx->r_esp += 8;   /* ret 4 */
        return;
    }
    sub_00435C20_gen(ctx, base);
}

/* ---- a car's gun without a gunner and without a turret (thiscall car, (type id), ret 4) ---------------------------
 * sub_00490130 aims a shot fired by a car. With nobody at the wheel ([car+0x7C] 0) it takes the turret's angle: the
 * component 0x72 from the car's list (sub_004BE980), else 0xF8 - and the second lookup (0x00490366) is used without a
 * test: [[node]] is read as the angle (u16). Issue #15 (v1.3.2, 2026-12-06): a car with neither, the player had just got
 * in -> guest 0 read. In that case the node is a cell pointing to the car's own sprite, so the shot leaves along the
 * car's heading ([[car+0x50]+0], the same Ang16) - or angle 0 when the car has no sprite. Logged a few times. */
extern void sub_004BE980_gen(RECOMP_PARAMS);
void sub_004BE980(RECOMP_PARAMS)
{
    uint32_t car = ctx->r_ecx, ret = wr_rd32(ctx->r_esp), id = wr_rd32(ctx->r_esp + 4);
    sub_004BE980_gen(ctx, base);
    if (ctx->r_eax || ret != 0x00490366u)
        return;
    static uint32_t cell, blank;
    static int logged;
    if (!cell) {
        cell = wr_galloc(0x10);
        blank = wr_galloc(0x40);   /* a sprite with angle 0 */
        for (uint32_t i = 0; blank && i < 0x40; i += 4)
            wr_wr32(blank + i, 0);
    }
    if (!cell || !blank)
        return;
    uint32_t spr = car && wr_mem_valid(car, 0x54) ? wr_rd32(car + 0x50) : 0;
    if (!spr || !wr_mem_valid(spr, 2))
        spr = blank;
    wr_wr32(cell, spr);
    if (logged < 5) {
        logged++;
        wr_log("car gun: car %08X has no gunner and no turret (id 0x%X) - %s (issue #15)", car, id,
               spr == blank ? "angle 0" : "the car's heading");
    }
    ctx->r_eax = cell;
}

/* ---- the pause menu over the HUD ---------------------------------------------------------- */
extern void sub_004CA440_gen(RECOMP_PARAMS);
void sub_004CA440(RECOMP_PARAMS)   /* draws the HUD each frame (thiscall HUD) */
{
    gta2_camera_keys();             /* CAMERA KEYS: Page Up / Down, MODERN d-pad up / down */
    gta2_camera_distance_apply();   /* CAMERA DISTANCE: writes only when the setting changed */
    gta2_fixed_camera_apply();      /* FIXED CAMERA: the fixed height of the player's cameras */
    gta2_saveany_frame(gta2_pause_open());   /* SAVE ANYWHERE: the height-still counter */
    gta2_rumble_frame(gta2_pause_open());    /* RUMBLE: a pulse when the player takes damage */
    gta2_saveany_game_running(ctx);          /* ... and the save name after a LOAD GAME */
    if (!gta2_pause_open())
        gta2_surface_debug_step(ctx);        /* settings.ini debug_surface: SINK / BACK from CHEATS (issue #16) */
    gbh_daynight_world_end();       /* DAY / NIGHT: the world is drawn - the HUD's sprites carry the same light flag */
    int map_up = gta2_pause_map_open();   /* MAP open: no minimap, sprint bar, radio, pan arrows (maintainer 2026-12-05) */
    if (!map_up)
        gta2_radar_draw(ctx);   /* MINIMAP: over the world, under all of the game's HUD (texts, bars, panels); reads the
                             * HUD (ecx) for the subtitle */
    int mod_hooks = gta2_mods_any_hooks();   /* MODS: the HUD's draw (RTX Remix: its HUD layer) */
    if (mod_hooks)
        gta2_mods_hud_draw(1);
    sub_004CA440_gen(ctx, base);
    if (mod_hooks)
        gta2_mods_hud_draw(0);
    uint32_t eax = ctx->r_eax;
    if (!map_up) {
        gta2_radio_label_draw(ctx);   /* MIXTAPE: station + song for a moment */
        gta2_sprint_bar_draw();       /* SPRINT BAR: stamina, on foot */
        gta2_pan_arrows_draw();       /* ANALOGUE: the pan arrows */
    }
    gta2_wheel_draw(ctx);             /* WEAPON WHEEL while its button is held */
    gta2_radio_draw(ctx);             /* RADIO while RADIO NEXT is held */
    gta2_pause_draw(ctx);
    ctx->r_eax = eax;
}

extern void sub_004C9FA0_gen(RECOMP_PARAMS);
/* The HUD's navigation arrows (thiscall arrow manager, plain ret; only drawing, docs/re/minimap.md 2.3):
 * NAVIGATION ARROWS decides which of the game's arrows show. */
extern void sub_004C84C0_gen(RECOMP_PARAMS);
/* one more run of the game's arrow draw (thiscall, plain ret): the return address pushed again */
static void arrows_draw_again(RECOMP_PARAMS, uint32_t mgr, uint32_t ret)
{
    ctx->r_esp -= 4;
    MEM32(ctx->r_esp) = ret;
    ctx->r_ecx = mgr;
    sub_004C84C0_gen(ctx, base);
}

/* one draw of the arrows (first: the game's own call, its return address still on the stack). GANG ARROWS (issue #24)
 * below 100 %: the gang arrows drawn on their own after the others, their alpha x s (gbh_alpha_scale) - only drawing,
 * the visible flags (+0x2D) are put back. */
static void arrows_call(RECOMP_PARAMS, uint32_t mgr, uint32_t ret, int first, float s)
{
    uint32_t gta2_radar_arrows_gang(uint32_t mgr);
    void gbh_alpha_scale(float s);
    uint32_t g = s < 1.0f ? gta2_radar_arrows_gang(mgr) : 0;
    if (!g) {
        if (first)
            sub_004C84C0_gen(ctx, base);
        else
            arrows_draw_again(ctx, base, mgr, ret);
        return;
    }
    uint32_t other = 0;
    for (int i = 0; i < 17; i++) {
        uint32_t a = mgr + (uint32_t)i * 0x7Cu;
        if (wr_rd8(a + 0x2D) && !(g & (1u << i)))
            other |= 1u << i;
        if (g & (1u << i))
            wr_wr8(a + 0x2D, 0);
    }
    if (first)
        sub_004C84C0_gen(ctx, base);   /* the others */
    else
        arrows_draw_again(ctx, base, mgr, ret);
    for (int i = 0; i < 17; i++) {
        uint32_t a = mgr + (uint32_t)i * 0x7Cu;
        wr_wr8(a + 0x2D, (g & (1u << i)) ? 1 : (other & (1u << i)) ? 0 : wr_rd8(a + 0x2D));
    }
    gbh_alpha_scale(s);
    arrows_draw_again(ctx, base, mgr, ret);   /* the gang arrows */
    gbh_alpha_scale(1.0f);
    for (int i = 0; i < 17; i++)
        if (other & (1u << i))
            wr_wr8(mgr + (uint32_t)i * 0x7Cu + 0x2D, 1);
}

static float gang_arrow_alpha(void)
{
    /* TRANSPARENCY in 5 % steps (choice c = c x 5 %); 100 % = the old 60 % (maintainer 2026-12-06: from there on they
     * are hardly seen - the game's arrow is see-through already), so the scale runs 0 .. 0.6 */
    int c = opt_get(OPT_GANG_ARROW_ALPHA);
    return c > 0 && c <= 20 ? 1.0f - 0.03f * (float)c : 1.0f;
}

/* the arrows - on the minimap's rim, and since 2026-12-06 at the player and the screen's edge alike (maintainer) - (2026-12-03): a thin dark outline - their shape in black, shifted by
 * 1 pixel four ways - then the arrows three times over it (their colours back over the dark, the see-through grey one
 * stronger). first: the game's own call (its return address still on the stack) is the first of them. */
static void arrows_rim_draws(RECOMP_PARAMS, uint32_t mgr, uint32_t ret, int first)
{
    static const float off[4][2] = { { -1.0f, 0 }, { 1.0f, 0 }, { 0, -1.0f }, { 0, 1.0f } };
    void gbh_force_colour(uint32_t rgba);
    void gta2_radar_arrows_shift(uint32_t mgr, float dx, float dy);
    /* GANG ARROWS TRANSPARENCY: the rim arrow is stacked draws - the outline 4 shifted copies, the arrow 3 times - so
     * each draw gets the alpha that, stacked, comes to about s (1 - (1 - a)^n = s) */
    float s = gang_arrow_alpha(), s3 = 1.0f - powf(1.0f - s, 1.0f / 3.0f), s4 = 1.0f - powf(1.0f - s, 0.25f);
    for (int k = 0; k < 7; k++) {
        if (k < 4) {
            gta2_radar_arrows_shift(mgr, off[k][0], off[k][1]);
            gbh_force_colour(0x50000000u);   /* soft (maintainer: too hard and dark) */
        } else if (k == 4) {
            gta2_radar_arrows_shift(mgr, 0, 0);
            gbh_force_colour(0);
        }
        arrows_call(ctx, base, mgr, ret, k == 0 && first, k < 4 ? s4 : s3);
    }
}

void sub_004C84C0(RECOMP_PARAMS)
{
    uint32_t mgr = ctx->r_ecx;
    int gta2_radar_arrows_on_rim(void);
    uint32_t gta2_radar_arrows_rim(uint32_t mgr);
    uint32_t ret = MEM32(ctx->r_esp);
    int first = 1;   /* the game's own call (its return address on the stack) not used yet */
    /* at the player: the arrows NAVIGATION ARROWS / LEVEL EXIT ARROW want there (bit i: arrow i hidden for this draw) */
    uint32_t hidden = gta2_radar_arrows_hide(mgr);
    if (hidden != 0xFFFFFFFFu) {   /* drawn like the rim arrows (outline + three times), the same transparency */
        gta2_radar_arrows_push(ctx, mgr);   /* ARROW DISTANCE (issue #24) */
        gta2_radar_arrows_hold(mgr);
        arrows_rim_draws(ctx, base, mgr, ret, 1);
        gta2_radar_arrows_restore(mgr, hidden);
        first = 0;
    }
    /* then on the minimap's rim: the ones wanted there */
    uint32_t h2 = gta2_radar_arrows_rim(mgr);
    if (h2 != 0xFFFFFFFFu) {
        if (gta2_radar_arrows_on_rim()) {
            arrows_rim_draws(ctx, base, mgr, ret, first);
            first = 0;
        }
        gta2_radar_arrows_restore(mgr, h2);
    }
    if (first)
        ctx->r_esp += 4;   /* ret: no arrows drawn */
}

void sub_004C9FA0(RECOMP_PARAMS)   /* the game's PAUSED panel (thiscall, plain ret) */
{
    if (gta2_pause_hide_panel()) {
        ctx->r_esp += 4;   /* ret */
        return;
    }
    sub_004C9FA0_gen(ctx, base);
}

/* ---- twin-stick walking (gta2_state.c) ----------------------------------------------------- */
int gta2_twin_move_angle(uint32_t obj);
float gta2_sprint_factor(uint32_t obj);

extern void sub_0041FC20_gen(RECOMP_PARAMS);
void sub_0041FC20(RECOMP_PARAMS)   /* (u16 *angle, speed *, out dx *, out dy *) stdcall: a vector along an angle */
{
    uint32_t ret = MEM32(ctx->r_esp);
    /* the player ped's walk step / velocity from its heading (object in
     * esi, angle = [esi+0x40]); measured: 0x0049ACBA and 0x0049AEA7 */
    if ((ret == 0x0049ACBAu || ret == 0x0049AEA7u) && MEM32(ctx->r_esp + 4) == ctx->r_esi + 0x40u) {
        float f = gta2_sprint_factor(ctx->r_esi);
        if (f != 1.0f) {   /* SPRINT: the speed (arg 2, Q14) scaled for this call */
            static uint32_t sp_tmp;
            if (!sp_tmp)
                sp_tmp = wr_galloc(16);
            MEM32(sp_tmp) = (uint32_t)(int32_t)((float)(int32_t)MEM32(MEM32(ctx->r_esp + 8)) * f);
            MEM32(ctx->r_esp + 8) = sp_tmp;
        }
    }
    static int tlog = -1;   /* GTA2_TWIN_LOG=1 (dev, issue Android #7): every player move call with its site and state */
    if (tlog < 0)
        tlog = getenv("GTA2_TWIN_LOG") != NULL;
    if (tlog && ret >= 0x0049A560u && ret < 0x0049B0C5u) {
        uint32_t ped = gta2_player_ped();
        if (ped && wr_mem_valid(ped, 0x280) && wr_rd32(ped + 0x168) == ctx->r_esi)
            wr_log("twin: site %08X angle-arg %s heading %u twin %d state %u/%u surf %u pos %.2f,%.2f,%.2f", ret,
                   MEM32(ctx->r_esp + 4) == ctx->r_esi + 0x40u ? "heading" : "other", MEM16(ctx->r_esi + 0x40) % 1440,
                   gta2_twin_move_angle(ctx->r_esi), wr_rd32(ped + 0x278), wr_rd32(ped + 0x27C), wr_rd32(ped + 0x254),
                   (int32_t)wr_rd32(ped + 0x1AC) / 16384.0, (int32_t)wr_rd32(ped + 0x1B0) / 16384.0,
                   (int32_t)wr_rd32(ped + 0x1B4) / 16384.0);
    }
    if ((ret == 0x0049ACBAu || ret == 0x0049AEA7u || ret == 0x0049A80Bu) &&
        MEM32(ctx->r_esp + 4) == ctx->r_esi + 0x40u) {
        int a = gta2_twin_move_angle(ctx->r_esi);
        if (a >= 0) {
            static uint32_t tmp;
            if (!tmp)
                tmp = wr_galloc(16);
            MEM16(tmp) = (uint16_t)a;
            MEM32(ctx->r_esp + 4) = tmp;   /* move along the left stick, keep facing the right one */
        }
    }
    sub_0041FC20_gen(ctx, base);
}

/* ---- GAMEPLAY: KEEP BODIES, MORE BLOOD (gta2_gameplay.c) ----------------------------------- */

extern void sub_004454E0_gen(RECOMP_PARAMS);
static void ped_tick_inner(RECOMP_PARAMS)
{
    uint32_t ped = ctx->r_ecx;
    int keep = gta2_body_before_tick(ped);
    if (keep == 2) {   /* KEEP BODIES: its time is up - the game's own removal */
        uint32_t esp = ctx->r_esp;
        ctx->r_ecx = ped;
        wr_call_guest(ctx, 0x0043E650u, 0, NULL);
        ctx->r_esp = esp;
        ctx->r_ecx = ped;
        keep = 0;
    }
    if (!keep) {
        sub_004454E0_gen(ctx, base);
        return;
    }
    uint8_t all = MEM8(0x005E5BEAu);
    uint16_t shown = MEM16(0x005E5BF4u);
    ctx->r_ecx = ped;
    sub_004454E0_gen(ctx, base);
    MEM8(0x005E5BEAu) = all;      /* a kept body does not count against the ped limits */
    MEM16(0x005E5BF4u) = shown;
}

void sub_004454E0(RECOMP_PARAMS)   /* one ped's tick (thiscall ped) */
{
    uint32_t ped = ctx->r_ecx;
    int punch = gta2_punch_swap(ped);   /* ANALOGUE: PUNCH puts the weapon away for this tick */
    ctx->r_ecx = ped;
    ped_tick_inner(ctx, base);
    if (punch)
        gta2_punch_restore(ped);
}

extern void sub_0048BE60_gen(RECOMP_PARAMS);
void sub_0048BE60(RECOMP_PARAMS)   /* the blood pool particle's tick (thiscall particle) */
{
    uint32_t p = ctx->r_ecx;
    gta2_blood_before_tick(p);
    ctx->r_ecx = p;
    sub_0048BE60_gen(ctx, base);
}


#include "render/gta2_render.h"

extern void sub_004BE060_gen(RECOMP_PARAMS);
uint32_t g_gta2_sprite_draws;   /* sprites drawn (frame-rate experiments) */

/* DAY / NIGHT: headlights off in the day (maintainer 2026-11-27) - the game's own "light broken" mechanism, at draw
 * time only. A car's delta mask car+8 holds the lights: bit 6 / 23 = left / right headlight, 11-14 / 28-31 the
 * pop-up frames (car info +0xD flag 2); a frontal crash (sub_00422F00 corners 0 / 1) clears them and the game never
 * sets them again for that corner. sub_004BE060 itself saves and restores car+8 around its draw (0x004BE224,
 * 0x004BE2E4 / 0x004BE518), so masking it here around the call is never seen by the simulation: at night the real
 * mask is back, damaged corners stay dark, brake lights (5 / 22) are untouched. Sprite = car when spr+0x30 == 2,
 * car = spr+8; car info = [[style 0x670684]+0x5C][model car+0x84]. */
static uint32_t daylight_mask_begin(uint32_t spr, uint32_t *saved)
{
    if (!gta2_daynight_lights_off() || !wr_mem_valid(spr + 0x30, 4) || MEM32(spr + 0x30) != 2)
        return 0;
    uint32_t car = MEM32(spr + 8);
    if (!car || !wr_mem_valid(car, 0x88))
        return 0;
    /* maintainer 2026-11-27: in the day every lamp off EXCEPT the sirens and the rear lights (they are the brake
     * lights too). docs/re/car_lights.md: keep 5 / 22 (brake), 16 + 15 on siren cars (the two siren phases), 17 / 18
     * (rear emergency lamps); off 6 / 23 (headlights), the pop-up frames (car info +0xD & 2), bit 15 when it is a
     * roof lamp (+0xC & 4: bus, limos, tow truck) or a taxi sign (+0xC & 0x20) - never on a siren car (+0xC & 2 or
     * model 0x54) or a decal car (+0xC & 0x40: painted, not a lamp). Lamps painted into a base sprite (U-Jerk Truck,
     * model 69) have no bit and stay. */
    uint32_t off = (1u << 6) | (1u << 23);   /* left / right headlight */
    uint32_t style = MEM32(0x670684), tab = style ? MEM32(style + 0x5C) : 0;
    if (tab) {
        uint32_t model = MEM8(car + 0x84), ci = MEM32(tab + 4u * model);
        if (ci && wr_mem_valid(ci + 0xC, 2)) {
            uint8_t f1 = MEM8(ci + 0xC), f2 = MEM8(ci + 0xD);
            if (f2 & 2)
                off |= 0x7800u | 0xF0000000u;   /* pop-up frames 11-14 and 28-31 */
            int siren_car = (f1 & 0x02) || model == 0x54;
            if (!siren_car && !(f1 & 0x40) && (f1 & (0x04 | 0x20)))
                off |= 1u << 15;                 /* roof lamp / taxi sign */
        }
    }
    *saved = MEM32(car + 8);
    MEM32(car + 8) = *saved & ~off;
    return car;
}

/* ---- SAVE ANYWHERE: LOAD GAME's slot name (issue #6; gta2_saveany.c) ------------------------------------------
 * sub_004528A0: void __stdcall (u8 slot, char *out), ret 8 - writes "player\plyslotN.svg"; while LOAD GAME runs
 * the frontend's own load path, the save-anywhere slot "player\anyslotN.svg" instead. */
extern void sub_004528A0_gen(RECOMP_PARAMS);
void sub_004528A0(RECOMP_PARAMS)
{
    uint32_t sp = ctx->r_esp, out = MEM32(sp + 8);
    char p[48];
    if (!gta2_saveany_redirect(MEM32(sp + 4) & 0xFF, p, sizeof p)) {   /* the chosen slot (autosave or 1..10) */
        sub_004528A0_gen(ctx, base);
        return;
    }
    if (out && wr_mem_valid(out, (uint32_t)strlen(p) + 1))
        memcpy(wr_ptr(out), p, strlen(p) + 1);
    ctx->r_esp = sp + 12;   /* the original is not called (the name is ours); ret 8: return address + both args */
}

/* ---- FIXED CAMERA (issue #6; gta2_gameplay.c) ------------------------------------------------------------------
 * sub_0041EBF0 (thiscall camera; car, &x, &y, &z; ret 0x10) is the follow camera's car part: above a speed
 * threshold it adds the speed zoom (z += 16 x |v|) and the look-ahead (x / y += the lead turned by the velocity
 * heading). With FIXED CAMERA on, for the player's own cameras, the target goes back to what it was before the
 * call: no speed zoom, no lead - the car in the middle. GTA2_CAM_LOG=1 logs the largest speed raise (to tune the
 * fixed height, gta2_gameplay.c FIXED_HEIGHT_Q14). */
/* ---- CAR CAMERA (issues #25, #30; maintainer 2026-12-18) -------------------------------------------------------
 * One camera setting for driving, in the same wrapper: ORIGINAL = the game's own lead (240 / 180 px by the heading,
 * jumping in at its speed threshold), CENTRED = no lead, the car in the middle (what MANUAL CAMERA did until now),
 * LOOK-AHEAD = our own lead: the view moves ahead of the car in the driving direction, so the car sits toward the
 * screen edge it drives away from (#25). Direction = the game's own lead vector (its velocity heading: backwards
 * when reversing, gone below its threshold); length = a share of the view's half size (the widescreen rect's E =
 * (7 + z) / zoom / 2, x times the aspect: the same on screen at any zoom) by the game's speed measure (the speed
 * raise 16 x |v|: 0 below 1.5, about 5.76 at the fastest cars); glides over about 0.6 s, frame-rate independent -
 * no jump on braking, turning or reversing. Nothing reads the lead (docs/re/camera_distance.md 7); a network game
 * keeps the original (the view rect drives spawning). */
static struct { float lx, ly; uint64_t last; } g_lead[2];   /* player+0x90, player+0x208 */

static int lead_slot(uint32_t cam)
{
    uint32_t p = gta2_player();
    return p && cam == p + 0x208 ? 1 : 0;
}

static void car_lead_reset(uint32_t cam)
{
    int i = lead_slot(cam);
    g_lead[i].lx = g_lead[i].ly = 0.0f;
    g_lead[i].last = 0;
}

static void car_lead(uint32_t cam, uint32_t px, uint32_t py, int32_t gx, int32_t gy, int32_t raise)
{
    static const float k_share[] = { 0.35f, 0.5f, 0.65f };   /* SHORT / MEDIUM / FAR: of the half view at top speed */
    int i = lead_slot(cam), d = opt_get(OPT_LOOKAHEAD);
    if (d < 0 || d > 2)
        d = 1;
    float want_x = 0.0f, want_y = 0.0f;
    float len = sqrtf((float)gx * (float)gx + (float)gy * (float)gy);
    float share = ((float)raise / 16384.0f - 1.5f) / 3.0f;   /* 0 at the threshold, 1 from 4.5 up */
    int32_t zoom = (int32_t)MEM32(cam + 0xA4);
    if (len > 1.0f && share > 0.0f && zoom > 0) {
        if (share > 1.0f)
            share = 1.0f;
        int32_t E = fxmul(fxmul(0x1C000 + (int32_t)MEM32(cam + 0xA0), fxdiv(0x4000, zoom)), 0x2000);
        float s = share * k_share[d];
        want_x = (float)gx / len * s * (float)fxmul(E, cam_aspect(cam));
        want_y = (float)gy / len * s * (float)E;
    }
    uint64_t now = SDL_GetTicksNS();
    float dt = g_lead[i].last ? (float)((now - g_lead[i].last) / 1e9) : 0.0f;
    g_lead[i].last = now;
    if (dt > 0.25f)
        dt = 0.25f;
    float k = dt / (0.6f + dt);
    g_lead[i].lx += (want_x - g_lead[i].lx) * k;
    g_lead[i].ly += (want_y - g_lead[i].ly) * k;
    MEM32(px) = (uint32_t)((int32_t)MEM32(px) + (int32_t)g_lead[i].lx);
    MEM32(py) = (uint32_t)((int32_t)MEM32(py) + (int32_t)g_lead[i].ly);
}

int gta2_car_camera(void)
{
    if (wr_rd32(0x00673E2Cu))
        return CAR_CAM_ORIGINAL;   /* network game: every player the same simulation */
    int m = opt_get(OPT_CAR_CAMERA);
    return m >= CAR_CAM_ORIGINAL && m <= CAR_CAM_LOOKAHEAD ? m : CAR_CAM_CENTRED;
}

extern void sub_0041EBF0_gen(RECOMP_PARAMS);
void sub_0041EBF0(RECOMP_PARAMS)
{
    uint32_t cam = ctx->r_ecx, sp = ctx->r_esp;
    uint32_t px = 0, py = 0, pz = 0, x0 = 0, y0 = 0, z0 = 0;
    int ok = wr_mem_valid(sp + 4, 0x10);
    if (ok) {
        px = MEM32(sp + 8);
        py = MEM32(sp + 0xC);
        pz = MEM32(sp + 0x10);
        ok = px && py && pz && wr_mem_valid(px, 4) && wr_mem_valid(py, 4) && wr_mem_valid(pz, 4);
    }
    if (ok) {
        x0 = MEM32(px);
        y0 = MEM32(py);
        z0 = MEM32(pz);
    }
    sub_0041EBF0_gen(ctx, base);
    if (!ok || !gta2_is_player_camera(cam))
        return;
    static int log = -1;
    static int32_t peak;
    if (log < 0)
        log = getenv("GTA2_CAM_LOG") != NULL;
    int32_t raise = (int32_t)MEM32(pz) - (int32_t)z0;
    gta2_camera_speed_raise = raise > 0 ? raise : 0;   /* DISTANCE AT SPEED reads the game's own speed measure */
    if (log && raise > peak) {
        peak = raise;
        wr_log("camera: speed raise peak %.3f (Q14 0x%X)", peak / 16384.0, (unsigned)peak);
    }
    int32_t gx = (int32_t)MEM32(px) - (int32_t)x0, gy = (int32_t)MEM32(py) - (int32_t)y0;   /* the game's own lead */
    if (gta2_fixed_camera_on())
        MEM32(pz) = z0;   /* no speed zoom: the fixed height comes from cam+0x40 */
    int mode = gta2_car_camera();
    if (mode == CAR_CAM_ORIGINAL) {
        car_lead_reset(cam);
        return;
    }
    MEM32(px) = x0;   /* CENTRED: no lead, the car in the middle */
    MEM32(py) = y0;
    if (mode == CAR_CAM_LOOKAHEAD)
        car_lead(cam, px, py, gx, gy, raise);
    else
        car_lead_reset(cam);
}

/* ---- painted headlamps (maintainer 2026-11-27: "the right one should be off") ---------------------------------
 * Some car sprites have their lamps painted into the base picture (U-Jerk Truck, model 69): the game switches the
 * headlight delta off (day, crash damage) but the painted lamp still shines. sub_0044AEA0 applies a car sprite's
 * deltas for every cache build and in-place patch (docs/re/car_lights.md); after it, for a headlight bit (6, or 23
 * mirrored) that is OFF in the full mask being built, the delta-6 pixel positions get the body pixel two rows
 * toward the car's middle (sprites face down: a smaller row; 8-bit palette indices, safe for every remap). When
 * the bit comes on later, the in-place patch writes delta 6 over exactly these pixels; when it goes off, the cache
 * must rebuild (no subset entry has the bit) - so the picture always follows the bit. Only with DAY / NIGHT on
 * (the original look otherwise), never on pop-up cars (their lowered look is the base sprite). */
static int g_lamp_patch;   /* set per car draw in sub_004BE060: patch this car's lamps */
static int g_lamp_model;   /* that car's model (car+0x84) */

/* Models whose lamps are painted beyond the headlight delta (maintainer: "the U-Jerk Truck: all 4 lamps lit at
 * night, none in the day"): per side the painted lamp rectangles in sprite pixels (front at the bottom; the
 * image's right half is the car's left = bit 6, the left half bit 23). Off = filled from the body two rows
 * toward the middle. Rendered from wil.sty sprite 62 (docs/re/car_lights.md). */
typedef struct { uint8_t x0, x1, y0, y1; } lamp_rect;
typedef struct { int model; lamp_rect left[2], right[2]; } lamp_model;   /* left = bit 6, right = bit 23 */
static const lamp_model k_lamp_models[] = {
    { 69, { { 31, 33, 53, 55 }, { 36, 38, 52, 55 } },   /* U-Jerk Truck: inner lamp, outer corner lamp */
          { { 20, 22, 53, 55 }, { 15, 17, 52, 55 } } },
};

static const lamp_model *lamp_model_of(int model)
{
    for (size_t i = 0; i < sizeof k_lamp_models / sizeof k_lamp_models[0]; i++)
        if (k_lamp_models[i].model == model)
            return &k_lamp_models[i];
    return NULL;
}

/* body layer: the lamp area gets the nearest body pixel above it in its column (2..8 rows up, skipping transparent
 * ones - the outer corners are rounded, two rows up is outside the car there; maintainer test 11-27) */
static void lamp_rects_off(const lamp_rect *r, int n, uint32_t dst)
{
    for (int k = 0; k < n; k++)
        for (uint32_t c = r[k].x0; c <= r[k].x1; c++) {
            uint8_t v = 0;
            for (uint32_t up = 2; up <= 8 && !v && r[k].y0 >= up; up++)
                v = MEM8(dst + (r[k].y0 - up) * 256u + c);
            if (!v)   /* nothing above in this column: the neighbour column's choice */
                for (uint32_t up = 2; up <= 8 && !v && r[k].y0 >= up; up++)
                    v = MEM8(dst + (r[k].y0 - up) * 256u + (c > r[k].x0 ? c - 1 : c + 1));
            if (!v)
                continue;
            for (uint32_t y = r[k].y0; y <= r[k].y1; y++)
                if (MEM8(dst + y * 256u + c))   /* keep transparent pixels (a dent may have cut the corner) */
                    MEM8(dst + y * 256u + c) = v;
        }
}

/* GTA2_LAMP_DUMP=1: a lamp-model car's picture before / after the lamp patch as data/lampdump_<n>_<layer>_<pre|post>.pgm
 * (8-bit palette indices as grey, 64 rows; the first 24 builds) - which pixels the patch really changed */
static void lamp_dump(uint32_t dst, uint32_t w, int light_layer, const char *when)
{
    static int on = -1, n;
    if (on < 0)
        on = getenv("GTA2_LAMP_DUMP") != NULL;
    if (!on || n >= 48 || !w || w > 256)
        return;
    char path[1200];
    snprintf(path, sizeof path, "%s/lampdump_%02d_%s_%s.pgm", g_wr_paths.data, n / 2, light_layer ? "light" : "body",
             when);
    if (when[1] == 'o')   /* "post": the pair is complete */
        n += 2;
    FILE *f = fopen(path, "wb");
    if (!f)
        return;
    fprintf(f, "P5\n%u 64\n255\n", w);
    for (uint32_t y = 0; y < 64; y++)
        for (uint32_t x = 0; x < w; x++)
            fputc(MEM8(dst + y * 256u + x), f);
    fclose(f);
}

/* the lamp's lit colour: the first non-zero pixel of the sprite's headlight delta 6 (the game's own lit lamp) */
static uint8_t lamp_lit_index(uint32_t spr)
{
    uint32_t style = MEM32(0x670684), tbl = style ? MEM32(style + 0x54) : 0, e;
    if (!tbl || spr >= MEM16(tbl) || !(e = MEM32(tbl + 4 + 4 * spr)) || MEM8(e + 2) <= 6)
        return 0;
    uint32_t rec = e + 4 + 6 * 8, p = MEM32(rec), end = p + MEM16(rec + 4);
    if (!p || !wr_mem_valid(p, end - p))
        return 0;
    while (p + 3 <= end) {
        uint32_t len = MEM8(p + 2);
        for (uint32_t j = 0; j < len; j++)
            if (MEM8(p + 3 + j))
                return MEM8(p + 3 + j);
        p += 3 + len;
    }
    return 0;
}

/* light layer (lighting on: sub_004BE060 draws the body, then a layer of only the light deltas over a transparent
 * base): a side whose headlight is on gets its whole painted lamps there in the lit colour - all four lamps glow
 * at night, not only the delta's few pixels */
static void lamp_rects_on(const lamp_rect *r, int n, uint32_t dst, uint8_t lit)
{
    for (int k = 0; k < n; k++)
        for (uint32_t y = r[k].y0; y <= r[k].y1; y++)
            for (uint32_t c = r[k].x0; c <= r[k].x1; c++)
                MEM8(dst + y * 256u + c) = lit;
}

static void lamp_off(uint32_t spr, uint32_t dst, uint32_t w, int mirror)
{
    uint32_t style = MEM32(0x670684), tbl = style ? MEM32(style + 0x54) : 0, e, cur = 0, n = 0;
    uint16_t pos[256];
    uint8_t top[256];
    if (!tbl || spr >= MEM16(tbl) || !(e = MEM32(tbl + 4 + 4 * spr)) || MEM8(e + 2) <= 6)
        return;
    uint32_t rec = e + 4 + 6 * 8, p = MEM32(rec), end = p + MEM16(rec + 4);
    if (!p || !wr_mem_valid(p, end - p))
        return;
    memset(top, 0xFF, sizeof top);
    while (p + 3 <= end && n < 256) {   /* {u16 skip, u8 len, len bytes} (sub_004C0290) */
        uint32_t len = MEM8(p + 2);
        cur += MEM16(p);
        for (uint32_t j = 0; j < len && n < 256; j++, cur++) {
            uint32_t r = cur >> 8, c = cur & 0xFF;
            pos[n++] = (uint16_t)cur;
            if (r < top[c])
                top[c] = (uint8_t)r;
        }
        p += 3 + len;
    }
    for (uint32_t i = 0; i < n; i++) {
        uint32_t r = pos[i] >> 8, c = pos[i] & 0xFF, cm = mirror ? w - 1 - c : c;   /* sub_004C02D0's mirror */
        if (top[c] < 2 || cm >= 256)
            continue;
        uint8_t v = MEM8(dst + (top[c] - 2u) * 256u + cm);
        if (v)   /* 0 = transparent: leave it */
            MEM8(dst + r * 256u + cm) = v;
    }
}

extern void sub_0044AEA0_gen(RECOMP_PARAMS);
void sub_0044AEA0(RECOMP_PARAMS)   /* applies a car sprite's deltas (stdcall 4 args, ecx = the full mask*) */
{
    uint32_t sp = ctx->r_esp;   /* the args before _gen pops them: +4 u16* sprite, +8 dest, +0xC mask*, +0x10 u8* w */
    int on = g_lamp_patch;
    uint32_t spr = 0, dst = 0, w = 0, full = 0;
    if (on && wr_mem_valid(sp + 4, 0x10) && ctx->r_ecx) {
        spr = MEM16(MEM32(sp + 4));
        dst = MEM32(sp + 8);
        w = MEM8(MEM32(sp + 0x10));
        full = MEM32(ctx->r_ecx);
    } else {
        on = 0;
    }
    sub_0044AEA0_gen(ctx, base);
    if (on && dst && w) {
        uint32_t eax = ctx->r_eax;
        const lamp_model *lm = lamp_model_of(g_lamp_model);
        if (lm) {   /* painted lamps known per model: the whole lamp per side follows its headlight bit */
            /* light layer = a transparent base with only light deltas: the middle column is empty from top to
             * bottom (lamps and brake lights sit off-centre); the body layer has the car there. (The sprite's
             * height byte after the width was not reliable: the body was taken for the light layer - test 11-27.) */
            int light_layer = 1;
            for (uint32_t y = 0; y < 64 && light_layer; y++)
                if (MEM8(dst + y * 256u + w / 2))
                    light_layer = 0;
            static int lamp_log = -1;
            if (lamp_log < 0)
                lamp_log = getenv("GTA2_LIGHT_LOG") != NULL;
            if (lamp_log)
                wr_log("lamps: model %d sprite %u w %u %s layer, mask %08X", g_lamp_model, spr, w,
                       light_layer ? "light" : "body", full);
            lamp_dump(dst, w, light_layer, "pre");
            if (light_layer) {
                /* all four only at full night; sunrise / sunset: the game's own headlight delta alone - the two
                 * middle lamps, as the original (maintainer 2026-11-27). The light layer's cache key holds the
                 * light bits only, so a change of phase must not reuse it: the hour decides per build, and the
                 * game rebuilds when the bits change (day <-> sunset); sunset -> night keeps the bits, so the
                 * sub_004BE060 wrapper sets bit 18 for the draw at full night (a lamp-model car has no delta 18
                 * and the game never sets it there: in the light mask 0xC78060, so the light layer's key changes) */
                uint8_t lit = (full & (1u << 18)) ? lamp_lit_index(spr) : 0;   /* bit 18 = full night marker */
                if (lit && (full & (1u << 6)))
                    lamp_rects_on(lm->left, 2, dst, lit);
                if (lit && (full & (1u << 23)))
                    lamp_rects_on(lm->right, 2, dst, lit);
            } else {
                if (!(full & (1u << 6)))
                    lamp_rects_off(lm->left, 2, dst);
                if (!(full & (1u << 23)))
                    lamp_rects_off(lm->right, 2, dst);
            }
            lamp_dump(dst, w, light_layer, "post");
        } else {    /* else: the headlight delta's own pixels */
            if (!(full & (1u << 6)))
                lamp_off(spr, dst, w, 0);
            if (!(full & (1u << 23)))
                lamp_off(spr, dst, w, 1);
        }
        ctx->r_eax = eax;
    }
}

/* GTA2_LIGHT_LOG=1: the player's car's delta mask (car+8), light flags (car+0xA4), model and car info flags in the
 * log whenever one changes - which bits a model lights, which ones a crash clears (docs/re/car_lights.md) */
static void light_log(uint32_t spr)
{
    static int on = -1;
    static uint32_t last_car, last_mask, last_a4;
    if (on < 0)
        on = getenv("GTA2_LIGHT_LOG") != NULL;
    if (!on || !wr_mem_valid(spr + 0x30, 4) || MEM32(spr + 0x30) != 2)
        return;
    uint32_t car = MEM32(spr + 8), ped = gta2_player_ped();
    if (!car || !ped || !wr_mem_valid(ped, 0x170) || MEM32(ped + 0x16C) != car || !wr_mem_valid(car, 0xA8))
        return;
    uint32_t mask = MEM32(car + 8), a4 = MEM32(car + 0xA4), model = MEM8(car + 0x84);
    if (car == last_car && mask == last_mask && a4 == last_a4)
        return;
    uint32_t style = MEM32(0x670684), tab = style ? MEM32(style + 0x5C) : 0, ci = tab ? MEM32(tab + 4u * model) : 0;
    int cic = ci && wr_mem_valid(ci + 0xC, 2) ? MEM8(ci + 0xC) : -1, cid = ci && wr_mem_valid(ci + 0xD, 1) ? MEM8(ci + 0xD) : -1;
    wr_log("lights: car %08X model %u mask %08X a4 %08X state %u ci+C %02X ci+D %02X (day off %d)", car, model, mask,
           a4, MEM32(car + 0x9C), cic & 0xFF, cid & 0xFF, gta2_daynight_lights_off());
    last_car = car;
    last_mask = mask;
    last_a4 = a4;
}

/* the sprite object sub_004BE060 is drawing (0 outside it): gbh.c reads what it is (car / person) where the picture
 * alone does not say - a car with a door open is drawn from a copy the game builds with the delta in it */
uint32_t g_gta2_object_drawing;

void sub_004BE060(RECOMP_PARAMS)   /* draws one sprite through gbh_DrawQuad (thiscall sprite) */
{
    g_gta2_sprite_draws++;
    float sc, ti, al;
    uint32_t spr = ctx->r_ecx;
    g_gta2_object_drawing = spr;
    if (gta2_mods_any_hooks())   /* MODS: the sprite object being drawn (RTX Remix: world sprites in 3D) */
        gta2_mods_object_draw(spr);
    light_log(spr);
    uint32_t lights_saved = 0, lights_car = daylight_mask_begin(spr, &lights_saved);
    g_lamp_patch = 0;   /* painted headlamps follow the bits: DAY / NIGHT on, a car, not a pop-up car */
    if (opt_get(OPT_DAY_NIGHT) && wr_mem_valid(spr + 0x30, 4) && MEM32(spr + 0x30) == 2) {
        uint32_t car = MEM32(spr + 8), style = MEM32(0x670684), tab = style ? MEM32(style + 0x5C) : 0;
        uint32_t ci = car && tab && wr_mem_valid(car + 0x84, 1) ? MEM32(tab + 4u * MEM8(car + 0x84)) : 0;
        g_lamp_patch = ci && wr_mem_valid(ci + 0xD, 1) && !(MEM8(ci + 0xD) & 2);
        g_lamp_model = g_lamp_patch ? MEM8(car + 0x84) : -1;
        /* lamp-model cars, for this draw only: bit 20 always (the body layer's mask is then never 0 - with 0 the
         * game builds the body without sub_0044AEA0 and the painted lamps stayed in the day, test 11-27; no delta
         * 20 on these cars, not in the light mask), bit 18 at full night (the light layer paints all four lamps) */
        if (g_lamp_patch && lamp_model_of(g_lamp_model)) {
            if (!lights_car) {
                lights_car = car;
                lights_saved = MEM32(car + 8);
            }
            MEM32(car + 8) |= 1u << 20;
            if (gta2_daynight_full_night())
                MEM32(car + 8) |= 1u << 18;
        }
    }
    int moved = gta2_fps_sprite_before(spr);   /* FRAME RATE: blended position */
    gta2_sprite_look(spr, &sc, &ti, &al);
    if (sc == 1.0f && ti == 1.0f && al == 1.0f) {
        sub_004BE060_gen(ctx, base);
    } else {
        g_port_quad_scale = sc;
        g_port_quad_tint = ti;
        g_port_quad_alpha = al;
        sub_004BE060_gen(ctx, base);   /* its quads are changed as they are emitted */
        g_port_quad_scale = g_port_quad_tint = g_port_quad_alpha = 1.0f;
    }
    if (moved)
        gta2_fps_sprite_after(spr);
    if (lights_car)
        MEM32(lights_car + 8) = lights_saved;   /* the real lights back */
    g_lamp_patch = 0;
    g_gta2_object_drawing = 0;
    if (gta2_mods_any_hooks())
        gta2_mods_object_draw(0);   /* MODS: the draw is over */
}

/* 0x00421000 a sprite from the pool (ecx = pool, the free list at [pool]): FRAME RATE forgets what
 * was drawn at this address before, so a reused slot never slides from the old object. */
extern void sub_00421000_gen(RECOMP_PARAMS);
void sub_00421000(RECOMP_PARAMS)
{
    sub_00421000_gen(ctx, base);
    gta2_fps_sprite_born(ctx->r_eax);
}

/* 0x004411B0 the pedestrian death handler (thiscall ped): every death ends here. MODS see the ped before the
 * handler runs (gta2-rtx-remix patched its first instructions for that); the game's registers are kept. */
extern void sub_004411B0_gen(RECOMP_PARAMS);
void sub_004411B0(RECOMP_PARAMS)
{
    if (gta2_mods_any_hooks()) {
        uint32_t r[7] = { ctx->r_eax, ctx->r_ecx, ctx->r_edx, ctx->r_ebx, ctx->r_esi, ctx->r_edi, ctx->r_ebp };
        gta2_mods_ped_death(ctx->r_ecx);
        ctx->r_eax = r[0]; ctx->r_ecx = r[1]; ctx->r_edx = r[2]; ctx->r_ebx = r[3];
        ctx->r_esi = r[4]; ctx->r_edi = r[5]; ctx->r_ebp = r[6];
    }
    sub_004411B0_gen(ctx, base);
}

/* ---- PEDESTRIANS 1x..4x (gta2_gameplay.c) ------------------------------------------------ */
extern void sub_004416B0_gen(RECOMP_PARAMS);
void sub_004416B0(RECOMP_PARAMS)   /* the ped manager's constructor: a new game */
{
    sub_004416B0_gen(ctx, base);
    uint32_t eax = ctx->r_eax;   /* the new manager (the caller stores it in [0x5E5BC0]) */
    gta2_peds_game_start(ctx, eax);
    ctx->r_eax = eax;
}

extern void sub_00403890_gen(RECOMP_PARAMS);
void sub_00403890(RECOMP_PARAMS)   /* ped pool pop (thiscall pool): it had no test for an empty pool */
{
    if (!MEM32(ctx->r_ecx) && !(ctx->r_ecx == MEM32(0x005E5BBCu) && gta2_peds_grow(ctx))) {
        static int n;
        if (n++ < 5)
            wr_log("pedestrians: ped pool empty - no new ped");
        ctx->r_eax = 0;
        ctx->r_esp += 4;   /* ret */
        return;
    }
    sub_00403890_gen(ctx, base);
}

extern void sub_004415E0_gen(RECOMP_PARAMS);
void sub_004415E0(RECOMP_PARAMS)   /* the ambient ped spawner (plain ret) */
{
    int k = gta2_ped_factor();
    if (getenv("WR_GAMEPLAY_LOG")) {
        static int n;
        uint32_t m = MEM32(0x005E5BC0u);
        if (m && n++ % 150 == 0)
            wr_log("pedestrians: %u ambient, %u on screen (cap %u, %dx)", MEM8(0x005E5BEAu), MEM8(m + 6), MEM16(m), k);
    }
    if (k == 1) {
        sub_004415E0_gen(ctx, base);
        return;
    }
    uint32_t ret = MEM32(ctx->r_esp), mgr = MEM32(0x005E5BC0u);
    for (int i = 0; i < k && mgr; i++) {
        if (!gta2_peds_spawn_ok())
            break;   /* keep room for the game's unchecked allocations */
        uint8_t shown = MEM8(mgr + 6);
        MEM8(mgr + 6) = (uint8_t)(shown / k);   /* on-screen cap: density / 25 * K */
        uint32_t sp = ctx->r_esp;
        MEM32(ctx->r_esp) = ret;
        sub_004415E0_gen(ctx, base);           /* pops its return address */
        ctx->r_esp = sp;
        MEM8(mgr + 6) = shown;
    }
    ctx->r_esp += 4;   /* ret */
}

/* ---- TRAFFIC 1x..4x (gta2_gameplay.c) ------------------------------------------------------ */
extern void sub_004B4A60_gen(RECOMP_PARAMS);
void sub_004B4A60(RECOMP_PARAMS)   /* the traffic generator for one player camera */
{
    int k = gta2_traffic_factor();
    uint32_t m = MEM32(0x005E4CA4u);
    if (k == 1 || !m) {
        sub_004B4A60_gen(ctx, base);
        return;
    }
    /* the cap "+0x40 + +0x28 == 16" sees the counts divided by K */
    int32_t a = (int32_t)MEM32(m + 0x40), b = (int32_t)MEM32(m + 0x28), total = a + b;
    int32_t sa = 0, sb = total >= 16 * k ? 16 : total / k;
    MEM32(m + 0x40) = (uint32_t)sa;
    MEM32(m + 0x28) = (uint32_t)sb;
    sub_004B4A60_gen(ctx, base);
    uint32_t eax = ctx->r_eax;
    MEM32(m + 0x40) = (uint32_t)(a + ((int32_t)MEM32(m + 0x40) - sa));   /* plus what it spawned */
    MEM32(m + 0x28) = (uint32_t)(b + ((int32_t)MEM32(m + 0x28) - sb));
    ctx->r_eax = eax;
}


/* ==== MIXTAPE in the car radio (gta2_mixtape.c, docs/re/radio.md section 7) ==== */
extern void sub_004B2CD0_gen(RECOMP_PARAMS);
void sub_004B2CD0(RECOMP_PARAMS)   /* radio key (thiscall mgr, dir): posts the change request */
{
    sub_004B2CD0_gen(ctx, base);
    gta2_radio_after_key();
}

extern void sub_004B2420_gen(RECOMP_PARAMS);
void sub_004B2420(RECOMP_PARAMS)   /* the station change: MIXTAPE after the last station */
{
    gta2_radio_cycle(ctx, sub_004B2420_gen, base);
}

extern void sub_004B1E40_gen(RECOMP_PARAMS);
void sub_004B1E40(RECOMP_PARAMS)   /* radio volume / static per tick: the game station muted under MIXTAPE */
{
    gta2_radio_before_volume();
    sub_004B1E40_gen(ctx, base);
    if (gta2_mixtape_audible() || gta2_radio_noise_on() || gta2_radio_off_now()) {
        uint32_t r[6] = { ctx->r_eax, ctx->r_ecx, ctx->r_edx, ctx->r_ebx, ctx->r_esi, ctx->r_edi };
        uint32_t a[2] = { 0, 0 };   /* slot 0, volume 0 */
        ctx->r_ecx = 0x0066C950u;
        wr_call_guest(ctx, 0x004B6890u, 2, a);
        ctx->r_eax = r[0]; ctx->r_ecx = r[1]; ctx->r_edx = r[2];
        ctx->r_ebx = r[3]; ctx->r_esi = r[4]; ctx->r_edi = r[5];
    }
}

extern void sub_004B2D50_gen(RECOMP_PARAMS);
void sub_004B2D50(RECOMP_PARAMS)   /* the radio's tick */
{
    sub_004B2D50_gen(ctx, base);
    gta2_radio_after_tick();
    gta2_radio_tick(ctx);   /* RADIO: tuning, REMEMBER RADIO STATION */
}

extern void sub_004B1D80_gen(RECOMP_PARAMS);
void sub_004B1D80(RECOMP_PARAMS)   /* the radio stops (level end, frontend music) */
{
    sub_004B1D80_gen(ctx, base);
    gta2_radio_stopped();
}


/* ==== text in languages the game fonts cannot draw (gta2_text.c, docs/re/text.md) ==== */
extern void sub_004CC100_gen(RECOMP_PARAMS);
void sub_004CC100(RECOMP_PARAMS)   /* the text drawer (stdcall, 9 args): our glyphs between the game's */
{
    gta2_text_draw(ctx);   /* draws a string with our characters itself and leaves the drawer an empty one */
    sub_004CC100_gen(ctx, base);
}

extern void sub_004BF570_gen(RECOMP_PARAMS);
void sub_004BF570(RECOMP_PARAMS)   /* a glyph's width (thiscall style, (u16 *font, u16 *ch), ret 8) */
{
    uint16_t w;
    if (gta2_text_width(ctx, &w)) {
        uint32_t ch = MEM32(ctx->r_esp + 8), keep = MEM16(ch);
        MEM16(ch) = 'A';                  /* a safe character for the original's table read ... */
        sub_004BF570_gen(ctx, base);      /* ... which does the ret 8 */
        MEM16(ch) = (uint16_t)keep;
        ctx->r_eax = (ctx->r_eax & 0xFFFF0000u) | w;
        return;
    }
    sub_004BF570_gen(ctx, base);
}

extern void sub_004C21A0_gen(RECOMP_PARAMS);
void sub_004C21A0(RECOMP_PARAMS)   /* upper case of one character (thiscall gxt, (u16 c), ret 4) */
{
    uint16_t u;
    if (gta2_text_upper((uint16_t)MEM32(ctx->r_esp + 4), &u)) {
        ctx->r_eax = (ctx->r_eax & 0xFFFF0000u) | u;
        ctx->r_esp += 8;   /* ret 4 */
        return;
    }
    sub_004C21A0_gen(ctx, base);
}

extern void sub_004C2620_gen(RECOMP_PARAMS);
void sub_004C2620(RECOMP_PARAMS)   /* the GXT object's ctor (thiscall): it accepts only e f g i s j */
{
    uint32_t self = ctx->r_ecx;
    sub_004C2620_gen(ctx, base);
    gta2_text_after_gxt_ctor(self);
}

/* the game's tick length (thiscall Game, ms in eax; 33, read at 0x00462B27 for the next tick's time): WEAPON WHEEL's
 * slow motion stretches it in single player (gta2_wheel.c); the frame blend follows (gta2_framerate.c) */
extern void sub_0045A460_gen(RECOMP_PARAMS);
uint32_t g_gta2_tick_ms = 33;
void sub_0045A460(RECOMP_PARAMS)
{
    sub_0045A460_gen(ctx, base);
    ctx->r_eax = gta2_wheel_tick_ms(ctx->r_eax);
    g_gta2_tick_ms = ctx->r_eax ? ctx->r_eax : 33;
}

/* ---- patch 1.03's script fixes (gta2_scrfix.c) ------------------------------------------------------------------
 * sub_0047F280 (thiscall script manager, (const char *name), ret 4) reads the level's main script; sub_00475E90
 * (thiscall, (name, u16 *out), ret 8) a mission's, from the file or the preload cache. After each the fixes go in,
 * before the declarations' pass (sub_00481400) and before the mission runs. */
void gta2_scrfix_main(void);
void gta2_scrfix_mission(void);
extern void sub_0047F280_gen(RECOMP_PARAMS);
void sub_0047F280(RECOMP_PARAMS)
{
    sub_0047F280_gen(ctx, base);
    gta2_scrfix_main();
}
extern void sub_00475E90_gen(RECOMP_PARAMS);
void sub_00475E90(RECOMP_PARAMS)
{
    uint32_t eax;
    sub_00475E90_gen(ctx, base);
    eax = ctx->r_eax;
    gta2_scrfix_mission();
    ctx->r_eax = eax;
}
