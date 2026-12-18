/*
 * GTA 2 Recompiled - BLOOD TRACKS (own switch, maintainer 2026-12-02): bloody tyre tracks. Now and then a pedestrian run over by the
 * player leaves blood on the tyres: from where the person was hit (where the game puts the blood pool) the four
 * wheels print the game's own skid mark (sprites 1067..1070, render/gbh.c gbh_ground_strip) in blood red, solid at
 * first, worn out as the blood on the tyres runs out after a few blocks. The tracks last as long as the blood pool
 * and dry with it (gta2_gameplay.c MORE BLOOD: ~33 s fresh, 20 s drying, 40 s pale). Drawn under the first sprite of
 * the world draw; the game's simulation is not touched.
 *
 * Run over = the splat sample (gta2_rumble.c, 12156 bytes) at a near volume while the player drives - the same test
 * as the rumble's bump. Time runs on the game's tick counter (a paused game keeps its tracks).
 */
#include "wr.h"
#include "gta2_options.h"
#include "gta2_state.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

void gbh_ground_strip(float ax, float ay, float az, float bx, float by, float bz, float w, float v0, float v1,
                      int stage, uint32_t rgba);
uint32_t gbh_blood_rgba(void);   /* render/gbh.c: the blood pool's colour (RGBA bytes), 0 = unknown */

#define TICK_PTR 0x005E5BF8u   /* u16, +1 per game tick (docs/re/framerate.md), 30 per second */
#define NPTS 4096              /* track points kept (4 wheels) */
/* the blood pool's MORE BLOOD life (gta2_gameplay.c): fresh, drying (darker, thinner), pale, gone */
#define FRESH_TICKS (g_more ? 1000 : 560)
#define DRY_TICKS (g_more ? 600 : 220)   /* without MORE BLOOD: the game's own pools, ~27 s, no pale stain */
#define PALE_TICKS (g_more ? 1200 : 0)
#define GONE_TICKS 60
static int g_more;   /* MORE BLOOD on: the tracks last as long as its longer-lived pools */
#define SPRITE_LEN (24.0f / 64.0f)   /* the skid sprite's length in blocks (4 x 24 texels, 64 texels per block) */
#define STEP (SPRITE_LEN / 6.0f)     /* a point every sixth of the sprite */
#define WIDTH (4.0f / 64.0f)         /* the sprite's width */
/* the blood on the tyres is used up after a random length per person run over (maintainer 2026-12-02) */
#define LEN_MIN 1.2f
#define LEN_MAX 5.0f

typedef struct pt { float x, y, z, a; uint32_t tick, track; int prev; uint8_t row, stage; } pt;

static pt g_pts[NPTS];
static int g_head, g_count;           /* ring: oldest at (g_head - g_count) */
static uint32_t g_ticks;              /* the game's tick counter widened to 32 bits */
static uint16_t g_last_tick16;
static int g_tick_init;

/* a car with blood on its tyres (any car: the player's and the traffic's, maintainer 2026-12-02) */
#define NPAINT 24   /* (maintainer 2026-12-03: every car that runs someone over leaves tracks) */
typedef struct painter {
    uint32_t car;                     /* 0 = free */
    float blood, blood0;              /* blood left on its tyres / at the start */
    float fresh;                      /* how fresh the blood it took was, 0..1 (the pool's age, the cars before) */
    float len;                        /* blocks until it is used up, this time */
    float hit[3];                     /* where the person was hit (the blood pool) */
    float hit_f[2];                   /* the car's forward then */
    uint32_t track_base;              /* track ids: base + wheel */
    float last[4][3];                 /* each wheel's last point */
    int have_last[4], last_idx[4];    /* ... and its index in the ring */
    uint8_t row[4];
} painter;
static painter g_paint[NPAINT];
static uint32_t g_track_next = 1;

/* the blood pools seen (map position): a new one under a moving car = a person run over */
#define NPOOL 128
typedef struct pool { float x, y, z; uint32_t seen, born; int cars; float r; } pool;   /* born: first seen; cars: tracks taken from it; r: drawn radius */
static pool g_pool[NPOOL];
static int g_npool;
/* each car's position a frame ago (index in the car pool): moving or not */
#define CAR_N 306
static float g_car_prev[CAR_N][2];
static uint32_t g_car_prev_tick[CAR_N];
static uint32_t g_car_from[CAR_N], g_car_from_tick[CAR_N];   /* the pool (index + 1) each car took blood from, when */
/* each car's way over the last ~2 s (a place every 2 ticks): the pool comes when the person lies still, a fast car
 * (the player's, maintainer 2026-12-03: "no tracks with my car") is past it by then - it took the blood on the way */
#define HIST 32
#define HIST_TICKS 75
static float g_hist[CAR_N][HIST][2];
static uint32_t g_hist_tick[CAR_N][HIST];
static uint8_t g_hist_pos[CAR_N];
static uint32_t g_rng = 0x2545F491u;

static float rnd01(void)
{
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    g_rng ^= g_rng << 5;
    return (float)(g_rng >> 8) / 16777216.0f;
}

static float q14(uint32_t v) { return (float)(int32_t)v / 16384.0f; }

typedef struct car_pose { float cx, cy, cz, fx, fy, sx, sy, half_len, half_w; } car_pose;

static int car_pose_of(uint32_t c, car_pose *p)
{
    if (!c || !wr_mem_valid(c, 0xBC))
        return 0;
    uint32_t spr = wr_rd32(c + 0x50);
    if (!spr || !wr_mem_valid(spr, 0x40))
        return 0;
    p->cx = q14(wr_rd32(spr + 0x14));
    p->cy = q14(wr_rd32(spr + 0x18));
    p->cz = q14(wr_rd32(spr + 0x1C));
    float a = (float)(wr_rd16(spr) % 1440u) * (6.28318531f / 1440.0f);
    p->fx = sinf(a);   /* forward on the map (gta2_lights.c forward) */
    p->fy = cosf(a);
    p->sx = p->fy;
    p->sy = -p->fx;
    /* the car's size from its sprite's corner cache (as gta2_lights.c), a typical car without it */
    p->half_len = 0.44f;
    p->half_w = 0.22f;
    uint32_t cc = wr_rd32(spr + 4);
    if (cc && wr_mem_valid(cc, 0x2C)) {
        float x0 = q14(wr_rd32(cc + 0x0C)), y0 = q14(wr_rd32(cc + 0x10)), x1 = q14(wr_rd32(cc + 0x14));
        float y1 = q14(wr_rd32(cc + 0x18)), x2 = q14(wr_rd32(cc + 0x1C)), y2 = q14(wr_rd32(cc + 0x20));
        float w = sqrtf((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0)) * 0.5f;
        float l = sqrtf((x2 - x1) * (x2 - x1) + (y2 - y1) * (y2 - y1)) * 0.5f;
        if (w > 0.1f && w < 1.5f && l > 0.1f && l < 3.0f) {
            p->half_w = w;
            p->half_len = l;
        }
    }
    return 1;
}

/* for gta2_carfire.c: centre x y z, forward x y, half length, half width */
int gta2_car_pose(uint32_t c, float o[7])
{
    car_pose p;
    if (!car_pose_of(c, &p))
        return 0;
    o[0] = p.cx; o[1] = p.cy; o[2] = p.cz; o[3] = p.fx; o[4] = p.fy; o[5] = p.half_len; o[6] = p.half_w;
    return 1;
}

static void wheel_at(const car_pose *p, int i, float *x, float *y)
{
    float along = (i < 2 ? 0.62f : -0.62f) * p->half_len, side = (i & 1 ? 0.75f : -0.75f) * p->half_w;
    *x = p->cx + p->fx * along + p->sx * side;
    *y = p->cy + p->fy * along + p->sy * side;
}

static int add_point(float x, float y, float z, float a, uint32_t track, int prev, uint8_t row, uint8_t stage)
{
    int i = g_head;
    g_pts[i] = (pt){ x, y, z, a, g_ticks, track, prev, row, stage };
    g_head = (g_head + 1) % NPTS;
    if (g_count < NPTS)
        g_count++;
    return i;
}

/* the splat sample (gta2_rumble.c): no longer the trigger - the blood pool itself is (any car, not only the
 * player's); kept for the rumble's call */
void gta2_bloodtracks_splat(float vol) { (void)vol; }

static void ticks_update(void)
{
    uint16_t t = wr_rd16(TICK_PTR);
    if (!g_tick_init) {
        g_tick_init = 1;
        g_last_tick16 = t;
    }
    g_ticks += (uint16_t)(t - g_last_tick16);
    g_last_tick16 = t;
}

#define CAR_POOL_PTR 0x005E4CA0u   /* +4 active list head, link car+0x4C, +8 the 306 cars x 0xBC (docs/re/minimap.md 9) */

static int car_index(uint32_t cars, uint32_t c)
{
    uint32_t o = c - (cars + 8);
    return o % 0xBCu == 0 && o / 0xBCu < CAR_N ? (int)(o / 0xBCu) : -1;
}

static int g_count_painting(void);
static void start_painter(uint32_t car, const car_pose *p, float hx, float hy, float hz, float hr, float fresh)
{
    painter *t = NULL;
    for (int i = 0; i < NPAINT; i++) {
        if (g_paint[i].car == car)
            return;   /* still bloody from the last one */
        if (!t && !g_paint[i].car)
            t = &g_paint[i];
    }
    if (!t)
        return;
    g_rng ^= wr_time_ms() * 2654435761u;
    /* GORE > TRACKS NPC CARS / TRACKS YOUR CAR (maintainer 2026-12-03; defaults ALWAYS / 25 %), and on its own DRIFT
     * BLOOD: the game's skid marks of this car turn bloody while it drifts (gta2_bloodtracks_skid) */
    uint32_t ped = gta2_player_ped();
    int mine = ped && wr_mem_valid(ped + 0x16C, 4) && wr_rd32(ped + 0x16C) == car;
    float chance = 0.05f * (float)opt_get(mine ? OPT_TRACKS_PLAYER : OPT_TRACKS_NPC);
    int trail = chance > 0.0f && rnd01() < chance;
    if (!trail)   /* (DRIFT is rolled on its own where the marks are made: gta2_bloodtracks_skid) */
        return;
    static int logged;
    if (mine && logged < 10) {
        logged++;
        wr_log("blood tracks: your car %08X, %.0f %% fresh", car, fresh * 100.0f);
    }
    t->car = car;
    t->hit[0] = hx;
    t->hit[1] = hy;
    t->hit[2] = hz;
    t->blood = t->blood0 = 0.6f + 0.4f * rnd01();
    t->fresh = fresh;
    /* GORE > TRACK LENGTH (blocks): RANDOM anything from short to long, else about that length */
    static const float tlen[4] = { 0.0f, 1.5f, 3.0f, 6.0f };
    int lc = opt_get(OPT_TRACKS_LEN);
    t->len = (0.35f + 0.65f * fresh) * (lc ? tlen[lc] * (0.85f + 0.3f * rnd01()) : LEN_MIN + (6.5f - LEN_MIN) * rnd01());
    t->track_base = g_track_next;
    g_track_next += 4;
    (void)hr;
    for (int i = 0; i < 4; i++) {
        /* each wheel's track starts level with the pool ON ITS OWN WHEEL'S LINE (maintainer 2026-12-18: they must not run
         * together into a V): the two sides run parallel from the start; the side that went through the
         * pool starts in the blood. Was: both near the pool's centre (3/4 of the half width), spreading out to the
         * wheels - a V, and a gap beside a small pool. */
        float wx0, wy0;
        wheel_at(p, i, &wx0, &wy0);
        float lw = (wx0 - p->cx) * p->sx + (wy0 - p->cy) * p->sy;   /* the wheel's line, across the car */
        float lp = (hx - p->cx) * p->sx + (hy - p->cy) * p->sy;     /* the pool's centre, across */
        float side = lw - lp;
        t->last[i][0] = hx + p->sx * side;
        t->last[i][1] = hy + p->sy * side;
        t->last[i][2] = hz;
        t->row[i] = (uint8_t)(rnd01() * 6.0f);
        t->last_idx[i] = -1;
        /* the wheels ahead of the pool start now; the others when they get there (painter_update) */
        float ahead = (t->last[i][0] - p->cx) * p->fx + (t->last[i][1] - p->cy) * p->fy;
        float wx, wy;
        wheel_at(p, i, &wx, &wy);
        float wa = (wx - p->cx) * p->fx + (wy - p->cy) * p->fy;
        t->have_last[i] = wa >= ahead;
        if (t->have_last[i])
            t->last_idx[i] = add_point(t->last[i][0], t->last[i][1], hz, 0.0f, t->track_base + (uint32_t)i, -1,
                                       t->row[i], 0);
    }
    t->hit_f[0] = p->fx;
    t->hit_f[1] = p->fy;
}

static int g_count_painting(void)
{
    int n = 0;
    for (int i = 0; i < NPAINT; i++)
        n += g_paint[i].car != 0;
    return n;
}

/* FOOTPRINTS (gta2_footprints.c): how wet with blood the ground is at x, y, z - 0 dry, else the freshest pool there
 * (1 just made .. a trace when old). r is each pool's drawn radius: a BIGGER POOL (1.6x) counts as far as it is
 * drawn (maintainer 2026-12-18: some pools are bigger). */
float gta2_bloodtracks_wet(float x, float y, float z)
{
    ticks_update();   /* (by the tick's change: safe to call often; the clock runs with BLOOD TRACKS off too) */
    float best = 0.0f;
    for (int i = 0; i < g_npool; i++) {
        const pool *p = &g_pool[i];
        if (g_ticks - p->seen > 30 || fabsf(p->z - z) > 0.75f)
            continue;   /* not drawn any more (dried up, gone), or another floor */
        float dx = x - p->x, dy = y - p->y;
        if (dx * dx + dy * dy > p->r * p->r)
            continue;
        float age = (float)(g_ticks - p->born) / 1200.0f;
        float fresh = age > 0.8f ? 0.2f : 1.0f - age;
        if (fresh > best)
            best = fresh;
    }
    return best;
}

/* render/gbh.c: a blood pool sprite (1048..1053) drawn at map x, y, z (its centre), r its drawn radius */
void gta2_bloodtracks_pool(float x, float y, float z, float r)
{
    if (!opt_get(OPT_BLOOD_TRACKS) && !opt_get(OPT_FOOTPRINTS))
        return;
    ticks_update();
    int k = -1;
    for (int i = 0; i < g_npool; i++)
        if (fabsf(g_pool[i].x - x) < 0.2f && fabsf(g_pool[i].y - y) < 0.2f && fabsf(g_pool[i].z - z) < 0.5f) {
            g_pool[i].seen = g_ticks;
            g_pool[i].r = r;
            k = i;
            break;
        }
    if (k < 0) {   /* new: remember it (the oldest seen goes) */
        k = g_npool < NPOOL ? g_npool++ : 0;
        if (k == 0 && g_npool == NPOOL)
            for (int i = 1; i < NPOOL; i++)
                if (g_pool[i].seen < g_pool[k].seen)
                    k = i;
        g_pool[k] = (pool){ x, y, z, g_ticks, g_ticks, 0, r };
    }
    if (!opt_get(OPT_BLOOD_TRACKS))
        return;   /* FOOTPRINTS only: the pool is known, no tyre tracks */
    /* every moving car on it, each with its own tracks (a person run over by several cars: one set per car); a
     * car takes blood from one pool once (it stays on it for some frames) */
    uint32_t cars = wr_rd32(CAR_POOL_PTR);
    if (!cars || !wr_mem_valid(cars, 8))
        return;
    uint32_t c = wr_rd32(cars + 4);
    for (int n = 0; c && n < CAR_N; n++, c = wr_rd32(c + 0x4C)) {
        if (!wr_mem_valid(c, 0xBC))
            break;
        car_pose p;
        int ci = car_index(cars, c);
        if (ci < 0 || !car_pose_of(c, &p) || fabsf(p.cz - z) > 0.6f)
            continue;
        float dx = x - p.cx, dy = y - p.cy;
        float along = dx * p.fx + dy * p.fy, across = dx * p.sx + dy * p.sy;
        int on = fabsf(along) <= p.half_len + 0.2f && fabsf(across) <= p.half_w + 0.15f;
        if (on) {
            if (g_ticks - g_car_prev_tick[ci] > 3)
                continue;   /* not seen a moment ago: no speed known */
            float mx = p.cx - g_car_prev[ci][0], my = p.cy - g_car_prev[ci][1];
            if (mx * mx + my * my < 0.0004f)
                continue;   /* standing: a person shot next to it, not run over */
        } else if (g_ticks - g_pool[k].born <= 2) {
            /* a new pool behind it: did it drive over that place in the last ~2.5 s, and on since? */
            int past = 0;
            for (int h = 0; h < HIST && !past; h++) {
                if (!g_hist_tick[ci][h] || g_ticks - g_hist_tick[ci][h] > HIST_TICKS)
                    continue;
                float hx = x - g_hist[ci][h][0], hy = y - g_hist[ci][h][1];
                float gx = p.cx - g_hist[ci][h][0], gy = p.cy - g_hist[ci][h][1];
                /* under it then (its heading now: a car seldom turns much in that time), and moved on since */
                past = fabsf(hx * p.fx + hy * p.fy) <= p.half_len + 0.2f && fabsf(hx * p.sx + hy * p.sy) <= p.half_w + 0.2f &&
                       gx * gx + gy * gy > 0.04f;
            }
            if (!past)
                continue;
        } else {
            continue;
        }
        uint32_t key = (uint32_t)k + 1u;
        if (g_car_from[ci] == key && g_ticks - g_car_from_tick[ci] < 90)
            continue;   /* this pool's blood is already on its tyres */
        g_car_from[ci] = key;
        g_car_from_tick[ci] = g_ticks;
        /* (maintainer 2026-12-03) only the first car gets fresh blood: each one after takes less (0.6x each), and an
         * older pool less too (drying over ~40 s, never below a trace) */
        float age = (float)(g_ticks - g_pool[k].born) / 1200.0f;
        float fresh = powf(0.6f, (float)g_pool[k].cars) * (age > 0.8f ? 0.2f : 1.0f - age);
        if (fresh < 0.08f)
            continue;   /* nothing left to take */
        int before = g_count_painting();
        start_painter(c, &p, x, y, z, g_pool[k].r, fresh);
        if (g_count_painting() > before)
            g_pool[k].cars++;
    }
}

static void cars_remember(void)
{
    uint32_t cars = wr_rd32(CAR_POOL_PTR);
    if (!cars || !wr_mem_valid(cars, 8))
        return;
    uint32_t c = wr_rd32(cars + 4);
    for (int n = 0; c && n < CAR_N; n++, c = wr_rd32(c + 0x4C)) {
        if (!wr_mem_valid(c, 0xBC))
            break;
        int ci = car_index(cars, c);
        uint32_t spr = wr_rd32(c + 0x50);
        if (ci < 0 || !spr || !wr_mem_valid(spr, 0x20))
            continue;
        /* a moment ago: kept for a few ticks, so a pool drawn in the same frame still sees the movement */
        if (g_ticks - g_car_prev_tick[ci] >= 2 || g_car_prev_tick[ci] > g_ticks) {
            g_car_prev[ci][0] = q14(wr_rd32(spr + 0x14));
            g_car_prev[ci][1] = q14(wr_rd32(spr + 0x18));
            g_car_prev_tick[ci] = g_ticks;
            int h = g_hist_pos[ci] = (uint8_t)((g_hist_pos[ci] + 1) % HIST);
            g_hist[ci][h][0] = g_car_prev[ci][0];
            g_hist[ci][h][1] = g_car_prev[ci][1];
            g_hist_tick[ci][h] = g_ticks;
        }
    }
}

/* a bloody car's wheels: new points where they moved on */
static void painter_update(painter *t)
{
    car_pose p;
    if (!t->car || t->blood <= 0.0f || !car_pose_of(t->car, &p)) {
        t->car = 0;
        return;
    }
    float moved = 0;
    for (int i = 0; i < 4; i++) {
        float x, y;
        wheel_at(&p, i, &x, &y);
        if (!t->have_last[i]) {
            /* a wheel reaches the place of the hit: its track starts there */
            if ((x - t->last[i][0]) * t->hit_f[0] + (y - t->last[i][1]) * t->hit_f[1] < 0.0f)
                continue;
            if ((x - t->last[i][0]) * (x - t->last[i][0]) + (y - t->last[i][1]) * (y - t->last[i][1]) > 4.0f)
                continue;   /* never got there (reversed away) */
            t->have_last[i] = 1;
            t->last_idx[i] = add_point(t->last[i][0], t->last[i][1], t->last[i][2], 0.0f,
                                       t->track_base + (uint32_t)i, -1, t->row[i], 0);
        }
        float dx = x - t->last[i][0], dy = y - t->last[i][1], d = sqrtf(dx * dx + dy * dy);
        if (d > 2.5f || fabsf(p.cz - t->last[i][2]) > 0.5f) {   /* a jump (respawn, ramp): this wheel stops */
            t->have_last[i] = 0;
            t->last[i][0] = 1e9f;   /* and does not start again */
            continue;
        }
        if (d < STEP)
            continue;
        /* long moves (fast cars) are cut into sprite-sixths, so the skid's texture runs along the track */
        int n = (int)(d / STEP);
        if (n > 40)
            n = 40;
        for (int k = 1; k <= n; k++) {
            float f = (float)k / (float)n;
            float s = t->blood / t->blood0 * t->fresh;   /* 1 = fresh blood on the tyre .. 0 = used up / old */
            /* the sprite's stage: solid while there is plenty, then worn out (the game's own four stages) */
            uint8_t stage = s > 0.7f ? 0 : s > 0.45f ? 1 : s > 0.2f ? 2 : 3;
            t->row[i] = (uint8_t)((t->row[i] + 1) % 6);
            t->last_idx[i] = add_point(t->last[i][0] + dx * f, t->last[i][1] + dy * f, p.cz, 0.55f + 0.45f * s,
                                       t->track_base + (uint32_t)i, t->last_idx[i], t->row[i], stage);
        }
        t->last[i][0] = x;
        t->last[i][1] = y;
        t->last[i][2] = p.cz;
        if (d > moved)
            moved = d;   /* the distance the blood is worn off */
    }
    t->blood -= moved / t->len * t->blood0;
    if (t->blood <= 0.0f)
        t->car = 0;
}

/* the segments to draw this frame, by the map block they lie on: each is drawn right after its ground tile (render/gbh.c
 * after a tile's lid), so the ground drawn later never covers it and sprites drawn later stand on it (maintainer
 * 2026-12-02: drawn once under the first sprite, later tiles covered the tracks - they vanished, popped up again
 * whole as the camera moved) */
typedef struct seg { float ax, ay, az, bx, by, bz, v0; uint32_t rgba; int stage, next; } seg;
#define NSEG NPTS
#define NBUCKET 1024
static seg g_seg[NSEG];
static int g_nseg, g_bucket[NBUCKET];
static uint64_t g_seg_frame = ~0ull;

static int bucket_of(int bx, int by) { return ((bx * 73856093) ^ (by * 19349663)) & (NBUCKET - 1); }

/* (maintainer 2026-12-03: the tracks shone) the pool's reddest colour is a pure red (8D 00 00): with the day's light on
 * top it turned neon. Dried blood on the road is a dark brownish red: less bright, a little green and blue in it, and
 * all tracks (tyre tracks and drift marks) take it. 0 stays 0 (no pool drawn yet). */
static uint32_t blood_tone(uint32_t c, float fresh)
{
    if (!c)
        c = 0xFF00008Du;   /* until a pool was drawn: its usual red */
    /* fresh 0..1 (maintainer 2026-12-03): the first car through a new pool spreads fresh blood - a stronger, purer red;
     * the cars after, an older pool and drying give the dark brownish one */
    if (fresh < 0.0f) fresh = 0.0f;
    if (fresh > 1.0f) fresh = 1.0f;
    float r = (float)(c & 0xFF);
    uint32_t R = (uint32_t)(r * (0.62f + 0.33f * fresh)), G = (uint32_t)(r * (0.09f - 0.04f * fresh)),
             B = (uint32_t)(r * (0.07f - 0.03f * fresh));
    return (c & 0xFF000000u) | B << 16 | G << 8 | R;
}

static void prepare(void)
{
    g_nseg = 0;
    for (int i = 0; i < NBUCKET; i++)
        g_bucket[i] = -1;
    if (!opt_get(OPT_BLOOD_TRACKS)) {
        g_count = 0;
        for (int i = 0; i < NPAINT; i++)
            g_paint[i].car = 0;
        return;
    }
    g_more = opt_get(OPT_MORE_BLOOD);
    ticks_update();
    for (int i = 0; i < NPAINT; i++)
        painter_update(&g_paint[i]);
    cars_remember();
    while (g_count > 0) {   /* gone with their blood */
        const pt *o = &g_pts[(g_head - g_count + NPTS) % NPTS];
        if (g_ticks - o->tick < FRESH_TICKS + DRY_TICKS + PALE_TICKS + GONE_TICKS)
            break;
        g_count--;
    }
    /* (maintainer 2026-12-02) the blood pool's own red, a little darker */
    uint32_t raw = gbh_blood_rgba();
    for (int k = g_count - 1; k > 0; k--) {
        const pt *b = &g_pts[(g_head - k + NPTS) % NPTS];
        /* the same wheel's previous point (still in the ring: the same track) */
        const pt *a = b->prev >= 0 && g_pts[b->prev].track == b->track ? &g_pts[b->prev] : NULL;
        if (!a)
            continue;
        /* as the blood pool: fresh, then darker and thinner while drying, then a pale stain, then gone */
        uint32_t age = g_ticks - b->tick;
        float tint = 1.0f, al = 1.0f;
        if (age >= FRESH_TICKS) {
            float t = (float)(age - FRESH_TICKS) / (float)DRY_TICKS;
            if (t > 1.0f) t = 1.0f;
            tint = 1.0f - 0.45f * t;
            al = 1.0f - 0.6f * t;
        }
        if (age >= FRESH_TICKS + DRY_TICKS + PALE_TICKS)
            al *= 1.0f - (float)(age - FRESH_TICKS - DRY_TICKS - PALE_TICKS) / (float)GONE_TICKS;
        al *= b->a;
        if (al <= 0.01f || g_nseg >= NSEG)
            continue;
        /* how fresh: the point's strength (0.55 + 0.45 x the car's blood x its freshness), less while drying */
        uint32_t c = blood_tone(raw, (b->a - 0.55f) / 0.45f * (tint - 0.55f) / 0.45f);
        float kk = 0.78f * tint;
        uint32_t r = (uint32_t)((float)(c & 0xFF) * kk), g = (uint32_t)((float)(c >> 8 & 0xFF) * kk),
                 bl = (uint32_t)((float)(c >> 16 & 0xFF) * kk);
        seg *sg = &g_seg[g_nseg];
        *sg = (seg){ a->x, a->y, a->z, b->x, b->y, b->z, (float)b->row / 6.0f,
                     (uint32_t)(al * 255.0f) << 24 | bl << 16 | g << 8 | r, b->stage, -1 };
        /* the block under the segment's middle */
        int h = bucket_of((int)floorf((a->x + b->x) * 0.5f), (int)floorf((a->y + b->y) * 0.5f));
        sg->next = g_bucket[h];
        g_bucket[h] = g_nseg++;
    }
}

/* ---- DRIFT BLOOD (maintainer 2026-12-03): the game's own skid marks of a car with blood on its tyres are drawn in blood
 * (render/gbh.c asks for each skid mark sprite 1067..1070 on the map). A mark first seen under a bloody wheel is
 * remembered by its place and keeps its colour, drying as the tracks do. */
#define NSKID 2048
#define DRIFT_REACH 2.0f   /* blocks around a pool: the drift marks out of it fade to none by here */
#define DRIFT_WET   0.55f  /* a wheel this near the pool's centre goes through the blood */
typedef struct bskid { int32_t kx, ky; uint32_t tick; float s; uint8_t used; } bskid;
static bskid g_skid[NSKID];

static uint32_t blood_colour(uint32_t age, float s)
{
    float tint = 1.0f, al = 1.0f;
    if (age >= FRESH_TICKS) {
        float t = (float)(age - FRESH_TICKS) / (float)DRY_TICKS;
        if (t > 1.0f) t = 1.0f;
        tint = 1.0f - 0.45f * t;
        al = 1.0f - 0.6f * t;
    }
    uint32_t c = blood_tone(gbh_blood_rgba(), s * (tint - 0.55f) / 0.45f);
    if (age >= FRESH_TICKS + DRY_TICKS + PALE_TICKS)
        al *= 1.0f - (float)(age - FRESH_TICKS - DRY_TICKS - PALE_TICKS) / (float)GONE_TICKS;
    al *= 0.55f + 0.45f * s;
    if (al <= 0.01f)
        return 0;
    float kk = 0.78f * tint;
    uint32_t r = (uint32_t)((float)(c & 0xFF) * kk), g = (uint32_t)((float)(c >> 8 & 0xFF) * kk),
             b = (uint32_t)((float)(c >> 16 & 0xFF) * kk);
    return (uint32_t)(al * 255.0f) << 24 | b << 16 | g << 8 | r;
}

/* a drift mark's colour: blood that fades into the mark's own black as s falls (the mark stays as opaque) */
static uint32_t drift_colour(uint32_t age, float s)
{
    uint32_t c = blood_colour(age, s), full = blood_colour(age, 1.0f);   /* the colour as fresh as s, the opacity whole */
    if (!c || !full)
        return 0;
    /* darker than the tracks: soaked into the rubber, not a wet line (maintainer 2026-12-03: too bright) */
    uint32_t o = (uint32_t)((float)(full >> 24) * 0.85f) << 24;
    for (int k = 0; k < 3; k++)
        o |= (uint32_t)((float)(c >> (8 * k) & 0xFFu) * s * 0.8f) << (8 * k);
    return o;
}

uint32_t gta2_bloodtracks_skid(float x, float y, float z)
{
    if (!opt_get(OPT_BLOOD_TRACKS) || (!opt_get(OPT_DRIFT_BLOOD) && !opt_get(OPT_DRIFT_PLAYER)))
        return 0;
    int32_t kx = (int32_t)floorf(x * 32.0f), ky = (int32_t)floorf(y * 32.0f);
    uint32_t h = ((uint32_t)kx * 73856093u ^ (uint32_t)ky * 19349663u) & (NSKID - 1);
    int free_at = -1;
    for (int k = 0; k < 16; k++) {
        bskid *b = &g_skid[(h + (uint32_t)k) & (NSKID - 1)];
        if (b->used && b->kx == kx && b->ky == ky) {
            uint32_t age = g_ticks - b->tick;
            if (age >= FRESH_TICKS + DRY_TICKS + PALE_TICKS + GONE_TICKS) {
                b->used = 0;
                return 0;
            }
            return b->s > 0.0f ? drift_colour(age, b->s) : 0;
        }
        if (free_at < 0 && (!b->used || g_ticks - b->tick >= FRESH_TICKS + DRY_TICKS + PALE_TICKS + GONE_TICKS))
            free_at = (int)((h + (uint32_t)k) & (NSKID - 1));
    }
    /* new (maintainer 2026-12-03): a drift mark near a blood pool - by the car whose wheel is on it; each car rolls
     * DRIFT YOUR CAR / DRIFT NPC CARS once per pool, then all its marks there are bloody (or none are) */
    int pk = -1;
    float best = DRIFT_REACH * DRIFT_REACH;
    for (int i = 0; i < g_npool; i++) {
        float dx = g_pool[i].x - x, dy = g_pool[i].y - y, d = dx * dx + dy * dy;
        if (d <= best && fabsf(g_pool[i].z - z) < 0.6f) {
            best = d;
            pk = i;
        }
    }
    if (pk < 0)
        return 0;
    uint32_t cars = wr_rd32(CAR_POOL_PTR), car = 0;
    int wet = 0;   /* one of its wheels is in the pool now */
    if (!cars || !wr_mem_valid(cars, 8))
        return 0;
    uint32_t c = wr_rd32(cars + 4);
    for (int n = 0; c && n < CAR_N && !car; n++, c = wr_rd32(c + 0x4C)) {
        car_pose p;
        if (!wr_mem_valid(c, 0xBC) || !car_pose_of(c, &p) || fabsf(p.cz - z) > 0.6f)
            continue;
        for (int w = 0; w < 4 && !car; w++) {
            float wx, wy;
            wheel_at(&p, w, &wx, &wy);
            if ((wx - x) * (wx - x) + (wy - y) * (wy - y) <= 0.5f * 0.5f)
                car = c;
        }
        for (int w = 0; car && w < 4; w++) {
            float wx, wy;
            wheel_at(&p, w, &wx, &wy);
            float dx = wx - g_pool[pk].x, dy = wy - g_pool[pk].y;
            wet |= dx * dx + dy * dy <= DRIFT_WET * DRIFT_WET;
        }
    }
    if (!car)
        return 0;   /* a mark of before: not decided here */
    /* this car's roll for this pool */
    static struct { uint32_t car, born; int pool, yes, wet; float s; } roll[32];
    static int roll_next;
    int r = -1;
    for (int i = 0; i < 32; i++)
        if (roll[i].car == car && roll[i].pool == pk && roll[i].born == g_pool[pk].born)
            r = i;
    if (r < 0) {
        uint32_t ped = gta2_player_ped();
        int mine = ped && wr_mem_valid(ped + 0x16C, 4) && wr_rd32(ped + 0x16C) == car;
        g_rng ^= wr_time_ms() * 2654435761u;
        float ch = 0.05f * (float)opt_get(mine ? OPT_DRIFT_PLAYER : OPT_DRIFT_BLOOD);
        float age = (float)(g_ticks - g_pool[pk].born) / 1200.0f;
        r = roll_next;
        roll_next = (roll_next + 1) % 32;
        roll[r].car = car;
        roll[r].pool = pk;
        roll[r].born = g_pool[pk].born;
        roll[r].yes = ch > 0.0f && rnd01() < ch;
        roll[r].wet = 0;
        roll[r].s = age > 0.8f ? 0.3f : 1.0f - 0.7f * age / 0.8f;   /* an older pool: paler */
    }
    /* (maintainer 2026-12-03: the marks come out of the pool) the tyres take blood only once through the pool: the
     * marks before stay black; then full at the pool, fading with the distance from it, none by DRIFT_REACH */
    roll[r].wet |= wet;
    float d = sqrtf(best), fall = d <= DRIFT_WET ? 1.0f : 1.0f - (d - DRIFT_WET) / (DRIFT_REACH - DRIFT_WET);
    float sv = roll[r].yes && roll[r].wet ? roll[r].s * fall * fall : 0.0f;
    if (sv < 0.05f)
        sv = 0.0f;
    if (free_at >= 0)
        g_skid[free_at] = (bskid){ kx, ky, g_ticks, sv, 1 };
    return sv > 0.0f ? drift_colour(0, sv) : 0;
}

/* render/gbh.c: a ground tile's lid was drawn - map block (bx, by) at height z; frame = the renderer's frame count */
void gta2_bloodtracks_tile(uint64_t frame, int bx, int by, float z)
{
    if (frame != g_seg_frame) {
        g_seg_frame = frame;
        prepare();
    }
    for (int i = g_bucket[bucket_of(bx, by)]; i >= 0; i = g_seg[i].next) {
        const seg *sg = &g_seg[i];
        float mx = (sg->ax + sg->bx) * 0.5f, my = (sg->ay + sg->by) * 0.5f;
        if ((int)floorf(mx) != bx || (int)floorf(my) != by || fabsf(sg->az - z) > 0.35f)
            continue;
        gbh_ground_strip(sg->ax, sg->ay, z, sg->bx, sg->by, z, WIDTH, sg->v0, sg->v0 + 1.0f / 6.0f, sg->stage,
                         sg->rgba);
    }
}
