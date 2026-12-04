/*
 * GTA 2 Recompiled - SAVE ANYWHERE (GTA 2 issue #6; maintainer 2026-11-28): SAVE GAME in the pause menu, LOAD GAME
 * in the main menu. docs/re/save_anywhere.md.
 *
 * The game's own save writer (sub_0047EF40, as the church - script opcode 0x1B6 - calls it) already stores the
 * player's real position; on load the player is created there (sub_00477140). So SAVE GAME calls that writer with
 * a slot of our own, player\anyslotN.svg (N = the profile slot) - the church save player\plyslotN.svg and the
 * game's RESUME SAVED STATUS stay untouched, a death still goes back to the church save. Free (the church costs
 * $50,000). Refused (maintainer): on a job, wanted, in a car, in water or falling - and conservatively anything but
 * plain standing / walking on foot. LOAD GAME runs the frontend's own load path with the slot name redirected
 * (wrapper of sub_004528A0) and starts the game.
 */
#include "wr.h"
#include "recomp_types.h"
#include "gta2_state.h"
#include "gta2_saveany.h"
#include "gta2_options.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FN_SAVE_GAME   0x0047EF40u   /* thiscall script [0x6644BC], (const char *path), ret 4 */
#define FN_HUD_MSG     0x004C6750u   /* thiscall [0x672F40]+0xE4, (1, char *gxt key): the HUD's message line */
#define FN_SAVE_NAME   0x0045E470u   /* thiscall 0x5EC070, (const char *name): the area's save name (+0x300) */
#define FN_SLOT_EXISTS 0x00452940u   /* thiscall fe, (u8 slot) -> al: the slot's file exists */
#define FN_LOAD_HEADER 0x00455850u   /* thiscall fe: reads the save's header, sets the level manager */
#define SCRIPT_PTR     0x006644BCu
#define HUD_PTR        0x00672F40u
#define GAME_SETUP     0x005EC070u   /* +0x300 save name, +0x402 bonus area, +0x403 profile slot */

static uint32_t call_this(X86Ctx *ctx, uint32_t fn, uint32_t self, int n, const uint32_t *args)
{
    uint32_t ecx = ctx->r_ecx;
    ctx->r_ecx = self;
    uint32_t r = wr_call_guest(ctx, fn, n, args);
    ctx->r_ecx = ecx;
    return r;
}

static uint32_t g_buf;   /* guest text buffer (path / gxt key) */

static uint32_t guest_text(const char *s)
{
    if (!g_buf)
        g_buf = wr_galloc(64);
    if (!g_buf)
        return 0;
    size_t n = strlen(s) + 1;
    memcpy(wr_ptr(g_buf), s, n > 64 ? 64 : n);
    return g_buf;
}

static unsigned profile_slot(void) { return wr_rd8(GAME_SETUP + 0x403); }

static void slot_path(char *out, size_t n) { snprintf(out, n, "player\\anyslot%u.svg", profile_slot()); }

/* ---- falling: the height must stand still for a while before the pause opened ---------------------------- */
static uint32_t g_zlast;
static int g_zstable;

/* ---- SURFACE WATCH + debug sink (GTA 2 issue #16; maintainer 2026-12-01) -----------------------------------------
 * The ground type under the player, ped+0x254 (0 air, 1 road, 2 pavement, 3 field, 4 water ...): in the reporter's log
 * every line after loading the save made while stuck under the city said surface 0, normal play surface 1. To learn
 * whether "standing still on air" means "under the city", each change of the value while the player stands on foot
 * goes into the log (max 60 lines a run). settings.ini debug_surface = 1 adds two CHEATS lines that put the player one
 * block below where he stands and back, to check the log and how the game behaves there. */
#define FN_SPRITE_SETPOS 0x00420600u   /* thiscall sprite, (x, y, z) Q14, ret 0xC (sub_00433880 calls it) */

static int g_sink_pending;   /* +1 sink, -1 back: done at the next frame in play */
static int32_t g_sink_from_z;
static int g_sink_done;
static uint64_t g_sink_ms;   /* when the last debug sink / level was done: the air rescue waits 3 s after it */

static int32_t g_abs_z;      /* g_sink_pending 2: put the player on this z (blocks * 0x4000) */
void gta2_surface_debug(int dir) { g_sink_pending = dir; }

/* dev only (debug_surface = 1): <WR_ROOT>/data/debug_z.txt with a block level (e.g. "0") puts the player on foot
 * on that level at the next frame in play; the file is removed once read (polled every 30 frames) */
static void debug_z_file(void)
{
    static int tick, on = -1;
    if (on < 0)
        on = wr_settings_get_int("debug_surface", 0) != 0;
    if (!on || ++tick < 30)
        return;
    tick = 0;
    const char *r = getenv("WR_ROOT");
    char p[1100];
    snprintf(p, sizeof p, "%s/data/debug_z.txt", r && *r ? r : ".");
    FILE *f = fopen(p, "r");
    if (!f)
        return;
    double lv = 0;
    int ok = fscanf(f, "%lf", &lv) == 1;
    fclose(f);
    remove(p);
    if (ok && lv >= 0 && lv <= 8) {
        g_abs_z = (int32_t)(lv * 0x4000);
        g_sink_pending = 2;
        wr_log("surface debug: debug_z.txt asks for level %.2f", lv);
    }
}

static uint32_t ped_sprite(uint32_t ped)
{
    uint32_t obj = wr_rd32(ped + 0x168);
    if (!obj || wr_rd32(ped + 0x16C) || !wr_mem_valid(obj, 0x84))
        return 0;
    uint32_t spr = wr_rd32(obj + 0x80);
    return spr && wr_mem_valid(spr, 0x20) ? spr : 0;
}

static void surface_watch(uint32_t ped)
{
    static uint32_t last = 0xFFFFFFFFu, last_ped;
    static int logged;
    if (!ped || !wr_mem_valid(ped, 0x2A0) || !ped_sprite(ped)) {
        last = 0xFFFFFFFFu;
        return;
    }
    uint32_t s = wr_rd32(ped + 0x254);
    if (ped != last_ped) {
        last_ped = ped;
        last = s;
    } else if (s != last) {
        if (logged < 60) {
            logged++;
            wr_log("surface: %u -> %u at %.2f,%.2f,%.2f state %u/%u still %d frames", last, s,
                   (int32_t)wr_rd32(ped + 0x1AC) / 16384.0, (int32_t)wr_rd32(ped + 0x1B0) / 16384.0,
                   (int32_t)wr_rd32(ped + 0x1B4) / 16384.0, wr_rd32(ped + 0x278), wr_rd32(ped + 0x27C), g_zstable);
        }
        last = s;
    }
}

/* ---- AIR RESCUE (issue #16): on foot with surface 0 (air) and either below level 0 or standing still on air, the
 * player is put back on the last safe spot (on foot, real ground, height still); a save made while stuck has none -
 * then the same x/y at level 2 (street level in the test, 12-01). Never while a debug sink is wanted. */
static int32_t g_safe_x, g_safe_y, g_safe_z;
static uint32_t g_safe_ped;
static int g_rescue_count;
static uint64_t g_rescue_quiet_ms;   /* no rescue before this: after a LOAD GAME the surface (ped+0x254) says air for
                                      * ~1 s at the restored spot (12-01: one harmless rescue onto the same spot) */

static int rescue_check(X86Ctx *ctx, uint32_t ped, uint32_t spr)
{
    uint32_t surf = wr_rd32(ped + 0x254);
    int32_t x = (int32_t)wr_rd32(spr + 0x14), y = (int32_t)wr_rd32(spr + 0x18), z = (int32_t)wr_rd32(spr + 0x1C);
    if (surf != 0) {
        /* real ground (not water), height still - by the ped's own height too: right after a debug sink / LEVEL the
         * sprite is already down while ped+0x1B4 and the surface still say the old spot (12-01: a rescue loop put the
         * player back on air every second) */
        if (surf != 4 && g_zstable >= 15 && z >= 0 && z == (int32_t)wr_rd32(ped + 0x1B4) &&
            !(g_sink_done && SDL_GetTicks() - g_sink_ms < 1000)) {
            g_safe_x = x, g_safe_y = y, g_safe_z = z, g_safe_ped = ped;
        }
        return 0;
    }
    static int wait_ms = -1;   /* settings.ini debug_rescue_wait (s, dev): how long a debug sink is left alone */
    if (wait_ms < 0)
        wait_ms = 1000 * wr_settings_get_int("debug_rescue_wait", 3);
    if (g_sink_done && SDL_GetTicks() - g_sink_ms < (uint64_t)wait_ms)   /* a debug sink just now: let the test show */
        return 0;
    if (g_sink_ms && SDL_GetTicks() - g_sink_ms < 500)   /* any debug move (also BACK): the surface follows a frame late */
        return 0;
    if (SDL_GetTicks() < g_rescue_quiet_ms)
        return 0;
    if (!(z < 0 || g_zstable >= 60))
        return 0;   /* a normal fall or jump */
    int have = g_safe_ped == ped;
    uint32_t a[3] = { (uint32_t)(have ? g_safe_x : x), (uint32_t)(have ? g_safe_y : y),
                      (uint32_t)(have ? g_safe_z : 2 * 0x4000) };
    uint32_t ecx = ctx->r_ecx;
    ctx->r_ecx = spr;
    wr_call_guest(ctx, FN_SPRITE_SETPOS, 3, a);
    ctx->r_ecx = ecx;
    g_zstable = 0;
    if (g_rescue_count < 20) {
        g_rescue_count++;
        wr_log("air rescue: on air at %.2f,%.2f,%.2f (state %u/%u) -> %s %.2f,%.2f,%.2f", x / 16384.0, y / 16384.0,
               z / 16384.0, wr_rd32(ped + 0x278), wr_rd32(ped + 0x27C), have ? "last safe spot" : "level 2 here",
               (int32_t)a[0] / 16384.0, (int32_t)a[1] / 16384.0, (int32_t)a[2] / 16384.0);
    }
    return 1;
}

void gta2_surface_debug_step(X86Ctx *ctx)
{
    debug_z_file();
    if (!g_sink_pending) {
        uint32_t ped = gta2_player_ped(), spr = ped && wr_mem_valid(ped, 0x2A0) ? ped_sprite(ped) : 0;
        if (spr)
            rescue_check(ctx, ped, spr);
        return;
    }
    int dir = g_sink_pending;
    g_sink_pending = 0;
    uint32_t ped = gta2_player_ped(), spr = ped && wr_mem_valid(ped, 0x2A0) ? ped_sprite(ped) : 0;
    if (!spr) {
        wr_log("surface debug: not on foot - nothing done");
        return;
    }
    int32_t x = (int32_t)wr_rd32(spr + 0x14), y = (int32_t)wr_rd32(spr + 0x18), z = (int32_t)wr_rd32(spr + 0x1C);
    int32_t nz;
    if (dir == 2) {
        g_sink_from_z = z;   /* BACK UP returns from here */
        g_sink_done = 1;
        nz = g_abs_z;
    } else if (dir > 0) {
        g_sink_from_z = z;
        g_sink_done = 1;
        nz = z - 0x4000;   /* one block down */
    } else {
        nz = g_sink_done ? g_sink_from_z : z + 0x4000;   /* back where it was sunk from, else one block up */
        g_sink_done = 0;
    }
    g_sink_ms = SDL_GetTicks();
    uint32_t a[3] = { (uint32_t)x, (uint32_t)y, (uint32_t)nz };
    uint32_t ecx = ctx->r_ecx;
    ctx->r_ecx = spr;
    wr_call_guest(ctx, FN_SPRITE_SETPOS, 3, a);
    ctx->r_ecx = ecx;
    wr_log("surface debug: %s - z %.2f -> %.2f at %.2f,%.2f (surface %u, state %u/%u)", dir == 2 ? "LEVEL" : dir > 0 ? "SINK" : "BACK",
           z / 16384.0, nz / 16384.0, x / 16384.0, y / 16384.0, wr_rd32(ped + 0x254), wr_rd32(ped + 0x278),
           wr_rd32(ped + 0x27C));
}

void gta2_saveany_frame(int paused)
{
    if (paused)
        return;   /* frozen while paused: counts only the play before it */
    uint32_t ped = gta2_player_ped();
    uint32_t z = ped && wr_mem_valid(ped, 0x2A0) ? wr_rd32(ped + 0x1B4) : 0;
    g_zstable = ped && z == g_zlast ? (g_zstable < 1000 ? g_zstable + 1 : g_zstable) : 0;
    g_zlast = z;
    surface_watch(ped);
}

/* NULL = a save is allowed now, else why not: a short English value for the pause line (it is right-aligned on the
 * line: a long one ran into "SAVE GAME", maintainer's screenshot 11-28; Recomp Options stay English) */
static const char *refusal(void);

const char GTA2_SAVE_BLOCKED_AIR[] = "BLOCKED";

const char *gta2_saveany_refusal(void)
{
    const char *why = refusal();
    static const char *last = "";
    if (why != last) {   /* the reason and the values behind it into the log, once per change */
        uint32_t ped = gta2_player_ped();
        if (ped && wr_mem_valid(ped, 0x2A0))
            wr_log("save anywhere: %s (state %u/%u, surface %u, car %08X, cop %d, health %d, still %d frames)",
                   why ? why : "allowed", wr_rd32(ped + 0x278), wr_rd32(ped + 0x27C), wr_rd32(ped + 0x254),
                   wr_rd32(ped + 0x16C), (int16_t)wr_rd16(ped + 0x20A), (int16_t)wr_rd16(ped + 0x216), g_zstable);
        last = why;
    }
    return why;
}

static const char *refusal(void)
{
    uint32_t s = wr_rd32(SCRIPT_PTR), ped = gta2_player_ped(), g = gta2_game();
    if (!s || !g || wr_rd32(g) != 2 || wr_rd32(0x00673E2Cu))   /* not a paused single-player game */
        return "NOT NOW";
    uint32_t m = wr_mem_valid(s + 0x344, 4) ? wr_rd32(s + 0x344) : 0;
    if (m && wr_mem_valid(m, 4) && wr_rd32(m))   /* a job runs - the church's own test */
        return "ON A JOB";
    if (wr_rd8(GAME_SETUP + 0x402))   /* bonus area */
        return "BONUS AREA";
    if (!ped || !wr_mem_valid(ped, 0x2A0))
        return "NOT NOW";
    if (wr_rd32(ped + 0x16C) || !wr_rd32(ped + 0x168))   /* in a car (no on-foot sprite) */
        return "IN A CAR";
    if ((int16_t)wr_rd16(ped + 0x20A) >= 600)   /* a wanted level: the HUD's first head (sub_00434C00); below it the
                                                  * player sees no wanted level (play log 11-28: 300 points refused) */
        return "WANTED";
    if (wr_rd32(ped + 0x254) == 4)   /* the lid under the ped is water */
        return "IN WATER";
    if (wr_rd32(ped + 0x254) == 0)   /* air: under the city (issue #16) - never save that */
        return GTA2_SAVE_BLOCKED_AIR;   /* + two hint lines under the pause menu (maintainer 12-01) */
    /* plain on-foot states only (not falling, knocked down, dead, getting in / out): (0, 0) and (7, 0xE) - the
     * latter is the one the game reports for a player standing still on foot (play log 11-28: state 7/14, no car,
     * height still for 32 s); widen it from play logs (the log line names the state) */
    uint32_t s1 = wr_rd32(ped + 0x278), s2 = wr_rd32(ped + 0x27C);
    int plain = (s1 == 0 && s2 == 0) || (s1 == 7 && s2 == 0xE);
    if (!plain || (int16_t)wr_rd16(ped + 0x216) <= 0)
        return "NOT ON FOOT";
    if (g_zstable < 15)   /* still falling or just landed */
        return "MOVING";
    return NULL;
}

int gta2_saveany_save(X86Ctx *ctx)
{
    if (!opt_get(OPT_SAVE_ANYWHERE) || gta2_saveany_refusal())
        return 0;
    char p[40];
    slot_path(p, sizeof p);
    uint32_t a = guest_text(p);
    if (!a)
        return 0;
    call_this(ctx, FN_SAVE_GAME, wr_rd32(SCRIPT_PTR), 1, &a);
    wr_log("save anywhere: %s", p);
    uint32_t hud = wr_rd32(HUD_PTR);
    if (hud) {   /* the game's own "Your status is saved!" (svdone), as the church */
        uint32_t k = guest_text("svdone"), args[2] = { 1, k };
        call_this(ctx, FN_HUD_MSG, hud + 0xE4, 2, args);
    }
    return 1;
}

/* ---- LOAD GAME ------------------------------------------------------------------------------------------------ */
static int g_anyslot;      /* 1: sub_004528A0 names the save-anywhere slot */
static int g_clear_name;   /* after a LOAD GAME: the area's save name back to "" once the game runs */

int gta2_saveany_exists(void)
{
    char p[40], full[1200];
    snprintf(p, sizeof p, "player/anyslot%u.svg", profile_slot());
    snprintf(full, sizeof full, "%s/%s", g_wr_paths.saves, p);
    SDL_PathInfo pi;
    return SDL_GetPathInfo(full, &pi) && pi.type == SDL_PATHTYPE_FILE;
}

/* the player block of the save (header +0x54: x / y / z Q14, docs/re/save_anywhere.md) - read before the load */
static int32_t g_load_x, g_load_y, g_load_z;
static int g_load_pos;   /* 1: put the player back on g_load_* once he is there */

static int read_saved_pos(void)
{
    char full[1200];
    snprintf(full, sizeof full, "%s/player/anyslot%u.svg", g_wr_paths.saves, profile_slot());
    FILE *f = fopen(full, "rb");
    if (!f)
        return 0;
    int32_t v[3];
    int ok = fseek(f, 0x54, SEEK_SET) == 0 && fread(v, 4, 3, f) == 3;
    fclose(f);
    if (!ok || v[2] < 0 || v[2] > 8 * 0x4000)
        return 0;
    g_load_x = v[0], g_load_y = v[1], g_load_z = v[2];
    return 1;
}

int gta2_saveany_load(X86Ctx *ctx, uint32_t fe)
{
    if (!fe || !gta2_saveany_exists())
        return 0;
    uint32_t slot = profile_slot();
    g_anyslot = 1;
    int ok = (call_this(ctx, FN_SLOT_EXISTS, fe, 1, &slot) & 0xFF) != 0;
    if (ok)
        call_this(ctx, FN_LOAD_HEADER, fe, 0, NULL);
    g_anyslot = 0;
    if (!ok)
        return 0;
    g_load_pos = read_saved_pos();   /* the exact spot: the game's spawn moves it (see gta2_saveany_game_running) */
    wr_wr8(fe + 0xEDF4, 0x10);   /* "start the game", as RESUME SAVED STATUS (0x459A11) */
    extern uint8_t g_gta2_fe_bg;
    g_gta2_fe_bg = 0x10;   /* a loaded game: DAY / NIGHT starts at a random hour */
    wr_wr32(fe + 0x110, 2);
    g_clear_name = 1;
    wr_log("load game: player\\anyslot%u.svg", slot);
    return 1;
}

/* once the game runs after a LOAD GAME: the area's save name back to "" - a church save then writes the church
 * slot again (sub_0047EF40 takes +0x300 when given no path) */
void gta2_saveany_game_running(X86Ctx *ctx)
{
    if (g_load_pos) {
        /* issue #16 (12-01): the spawn (sub_00477140) snaps x / y to a block centre - it can be the next block
         * (ramp save 126.04,132.50,2.52 came back at 126.50,133.50,2.52: air, the player fell under the city) - and
         * keeps the height. A save anywhere is made standing still on foot on real ground: put him back exactly. */
        uint32_t ped = gta2_player_ped(), spr = ped && wr_mem_valid(ped, 0x2A0) ? ped_sprite(ped) : 0;
        if (spr) {
            g_load_pos = 0;
            int32_t x = (int32_t)wr_rd32(spr + 0x14), y = (int32_t)wr_rd32(spr + 0x18), z = (int32_t)wr_rd32(spr + 0x1C);
            uint32_t a[3] = { (uint32_t)g_load_x, (uint32_t)g_load_y, (uint32_t)g_load_z };
            call_this(ctx, FN_SPRITE_SETPOS, spr, 3, a);
            g_safe_x = g_load_x, g_safe_y = g_load_y, g_safe_z = g_load_z, g_safe_ped = ped;   /* the rescue's spot */
            g_rescue_quiet_ms = SDL_GetTicks() + 3000;
            wr_log("load game: spawn %.2f,%.2f,%.2f -> saved spot %.2f,%.2f,%.2f", x / 16384.0, y / 16384.0, z / 16384.0,
                   g_load_x / 16384.0, g_load_y / 16384.0, g_load_z / 16384.0);
        }
    }
    if (!g_clear_name || !gta2_player_ped())
        return;
    g_clear_name = 0;
    uint32_t a = guest_text("");
    call_this(ctx, FN_SAVE_NAME, GAME_SETUP, 1, &a);
}

/* the slot-name wrapper (sub_004528A0, in gta2_manual.c: the lifter takes wrappers from there) asks this */
int gta2_saveany_redirect(void) { return g_anyslot; }
