/*
 * GTA 2 Recompiled - FOG made of the game's own pictures (maintainer 2026-12-06: "jetzt erstelle aus den game assets
 * nebel"; the first kind of ENHANCEMENTS > WEATHER).
 *
 * The wisps are the .sty's cloud and dust sprites (code objects; tools/sty_sheets.py shows them):
 *   438-445   the white-teal cloud that thins out (the game's water spray / steam)
 *   319-320   the small grey smoke puffs
 *   410-411   the pale dust clouds
 * made grey-white when loaded: alpha = the pixel's brightness (the dark rims vanish), then enlarged 4x and softened
 * (bilinear + a small blur), so a few hundred screen pixels wide they read as haze, not blocks. Then:
 *   - wisps: big patches lying at a few heights between the street and the camera, drifting with the wind, fading in
 *     and out; the higher ones move faster over the screen (they are nearer the lens) - depth
 *   - a veil over the whole game screen, thin, in the fog's colour
 * Lit by the world's light (dark at night). Purely a picture, own random numbers: multiplayer lockstep untouched.
 * Time runs on the game's ticks (a paused game holds it still).
 *
 * When and how strong: ENHANCEMENTS > WEATHER (gta2_weather.c: MODE, FOG STRENGTH LIGHT / MEDIUM / THICK, the fades);
 * dev: GTA2_FOG=0..3 sets a strength at once.
 */
#include "wr.h"
#include "gta2_options.h"
#include "gta2_radar_map.h"
#include "render/gta2_render.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

int gbh_camera_z(float *z);
int gbh_view_rect(float z, float r[4]);
void gbh_world_light(float rgb[3]);
void gbh_map_sprite(void *tex, float x, float y, float z, float w, float h, float rot, uint32_t rgba, int lit);
const char *gta2_radar_level_sty(void);
void gbh_fog_veil(uint32_t rgba);
int gbh_fog_layer_begin(void);
void gbh_fog_layer_end(void);

#define TICK_PTR 0x005E5BF8u   /* u16, +1 per game tick, 30 per second */
#define MAXWISP 96
#define UP 4                   /* enlargement when loaded */

static const int k_frame[] = { 438, 439, 440, 441, 442, 443, 444, 445, 319, 320, 410, 411 };
#define NPIC ((int)(sizeof k_frame / sizeof k_frame[0]))
static void *g_tex[NPIC];
static float g_aspect[NPIC];   /* height / width */
static char g_tex_sty[256];

typedef struct wisp {
    float x, y, z, size, rot, vrot, vx, vy;
    float ox, oy, ovx, ovy;   /* pushed by a blast: the offset and its speed, back to 0 (2026-12-18) */
    uint16_t age, life;
    uint8_t pic;
} wisp;
static wisp g_w[MAXWISP];
static int g_nw;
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

float gta2_weather_fog(void);   /* gta2_weather.c: the density, 0 none, 1 LIGHT .. 3 THICK */
int gta2_carfire_haze(float (*out)[5], int max);   /* gta2_carfire.c: fires x, y, z, radius, strength */
int gta2_blast_list(float (*out)[5], int max);     /* gta2_blast.c: blasts x, y, z, age in ticks, id */

/* the density this frame (dev: GTA2_FOG=0..3 fixed) */
static float density(void)
{
    const char *e = getenv("GTA2_FOG");
    if (e && *e) {
        float v = (float)atof(e);
        return v < 0 ? 0 : v > 3 ? 3 : v;
    }
    return gta2_weather_fog();
}

/* one game sprite as a soft white wisp: alpha from brightness, UP x bigger (bilinear), blurred, a clear border */
void *gta2_fog_soft_sprite(const uint32_t *src, int w, int h, int *ow, int *oh);
static void *make_wisp(const uint32_t *src, int w, int h)
{
    return gta2_fog_soft_sprite(src, w, h, NULL, NULL);
}

/* a game sprite made a soft white picture (alpha = brightness), UP x bigger */
void *gta2_fog_soft_sprite(const uint32_t *src, int w, int h, int *ow, int *oh)
{
    int B = 3 * UP;   /* border: room for the blur, no hard edge at the quad's rim */
    int W = w * UP + 2 * B, H = h * UP + 2 * B;
    float *a = calloc((size_t)W * (size_t)H, sizeof(float)), *b = calloc((size_t)W * (size_t)H, sizeof(float));
    uint32_t *img = calloc((size_t)W * (size_t)H, sizeof(uint32_t));
    void *t = NULL;
    if (!a || !b || !img)
        goto out;
    for (int y = 0; y < h * UP; y++)
        for (int x = 0; x < w * UP; x++) {
            /* bilinear between the source pixels' brightness (0 where see-through) */
            float fx = ((float)x + 0.5f) / UP - 0.5f, fy = ((float)y + 0.5f) / UP - 0.5f;
            int x0 = (int)floorf(fx), y0 = (int)floorf(fy);
            float tx = fx - (float)x0, ty = fy - (float)y0, v = 0;
            for (int j = 0; j < 2; j++)
                for (int i = 0; i < 2; i++) {
                    int sx = x0 + i, sy = y0 + j;
                    float l = 0;
                    if (sx >= 0 && sy >= 0 && sx < w && sy < h) {
                        uint32_t c = src[sy * w + sx];
                        if (c >> 24)
                            l = (0.30f * (float)(c & 0xFF) + 0.55f * (float)(c >> 8 & 0xFF) + 0.15f * (float)(c >> 16 & 0xFF)) / 255.0f;
                    }
                    v += l * (i ? tx : 1 - tx) * (j ? ty : 1 - ty);
                }
            a[(size_t)(y + B) * (size_t)W + (size_t)(x + B)] = v;
        }
    for (int pass = 0; pass < 2; pass++) {   /* a box blur twice: soft */
        int r = UP;
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                float s = 0;
                int n = 0;
                for (int k = -r; k <= r; k++) {
                    int xx = x + k;
                    if (xx >= 0 && xx < W) {
                        s += a[(size_t)y * (size_t)W + (size_t)xx];
                        n++;
                    }
                }
                b[(size_t)y * (size_t)W + (size_t)x] = s / (float)n;
            }
        for (int y = 0; y < H; y++)
            for (int x = 0; x < W; x++) {
                float s = 0;
                int n = 0;
                for (int k = -r; k <= r; k++) {
                    int yy = y + k;
                    if (yy >= 0 && yy < H) {
                        s += b[(size_t)yy * (size_t)W + (size_t)x];
                        n++;
                    }
                }
                a[(size_t)y * (size_t)W + (size_t)x] = s / (float)n;
            }
    }
    for (size_t i = 0; i < (size_t)W * (size_t)H; i++) {
        float v = a[i] * 1.4f;
        v = v > 1 ? 1 : v;
        img[i] = (uint32_t)(v * 255.0f + 0.5f) << 24 | 0xFFFFFFu;
    }
    t = gbh_port_atlas_create(img, (uint32_t)W, (uint32_t)H);
    if (ow)
        *ow = W;
    if (oh)
        *oh = H;
out:
    free(a);
    free(b);
    free(img);
    return t;
}

static int tex_ready(void)
{
    const char *sty = gta2_radar_level_sty();
    if (!sty || !sty[0])
        return 0;
    if (!strcmp(sty, g_tex_sty))   /* this level's style tried already: no new try (or log line) every frame */
        return g_tex[0] != NULL;
    snprintf(g_tex_sty, sizeof g_tex_sty, "%s", sty);
    for (int i = 0; i < NPIC; i++)
        if (g_tex[i]) {
            gbh_port_atlas_free(g_tex[i]);
            g_tex[i] = NULL;
        }
    char hs[1200];
    if (!wr_path_resolve_read(sty, hs, sizeof hs))
        return 0;
    for (int i = 0; i < NPIC; i++) {
        int w = 0, h = 0;
        uint32_t *px = gta2_radar_sprite_rgba(hs, 2, k_frame[i], &w, &h);
        if (px && w && h) {
            g_tex[i] = make_wisp(px, w, h);
            g_aspect[i] = (float)(h * UP + 6 * UP) / (float)(w * UP + 6 * UP);
        }
        free(px);
    }
    wr_log("[FOG] wisps from %s: %s", sty, g_tex[0] ? "ok" : "missing");
    return g_tex[0] != NULL;
}

static void spawn(wisp *p, const float r[4], float ground, float camz, int fill)
{
    p->x = r[0] + (r[2] - r[0]) * rnd01();
    p->y = r[1] + (r[3] - r[1]) * rnd01();
    float hi = camz - 2.0f;
    if (hi > ground + 3.5f)
        hi = ground + 3.5f;
    if (hi < ground + 0.6f)
        hi = ground + 0.6f;
    p->z = ground + 0.3f + (hi - ground - 0.3f) * rnd01();
    p->size = 2.5f + 3.5f * rnd01();
    p->rot = rnd01() * 6.2832f;
    p->vrot = (rnd01() - 0.5f) * 0.002f;
    p->vx = 0.006f + 0.006f * rnd01();   /* a slow breeze, a little scatter */
    p->vy = 0.002f * (rnd01() - 0.5f);
    p->ox = p->oy = p->ovx = p->ovy = 0.0f;
    p->life = (uint16_t)(600 + rnd01() * 900);   /* 20 .. 50 s */
    p->age = fill ? (uint16_t)(rnd01() * (float)p->life) : 0;
    int n = NPIC;
    p->pic = (uint8_t)(rnd01() * ((float)n - 0.01f));
    if (!g_tex[p->pic])
        p->pic = 0;
}

void gta2_fog_draw(void)
{
    float dens = density();
    if (dens <= 0.001f) {
        g_nw = 0;
        return;
    }
    float camz;
    if (!gbh_camera_z(&camz) || !tex_ready())
        return;
    const float ground = 2.0f;   /* the street (wil: street level, block z 1 + 1) */
    float r[4];
    if (!gbh_view_rect(ground, r))
        return;
    float mx = (r[2] - r[0]) * 0.25f + 3.0f, my = (r[3] - r[1]) * 0.25f + 3.0f;
    r[0] -= mx;
    r[1] -= my;
    r[2] += mx;
    r[3] += my;

    /* x1.5 denser than the first look (maintainer 2026-12-06 "1.5 so viel für dichter ... für den nebel"):
     * 1.5x the wisps, 1.5x the veil, the wisps' alpha 1.5x (capped) */
    static const int k_count[4] = { 0, 27, 51, 84 };
    static const float k_veil[4] = { 0, 0.105f, 0.21f, 0.36f }, k_alpha[4] = { 0, 0.33f, 0.48f, 0.60f };
    /* the density between the three strengths (below LIGHT: LIGHT faded) */
    int lo = dens < 1 ? 0 : dens >= 3 ? 2 : (int)dens, hi = lo + 1;
    float t = dens - (float)lo;
    float n_wisps = (float)k_count[lo] + ((float)k_count[hi] - (float)k_count[lo]) * t;
    float veil = k_veil[lo] + (k_veil[hi] - k_veil[lo]) * t, alpha = k_alpha[lo] + (k_alpha[hi] - k_alpha[lo]) * t;
    if (dens < 1) {   /* LIGHT's wisps, fainter */
        n_wisps = (float)k_count[1];
        alpha = k_alpha[1] * dens;
    }
    int want = (int)(n_wisps + 0.5f);

    uint16_t t16 = wr_rd16(TICK_PTR);
    if (!g_tinit) {
        g_tinit = 1;
        g_last16 = t16;
    }
    int dt = (uint16_t)(t16 - g_last16);
    if (dt > 30)
        dt = 30;
    g_last16 = t16;

    while (g_nw < want)
        spawn(&g_w[g_nw++], r, ground, camz, 1);
    if (g_nw > want)
        g_nw = want;
    /* FIRE AND BLASTS IN THE FOG (maintainer 2026-12-18): a new blast pushes the wisps near it away, and they drift
     * back; fires and a blast's flash light the wisps near them orange; over a fire the fog thins (the heat) */
    float fires[16][5], blasts[16][5];
    int nf = gta2_carfire_haze(fires, 16), nb = gta2_blast_list(blasts, 16);
    static uint32_t pushed_id;
    uint32_t seen_id = pushed_id;
    for (int b = 0; b < nb; b++) {
        uint32_t id = (uint32_t)blasts[b][4];
        if (id <= seen_id)
            continue;
        if (id > pushed_id)
            pushed_id = id;
        for (int i = 0; i < g_nw; i++) {
            wisp *p = &g_w[i];
            float dx = p->x + p->ox - blasts[b][0], dy = p->y + p->oy - blasts[b][1], d = sqrtf(dx * dx + dy * dy);
            if (d > 7.0f)
                continue;
            float k = 0.22f * (1.0f - d / 7.0f) / (d > 0.3f ? d : 0.3f);
            p->ovx += dx * k;
            p->ovy += dy * k;
        }
    }
    int respawn = 0;
    for (int i = 0; i < g_nw; i++) {
        wisp *p = &g_w[i];
        for (int s = 0; s < dt; s++) {   /* the push: fast out, slowed, pulled back over a few seconds */
            p->ox += p->ovx;
            p->oy += p->ovy;
            p->ovx = p->ovx * 0.88f - p->ox * 0.004f;
            p->ovy = p->ovy * 0.88f - p->oy * 0.004f;
        }
        p->x += p->vx * (float)dt;
        p->y += p->vy * (float)dt;
        p->rot += p->vrot * (float)dt;
        p->age = (uint16_t)(p->age + dt);
        if (p->age >= p->life || p->x < r[0] || p->x > r[2] || p->y < r[1] || p->y > r[3]) {
            respawn += p->age < p->life;
            spawn(p, r, ground, camz, p->age < p->life);   /* moved out of view: anywhere again */
        }
    }

    float light[3];
    gbh_world_light(light);
    /* dev GTA2_FOG_LOG=1 (maintainer 2026-12-18: the fog changes for a moment at every flamethrower / shotgun shot):
     * the world's light and the view rect when they change, and frames where wisps left the view at once */
    static int flog = -1;
    if (flog < 0)
        flog = getenv("GTA2_FOG_LOG") != NULL;
    if (flog) {
        static float ll[3] = { -1, -1, -1 }, lr[4];
        if (light[0] != ll[0] || light[1] != ll[1] || light[2] != ll[2])
            wr_log("[FOG] light %.3f %.3f %.3f (was %.3f)", light[0], light[1], light[2], ll[0]);
        float jump = fabsf(r[0] - lr[0]) + fabsf(r[1] - lr[1]);
        if (respawn >= 3 || jump > 1.0f)
            wr_log("[FOG] view %.2f,%.2f..%.2f,%.2f (moved %.2f) - %d wisps out of view at once", r[0], r[1], r[2],
                   r[3], jump, respawn);
        memcpy(ll, light, sizeof ll);
        memcpy(lr, r, sizeof lr);
    }
    float fog[3];
    for (int c = 0; c < 3; c++)   /* a cool grey-white, in the world's light (a little visible at night) */
        fog[c] = (c == 2 ? 0.86f : c == 1 ? 0.84f : 0.80f) * (0.18f + 0.82f * light[c]);
    uint32_t rgb = (uint32_t)(fog[0] * 255.0f) | (uint32_t)(fog[1] * 255.0f) << 8 | (uint32_t)(fog[2] * 255.0f) << 16;

    /* the veil first, the wisps over it (lower ones first) */
    gbh_fog_veil(rgb | (uint32_t)(veil * 255.0f) << 24);
    int layer = g_nw > 0 && gbh_fog_layer_begin();   /* the wisps into the smaller fog layer (gbh.c) */
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < g_nw; i++) {
            const wisp *p = &g_w[i];
            if ((p->z > ground + 1.8f) != (pass == 1))
                continue;
            float a = (float)p->age / (float)p->life;
            float f = a < 0.2f ? a / 0.2f : a > 0.75f ? (1.0f - a) / 0.25f : 1.0f;   /* fade in / out */
            float x = p->x + p->ox, y = p->y + p->oy, glow = 0.0f, heat = 0.0f;
            for (int k = 0; k < nf; k++) {   /* a burning car: lit, and thinned by its heat */
                float dx = x - fires[k][0], dy = y - fires[k][1], d = sqrtf(dx * dx + dy * dy);
                float reach = fires[k][3] + 3.0f, s = fires[k][4] > 1.0f ? 1.0f : fires[k][4];
                if (d < reach) {
                    float w = (1.0f - d / reach) * s;
                    glow += 0.55f * w;
                    heat += 0.5f * w;
                }
            }
            for (int k = 0; k < nb; k++) {   /* a blast's flash, a second and a half */
                float age = blasts[k][3];
                if (age > 45.0f)
                    continue;
                float dx = x - blasts[k][0], dy = y - blasts[k][1], d = sqrtf(dx * dx + dy * dy);
                if (d < 8.0f)
                    glow += (1.0f - age / 45.0f) * (1.0f - d / 8.0f);
            }
            glow = glow > 0.8f ? 0.8f : glow;
            heat = heat > 0.6f ? 0.6f : heat;
            uint32_t col = rgb;
            if (glow > 0.0f) {   /* toward a fire's orange, whatever the world's light (a fire glows at night too) */
                float c0 = fog[0] + (1.00f - fog[0]) * glow, c1 = fog[1] + (0.55f - fog[1]) * glow,
                      c2 = fog[2] + (0.22f - fog[2]) * glow;
                col = (uint32_t)(c0 * 255.0f) | (uint32_t)(c1 * 255.0f) << 8 | (uint32_t)(c2 * 255.0f) << 16;
            }
            uint32_t al = (uint32_t)(alpha * f * (1.0f - heat) * 255.0f);
            gbh_map_sprite(g_tex[p->pic], x, y, p->z, p->size, p->size * g_aspect[p->pic], p->rot, col | al << 24, 0);
        }
    if (layer)
        gbh_fog_layer_end();
    if (flog) {
        static int ll = -1;
        if (layer != ll && g_nw > 0)
            wr_log("[FOG] layer %s", layer ? "used" : "NOT used (straight onto the picture)");
        ll = g_nw > 0 ? layer : ll;
    }
}
