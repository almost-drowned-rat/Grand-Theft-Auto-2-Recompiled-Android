/*
 * GTA 2 Recompiled - ENHANCED LIGHTING: the port's own lights for each world draw (render/gbh.c gbh_synth_add,
 * docs/re/lighting.md). The game's own lights (street lamps, neon, traffic signals) come through gbh_AddLight;
 * here the cars' lamps: headlights, tail / brake lights, sirens and roof lamps. Each light sits on the pixels
 * where the game draws that lamp's delta and is on exactly while the game shows the delta (car+8 mask,
 * docs/re/car_lights.md) - so damage, DAY / NIGHT and the siren flasher switch these lights too. Glows (fire,
 * explosions, muzzle flashes) are made in gbh.c.
 */
#include "wr.h"
#include "gta2_options.h"

#include <math.h>
#include <stdlib.h>

void gbh_synth_add(float x, float y, float z, float r, float g, float b, float intensity, float radius, float dx,
                   float dy, float dz, float cosc);

#define CAR_POOL_PTR 0x005E4CA0u   /* +4 active list head, link car+0x4C (docs/re/minimap.md 9) */
#define CAR_N 306
#define STYLE_PTR 0x00670684u

/* encodings of gbh_synth_add's cosc (render/shaders/gbh.frag) */
#define SOFT_POINT (-3.0f)
#define BEAM(cosc) ((cosc) - 10.0f)

static float q14(uint32_t v) { return (float)(int32_t)v / 16384.0f; }

static int car_wrecked(uint32_t c)
{
    uint32_t st = wr_rd32(c + 0x88);
    return (int16_t)wr_rd16(c + 0x74) >= 0x7D00 || st == 5 || st == 6;
}

/* Ang16 heading (0..1439) -> the car's forward direction on the map (x right, y down): (sin, cos) - measured
 * 2026-12-02 against 315 moves of driven cars (every one forward; heading 0 drives +y) */
static void forward(uint32_t ang, float *fx, float *fy)
{
    float a = (float)(ang % 1440u) * (6.28318531f / 1440.0f);
    *fx = sinf(a);
    *fy = cosf(a);
}

/* Where the game draws a car's lamp deltas (docs/re/car_lights.md): the delta index [style+0x54] (u16 count, then per
 * sprite a pointer to {.., u8 count @+2, count x {u32 data, u16 size, pad} @+4}); a delta's data are runs of
 * {u16 skip, u8 length, pixels} in a 256-wide page (sub_004C0290). The sprite index [style+0x20] has 8 bytes per
 * sprite, +4 / +5 width / height [I]. Kept: the centre of each lamp delta's pixels in sprite pixels. */
enum { D_BRAKE = 5, D_HEAD = 6, D_ROOF = 15, D_SIREN_A = 16, D_REAR_B = 17, D_REAR_A = 18, D_N = 19 };
typedef struct { int ok; uint32_t have; float w, h, x[D_N], y[D_N]; } lamp_pos;
static lamp_pos g_lamps[4096];

static int delta_centre(uint32_t table, uint32_t sprite, int delta, float *cx, float *cy)
{
    if (sprite >= wr_rd16(table))
        return 0;
    uint32_t e = wr_rd32(table + 4 + sprite * 4);
    if (!e || !wr_mem_valid(e, 4) || delta >= (int)wr_rd8(e + 2))
        return 0;
    uint32_t d = wr_rd32(e + 4 + (uint32_t)delta * 8), size = wr_rd16(e + 8 + (uint32_t)delta * 8);
    if (!d || !size || size > 8192 || !wr_mem_valid(d, size))
        return 0;
    double sx = 0, sy = 0;
    uint32_t pos = 0, i = 0, n = 0;
    while (i + 3 <= size) {
        pos += wr_rd16(d + i);
        uint32_t len = wr_rd8(d + i + 2);
        for (uint32_t k = 0; k < len; k++, pos++) {
            sx += (double)(pos % 256u) + 0.5;
            sy += (double)(pos / 256u) + 0.5;
            n++;
        }
        i += 3 + len;
    }
    if (!n)
        return 0;
    *cx = (float)(sx / n);
    *cy = (float)(sy / n);
    return 1;
}

static const lamp_pos *car_lamps(uint32_t sprite)
{
    if (sprite >= 4096)
        return NULL;
    lamp_pos *L = &g_lamps[sprite];
    if (L->ok)
        return L->ok > 0 ? L : NULL;
    L->ok = -1;
    uint32_t st = wr_rd32(STYLE_PTR);
    if (!st || !wr_mem_valid(st, 0x58))
        return NULL;
    uint32_t table = wr_rd32(st + 0x54), idx = wr_rd32(st + 0x20);
    if (!table || !idx || !wr_mem_valid(table, 4) || !wr_mem_valid(idx + sprite * 8, 8))
        return NULL;
    L->w = (float)wr_rd8(idx + sprite * 8 + 4);
    L->h = (float)wr_rd8(idx + sprite * 8 + 5);
    static const int want[] = { D_BRAKE, D_HEAD, D_ROOF, D_SIREN_A, D_REAR_B, D_REAR_A };
    for (unsigned i = 0; i < sizeof want / sizeof want[0]; i++)
        if (delta_centre(table, sprite, want[i], &L->x[want[i]], &L->y[want[i]]))
            L->have |= 1u << want[i];
    if (L->w > 0 && L->h > 0 && L->have)
        L->ok = 1;
    return L->ok > 0 ? L : NULL;
}

/* the car's info flags (car info = [[style+0x5C] + 4 * model]; +0xC & 0x02 siren car, or model 0x54) */
static uint32_t car_info_c(uint32_t car)
{
    uint32_t st = wr_rd32(STYLE_PTR), model = wr_rd32(car + 0x84);
    if (model == 0x54)
        return 0x02u;
    if (!st || model > 255 || !wr_mem_valid(st + 0x5C, 4))
        return 0;
    uint32_t tab = wr_rd32(st + 0x5C);
    if (!tab || !wr_mem_valid(tab + model * 4, 4))
        return 0;
    uint32_t info = wr_rd32(tab + model * 4);
    return info && wr_mem_valid(info + 0xC, 2) ? wr_rd8(info + 0xC) : 0;
}

typedef struct {
    float x, y, z, fx, fy, sx, sy, k, half_len, half_w;
    const lamp_pos *lp;
} car_frame;

/* a lamp's spot on the map: delta d of the sprite, mirrored for the right-hand side (cars face down in the sprite:
 * sprite +y = forward); without delta data a fallback in car units (forward, side: -1..1) */
static void lamp_at(const car_frame *f, int d, int mirror, float fb_fwd, float fb_side, float *ox, float *oy)
{
    float a, s;
    if (f->lp && (f->lp->have >> d & 1)) {
        float px = mirror ? f->lp->w - f->lp->x[d] : f->lp->x[d];
        a = (f->lp->y[d] - f->lp->h * 0.5f) * f->k;
        s = (px - f->lp->w * 0.5f) * f->k;
    } else {
        a = fb_fwd * f->half_len;
        s = fb_side * f->half_w;
    }
    *ox = f->x + f->fx * a + f->sx * s;
    *oy = f->y + f->fy * a + f->sy * s;
}

void gta2_lights_world(void)
{
    uint32_t cars = wr_rd32(CAR_POOL_PTR);
    if (!cars || !wr_mem_valid(cars, 8))
        return;
    uint32_t c = wr_rd32(cars + 4);
    for (int n = 0; c && n < CAR_N; n++, c = wr_rd32(c + 0x4C)) {
        if (!wr_mem_valid(c, 0xBC))
            break;
        if (car_wrecked(c))
            continue;
        uint32_t mask = wr_rd32(c + 8);
        /* bits 5 / 22 brake, 6 / 23 headlights, 15..18 roof lamp / sirens / rear emergency lamps */
        if (!(mask & (1u << 5 | 1u << 22 | 1u << 6 | 1u << 23 | 0xFu << 15)))
            continue;
        uint32_t spr = wr_rd32(c + 0x50);
        if (!spr || !wr_mem_valid(spr, 0x40))
            continue;
        car_frame f;
        f.x = q14(wr_rd32(spr + 0x14));
        f.y = q14(wr_rd32(spr + 0x18));
        f.z = q14(wr_rd32(spr + 0x1C));
        forward(wr_rd16(spr), &f.fx, &f.fy);
        f.sx = f.fy;   /* sprite +x on the map (heading 0: +x) */
        f.sy = -f.fx;
        /* the car's size from its sprite's corner cache ([spr+4] +0x0C.. four corners, Q14; corner 0 -> 1 is the
         * width, 1 -> 2 the length); a typical car while the cache is not there */
        f.half_len = 0.44f;
        f.half_w = 0.3f;
        uint32_t cc = wr_rd32(spr + 4);
        if (cc && wr_mem_valid(cc, 0x2C)) {
            float x0 = q14(wr_rd32(cc + 0x0C)), y0 = q14(wr_rd32(cc + 0x10)), x1 = q14(wr_rd32(cc + 0x14));
            float y1 = q14(wr_rd32(cc + 0x18)), x2 = q14(wr_rd32(cc + 0x1C)), y2 = q14(wr_rd32(cc + 0x20));
            float w = sqrtf((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0)) * 0.5f;
            float l = sqrtf((x2 - x1) * (x2 - x1) + (y2 - y1) * (y2 - y1)) * 0.5f;
            if (w > 0.1f && w < 1.5f && l > 0.1f && l < 3.0f) {
                f.half_w = w * 0.72f;
                f.half_len = l;
            }
        }
        f.lp = car_lamps(wr_rd16(spr + 0x22));
        f.k = f.lp ? f.half_len * 2.0f / f.lp->h : 0;   /* blocks per sprite pixel */
        float z = f.z;
        int lights_on = (mask >> 6 & 1) || (mask >> 23 & 1);

        for (int side = 0; side < 2; side++) {
            float lx, ly;
            /* headlight: an oval pool on the road ahead + the lamp's own small glow (maintainer 2026-12-02: small,
             * forward, starting at the lamp delta, natural) */
            if (mask >> (side ? 23 : 6) & 1) {
                lamp_at(&f, D_HEAD, side, 1.0f, side ? 1.0f : -1.0f, &lx, &ly);
                gbh_synth_add(lx, ly, z + 0.04f, 1.0f, 0.94f, 0.82f, 0.42f, 1.25f, f.fx, f.fy, -0.04f, BEAM(0.82f));
                gbh_synth_add(lx + f.fx * 0.03f, ly + f.fy * 0.03f, z + 0.1f, 1.0f, 0.95f, 0.85f, 0.5f, 0.16f, 0, 0, 0,
                              SOFT_POINT);
            }
            /* tail light: the brake delta's spot; a dim red glow while the lights are on (like real tail lights),
             * bright with a short red pool behind the car while braking (bits 5 / 22) */
            int brake = mask >> (side ? 22 : 5) & 1;
            if (brake || lights_on) {
                lamp_at(&f, D_BRAKE, side, -1.0f, side ? 1.0f : -1.0f, &lx, &ly);
                if (brake) {
                    /* (maintainer 2026-12-02: brake lights glow, they are no beams) a bright red lamp glow and a soft
                     * red halo on the road right behind the tail */
                    gbh_synth_add(lx - f.fx * 0.02f, ly - f.fy * 0.02f, z + 0.08f, 1.0f, 0.06f, 0.03f, 0.9f, 0.2f, 0, 0,
                                  0, SOFT_POINT);
                    gbh_synth_add(lx - f.fx * 0.08f, ly - f.fy * 0.08f, z + 0.15f, 1.0f, 0.08f, 0.04f, 0.35f, 0.45f, 0,
                                  0, 0, SOFT_POINT);
                } else {
                    gbh_synth_add(lx - f.fx * 0.03f, ly - f.fy * 0.03f, z + 0.1f, 1.0f, 0.1f, 0.05f, 0.22f, 0.13f, 0,
                                  0, 0, SOFT_POINT);
                }
            }
        }

        /* U-Jerk Truck (model 69, docs/re/car_lights.md): its front lamp strip is painted into the base sprite (orange,
         * under delta 15, which nothing ever sets) - it glows amber while the headlights are on */
        if (lights_on && wr_rd32(c + 0x84) == 69 && f.lp && (f.lp->have >> D_ROOF & 1)) {
            float lx, ly;
            lamp_at(&f, D_ROOF, 0, 0, 0, &lx, &ly);
            gbh_synth_add(lx, ly, z + 0.1f, 1.0f, 0.55f, 0.15f, 0.45f, 0.3f, 0, 0, 0, SOFT_POINT);
        }

        /* sirens and roof lamps (bits 15..18, docs/re/car_lights.md "Bits 15..18"): the game's flasher switches the
         * bits, so the light flashes with the drawn lamp. Siren cars: 16 / 18 phase A (red), 15 / 17 phase B
         * (blue); other cars: 15 is a roof lamp / taxi sign (warm, small), 17 / 18 rear emergency lamps */
        if (mask & 0xFu << 15) {
            /* a siren car: the car info flag, or a sprite with the siren's phase A delta (16 is only ever the siren) */
            int siren = (car_info_c(c) & 0x02u) != 0 || (f.lp && (f.lp->have >> D_SIREN_A & 1));
            for (int b = 15; b <= 18; b++) {
                if (!(mask >> b & 1) || !f.lp || !(f.lp->have >> b & 1))
                    continue;
                float lx, ly;
                lamp_at(&f, b, 0, 0, 0, &lx, &ly);
                if (siren || b != 15) {
                    int red = b == 16 || b == 18;
                    float r = red ? 1.0f : 0.1f, g = red ? 0.06f : 0.25f, bl = red ? 0.04f : 1.0f;
                    /* lights the street and the walls around the car, flashing with the game's lamp */
                    /* (maintainer 2026-12-02 play test: the police car itself glowed pink) higher and weaker, so it
                     * colours the street around the car, the car only a little */
                    /* (maintainer 2026-12-02 play test: police cars bathed in blue) smaller and weaker again: the
                     * street close around the car, the car itself only touched */
                    gbh_synth_add(lx, ly, z + 0.7f, r, g, bl, 0.2f, 1.3f, 0, 0, 0, SOFT_POINT);
                    gbh_synth_add(lx, ly, z + 0.12f, r, g, bl, 0.35f, 0.12f, 0, 0, 0, SOFT_POINT);
                } else {
                    gbh_synth_add(lx, ly, z + 0.2f, 1.0f, 0.85f, 0.55f, 0.3f, 0.35f, 0, 0, 0, SOFT_POINT);
                }
            }
        }
    }
}
