/*
 * GTA 2 Recompiled - ENHANCEMENTS > EXPLOSIONS (issue #30, maintainer 2026-12-18: "Debris falling away from it, the
 * cars have a cloud of smoke after it"). Only pictures: own random numbers, nothing the game reads - the game's own
 * burning debris (4 pieces of a large blast, real objects that set fire) stays as it is.
 *
 * - SMOKE AFTER A BLAST: once a blast's fireball has burnt out (its sprites 877..896 no longer drawn), about a second
 *   of dark billows that rise, drift with the wind and thin out. A car that burns on smokes by chance as before
 *   (gta2_carfire.c - the maintainer's choice), the cloud only bridges the blast.
 * - SCORCH MARKS: a burnt patch on the ground where it blew up, a minute, then it fades. Drawn on the ground tiles
 *   (render/gbh.c, after each tile like the blood tracks): every sprite stands on it.
 * - DEBRIS (OFF / FEW / MANY): pieces of a car that blows up (the game's wrecked test turning on, gta2_carfire.c), a
 *   good half in the car's own paint (the mean colour of its sprite, render/gbh.c), the rest dark metal, some glowing
 *   at first with a trail of embers. They fly, spin, bounce, lie for half a minute, then fade.
 * - For the FOG (gta2_fog.c): the blasts of the last seconds - a blast pushes the wisps away and lights them.
 * Time runs on the game's ticks (a paused game holds everything still). Drawn with ENHANCED LIGHTING (it finds the
 * blasts and the world's light).
 */
#include "wr.h"
#include "gta2_options.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

void gbh_puff(float x, float y, float z, float size, float rot, uint32_t rgba);   /* render/gbh.c */
void gbh_map_quad(void *tex, const float xy[4][2], float z, const float uv[4][2], uint32_t rgba, int lit, int additive);
void *gbh_port_atlas_create(const uint32_t *rgba, uint32_t w, uint32_t h);
void gta2_fx_embers(float x, float y, float z, int n, int big);                    /* gta2_fx.c */

#define TICK_PTR 0x005E5BF8u   /* u16, +1 per game tick, 30 per second */

static uint32_t g_ticks;
static uint16_t g_last16;
static int g_tinit;
static uint32_t g_rng = 0x2545F491u;

static float rnd01(void)
{
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    g_rng ^= g_rng << 5;
    return (float)(g_rng >> 8) / 16777216.0f;
}

/* ---- the blasts ---------------------------------------------------------------------------------------------- */
#define NBLAST 16
#define FIREBALL_GONE 4     /* ticks without a sprite: the fireball has burnt out */
#define CLOUD_TICKS 30      /* the cloud's billows come for about a second */
typedef struct blast {
    float x, y, z;
    uint32_t born, seen, id;
    int cloud;              /* 0 waiting for the fireball, 1 billowing, 2 done */
    uint32_t cloud_at;
    float acc;
    int plume;              /* BIG PLUME (maintainer 2026-12-18): a large column rising during the fireball, by chance */
    float pacc;
} blast;
static blast g_bl[NBLAST];
static int g_nbl;
static uint32_t g_next_id = 1;

/* ---- the cloud's billows ------------------------------------------------------------------------------------- */
#define NPUFF 768
/* kind 0: a billow of the cloud after the blast (drifts, rises); the MUSHROOM (maintainer 2026-12-18: "ein richtiger
 * pilz wie ein atompilz"): 1 the stem (shoots up from the blast, slows), 2 the cap (a ring rolling outward at the top,
 * its underside lit by the fire at first), 3 the ground ring (dust rushing out along the street). The mushroom's parts
 * move on curves from the blast's centre (cx, cy, zb), leaning with the wind with their height (seen from above, the
 * stem shows beside the cap). */
typedef struct puff {
    float x, y, z, vx, vy, vz, size0, size1, rot, spin, dark;
    uint32_t born, life;
    int kind;
    float cx, cy, zb, ang, r0, r1, h;
} puff;
static puff g_puff[NPUFF];
static int g_npuff;
#define LEAN_X 0.22f   /* the mushroom's lean per block of height (the wind, as the car fires' smoke) */
#define LEAN_Y -0.10f

static void puff_add(float x, float y, float z, float s0, float s1, uint32_t life, float dark)
{
    if (g_npuff >= NPUFF)
        return;
    puff *p = &g_puff[g_npuff++];
    p->x = x;
    p->y = y;
    p->z = z;
    p->vx = 0.007f + (rnd01() - 0.5f) * 0.012f;   /* the wind, as the car fires' smoke */
    p->vy = -0.005f + (rnd01() - 0.5f) * 0.012f;
    p->vz = 0.012f;   /* rising */
    p->size0 = s0;
    p->size1 = s1;
    p->rot = rnd01() * 6.2832f;
    p->spin = (rnd01() - 0.5f) * 0.03f;
    p->dark = dark;
    p->born = g_ticks;
    p->life = life;
    p->kind = 0;
}

/* a part of the mushroom: kind 1..3, at angle ang between radius r0 and r1, h its height above the blast */
static void mush_add(const blast *b, int kind, float ang, float r0, float r1, float h, float s0, float s1, uint32_t life)
{
    if (g_npuff >= NPUFF)
        return;
    puff *p = &g_puff[g_npuff++];
    memset(p, 0, sizeof *p);
    p->kind = kind;
    p->cx = b->x;
    p->cy = b->y;
    p->zb = b->z;
    p->ang = ang;
    p->r0 = r0;
    p->r1 = r1;
    p->h = h;
    p->size0 = s0;
    p->size1 = s1;
    p->rot = rnd01() * 6.2832f;
    p->spin = (rnd01() - 0.5f) * 0.02f;
    p->dark = kind == 1 ? 0.9f : kind == 2 ? 0.45f : 0.2f;   /* the stem darkest, the cap lighter, the dust light */
    p->born = g_ticks;
    p->life = life;
}

/* where a puff is now (age in ticks): x, y, z, and how much the fire still lights it (0..1) */
static void puff_place(const puff *p, float age, float *x, float *y, float *z, float *warm)
{
    float e;
    switch (p->kind) {
    case 1:   /* the stem: up fast, slowing (most of the height in the first second and a half) */
        e = 1.0f - expf(-age / 14.0f);
        *z = p->zb + p->h * e;
        *x = p->cx + cosf(p->ang) * p->r0 + LEAN_X * (*z - p->zb);
        *y = p->cy + sinf(p->ang) * p->r0 + LEAN_Y * (*z - p->zb);
        *warm = age < 40.0f ? 1.0f - age / 40.0f : 0.0f;
        return;
    case 2: {   /* the cap: rises a little more while its ring rolls outward */
        e = 1.0f - expf(-age / 26.0f);
        float r = p->r0 + (p->r1 - p->r0) * e;
        *z = p->zb + p->h + 0.6f * (1.0f - expf(-age / 40.0f));
        *x = p->cx + cosf(p->ang) * r + LEAN_X * (*z - p->zb);
        *y = p->cy + sinf(p->ang) * r + LEAN_Y * (*z - p->zb);
        *warm = age < 50.0f ? (1.0f - age / 50.0f) * (p->r1 > 0.5f ? 0.8f : 1.0f) : 0.0f;
        return;
    }
    case 4: {   /* the plume: from where it formed a little outward and up, slowing; the core lit by the fire */
        e = 1.0f - expf(-age / 30.0f);
        float r = p->r0 + (p->r1 - p->r0) * e;
        *z = p->zb + p->h + 0.5f * e;
        *x = p->cx + cosf(p->ang) * r + LEAN_X * 0.3f * (*z - p->zb);
        *y = p->cy + sinf(p->ang) * r + LEAN_Y * 0.3f * (*z - p->zb);
        float core = 1.0f - p->dark;   /* 1 at the centre */
        *warm = age < 35.0f ? (1.0f - age / 35.0f) * core * core : 0.0f;
        return;
    }
    case 3: {   /* the ground ring: rushes out, stops */
        e = 1.0f - expf(-age / 9.0f);
        float r = p->r0 + (p->r1 - p->r0) * e;
        *z = p->zb + 0.15f;
        *x = p->cx + cosf(p->ang) * r;
        *y = p->cy + sinf(p->ang) * r;
        *warm = 0.0f;
        return;
    }
    default:
        *x = p->x + p->vx * age;
        *y = p->y + p->vy * age;
        *z = p->z + p->vz * age;
        *warm = 0.0f;
    }
}

/* ---- scorch marks -------------------------------------------------------------------------------------------- */
#define NSCORCH 24
#define SCORCH_FULL 1800    /* a minute */
#define SCORCH_FADE 600
typedef struct scorch { float x, y, z, r; uint32_t born; uint8_t var, flip; } scorch;
static scorch g_sc[NSCORCH];
static int g_nsc;

/* ---- debris -------------------------------------------------------------------------------------------------- */
#define NPIECE 192
#define PIECE_LIE 900       /* half a minute on the ground */
#define PIECE_FADE 150
typedef struct piece {
    float x, y, z, vx, vy, vz, rot, spin, size, ground, hot, eacc;
    uint32_t rgba, landed;
    uint8_t shape, bounces;
} piece;
static piece g_pc[NPIECE];
static int g_npc;

/* the cars' paint (render/gbh.c, every car drawn): a small table by car */
#define NPAINT 128
static struct { uint32_t car, rgba; } g_paint[NPAINT];

void gta2_blast_car_paint(uint32_t car, uint32_t rgba)
{
    uint32_t h = (car * 2654435761u) >> 25;   /* 0..127 */
    g_paint[h].car = car;
    g_paint[h].rgba = rgba;
}

static uint32_t paint_of(uint32_t car)
{
    uint32_t h = (car * 2654435761u) >> 25;
    return g_paint[h].car == car ? g_paint[h].rgba : 0;
}

/* ---- the pictures: shards and scorch marks, made once -------------------------------------------------------- */
#define SH_N 8              /* shard shapes, 16 x 16 each, in a 128 x 16 atlas */
#define SC_N 2              /* scorch marks, 64 x 64 each, in a 128 x 64 atlas */
static void *g_shards, *g_scorch;
static int g_tex_tried;

static float hash01(uint32_t a)
{
    a ^= a >> 16; a *= 0x7FEB352Du; a ^= a >> 15; a *= 0x846CA68Bu; a ^= a >> 16;
    return (float)(a >> 8) / 16777216.0f;
}

static void make_textures(void)
{
    if (g_tex_tried)
        return;
    g_tex_tried = 1;
    /* shards: an irregular polygon of 5..7 corners, white with a darker rim and a light edge on one side (metal) */
    static uint32_t img[128 * 16];
    memset(img, 0, sizeof img);
    for (int s = 0; s < SH_N; s++) {
        int nc = 5 + (int)(hash01(s * 31u + 7u) * 3.0f);
        float px[8], py[8];
        for (int i = 0; i < nc; i++) {
            float a = 6.2832f * ((float)i + 0.6f * hash01(s * 97u + i)) / (float)nc;
            float r = 4.0f + 3.5f * hash01(s * 131u + i * 7u);
            if (s & 1)
                r *= i & 1 ? 0.55f : 1.0f;   /* every other shape long and thin: a strip of sheet metal */
            px[i] = 8.0f + cosf(a) * r;
            py[i] = 8.0f + sinf(a) * r;
        }
        for (int y = 0; y < 16; y++)
            for (int x = 0; x < 16; x++) {
                float fx = (float)x + 0.5f, fy = (float)y + 0.5f, dmin = 99.0f;
                int in = 0;
                for (int i = 0, j = nc - 1; i < nc; j = i++) {
                    if ((py[i] > fy) != (py[j] > fy) && fx < (px[j] - px[i]) * (fy - py[i]) / (py[j] - py[i]) + px[i])
                        in = !in;
                    float ex = px[j] - px[i], ey = py[j] - py[i], l2 = ex * ex + ey * ey;
                    float t = l2 > 0 ? ((fx - px[i]) * ex + (fy - py[i]) * ey) / l2 : 0;
                    t = t < 0 ? 0 : t > 1 ? 1 : t;
                    float dx = fx - (px[i] + ex * t), dy = fy - (py[i] + ey * t), d = sqrtf(dx * dx + dy * dy);
                    if (d < dmin)
                        dmin = d;
                }
                if (!in)
                    continue;
                float shade = dmin < 1.0f ? 0.7f : 1.0f;
                if (dmin < 1.0f && fx + fy < 16.0f)
                    shade = 1.0f;   /* the edge toward the light */
                shade *= 0.88f + 0.12f * hash01((uint32_t)(s * 4099 + y * 16 + x));
                uint32_t v = (uint32_t)(shade * 255.0f);
                img[y * 128 + s * 16 + x] = 0xFF000000u | v << 16 | v << 8 | v;
            }
    }
    g_shards = gbh_port_atlas_create(img, 128, 16);
    /* scorch marks: a dark brown-black patch, densest in the middle, frayed into streaks at the rim */
    static uint32_t sc[128 * 64];
    for (int v = 0; v < SC_N; v++)
        for (int y = 0; y < 64; y++)
            for (int x = 0; x < 64; x++) {
                float dx = ((float)x + 0.5f) / 32.0f - 1.0f, dy = ((float)y + 0.5f) / 32.0f - 1.0f;
                float r = sqrtf(dx * dx + dy * dy), a = atan2f(dy, dx);
                int k = (int)((a + 3.1416f) / 6.2832f * 24.0f) % 24;
                float streak = 0.55f + 0.35f * hash01(v * 1000u + (uint32_t)k) + 0.1f * hash01(v * 777u + (uint32_t)(k + 1));
                float edge = r / streak;
                float al = edge < 0.35f ? 0.9f : edge < 1.0f ? 0.9f * (1.0f - (edge - 0.35f) / 0.65f) : 0.0f;
                al *= 0.75f + 0.25f * hash01((uint32_t)(v * 9001 + y * 64 + x));
                if (al < 0)
                    al = 0;
                uint32_t c = 0x00101418u;   /* R 0x18 G 0x14 B 0x10: soot */
                sc[y * 128 + v * 64 + x] = (uint32_t)(al * 255.0f) << 24 | c;
            }
    g_scorch = gbh_port_atlas_create(sc, 128, 64);
    wr_log("[BLAST] pictures: shards %s, scorch %s", g_shards ? "ok" : "FAILED", g_scorch ? "ok" : "FAILED");
}

/* ---- from the renderer / the car fires ----------------------------------------------------------------------- */
/* every explosion sprite drawn (render/gbh.c -> gta2_carfire_explosion): a new blast, or one still burning */
void gta2_blast_note(float x, float y, float z)
{
    for (int i = 0; i < g_nbl; i++)
        if (fabsf(g_bl[i].x - x) < 1.5f && fabsf(g_bl[i].y - y) < 1.5f && g_ticks - g_bl[i].seen < 30) {
            g_bl[i].seen = g_ticks;
            return;
        }
    int k = 0;
    if (g_nbl < NBLAST)
        k = g_nbl++;
    else
        for (int i = 1; i < NBLAST; i++)
            if (g_bl[i].seen < g_bl[k].seen)
                k = i;
    /* the big plume: by chance (40 %), dev GTA2_BLAST_PLUME=1 every blast (to judge it), =0 never */
    static int force = -2;
    if (force == -2) {
        const char *e = getenv("GTA2_BLAST_PLUME");
        force = e && *e ? (*e == '1') : -1;
    }
    /* BLAST CLOUD (maintainer 2026-12-18): 0 OFF, 1 ORIGINAL (the first column), 2 MUSHROOM, 3 PLUME, 4 RANDOM (one of
     * the three, new for every blast); plume = the kind this blast raises, 0 none */
    int style = opt_get(OPT_BLAST_CLOUD), plume = 0;
    if (style > 0 && (force >= 0 ? force : rnd01() < 0.4f))
        plume = style == 4 ? 1 + (int)(rnd01() * 2.999f) : style;
    g_bl[k] = (blast){ x, y, z, g_ticks, g_ticks, g_next_id++, 0, 0, 0.0f, plume, 0.0f };
    if (opt_get(OPT_SCORCH)) {
        int s = 0;
        if (g_nsc < NSCORCH)
            s = g_nsc++;
        else
            for (int i = 1; i < NSCORCH; i++)
                if (g_sc[i].born < g_sc[s].born)
                    s = i;
        g_sc[s] = (scorch){ x, y, z, 0.75f + 0.4f * rnd01(), g_ticks, (uint8_t)(rnd01() * SC_N), (uint8_t)(rnd01() * 4.0f) };
    }
}

/* a car just turned into a wreck (gta2_carfire.c): its pieces fly. o = centre xyz, forward xy, half length, width */
void gta2_blast_car(uint32_t car, const float o[7])
{
    int mode = opt_get(OPT_DEBRIS);
    if (mode <= 0)
        return;
    g_rng ^= car * 2654435761u ^ g_ticks;
    int n = mode == 1 ? 6 + (int)(rnd01() * 3.0f) : 12 + (int)(rnd01() * 5.0f);
    uint32_t paint = paint_of(car);
    for (int i = 0; i < n && g_npc < NPIECE; i++) {
        piece *p = &g_pc[g_npc++];
        memset(p, 0, sizeof *p);
        float al = (rnd01() * 2.0f - 1.0f) * o[5] * 0.8f, ac = (rnd01() * 2.0f - 1.0f) * o[6] * 0.8f;
        p->x = o[0] + o[3] * al + o[4] * ac;
        p->y = o[1] + o[4] * al - o[3] * ac;
        p->z = o[2] + 0.3f;
        p->ground = o[2];
        float a = rnd01() * 6.2832f, sp = 0.035f + 0.08f * rnd01();
        p->vx = cosf(a) * sp;
        p->vy = sinf(a) * sp;
        p->vz = 0.07f + 0.1f * rnd01();
        p->rot = rnd01() * 6.2832f;
        p->spin = (rnd01() - 0.5f) * 0.6f;
        {   /* (maintainer 2026-12-18: random sizes) mostly small splinters, some middling, now and then a big panel */
            float r = rnd01();
            p->size = r < 0.55f ? 0.04f + 0.05f * rnd01() : r < 0.88f ? 0.09f + 0.07f * rnd01() : 0.18f + 0.12f * rnd01();
            if (p->size > 0.17f) {   /* a big piece flies lower and slower */
                p->vx *= 0.6f;
                p->vy *= 0.6f;
                p->vz *= 0.7f;
            }
        }
        p->shape = (uint8_t)(rnd01() * SH_N);
        if (paint && rnd01() < 0.55f) {   /* the car's own paint, a little lighter or darker */
            float k = 0.6f + 0.45f * rnd01();
            uint32_t r = (uint32_t)((float)(paint & 255) * k), g = (uint32_t)((float)(paint >> 8 & 255) * k),
                     b = (uint32_t)((float)(paint >> 16 & 255) * k);
            p->rgba = 0xFF000000u | (b > 255 ? 255 : b) << 16 | (g > 255 ? 255 : g) << 8 | (r > 255 ? 255 : r);
        } else {   /* dark metal, a cool grey */
            uint32_t v = 34u + (uint32_t)(40.0f * rnd01());
            p->rgba = 0xFF000000u | (v + 6) << 16 | (v + 2) << 8 | v;
        }
        p->hot = rnd01() < 0.35f ? 1.0f : 0.0f;
    }
}

/* the blasts of the last seconds, for the fog: x, y, z, age in ticks, id (new ones: a push) */
int gta2_blast_list(float (*out)[5], int max)
{
    int n = 0;
    for (int i = 0; i < g_nbl && n < max; i++) {
        uint32_t age = g_ticks - g_bl[i].born;
        if (age > 120)
            continue;
        out[n][0] = g_bl[i].x;
        out[n][1] = g_bl[i].y;
        out[n][2] = g_bl[i].z;
        out[n][3] = (float)age;
        out[n][4] = (float)g_bl[i].id;
        n++;
    }
    return n;
}

/* ---- each frame ---------------------------------------------------------------------------------------------- */
static void piece_step(piece *p)
{
    if (p->landed)
        return;
    p->vz -= 0.011f;   /* gravity, blocks a tick squared */
    p->vx *= 0.99f;
    p->vy *= 0.99f;
    p->x += p->vx;
    p->y += p->vy;
    p->z += p->vz;
    p->rot += p->spin;
    if (p->z <= p->ground) {
        p->z = p->ground;
        if (p->vz < -0.035f && p->bounces < 2) {   /* a bounce or two, each lower */
            p->vz = -p->vz * 0.3f;
            p->vx *= 0.5f;
            p->vy *= 0.5f;
            p->spin *= 0.5f;
            p->bounces++;
        } else {
            p->vx = p->vy = p->vz = p->spin = 0.0f;
            p->landed = g_ticks ? g_ticks : 1;
        }
    }
}

static void piece_quad(const piece *p, float xy[4][2], float uv[4][2])
{
    float cs = cosf(p->rot), sn = sinf(p->rot), h = p->size * 0.5f;
    static const float cu[4] = { -1, 1, 1, -1 }, cv[4] = { -1, -1, 1, 1 };
    float u0 = (float)p->shape / SH_N, du = 1.0f / SH_N;
    for (int i = 0; i < 4; i++) {
        xy[i][0] = p->x + (cu[i] * cs - cv[i] * sn) * h;
        xy[i][1] = p->y + (cu[i] * sn + cv[i] * cs) * h;
        uv[i][0] = u0 + (cu[i] > 0 ? du : 0.0f);
        uv[i][1] = cv[i] > 0 ? 1.0f : 0.0f;
    }
}

static uint32_t with_alpha(uint32_t rgba, float a)
{
    a = a < 0 ? 0 : a > 1 ? 1 : a;
    return (rgba & 0xFFFFFFu) | (uint32_t)((float)(rgba >> 24) * a) << 24;
}

static float piece_alpha(const piece *p)
{
    if (!p->landed)
        return 1.0f;
    uint32_t age = g_ticks - p->landed;
    return age < PIECE_LIE ? 1.0f : 1.0f - (float)(age - PIECE_LIE) / PIECE_FADE;
}

/* world end (render/gbh.c gbh_daynight_world_end, ENHANCED LIGHTING): time on, the clouds, the pieces in the air */
void gta2_blast_draw(void)
{
    make_textures();
    uint16_t t16 = wr_rd16(TICK_PTR);
    if (!g_tinit) {
        g_tinit = 1;
        g_last16 = t16;
    }
    uint32_t dt = (uint16_t)(t16 - g_last16);
    if (dt > 30)
        dt = 30;   /* a load or a long pause: no burst */
    g_last16 = t16;

    for (uint32_t s = 0; s < dt; s++) {
        g_ticks++;
        /* the blasts: once the fireball is gone, a second of billows */
        for (int i = 0; i < g_nbl; i++) {
            blast *b = &g_bl[i];
            if (b->plume) {   /* the MUSHROOM: stem, cap, ground ring - each part at its time */
                uint32_t age = g_ticks - b->born;
                /* the cap's height above the blast, in blocks: the camera hangs ~7 above the street, so the cap comes
                 * close to it and looks about twice as big - higher would fill the screen */
                /* (maintainer 2026-12-18, first look: single clouds, not joined, too big) many smaller, fainter billows
                 * that overlap - the density builds up between them; the ring's angles evenly spread (the golden
                 * angle), close enough to overlap; lower and smaller */
                /* (maintainer 2026-12-18, second look: join it all into one big dark circle, the middle first, then
                 * growing outward like a real plume) ONE dark round cloud: a dense core first, then
                 * its edge grows outward in the first second; new billows always fill the whole disc inside the edge
                 * (spread evenly over its area), each drifting a little outward and up - they overlap to one mass */
                if (b->plume == 1) {
                    /* ORIGINAL (the first version, kept by the maintainer's word 2026-12-18): big grey-black billows
                     * rising high from the blast for over a second, slow to go */
                    if (age < 40) {
                        b->pacc += 0.45f;
                        while (b->pacc >= 1.0f && g_npuff < NPUFF) {
                            b->pacc -= 1.0f;
                            float a = rnd01() * 6.2832f, r = 0.35f * sqrtf(rnd01());
                            puff_add(b->x + cosf(a) * r, b->y + sinf(a) * r, b->z + 0.5f, 0.8f, 2.6f + 0.9f * rnd01(),
                                     160u + (uint32_t)(80.0f * rnd01()), 0.6f + 0.4f * rnd01());
                            g_puff[g_npuff - 1].vz = 0.03f + 0.02f * rnd01();
                        }
                    }
                } else if (b->plume == 2) {
                    /* MUSHROOM (the default; maintainer 2026-12-18 third look: the rest was fine, it should only start in the
                     * middle and grow outward to a closed circle): ground ring, stem
                     * and cap as before, but the cap starts in the middle and grows outward to a closed disc - each
                     * billow starts at the centre and rolls out to its own place inside the edge of the moment */
                    const float H = 1.9f;
                    if (age < 2)   /* the ground ring: 24 fine billows round the blast, all at once */
                        for (int k = 0; k < 12; k++) {
                            float a = (float)(age * 12 + k) * (6.2832f / 24.0f) + 0.1f * rnd01();
                            mush_add(b, 3, a, 0.25f, 1.4f + 0.4f * rnd01(), 0.0f, 0.3f, 0.65f + 0.15f * rnd01(),
                                     70u + (uint32_t)(25.0f * rnd01()));
                        }
                    if (age < 24)   /* the stem: a billow every tick, each to its own height (the column fills in) */
                        mush_add(b, 1, rnd01() * 6.2832f, 0.08f * rnd01(), 0.0f,
                                 H * (0.15f + 0.85f * (float)age / 24.0f), 0.3f, 0.55f + 0.15f * rnd01(),
                                 170u + (uint32_t)(60.0f * rnd01()));
                    if (age >= 5 && age < 35) {   /* the cap: from the middle out, filling the disc as it grows */
                        float R = 0.2f + 0.85f * (1.0f - expf(-(float)(age - 5) / 9.0f));
                        for (int k = 0; k < 5 && g_npuff < NPUFF; k++)
                            mush_add(b, 2, rnd01() * 6.2832f, 0.0f, R * sqrtf(rnd01()), H + 0.15f * rnd01(), 0.45f,
                                     0.85f + 0.25f * rnd01(), 200u + (uint32_t)(70.0f * rnd01()));
                    }
                } else if (b->plume == 3 && age < 32) {   /* PLUME (the alternative) */
                    float R = 0.15f + 1.55f * (1.0f - expf(-(float)age / 10.0f));   /* the edge: fast, then slow */
                    int n = age < 4 ? 10 : 7;
                    for (int k = 0; k < n && g_npuff < NPUFF; k++) {
                        float rr = R * sqrtf(rnd01());
                        mush_add(b, 4, rnd01() * 6.2832f, rr, rr * 1.12f + 0.08f, 0.8f, 0.45f,
                                 0.8f + 0.25f * rnd01(), 190u + (uint32_t)(80.0f * rnd01()));
                        g_puff[g_npuff - 1].dark = rr / 1.7f;   /* (here: how far out, 0 the core .. 1 the edge) */
                    }
                }
            }
            if (b->cloud == 0 && g_ticks - b->seen > FIREBALL_GONE) {
                b->cloud = opt_get(OPT_BLAST_SMOKE) ? 1 : 2;
                b->cloud_at = g_ticks;
            }
            if (b->cloud == 1) {
                b->acc += 0.6f;
                while (b->acc >= 1.0f) {
                    b->acc -= 1.0f;
                    float a = rnd01() * 6.2832f, r = 0.5f * sqrtf(rnd01());
                    int big = rnd01() < 0.45f;   /* large billows among the smaller ones */
                    puff_add(b->x + cosf(a) * r, b->y + sinf(a) * r, b->z + 0.3f, big ? 0.5f : 0.3f,
                             big ? 1.7f + 0.4f * rnd01() : 1.1f + 0.3f * rnd01(), 90u + (uint32_t)(50.0f * rnd01()),
                             0.8f + 0.2f * rnd01());
                }
                if (g_ticks - b->cloud_at >= CLOUD_TICKS)
                    b->cloud = 2;
            }
        }
        /* the pieces: fly, bounce, cool; a hot one in the air trails embers */
        for (int i = 0; i < g_npc; i++) {
            piece *p = &g_pc[i];
            piece_step(p);
            if (p->hot > 0.0f) {
                p->hot -= 0.022f;   /* about a second and a half */
                if (!p->landed && p->hot > 0.3f) {
                    p->eacc += 0.35f;
                    if (p->eacc >= 1.0f) {
                        p->eacc -= 1.0f;
                        gta2_fx_embers(p->x, p->y, p->z, 1, 0);
                    }
                }
            }
        }
    }
    /* drop what is gone */
    int w = 0;
    for (int i = 0; i < g_npc; i++)
        if (piece_alpha(&g_pc[i]) > 0.0f)
            g_pc[w++] = g_pc[i];
    g_npc = w;
    w = 0;
    for (int i = 0; i < g_npuff; i++)
        if (g_ticks - g_puff[i].born < g_puff[i].life)
            g_puff[w++] = g_puff[i];
    g_npuff = w;
    w = 0;
    for (int i = 0; i < g_nsc; i++)
        if (g_ticks - g_sc[i].born < SCORCH_FULL + SCORCH_FADE)
            g_sc[w++] = g_sc[i];
    g_nsc = w;

    /* the cloud and the mushroom: drift, rise, grow, thin out - drawn from low to high (seen from above, the cap
     * covers the stem, the stem the ground ring) */
    static float pz[NPUFF];
    static int order[NPUFF];
    for (int i = 0; i < g_npuff; i++) {
        float x, y, warm;
        puff_place(&g_puff[i], (float)(g_ticks - g_puff[i].born), &x, &y, &pz[i], &warm);
        int k = i;
        while (k > 0 && pz[order[k - 1]] > pz[i]) {
            order[k] = order[k - 1];
            k--;
        }
        order[k] = i;
    }
    for (int j = 0; j < g_npuff; j++) {
        const puff *p = &g_puff[order[j]];
        float age = (float)(g_ticks - p->born), a = age / (float)p->life;
        float x, y, z, warm;
        puff_place(p, age, &x, &y, &z, &warm);
        float size = p->size0 + (p->size1 - p->size0) * sqrtf(a);
        float dens;
        if (p->kind == 0) {
            dens = (a < 0.1f ? a / 0.1f : 1.0f) * (1.0f - a) * (1.0f - a) * 0.7f;
        } else {   /* the mushroom: in over half a second (the fireball shows through), thick, then thinning late */
            float in = age < 15.0f ? age / 15.0f : 1.0f;
            /* faint each: many overlap, the thickness comes from their number (no single disc stands out) */
            dens = in * (a < 0.55f ? 1.0f : (1.0f - a) / 0.45f) *
                   (p->kind == 4 ? 0.30f : p->kind == 3 ? 0.22f : p->kind == 2 ? 0.38f : 0.42f);
        }
        float g = (30.0f + 60.0f * a) * (1.1f - 0.3f * p->dark);   /* soot black at first, greyer as it thins */
        if (p->kind == 1)
            g = 45.0f + 55.0f * a;   /* the stem: dark grey */
        if (p->kind == 2)
            g = 75.0f + 60.0f * a;   /* the cap: lighter, its top catches the light */
        if (p->kind == 3)
            g = 105.0f + 40.0f * a;   /* the dust: a light brown-grey */
        if (p->kind == 4)
            g = 22.0f + 50.0f * a + 18.0f * p->dark;   /* the plume: near black, the edge a little greyer, greying late */
        float r = g, gg = g, bb = g - 4.0f;
        if (p->kind == 3) {
            r = g + 10.0f;
            bb = g - 14.0f;
        }
        if (warm > 0.0f) {   /* lit by the fire from below: toward a glowing orange */
            r += (255.0f - r) * warm;
            gg += (125.0f - gg) * warm;
            bb += (40.0f - bb) * warm;
        }
        uint32_t cr = (uint32_t)(r < 4 ? 4 : r > 255 ? 255 : r), cg = (uint32_t)(gg < 4 ? 4 : gg > 255 ? 255 : gg),
                 cb = (uint32_t)(bb < 4 ? 4 : bb > 255 ? 255 : bb), al = (uint32_t)(dens * 255.0f);
        gbh_puff(x, y, z, size, p->rot + p->spin * age, al << 24 | cb << 16 | cg << 8 | cr);
    }
    /* the pieces still in the air (the ones lying are drawn on their ground tile) */
    if (!g_shards)
        return;
    for (int i = 0; i < g_npc; i++) {
        const piece *p = &g_pc[i];
        if (p->landed)
            continue;
        float xy[4][2], uv[4][2];
        piece_quad(p, xy, uv);
        gbh_map_quad(g_shards, xy, p->z, uv, p->rgba, 1, 0);
        if (p->hot > 0.0f) {   /* glowing: an orange added over it */
            uint32_t k = (uint32_t)(p->hot * 255.0f);
            gbh_map_quad(g_shards, xy, p->z, uv, 0xFF000000u | (k * 40 / 255) << 16 | (k * 120 / 255) << 8 | k, 0, 1);
        }
    }
}

/* render/gbh.c: a ground tile's lid was drawn - map block (bx, by) at height z: the scorch marks and pieces on it */
void gta2_blast_tile(uint64_t frame, int bx, int by, float z)
{
    (void)frame;
    if (!g_nsc && !g_npc)
        return;
    float x0 = (float)bx, y0 = (float)by, x1 = x0 + 1.0f, y1 = y0 + 1.0f;
    if (g_scorch)
        for (int i = 0; i < g_nsc; i++) {
            const scorch *s = &g_sc[i];
            if (fabsf(s->z - z) > 0.75f)
                continue;
            float sx0 = s->x - s->r, sy0 = s->y - s->r, sx1 = s->x + s->r, sy1 = s->y + s->r;
            float ax = sx0 > x0 ? sx0 : x0, ay = sy0 > y0 ? sy0 : y0, cx = sx1 < x1 ? sx1 : x1, cy = sy1 < y1 ? sy1 : y1;
            if (ax >= cx || ay >= cy)
                continue;   /* not on this block */
            /* the part of the mark over this block: its texture coordinates in proportion (mirrored by flip) */
            float u0 = (ax - sx0) / (2.0f * s->r), u1 = (cx - sx0) / (2.0f * s->r);
            float v0 = (ay - sy0) / (2.0f * s->r), v1 = (cy - sy0) / (2.0f * s->r);
            if (s->flip & 1) { float t = 1.0f - u0; u0 = 1.0f - u1; u1 = t; }
            if (s->flip & 2) { float t = 1.0f - v0; v0 = 1.0f - v1; v1 = t; }
            float base = (float)s->var / SC_N, du = 1.0f / SC_N;
            const float xy[4][2] = { { ax, ay }, { cx, ay }, { cx, cy }, { ax, cy } };
            float uv[4][2] = { { base + u0 * du, v0 }, { base + u1 * du, v0 }, { base + u1 * du, v1 }, { base + u0 * du, v1 } };
            if (s->flip & 1) {   /* mirrored in x: the left corners take the right coordinates */
                uv[0][0] = base + u1 * du; uv[1][0] = base + u0 * du; uv[2][0] = base + u0 * du; uv[3][0] = base + u1 * du;
            }
            if (s->flip & 2) {
                uv[0][1] = v1; uv[1][1] = v1; uv[2][1] = v0; uv[3][1] = v0;
            }
            uint32_t age = g_ticks - s->born;
            float a = age < 20 ? (float)age / 20.0f : age < SCORCH_FULL ? 1.0f : 1.0f - (float)(age - SCORCH_FULL) / SCORCH_FADE;
            gbh_map_quad(g_scorch, xy, z, uv, with_alpha(0xFFFFFFFFu, a * 0.85f), 1, 0);
        }
    if (g_shards)
        for (int i = 0; i < g_npc; i++) {
            const piece *p = &g_pc[i];
            if (!p->landed || (int)floorf(p->x) != bx || (int)floorf(p->y) != by || fabsf(p->ground - z) > 0.75f)
                continue;
            float xy[4][2], uv[4][2];
            piece_quad(p, xy, uv);
            gbh_map_quad(g_shards, xy, z, uv, with_alpha(p->rgba, piece_alpha(p)), 1, 0);
            if (p->hot > 0.0f) {
                uint32_t k = (uint32_t)(p->hot * 255.0f);
                gbh_map_quad(g_shards, xy, z, uv, 0xFF000000u | (k * 40 / 255) << 16 | (k * 120 / 255) << 8 | k, 0, 1);
            }
        }
}
