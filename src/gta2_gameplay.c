/*
 * GTA 2 Recompiled - GAMEPLAY options (docs/re/enhancements.md §2).
 *
 * MORE BLOOD is one setting (maintainer 2026-11-26): the dead stay with
 * their blood and go together with its pale stain. Bodies: the dead stay while a player is near (they are removed by the
 * game once they have been off screen for 40..200 ticks). The ped tick
 * (sub_004454E0) gets the off-screen counter ped+0x20E reset first, so none
 * of the three removal tests fires, and the kept body does not count against
 * the ped limits ([0x5E5BEA] all, [0x5E5BF4] on screen; recounted every
 * tick). At most MAX_BODIES are kept, the oldest go first; far away the game
 * removes them as before.
 *
 * MORE BLOOD: about one pool in four is drawn bigger, and pools dry in twice
 * the original time (about 53 s instead of 27 s): the particle tick
 * sub_0048BE60 runs their life down by one per tick, the wrapper gives every
 * other step back.
 */
#include "gta2_gameplay.h"
#include "gta2_options.h"
#include "gta2_input.h"
#include "gta2_state.h"
#include "wr.h"
#include <SDL3/SDL_timer.h>

#include <stdlib.h>
#include <string.h>

#define MAX_BODIES 40
#define NEAR_BLOCKS 24   /* "near": within 24 blocks of the player (about four screens) */

static uint32_t g_game_seen;

static int near_player(int32_t x, int32_t y)
{
    uint32_t pp = gta2_player_ped();
    if (!pp || !wr_mem_valid(pp, 0x1B4))
        return 0;
    int32_t dx = (int32_t)wr_rd32(pp + 0x1AC) - x, dy = (int32_t)wr_rd32(pp + 0x1B0) - y;
    int64_t r = (int64_t)NEAR_BLOCKS << 14;
    return (int64_t)dx * dx + (int64_t)dy * dy < r * r;
}

static void new_game_check(void);
static int g_npale;
static uint32_t g_life_spr[1024];

/* ---- KEEP BODIES ---------------------------------------------------------------------------- */

static uint32_t g_body[MAX_BODIES];   /* kept dead peds, oldest first */
static uint32_t g_body_t0[MAX_BODIES];   /* when each was first kept (ms) */
#define BODY_KEEP_MS 93000   /* as long as its blood lasts: ~33 s fresh + 20 s drying + 40 s pale */
static int g_nbody;

static int body_index(uint32_t ped)
{
    for (int i = 0; i < g_nbody; i++)
        if (g_body[i] == ped)
            return i;
    return -1;
}

static void body_drop(int i)
{
    memmove(&g_body[i], &g_body[i + 1], (size_t)(g_nbody - i - 1) * sizeof g_body[0]);
    memmove(&g_body_t0[i], &g_body_t0[i + 1], (size_t)(g_nbody - i - 1) * sizeof g_body_t0[0]);
    g_nbody--;
}

/* Before the game's tick of one ped: 1 = keep it this tick (the caller then
 * undoes its count), 2 = remove it now (the caller calls sub_0043E650). */
int gta2_body_before_tick(uint32_t ped)
{
    new_game_check();
    int i = body_index(ped);
    if (!opt_get(OPT_KEEP_BODIES) || !wr_mem_valid(ped, 0x280) || wr_rd32(ped + 0x278) != 9 ||
        wr_rd32(ped + 0x234) == 2) {   /* not dead (a reused slot), or already being removed */
        if (i >= 0)
            body_drop(i);
        return 0;
    }
    if (!near_player((int32_t)wr_rd32(ped + 0x1AC), (int32_t)wr_rd32(ped + 0x1B0))) {
        if (i >= 0)
            body_drop(i);   /* far away: the game's own rules */
        return 0;
    }
    if (i < 0) {
        if (g_nbody == MAX_BODIES)
            body_drop(0);   /* the oldest is no longer kept */
        g_body_t0[g_nbody] = wr_time_ms();
        g_body[g_nbody++] = ped;
    } else if (wr_time_ms() - g_body_t0[i] > BODY_KEEP_MS) {
        body_drop(i);
        return 2;   /* its time is up: it goes now, with its pale stain (maintainer) */
    }
    wr_wr16(ped + 0x20E, 0);
    static uint32_t last;
    if (getenv("WR_GAMEPLAY_LOG") && wr_time_ms() - last > 3000) {
        last = wr_time_ms();
        wr_log("gameplay: %d bodies kept, do_blood %u", g_nbody, wr_rd8(0x005EAD51u));
    }
    return 1;
}

/* ---- MORE BLOOD ----------------------------------------------------------------------------- */


/* Before the blood pool's particle tick (sub_0048BE60, thiscall particle). */
/* sprite -> its pool's remaining life, for the drawing (a small open table) */
#define LIFE_SLOTS 1024

static uint16_t g_life[LIFE_SLOTS];

static int life_slot(uint32_t spr, int add)
{
    uint32_t h = (spr * 2654435761u) >> 22;   /* 10 bits */
    for (int i = 0; i < LIFE_SLOTS; i++) {
        int k = (int)((h + (uint32_t)i) & (LIFE_SLOTS - 1));
        if (g_life_spr[k] == spr)
            return k;
        if (!g_life_spr[k])
            return add ? (g_life_spr[k] = spr, k) : -1;
    }
    return -1;
}

/* pale stains left at the end (they never go): oldest first */
#define MAX_PALE 64
#define PALE_LIFE 2         /* held here: the pool stays as a pale stain */
#define FADE_TICKS 300      /* the last ~10 s: darker and fading */
static uint32_t g_pale[MAX_PALE];
static uint32_t g_pale_t0[MAX_PALE];   /* when each turned pale (ms) */
#define PALE_KEEP_MS 40000

void gta2_blood_before_tick(uint32_t p)
{
    if (!opt_get(OPT_MORE_BLOOD) || !wr_mem_valid(p, 0x50) || wr_rd32(p + 0x38) != 0x27)
        return;
    uint16_t life = wr_rd16(p + 0x2C);   /* already decremented this tick */
    uint32_t spr = wr_rd32(p + 0x30);
    int pale = -1;
    for (int i = 0; i < g_npale; i++)
        if (g_pale[i] == p)
            pale = i;
    if (life == 0)
        return;   /* a pale stain pushed out by newer ones: it goes now */
    if (life <= PALE_LIFE) {
        if (pale < 0) {   /* a new pale stain; the oldest one goes when there are too many */
            if (g_npale == MAX_PALE) {
                uint32_t old = g_pale[0];
                memmove(&g_pale[0], &g_pale[1], (MAX_PALE - 1) * sizeof g_pale[0]);
                memmove(&g_pale_t0[0], &g_pale_t0[1], (MAX_PALE - 1) * sizeof g_pale_t0[0]);
                g_npale--;
                if (wr_mem_valid(old, 0x50) && wr_rd32(old + 0x38) == 0x27)
                    wr_wr16(old + 0x2C, 1);   /* its next tick frees it */
            }
            g_pale_t0[g_npale] = wr_time_ms();
            g_pale[g_npale++] = p;
        } else if (wr_time_ms() - g_pale_t0[pale] > PALE_KEEP_MS) {
            /* pale long enough: it goes (with its body, about) */
            memmove(&g_pale[pale], &g_pale[pale + 1], (size_t)(g_npale - pale - 1) * sizeof g_pale[0]);
            memmove(&g_pale_t0[pale], &g_pale_t0[pale + 1], (size_t)(g_npale - pale - 1) * sizeof g_pale_t0[0]);
            g_npale--;
            wr_wr16(p + 0x2C, 0);   /* freed by this tick (the game's test follows) */
            return;
        }
        life = PALE_LIFE + 1;   /* held: the next decrement brings it back to PALE_LIFE */
    } else if (wr_rd8(p + 0x48) & 1) {
        life++;   /* dries in twice the original time: every other decrement given back */
    }
    wr_wr16(p + 0x2C, life);
    if (spr) {
        int k = life_slot(spr, 1);
        if (k >= 0)
            g_life[k] = life;
    }
}

/* How a blood pool sprite is drawn: size, colour factor, opacity. */
void gta2_sprite_look(uint32_t spr, float *scale, float *tint, float *alpha)
{
    *scale = *tint = *alpha = 1.0f;
    int big = opt_get(OPT_BIG_POOLS), longer = opt_get(OPT_MORE_BLOOD);
    if ((!big && !longer) || !wr_mem_valid(spr, 0x24))
        return;
    uint32_t st = wr_rd32(0x00665B40u);
    if (!st)
        return;
    int f = (int)wr_rd16(spr + 0x22) - (int)(uint16_t)(wr_rd16(st + 0x8CA4) + 0xBF);
    if (f < 0 || f > 5)
        return;   /* not one of the six blood pool frames */
    /* by chance (fixed per pool: from its position) the bigger pool */
    uint32_t h = wr_rd32(spr + 0x14) * 2654435761u ^ wr_rd32(spr + 0x18) * 40503u;
    h ^= h >> 15;
    if (big && (int)(h % 100u) < 5 * big)   /* GORE > BIGGER POOLS: that share of the pools, fixed per pool */
        *scale = 1.6f;
    if (!longer)
        return;
    int k = life_slot(spr, 0);
    if (k < 0)
        return;
    int life = g_life[k];
    if (life >= FADE_TICKS)
        return;
    /* drying: from fresh (1) to the pale stain it ends as (darker, 40 % opaque) */
    float t = (float)(life - PALE_LIFE) / (float)(FADE_TICKS - PALE_LIFE);
    if (t < 0) t = 0;
    *tint = 0.55f + 0.45f * t;
    *alpha = 0.40f + 0.60f * t;
}

int gta2_more_blood(void) { return opt_get(OPT_MORE_BLOOD); }

/* a new game: nothing kept from the last one */
static void new_game_check(void)
{
    uint32_t g = gta2_game();
    if (g != g_game_seen) {
        g_game_seen = g;
        g_nbody = 0;
        g_npale = 0;
        memset(g_life_spr, 0, sizeof g_life_spr);
    }
}


/* ---- PEDESTRIANS 1x..4x (docs/re/enhancements.md §1; maintainer 2026-11-26) ----------- *
 * Read at game start (the ped manager is built per game, sub_004416B0):
 *  - the three pools get extra entries appended to their free lists (the game
 *    never turns a pointer into an index): peds (200 + 136 per step, incl.
 *    traffic drivers), ped physics objects (400 + 136 per step) and the
 *    8-byte list nodes (100 + 100 per step)
 *  - the global cap u16 [[0x5E5BC0]] = 50 * K
 *  - the on-screen cap: the spawner compares the byte mgr+6 (peds on screen)
 *    with zone density / 25; it gets mgr+6 / K for that comparison
 *  - the spawner runs K times per tick (sub_004415E0)
 * The pool pop sub_00403890 returns 0 when empty (it had no test), and the
 * spawner pauses while fewer than 40 peds are free. */

#define FN_PED_CTOR   0x0043AE70u   /* thiscall ped */
#define FN_PHYS_CTOR  0x00497A60u   /* thiscall phys object */
#define PED_SIZE      0x294u
#define PHYS_SIZE     0xB4u

#define MAX_EXTRA 24  /* extra arrays per pool and game (each raise of K adds one, each empty pool one: gta2_peds_grow) */
static uint32_t g_extra[3][MAX_EXTRA];
static int g_nextra[3];
static int g_n_extra_ped;     /* extra peds in the pool now */
static int g_ped_factor = 1;  /* K in effect */
int g_gta2_peds_pending;      /* PEDESTRIANS changed: apply at the next loop step */

int gta2_ped_factor(void) { return g_ped_factor; }

/* n new entries in front of a pool's free list (head at head_va): works at any time */
static uint32_t prepend(X86Ctx *ctx, uint32_t head_va, uint32_t n, uint32_t size, uint32_t link_off, uint32_t ctor)
{
    uint32_t arr = wr_heap_alloc(n * size, 1);
    if (!arr)
        return 0;
    memset(wr_ptr(arr), 0, (size_t)n * size);
    uint32_t ecx = ctx->r_ecx;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t e = arr + i * size;
        if (ctor) {
            ctx->r_ecx = e;
            wr_call_guest(ctx, ctor, 0, NULL);
        }
        wr_wr32(e + link_off, i + 1 < n ? e + size : wr_rd32(head_va));
    }
    ctx->r_ecx = ecx;
    wr_wr32(head_va, arr);
    return arr;
}

/* Bring the pools and limits to K (pools only grow within a game). */
static void peds_apply(X86Ctx *ctx, uint32_t mgr)
{
    int k = opt_get(OPT_PEDESTRIANS) + 1;
    if (wr_rd32(0x00673E2Cu))
        k = 1;   /* network game: every player must run the same simulation */
    uint32_t pool = wr_rd32(0x005E5BBCu), phys = wr_rd32(0x0066A3B4u), nodes = wr_rd32(0x005E5FBCu);
    if (!pool || !phys || !nodes || !mgr) {
        wr_log("pedestrians: %dx not applied (pools %08X %08X %08X, manager %08X)", k, pool, phys, nodes, mgr);
        return;
    }
    int kt = opt_get(OPT_TRAFFIC) + 1;   /* traffic drivers come from the same pool */
    int want = 136 * ((k > kt ? k : kt) - 1);
    if (want > g_n_extra_ped && g_nextra[0] < MAX_EXTRA) {
        uint32_t n = (uint32_t)(want - g_n_extra_ped);
        uint32_t a = prepend(ctx, pool, n, PED_SIZE, 0x160u, FN_PED_CTOR);
        uint32_t b = prepend(ctx, phys, n, PHYS_SIZE, 0x78u, FN_PHYS_CTOR);
        uint32_t c = prepend(ctx, nodes, n * 100u / 136u, 8u, 4u, 0);
        if (a) { g_extra[0][g_nextra[0]++] = a; g_n_extra_ped += (int)n; }
        if (b) g_extra[1][g_nextra[1]++] = b;
        if (c) g_extra[2][g_nextra[2]++] = c;
    }
    g_ped_factor = k;
    wr_wr16(mgr, (uint16_t)(50 * k));
    wr_log("pedestrians: %dx (%d extra peds, cap %d)", k, g_n_extra_ped, 50 * k);
}

/* The ped pool is empty (issue #19: a car with its driver made in a mission - sub_004AA7B0 -> sub_0043DF60 - does not
 * test for it and crashed; kept bodies and 4X pedestrians use many): 64 more peds, physics objects and list nodes at
 * once, so the pop goes on. 1 = grown. */
int gta2_peds_grow(X86Ctx *ctx)
{
    uint32_t pool = wr_rd32(0x005E5BBCu), phys = wr_rd32(0x0066A3B4u), nodes = wr_rd32(0x005E5FBCu);
    if (!pool || !phys || !nodes || g_nextra[0] >= MAX_EXTRA || g_nextra[1] >= MAX_EXTRA || g_nextra[2] >= MAX_EXTRA)
        return 0;
    uint32_t a = prepend(ctx, pool, 64, PED_SIZE, 0x160u, FN_PED_CTOR);
    if (!a)
        return 0;
    g_extra[0][g_nextra[0]++] = a;
    g_n_extra_ped += 64;
    uint32_t b = prepend(ctx, phys, 64, PHYS_SIZE, 0x78u, FN_PHYS_CTOR);   /* each ped takes a physics object */
    if (b)
        g_extra[1][g_nextra[1]++] = b;
    uint32_t c = prepend(ctx, nodes, 48, 8u, 4u, 0);
    if (c)
        g_extra[2][g_nextra[2]++] = c;
    wr_log("pedestrians: ped pool empty - 64 more peds (%d extra now)", g_n_extra_ped);
    return 1;
}

/* The 16-byte node pool at 0x005D85A0 (issue #19 again, 2026-12-18: two crashes in Penal Ties! inside the prison): its
 * pop sub_00410730 (called by sub_00410750, from sub_004B9CA0) reads the head's link at +0xC with no test, so an empty
 * pool crashed at guest address 0xC. Its free list: head at [0x005D85A0], link at +0xC, freed nodes go back to the
 * head (sub_0040FE60), nothing turns a node into an index. Checked between two game loop steps: with fewer than 64
 * free nodes left, 512 more go in front. Never shrinks within a run (16 bytes a node). */
#define NODE_POOL 0x005D85A0u
void gta2_node_pool_tick(X86Ctx *ctx)
{
    static int grown;
    if (!wr_mem_valid(NODE_POOL, 4))
        return;
    uint32_t e = wr_rd32(NODE_POOL);
    int n = 0;
    while (e && n < 64 && wr_mem_valid(e, 0x10)) {
        e = wr_rd32(e + 0xC);
        n++;
    }
    if (n >= 64 || grown >= 64)   /* at most 64 x 512 nodes (512 KB) */
        return;
    if (prepend(ctx, NODE_POOL, 512, 0x10u, 0xCu, 0)) {
        grown++;
        wr_log("node pool: %d free left - 512 more (%d x now)", n, grown);
    }
}

/* After the ped manager's constructor (sub_004416B0): a new game. */
void gta2_peds_game_start(X86Ctx *ctx, uint32_t mgr)
{
    for (int p = 0; p < 3; p++) {   /* the last game's extras are gone with its pools */
        for (int i = 0; i < g_nextra[p]; i++)
            wr_heap_free(g_extra[p][i]);
        g_nextra[p] = 0;
    }
    g_n_extra_ped = 0;
    g_ped_factor = 1;
    g_gta2_peds_pending = 0;
    if (opt_get(OPT_PEDESTRIANS) > 0)
        peds_apply(ctx, mgr);
}

/* PEDESTRIANS changed during a game (loop-step boundary). */
void gta2_peds_live(X86Ctx *ctx)
{
    if (!g_gta2_peds_pending)
        return;
    g_gta2_peds_pending = 0;
    uint32_t mgr = wr_rd32(0x005E5BC0u);
    if (mgr)
        peds_apply(ctx, mgr);
}

/* The spawner may run only with enough free peds (unchecked callers elsewhere). */
int gta2_peds_spawn_ok(void)
{
    uint32_t pool = wr_rd32(0x005E5BBCu);
    if (!pool)
        return 0;
    int total = 200 + g_n_extra_ped;
    return total - (int)wr_rd16(pool + 0x203A8u) >= 40;
}

/* ---- TRAFFIC 1x..4x (docs/re/enhancements.md §1.6; maintainer 2026-11-26) ------------- *
 * The traffic cap is "recycled + protected recycled cars == 16" (an equality
 * test); around the generator the two counts are shown divided by K. The
 * spawn interval: every tick a player gains 1 credit (up to 100) and a car
 * costs a zone-dependent amount; K-1 more credit per tick = K times the cars. */
int gta2_traffic_factor(void)
{
    if (wr_rd32(0x00673E2Cu))
        return 1;   /* network game: every player must run the same simulation */
    return opt_get(OPT_TRAFFIC) + 1;
}

/* once per game tick */
void gta2_traffic_tick(void)
{
    int k = gta2_traffic_factor();
    uint32_t p = gta2_player();
    if (k == 1 || !p || !wr_mem_valid(p + 0x680, 2))
        return;
    uint32_t c = wr_rd16(p + 0x680) + (uint32_t)(k - 1);
    wr_wr16(p + 0x680, (uint16_t)(c > 100 ? 100 : c));
}

/* ---- CAMERA DISTANCE (issue #2, maintainer 2026-11-27; docs/re/camera_distance.md) -------------
 * The follow camera aims at one zoom constant, [0x5E3EB4] (0.8875, Q14 0x38CC, on foot and in a car),
 * and [0x5E3ECC] for a dead player (3.55). Both are only read by the camera code; dividing them by F
 * moves the view out by F, the smoothing glides there, and the view rect - drawing, culling, the
 * spawn ring, removal - follows by itself. The live camera fields are never touched. */
#define ZOOM_WALK 0x005E3EB4u
#define ZOOM_DEAD 0x005E3ECCu
/* The camera's lead (car look-ahead, look-around) is in screen pixels, so at F it lands F times further in
 * the world, but the chase that follows it (sub_0041F2F0 -> sub_00472670) is tuned in world units: it fell
 * behind, overshot and restarted all the time - the restless camera the maintainer saw. Its x/y acceleration
 * and top-speed factor (read only there) are scaled by F too, so on screen it moves as at 1.0X
 * (docs/re/camera_distance.md 6). */
#define CHASE_ACCEL 0x005E3F38u
#define CHASE_TOP   0x005E3DCCu
/* ZOOM SPEED (maintainer 2026-12-05): the zoom glide's two rates (sub_0041F2F0 -> sub_00472670 on cam+0xA4: the
 * change per tick and its step, built at static init - docs/re/camera_distance.md 4) times the factor */
#define ZRATE_A 0x005E3D28u
#define ZRATE_B 0x005E3E54u
static float zoom_speed(void)
{
    static const float k[] = { 0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 5.0f };
    int i = opt_get(OPT_ZOOM_SPEED);
    return i >= 0 && i < 9 ? k[i] : 1.0f;
}
static void zoom_speed_apply(void)
{
    static uint32_t orig_a, orig_b;
    static float applied = -1.0f;
    float s = zoom_speed();
    if (s == applied || !wr_mem_valid(ZRATE_A, 4) || !wr_mem_valid(ZRATE_B, 4))
        return;
    if (!orig_a) {
        orig_a = wr_rd32(ZRATE_A);
        orig_b = wr_rd32(ZRATE_B);
        if (!orig_a || !orig_b)
            return;
    }
    uint32_t a = (uint32_t)((float)orig_a * s + 0.5f), b = (uint32_t)((float)orig_b * s + 0.5f);
    wr_wr32(ZRATE_A, a ? a : 1);
    wr_wr32(ZRATE_B, b ? b : 1);
    applied = s;
    wr_log("zoom speed: %.2fX (rates 0x%X/0x%X -> 0x%X/0x%X)", s, orig_a, orig_b, wr_rd32(ZRATE_A), wr_rd32(ZRATE_B));
}

static uint32_t orig_walk;   /* the game's own zoom [0x5E3EB4], read before the first change */

int32_t gta2_camera_speed_raise;   /* set by the sub_0041EBF0 wrapper (gta2_manual.c) */

/* DISTANCE AT SPEED (issue #18): 0 standing .. 1 fast, from the game's own speed zoom (16 x |v| above its
 * threshold, about 5.76 at the fastest cars - docs/re/camera_distance.md 7), smoothed over about a second so the
 * view breathes out and in with the speed instead of jumping with every bump. Frame-rate independent. */
static float speed_share(void)
{
    static float s;
    static uint64_t last;
    uint64_t now = SDL_GetTicksNS();
    float dt = last ? (float)((now - last) / 1e9) : 0.0f;
    last = now;
    if (dt > 0.25f)
        dt = 0.25f;
    float want = gta2_player_driving() ? (float)gta2_camera_speed_raise / (4.0f * 16384.0f) : 0.0f;
    if (want > 1.0f)
        want = 1.0f;
    float k = dt / ((want > s ? 1.2f : 0.8f) / zoom_speed() + dt);   /* ZOOM SPEED */   /* out a bit slower than back in (braking) */
    s += (want - s) * k;
    return s;
}

void gta2_camera_distance_apply(void)
{
    /* 0.6 / 0.8 closer (issue #13), 1.0 .. 2.0 (CAM_DIST_1X = the index of 1.0) */
    static const uint32_t f_q14[] = { 0x2666, 0x3333, 0x4000, 0x5000, 0x6000, 0x7000, 0x8000 };
    enum { N_F = (int)(sizeof f_q14 / sizeof f_q14[0]) };
    static uint32_t orig_dead, orig_accel, orig_top;
    static int applied = -1;
    static uint32_t applied_f;
    /* the step the camera buttons set; MANUAL CAMERA off = the game's own distance (maintainer 2026-11-27:
     * no CAMERA DISTANCE line in the menu) */
    /* on foot and in a car each their own (issues #17, #18): getting in or out glides to the other one */
    zoom_speed_apply();
    int manual = opt_get(OPT_MANUAL_CAMERA);
    int c = manual ? opt_get(gta2_player_driving() ? OPT_CAMERA_DISTANCE_CAR : OPT_CAMERA_DISTANCE) : CAM_DIST_1X;
    int iz = gta2_izoom_on();   /* INSTANT ZOOM: its factor instead (and no speed glide) */
    if (iz)
        c = opt_get(gta2_player_driving() ? OPT_IZOOM_CAR : OPT_IZOOM);
    if (c < 0 || c >= N_F)
        c = CAM_DIST_1X;
    uint32_t f = f_q14[c];
    if (iz)
        manual = 0, c += 100;   /* c only tells "changed" for the log below */
    else
        manual = opt_get(OPT_MANUAL_CAMERA);
    /* DISTANCE AT SPEED: between the car's distance and this one by the speed (also out of the car, gliding back) */
    int sp = manual ? opt_get(OPT_CAMERA_SPEED) : 0;
    float share = speed_share();
    if (sp > 0 && sp < N_F && share > 0.002f)
        f = (uint32_t)((float)f + ((float)f_q14[sp] - (float)f) * share);
    if ((c == applied && f == applied_f) || !wr_mem_valid(ZOOM_WALK, 4) || !wr_mem_valid(ZOOM_DEAD, 4) ||
        !wr_mem_valid(CHASE_ACCEL, 4) || !wr_mem_valid(CHASE_TOP, 4))
        return;
    if (!orig_walk) {   /* the game's own values, read before the first change */
        orig_walk = wr_rd32(ZOOM_WALK);
        orig_dead = wr_rd32(ZOOM_DEAD);
        orig_accel = wr_rd32(CHASE_ACCEL);
        orig_top = wr_rd32(CHASE_TOP);
        if (!orig_walk || !orig_dead)
            return;
    }
    wr_wr32(ZOOM_WALK, (uint32_t)(((uint64_t)orig_walk << 14) / f));
    wr_wr32(ZOOM_DEAD, (uint32_t)(((uint64_t)orig_dead << 14) / f));
    wr_wr32(CHASE_ACCEL, (uint32_t)(((uint64_t)orig_accel * f) >> 14));
    wr_wr32(CHASE_TOP, (uint32_t)(((uint64_t)orig_top * f) >> 14));
    applied_f = f;
    if (c == applied)
        return;   /* a speed glide: no log line per frame */
    applied = c;
    if (c >= 100)
        c -= 100;
    wr_log("camera distance: %s (zoom 0x%X -> 0x%X, chase 0x%X/0x%X -> 0x%X/0x%X)",
           opt_choice_label(OPT_CAMERA_DISTANCE, c), orig_walk, wr_rd32(ZOOM_WALK), orig_accel, orig_top,
           wr_rd32(CHASE_ACCEL), wr_rd32(CHASE_TOP));
}

/* ---- FIXED CAMERA, part of MANUAL CAMERA (issue #6, maintainer 2026-11-28; docs/re/camera_distance.md 7) ------
 * The game's follow camera raises itself with the car's speed (sub_0041EBF0: target z += 16 x |v| above a
 * threshold) and leads ahead in the driving direction (240 / 180 px turned by the heading, gone below the
 * threshold) - the zooming and swinging of issue #6. FIXED CAMERA ON: the wrapper of sub_0041EBF0 takes both back
 * (target = the car itself), and one fixed extra height for the player's cameras on foot and in a car alike -
 * the game's own camera height offset cam+0x40 (sub_0041E3D0 adds it to the target, its "debug height") - set to
 * about the car's far view. MANUAL CAMERA still zooms on top (it scales the zoom +0xA4, independent of the
 * height). Nothing reads the lead (spawning, culling use the view rect), so a centred camera is safe. Off in a
 * network game (the view rect drives spawning: every player must run the same simulation). */
#define FIXED_HEIGHT_Q14 (5u * 0x4000u)   /* the car's far view: 16 x top speed; tuned in play (GTA2_CAM_LOG) */

/* part of MANUAL CAMERA (maintainer 2026-11-28: "together they work well, each alone is meh"): MANUAL CAMERA on =
 * the fixed height, no speed zoom, and the zoom on the player's buttons; off = the original camera. The lead (the
 * car's place in the view) is CAR CAMERA's since issues #25 / #30 (gta2_manual.c), for both */
int gta2_fixed_camera_on(void)
{
    return opt_get(OPT_MANUAL_CAMERA) && !wr_rd32(0x00673E2Cu);
}

/* the player's own cameras (player+0x90, player+0x208) */
int gta2_is_player_camera(uint32_t cam)
{
    uint32_t p = gta2_player();
    return p && (cam == p + 0x90 || cam == p + 0x208);
}

/* Issue #9 (v0.9.1): the shadows' offset under MANUAL CAMERA. The game draws a sprite's shadow as a black copy moved
 * 5 x the HUD scale ([cam+0xA8]) right and down (sub_004BE060, 0x004BE324-0x004BE43B: flags 0x2180, colour
 * 0xA0000000) - in screen pixels, whatever the zoom; so with the camera further out (CAMERA DISTANCE, the fixed
 * height) cars and peds shrink but their shadows stay as far away and they seem to float. The picture's scale goes
 * with zoom / (7 + height) (docs/re/camera_distance.md 2: the view rect's half width is (7 + z) / zoom / 2), so the
 * offset is scaled by that against the game's own camera: its zoom and the height without our fixed extra one.
 * 1.0 = as the original (MANUAL CAMERA off). cam = the render camera [0x5E3CC4]; all Q14. */
float gta2_shadow_scale(void)
{
    if (!opt_get(OPT_MANUAL_CAMERA) || !orig_walk)
        return 1.0f;
    uint32_t cam = wr_rd32(0x005E3CC4u);
    if (!cam || !wr_mem_valid(cam + 0x40, 4) || !wr_mem_valid(cam + 0xA0, 8))
        return 1.0f;
    float z = (float)(int32_t)wr_rd32(cam + 0xA0) / 16384.0f, zoom = (float)(int32_t)wr_rd32(cam + 0xA4);
    float extra = (float)(int32_t)wr_rd32(cam + 0x40) / 16384.0f;
    float z0 = z - extra;
    if (zoom <= 0 || z0 < 0 || 7.0f + z <= 0)
        return 1.0f;
    float s = (zoom / (float)orig_walk) * (7.0f + z0) / (7.0f + z);
    return s < 0.2f ? 0.2f : s > 2.0f ? 2.0f : s;   /* > 1: 0.6X / 0.8X closer than the game (issue #13) */
}

/* every frame (next to gta2_camera_distance_apply): the fixed extra height, or back to 0 once we set it */
void gta2_fixed_camera_apply(void)
{
    static int we_set;
    uint32_t p = gta2_player();
    if (!p || !wr_mem_valid(p + 0x208 + 0x44, 4))
        return;
    uint32_t k = gta2_fixed_camera_on() ? FIXED_HEIGHT_Q14 : 0;
    if (!k && !we_set)
        return;   /* never touch the game's own value unless we changed it */
    for (int i = 0; i < 2; i++) {
        uint32_t a = p + (i ? 0x208u : 0x90u) + 0x40u;
        if (wr_rd32(a) != k)
            wr_wr32(a, k);
    }
    we_set = k != 0;
}
