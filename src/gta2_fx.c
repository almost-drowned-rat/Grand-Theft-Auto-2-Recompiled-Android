/*
 * GTA 2 Recompiled - ENHANCED LIGHTING: embers (maintainer 2026-12-02: "Glutfunken wirken perfekt" - keep).
 * Embers rise from burning cars and burning people (gta2_carfire.c calls gta2_fx_embers): tiny glowing bits that
 * drift on the wind, flicker and cool from yellow over orange to a dark red before they go out. (Sparks at hits and
 * crashes were tried and taken out: the maintainer wants those stock.) The particle code keeps a spark kind (falling,
 * bouncing) unused.
 * Drawn added (render/gbh.c gbh_streak) after the world, before the bloom - the hot ones bloom. Time runs on the game's
 * ticks: a paused game holds them still.
 */
#include "wr.h"

#include <math.h>
#include <stdint.h>

void gbh_streak(float ax, float ay, float az, float bx, float by, float bz, float width, uint32_t rgba);
void gbh_fx_light(float x, float y, float z, float r, float g, float b, float rad);

#define TICK_PTR 0x005E5BF8u   /* u16, +1 per game tick, 30 per second */
#define NPART 6000

typedef struct part {
    float x, y, z, vx, vy, vz, px, py, pz, ground;
    uint16_t age, life;
    uint8_t spark;             /* 1 spark, 0 ember */
    uint8_t seed;
} part;

static part g_part[NPART];
static int g_npart;
static uint16_t g_last16;
static int g_tinit, g_dt;
static uint32_t g_rng = 0x1B873593u;

static float rnd01(void)
{
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    g_rng ^= g_rng << 5;
    return (float)(g_rng >> 8) / 16777216.0f;
}

static part *alloc(void)
{
    if (g_npart < NPART)
        return &g_part[g_npart++];
    return &g_part[(int)(rnd01() * NPART) % NPART];   /* full: an old one makes room */
}

/* embers from a fire at x y z (the flames' centre), n of them; big = a big fire (higher, longer) */
void gta2_fx_embers(float x, float y, float z, int n, int big)
{
    for (int i = 0; i < n; i++) {
        part *p = alloc();
        float r = big ? 0.3f : 0.18f;
        p->x = p->px = x + (rnd01() - 0.5f) * r;
        p->y = p->py = y + (rnd01() - 0.5f) * r;
        p->z = p->pz = z + 0.1f + rnd01() * 0.2f;
        p->ground = z;
        p->vx = 0.006f + (rnd01() - 0.5f) * 0.02f;   /* the smoke's wind (gta2_carfire.c), wider */
        p->vy = -0.004f + (rnd01() - 0.5f) * 0.02f;
        p->vz = 0.012f + rnd01() * (big ? 0.02f : 0.012f);
        p->age = 0;
        p->life = (uint16_t)(18 + rnd01() * (big ? 40 : 25));
        p->spark = 0;
        p->seed = (uint8_t)(rnd01() * 255);
    }
}

void gta2_fx_draw(void)
{
    uint16_t t16 = wr_rd16(TICK_PTR);
    if (!g_tinit) {
        g_tinit = 1;
        g_last16 = t16;
    }
    g_dt = (uint16_t)(t16 - g_last16);
    if (g_dt > 30)
        g_dt = 30;   /* a load or a long pause: no jump */
    g_last16 = t16;
    int dt = g_dt;
    int w = 0;
    for (int i = 0; i < g_npart; i++) {
        part *p = &g_part[i];
        p->px = p->x;
        p->py = p->y;
        p->pz = p->z;
        for (int t = 0; t < dt; t++) {
            p->age++;
            if (p->spark) {
                p->vz -= 0.006f;   /* falling */
                p->vx *= 0.96f;
                p->vy *= 0.96f;
            } else {
                /* an ember: rises slower as it cools, swirls a little */
                p->vz *= 0.97f;
                float sw = sinf((float)(p->age + p->seed) * 0.35f) * 0.002f;
                p->vx += sw;
                p->vy += cosf((float)(p->age * 1.3f + p->seed) * 0.3f) * 0.002f;
            }
            p->x += p->vx;
            p->y += p->vy;
            p->z += p->vz;
            if (p->spark && p->z < p->ground) {   /* the ground: one bounce, most of the speed gone */
                p->z = p->ground;
                p->vz = -p->vz * 0.35f;
                p->vx *= 0.6f;
                p->vy *= 0.6f;
            }
        }
        if (p->age >= p->life)
            continue;
        g_part[w++] = *p;
    }
    g_npart = w;
    for (int i = 0; i < g_npart; i++) {
        const part *p = &g_part[i];
        float a = (float)p->age / (float)p->life;   /* 0 hot .. 1 out */
        float r, g, b, width;
        if (p->spark) {
            /* white-yellow, then orange; the streak = this frame's way (at least a short one) */
            float k = 1.0f - a * a;
            r = 1.0f * k;
            g = (0.85f - 0.45f * a) * k;
            b = (0.55f - 0.5f * a) * k;
            width = 1.1f;
        } else {
            /* yellow-orange to a dark red, flickering */
            float fl = 0.7f + 0.3f * sinf((float)(p->age * 2 + p->seed) * 0.9f);
            float k = (a < 0.1f ? a / 0.1f : 1.0f) * (1.0f - a) * fl;
            r = 1.0f * k;
            g = (0.55f - 0.4f * a) * k;
            b = 0.12f * (1.0f - a) * k;
            width = 1.4f;
        }
        float ax = p->px, ay = p->py, az = p->pz;
        float dx = p->x - ax, dy = p->y - ay;
        if (dx * dx + dy * dy < 0.0004f) {   /* standing (a paused game, a slow ember): a dot */
            ax = p->x - p->vx * 0.5f;
            ay = p->y - p->vy * 0.5f;
        }
        uint32_t c = (uint32_t)(b * 255.0f) << 16 | (uint32_t)(g * 255.0f) << 8 | (uint32_t)(r * 255.0f);
        gbh_streak(ax, ay, az, p->x, p->y, p->z, width, c);
    }
}
