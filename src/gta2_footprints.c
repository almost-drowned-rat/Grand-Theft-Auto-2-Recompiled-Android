/*
 * GTA 2 Recompiled - GORE > FOOTPRINTS (maintainer 2026-12-18): people who walk through a blood pool leave a few
 * bloody footprints, left and right in turn, fainter with every step as the blood on their soles runs out; the prints
 * dry (darker, then fade) like the pools. Any pool counts as far as it is drawn - a BIGGER POOL (1.6x) too
 * (gta2_bloodtracks_wet, render/gbh.c pool_report).
 * The people come from the renderer (render/gbh.c: every person sprite drawn - its object and map centre), so only
 * people on screen print; a picture only, own state: the game and multiplayer untouched.
 * Drawn on the ground tiles (render/gbh.c, after each tile like the blood tracks): every sprite stands on them.
 */
#include "wr.h"
#include "gta2_options.h"
#include "gta2_state.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

float gta2_bloodtracks_wet(float x, float y, float z);   /* gta2_bloodtracks.c: 0 dry, else the pool's freshness */
uint32_t gbh_blood_rgba(void);                            /* render/gbh.c: the pool's red (RGBA bytes), 0 unknown */
void gbh_map_quad(void *tex, const float xy[4][2], float z, const float uv[4][2], uint32_t rgba, int lit, int additive);
void *gbh_port_atlas_create(const uint32_t *rgba, uint32_t w, uint32_t h);

#define TICK_PTR 0x005E5BF8u   /* u16, +1 per game tick, 30 per second */
#define STRIDE 0.17f           /* blocks between two prints (one foot, then the other) */
#define STEPS_WET 8            /* prints after leaving a fresh pool */
#define FOOT_W 0.055f
#define FOOT_L 0.10f
#define SIDE 0.032f            /* each foot's distance from the walking line */
#define PRINT_FRESH 900        /* ticks: 30 s red, then drying */
#define PRINT_DRY 450

static uint32_t g_ticks;
static uint16_t g_last16;
static int g_tinit;

static void ticks_update(void)
{
    uint16_t t = wr_rd16(TICK_PTR);
    if (!g_tinit) {
        g_tinit = 1;
        g_last16 = t;
    }
    g_ticks += (uint16_t)(t - g_last16);
    g_last16 = t;
}

/* ---- the people seen ----------------------------------------------------------------------------------------- */
#define NWALK 256
typedef struct walker {
    uint32_t obj;
    uint64_t frame;
    float x, y, z, sx, sy;   /* now, and where the last step was */
    float wet, fresh;        /* prints left on the soles, how fresh that blood was */
    uint8_t side;
} walker;
static walker g_wk[NWALK];

/* ---- the prints ---------------------------------------------------------------------------------------------- */
#define NPRINT 1024
typedef struct print { float x, y, z, rot, strength, fresh; uint32_t born; uint8_t side; } print;
static print g_pr[NPRINT];
static int g_phead, g_pcount;

static void *g_tex;
static int g_tex_tried;

/* two soles (left, right) in a 32 x 32 atlas: the ball of the foot, a gap, the heel; ragged, never quite solid */
static void make_tex(void)
{
    if (g_tex_tried)
        return;
    g_tex_tried = 1;
    static uint32_t img[32 * 32];
    uint32_t h = 0x9E3779B9u;
    for (int s = 0; s < 2; s++)
        for (int y = 0; y < 32; y++)
            for (int x = 0; x < 16; x++) {
                float fx = ((float)x + 0.5f) / 16.0f * 2.0f - 1.0f, fy = ((float)y + 0.5f) / 32.0f;
                if (s)
                    fx = -fx;   /* the right foot: the left mirrored */
                /* the ball: an oval, its inner side a little fuller; the heel: a smaller round */
                float bx = (fx + 0.08f) / 0.78f, by = (fy - 0.33f) / 0.30f;
                float hx = (fx + 0.02f) / 0.58f, hy = (fy - 0.80f) / 0.16f;
                float ball = 1.0f - (bx * bx + by * by), heel = 1.0f - (hx * hx + hy * hy);
                float a = ball > heel ? ball : heel;
                h ^= h << 13; h ^= h >> 17; h ^= h << 5;
                float n = (float)(h >> 8) / 16777216.0f;
                a = a <= 0.0f ? 0.0f : (a > 0.25f ? 1.0f : a / 0.25f) * (0.55f + 0.45f * n);
                img[y * 32 + s * 16 + x] = (uint32_t)(a * 255.0f) << 24 | 0x00FFFFFFu;
            }
    g_tex = gbh_port_atlas_create(img, 32, 32);
    wr_log("[FOOTPRINTS] picture %s", g_tex ? "ok" : "FAILED");
}

static void add_print(float x, float y, float z, float rot, float strength, float fresh, uint8_t side)
{
    print *p = &g_pr[g_phead];
    g_phead = (g_phead + 1) % NPRINT;
    if (g_pcount < NPRINT)
        g_pcount++;
    *p = (print){ x, y, z, rot, strength, fresh, g_ticks, side };
}

/* render/gbh.c: a person's sprite drawn this frame - obj its object, x y z its centre on the map */
void gta2_footprints_person(uint64_t frame, uint32_t obj, float x, float y, float z)
{
    int mode = opt_get(OPT_FOOTPRINTS);   /* 0 OFF, 1 PLAYER, 2 NPC, 3 ALL */
    int you = mode == 1 || mode == 3, npc = mode >= 2;
    if (!mode || !obj)
        return;
    if (mode != 3) {   /* PLAYER or NPC only: is this the player? (the ped's own place) */
        uint32_t ped = gta2_player_ped();
        int mine = 0;
        if (ped && wr_mem_valid(ped + 0x1AC, 8)) {
            float pdx = (float)(int32_t)wr_rd32(ped + 0x1AC) / 16384.0f - x,
                  pdy = (float)(int32_t)wr_rd32(ped + 0x1B0) / 16384.0f - y;
            mine = pdx * pdx + pdy * pdy < 0.3f * 0.3f;
        }
        if (mine ? !you : !npc)
            return;
    }
    ticks_update();
    uint32_t hsh = (obj * 2654435761u) >> 24;   /* 0..255 */
    walker *w = &g_wk[hsh];
    if (w->obj == obj && w->frame == frame)
        return;   /* this person's other layer (shadow, the body over it): once a frame */
    float dx = x - w->sx, dy = y - w->sy, d = sqrtf(dx * dx + dy * dy);
    if (w->obj != obj || fabsf(z - w->z) > 0.75f || d > 1.5f) {   /* a new person here, a floor change, a jump */
        memset(w, 0, sizeof *w);
        w->obj = obj;
        w->sx = x;
        w->sy = y;
        d = 0.0f;
    }
    w->frame = frame;
    w->x = x;
    w->y = y;
    w->z = z;
    /* in a pool: the soles soak it up (the pool's freshness; a fresher pool tops it up) */
    float wet = gta2_bloodtracks_wet(x, y, z);
    if (wet > 0.0f && (w->wet < STEPS_WET || wet > w->fresh)) {
        w->wet = (float)STEPS_WET;
        w->fresh = wet;
    }
    if (d < STRIDE)
        return;
    /* a step: the print beside the walking line, along it */
    float ux = dx / d, uy = dy / d;
    if (w->wet > 0.0f && wet <= 0.0f) {   /* in the pool itself the blood hides the prints */
        float sg = w->side ? 1.0f : -1.0f;
        float px = x - uy * SIDE * sg, py = y + ux * SIDE * sg;
        add_print(px, py, z, atan2f(uy, ux), w->wet / (float)STEPS_WET, w->fresh, w->side);
        w->wet -= 1.0f;
    }
    w->side ^= 1;
    w->sx = x;
    w->sy = y;
}

static uint32_t print_rgba(const print *p)
{
    uint32_t c = gbh_blood_rgba();
    if (!c)
        c = 0xFF00008Du;   /* the pools' usual red until one was drawn */
    uint32_t age = g_ticks - p->born;
    float dry = age < PRINT_FRESH ? 0.0f : (float)(age - PRINT_FRESH) / PRINT_DRY;   /* 0 fresh .. 1 gone */
    float dark = 0.75f + 0.25f * p->fresh - 0.3f * (dry > 1.0f ? 1.0f : dry);       /* drying: darker */
    float a = (0.35f + 0.55f * p->strength) * (1.0f - dry);
    if (a <= 0.0f)
        return 0;
    uint32_t r = (uint32_t)((float)(c & 255) * dark), g = (uint32_t)((float)(c >> 8 & 255) * dark),
             b = (uint32_t)((float)(c >> 16 & 255) * dark);
    return (uint32_t)(a * 255.0f) << 24 | (b > 255 ? 255 : b) << 16 | (g > 255 ? 255 : g) << 8 | (r > 255 ? 255 : r);
}

/* ---- the prints by block, made at the first tile of a frame -------------------------------------------------- */
#define NBUCKET 512
static int g_bucket[NBUCKET], g_next[NPRINT];
static uint64_t g_bucket_frame = (uint64_t)-1;

static int bucket_of(int bx, int by) { return ((bx * 73856093) ^ (by * 19349663)) & (NBUCKET - 1); }

/* render/gbh.c: a ground tile's lid was drawn - map block (bx, by) at height z: the prints on it */
void gta2_footprints_tile(uint64_t frame, int bx, int by, float z)
{
    if (!g_pcount)
        return;
    if (!opt_get(OPT_FOOTPRINTS)) {
        g_pcount = 0;
        return;
    }
    if (frame != g_bucket_frame) {
        g_bucket_frame = frame;
        ticks_update();
        make_tex();
        for (int i = 0; i < NBUCKET; i++)
            g_bucket[i] = -1;
        for (int k = 0; k < g_pcount; k++) {
            int i = (g_phead - 1 - k + NPRINT) % NPRINT;
            if (g_ticks - g_pr[i].born >= PRINT_FRESH + PRINT_DRY)
                continue;
            int b = bucket_of((int)floorf(g_pr[i].x), (int)floorf(g_pr[i].y));
            g_next[i] = g_bucket[b];
            g_bucket[b] = i;
        }
    }
    if (!g_tex)
        return;
    for (int i = g_bucket[bucket_of(bx, by)]; i >= 0; i = g_next[i]) {
        const print *p = &g_pr[i];
        if ((int)floorf(p->x) != bx || (int)floorf(p->y) != by || fabsf(p->z - z) > 0.75f)
            continue;
        uint32_t rgba = print_rgba(p);
        if (!rgba)
            continue;
        /* the sole along the walking direction: its length forward, the toes ahead */
        float fx = cosf(p->rot), fy = sinf(p->rot), sx = -fy, sy = fx;
        float l = FOOT_L * 0.5f, w = FOOT_W * 0.5f;
        const float xy[4][2] = {
            { p->x + fx * l - sx * w, p->y + fy * l - sy * w }, { p->x + fx * l + sx * w, p->y + fy * l + sy * w },
            { p->x - fx * l + sx * w, p->y - fy * l + sy * w }, { p->x - fx * l - sx * w, p->y - fy * l - sy * w } };
        float u0 = p->side ? 0.5f : 0.0f;
        const float uv[4][2] = { { u0, 0 }, { u0 + 0.5f, 0 }, { u0 + 0.5f, 1 }, { u0, 1 } };
        gbh_map_quad(g_tex, xy, z, uv, rgba, 1, 0);
    }
}
