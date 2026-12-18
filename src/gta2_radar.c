/*
 * GTA 2 Recompiled - MINIMAP (GAMEPLAY > MINIMAP; maintainer 2026-11-27), see gta2_radar.h.
 *
 * The level's files: every path the game resolves goes past g_wr_read_map;
 * the last .gmp and level .sty (not the frontend's fstyle.sty) name the
 * district. Its picture (gta2_radar_map.c) is made on the first frame drawn
 * after a change and kept as one texture.
 *
 * Layout in fractions of the game screen (any aspect ratio, windowed too):
 * a square in the bottom left corner, north up (GTA 2's camera never turns),
 * the player in the middle; outside the map is black.
 */
#include "gta2_radar.h"
#include "gta2_radar_map.h"
#include "gta2_menu.h"
#include "gta2_options.h"
#include "gta2_state.h"
#include "render/gta2_render.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PX 4   /* picture pixels per block: 1024 x 1024 */
#define MAP_N 256

static const char *(*g_prev_read_map)(const char *rel);
static char g_gmp[256], g_sty[256];      /* guest-relative, as the game named them */
static char g_built_gmp[256], g_built_sty[256];
static wr_vk_texture *g_tex;

static int ends_with_ci(const char *s, const char *end)
{
    size_t n = strlen(s), m = strlen(end);
    if (n < m)
        return 0;
    for (size_t i = 0; i < m; i++)
        if (tolower((unsigned char)s[n - m + i]) != tolower((unsigned char)end[i]))
            return 0;
    return 1;
}

static const char *watch_read(const char *rel)
{
    if (ends_with_ci(rel, ".gmp"))
        snprintf(g_gmp, sizeof g_gmp, "%s", rel);
    else if (ends_with_ci(rel, ".sty") && !ends_with_ci(rel, "fstyle.sty"))
        snprintf(g_sty, sizeof g_sty, "%s", rel);
    return g_prev_read_map ? g_prev_read_map(rel) : NULL;
}

/* WEATHER: the level now loaded, as the game named its files (guest-relative; "" = none yet) */
const char *gta2_radar_level_sty(void) { return g_sty; }

/* a HUD (user) sprite of the level's .sty as a texture of its own, in its own size; cached per frame, made again when
 * the level's style changes. For the MODERN pause panel's PAUSED badge (gta2_menu.c, maintainer 2026-12-18): drawn
 * by the port at exact pixels - the game's HUD draw moves sprites by screen zones and tore the badge apart in 16:9. */
void *gta2_radar_user_sprite(int frame, int *w, int *h)
{
    enum { N = 8 };
    static struct { int frame, w, h; void *tex; char sty[256]; } c[N];
    if (!g_sty[0])
        return NULL;
    for (int i = 0; i < N; i++)
        if (c[i].tex && c[i].frame == frame && !strcmp(c[i].sty, g_sty)) {
            *w = c[i].w, *h = c[i].h;
            return c[i].tex;
        }
    char hs[512];
    if (!wr_path_resolve_read(g_sty, hs, sizeof hs))
        return NULL;
    int sw = 0, sh = 0;
    uint32_t *px = gta2_radar_sprite_rgba(hs, 4, frame, &sw, &sh);
    if (!px)
        return NULL;
    int k = 0;   /* a free slot, else the first */
    while (k < N && c[k].tex)
        k++;
    if (k == N) {
        k = 0;
        gbh_port_atlas_free(c[0].tex);
    }
    c[k].tex = gbh_port_atlas_create(px, (uint32_t)sw, (uint32_t)sh);
    free(px);
    c[k].frame = frame, c[k].w = sw, c[k].h = sh;
    snprintf(c[k].sty, sizeof c[k].sty, "%s", g_sty);
    *w = sw, *h = sh;
    return c[k].tex;
}

void gta2_radar_init(void)
{
    if (g_wr_read_map == watch_read)
        return;
    g_prev_read_map = g_wr_read_map;
    g_wr_read_map = watch_read;
}

/* the picture of the level now loaded: made again when the files changed */
static int picture_ready(void)
{
    if (!g_gmp[0] || !g_sty[0])
        return 0;
    if (g_tex && !strcmp(g_gmp, g_built_gmp) && !strcmp(g_sty, g_built_sty))
        return 1;
    snprintf(g_built_gmp, sizeof g_built_gmp, "%s", g_gmp);
    snprintf(g_built_sty, sizeof g_built_sty, "%s", g_sty);
    if (g_tex) {   /* under a renderer mod the mod's handle: freed through it */
        gbh_port_atlas_free(g_tex);
        g_tex = NULL;
    }
    char hg[1200], hs[1200];
    if (!wr_path_resolve_read(g_gmp, hg, sizeof hg) || !wr_path_resolve_read(g_sty, hs, sizeof hs)) {
        wr_log("radar: %s / %s not found", g_gmp, g_sty);
        return 0;
    }
    uint32_t t0 = wr_time_ms();
    uint32_t *img = gta2_radar_build_picture(hg, hs, PX);
    if (!img) {
        wr_log("radar: no map picture from %s + %s", g_gmp, g_sty);
        return 0;
    }
    g_tex = gbh_port_atlas_create(img, MAP_N * PX, MAP_N * PX);
    free(img);
    wr_log("radar: map picture of %s + %s in %u ms", g_gmp, g_sty, wr_time_ms() - t0);
    return g_tex != NULL;
}

/* ---- drawing ---------------------------------------------------------------------------------- */

typedef struct {
    float x, y, s;          /* the square on the game screen */
    float cx, cy, r;        /* the view: centre (blocks) and half width (blocks) */
    int round;              /* SHAPE ROUND: a disc of diameter s in the square (maintainer 2026-12-03) */
    int clip;               /* FULL SCREEN MAP: the square is bigger than the screen; inside = this rectangle */
    float cl_x0, cl_y0, cl_x1, cl_y1;
    float rad;              /* SHAPE WIDE: the clip rectangle with corners of this radius (0 = sharp) */
} view;

static int to_screen(const view *v, float bx, float by, float *sx, float *sy)
{
    *sx = v->x + (bx - (v->cx - v->r)) / (2 * v->r) * v->s;
    *sy = v->y + (by - (v->cy - v->r)) / (2 * v->r) * v->s;
    if (v->clip)
        return *sx >= v->cl_x0 && *sx <= v->cl_x1 && *sy >= v->cl_y0 && *sy <= v->cl_y1;
    if (v->round) {
        float dx = *sx - (v->x + v->s / 2), dy = *sy - (v->y + v->s / 2);
        return dx * dx + dy * dy <= v->s * v->s / 4;
    }
    return *sx >= v->x && *sx <= v->x + v->s && *sy >= v->y && *sy <= v->y + v->s;
}

/* SHAPE WIDE: the rectangle (cl_*) with rounded corners - two crossed rectangles and a disc in each corner, all with
 * the same map mapping (where they overlap they draw the same pixels); atlas NULL = plain colour */
static void wide_fill(const view *v, void *atlas, uint32_t rgba)
{
    float x0 = v->cl_x0, y0 = v->cl_y0, x1 = v->cl_x1, y1 = v->cl_y1, R = v->rad;
    float k = 2 * v->r / v->s / MAP_N;   /* uv per screen pixel */
#define U(sx) (((v->cx - v->r) + ((sx) - v->x) / v->s * 2 * v->r) / MAP_N)
#define V(sy) (((v->cy - v->r) + ((sy) - v->y) / v->s * 2 * v->r) / MAP_N)
    if (atlas) {
        gbh_port_atlas_quad(atlas, x0 + R, y0, x1 - x0 - 2 * R, y1 - y0, U(x0 + R), V(y0), U(x1 - R), V(y1), rgba, 0);
        gbh_port_atlas_quad(atlas, x0, y0 + R, R, y1 - y0 - 2 * R, U(x0), V(y0 + R), U(x0 + R), V(y1 - R), rgba, 0);
        gbh_port_atlas_quad(atlas, x1 - R, y0 + R, R, y1 - y0 - 2 * R, U(x1 - R), V(y0 + R), U(x1), V(y1 - R), rgba, 0);
    } else {
        gbh_port_rect(x0 + R, y0, x1 - x0 - 2 * R, y1 - y0, rgba);
        gbh_port_rect(x0, y0 + R, R, y1 - y0 - 2 * R, rgba);
        gbh_port_rect(x1 - R, y0 + R, R, y1 - y0 - 2 * R, rgba);
    }
    const float cx[4] = { x0 + R, x1 - R, x0 + R, x1 - R }, cy[4] = { y0 + R, y0 + R, y1 - R, y1 - R };
    for (int i = 0; i < 4; i++)
        gbh_port_atlas_disc(atlas, cx[i], cy[i], R, atlas ? U(cx[i]) : 0, atlas ? V(cy[i]) : 0, atlas ? R * k : 0, rgba);
#undef U
#undef V
}

static void draw_map(const view *v)
{
    if (v->rad > 0) {   /* WIDE: a black rounded rectangle, the map on it */
        /* the rim first: the same shape grown by its thickness, the map covers all but an even band - the corners as
         * thick as the edges (maintainer 2026-12-18: the arcs of small squares looked thicker) */
        float t = fmaxf(2.0f, (v->cl_y1 - v->cl_y0) / 45.0f);
        view rim = *v;
        rim.cl_x0 -= t, rim.cl_y0 -= t, rim.cl_x1 += t, rim.cl_y1 += t, rim.rad += t;
        wide_fill(&rim, NULL, 0xE0101010u);
        wide_fill(v, NULL, 0xFF000000u);
        wide_fill(v, g_tex, 0xFFFFFFFFu);
        return;
    }
    if (v->round) {   /* ROUND: a black disc, the map's disc on it */
        float c = v->s / 2;
        gbh_port_atlas_disc(NULL, v->x + c, v->y + c, c, 0, 0, 0, 0xFF000000u);
        gbh_port_atlas_disc(g_tex, v->x + c, v->y + c, c, v->cx / MAP_N, v->cy / MAP_N, v->r / MAP_N, 0xFFFFFFFFu);
        return;
    }
    gbh_port_rect(v->x, v->y, v->s, v->s, 0xFF000000u);
    float b0x = fmaxf(v->cx - v->r, 0), b1x = fminf(v->cx + v->r, MAP_N);
    float b0y = fmaxf(v->cy - v->r, 0), b1y = fminf(v->cy + v->r, MAP_N);
    if (b1x <= b0x || b1y <= b0y)
        return;
    float sx0, sy0, sx1, sy1;
    to_screen(v, b0x, b0y, &sx0, &sy0);
    to_screen(v, b1x, b1y, &sx1, &sy1);
    gbh_port_atlas_quad(g_tex, sx0, sy0, sx1 - sx0, sy1 - sy0, b0x / MAP_N, b0y / MAP_N, b1x / MAP_N, b1y / MAP_N,
                        0xFFFFFFFFu, 0);
}

static void draw_frame(const view *v)
{
    float t = fmaxf(1.0f, v->s / 90.0f);
    uint32_t c = 0xE0101010u;
    if (v->rad > 0)
        return;   /* WIDE: its rim is drawn under the map (draw_map), as thick in the corners as on the edges */
    if (v->round) {   /* a ring: small rects along the circle */
        float cx = v->x + v->s / 2, cy = v->y + v->s / 2, rr = v->s / 2 + t / 2;
        int n = (int)(v->s * 1.6f) + 32;
        for (int i = 0; i < n; i++) {
            float a = (float)i * 6.2831853f / (float)n;
            gbh_port_rect(cx + cosf(a) * rr - t / 2 - 0.5f, cy + sinf(a) * rr - t / 2 - 0.5f, t + 1, t + 1, c);
        }
        return;
    }
    t = fmaxf(2.0f, v->s / 45.0f);   /* SQUARE thicker too (maintainer 2026-12-18) */
    gbh_port_rect(v->x - t, v->y - t, v->s + 2 * t, t, c);
    gbh_port_rect(v->x - t, v->y + v->s, v->s + 2 * t, t, c);
    gbh_port_rect(v->x - t, v->y, t, v->s, c);
    gbh_port_rect(v->x + v->s, v->y, t, v->s, c);
}

/* ---- blips (docs/re/minimap.md) ----------------------------------------------------------------
 * Shapes are drawn here once into one texture: a white fill and a near-black rim, so the quad's colour
 * tints the fill and the rim stays dark. */

enum { SH_CIRCLE, SH_SQUARE, SH_DIAMOND, SH_UP, SH_DOWN, SH_CROSS, SH_RING, SH_X, SH_N };
#define SHAPE_PX 32
#define SHAPE_SS 4
static wr_vk_texture *g_shapes;

static int shape_in(int sh, float x, float y, float grow)   /* x, y in -1..1 */
{
    float ax = fabsf(x), ay = fabsf(y), g = grow;
    switch (sh) {
    case SH_CIRCLE: return x * x + y * y <= (0.62f + g) * (0.62f + g);
    case SH_SQUARE: return ax <= 0.52f + g && ay <= 0.52f + g;
    case SH_DIAMOND: return ax + ay <= 0.72f + g * 1.4f;
    case SH_UP: return y <= 0.55f + g && y >= -0.75f - g && ax <= (y + 0.75f) * 0.62f + g;
    case SH_DOWN: return y >= -0.55f - g && y <= 0.75f + g && ax <= (0.75f - y) * 0.62f + g;
    case SH_CROSS: return (ax <= 0.16f + g && ay <= 0.75f + g) ||            /* upright */
                          (fabsf(y + 0.2f) <= 0.16f + g && ax <= 0.5f + g);  /* cross bar, a bit high */
    case SH_RING: {
        float r = sqrtf(x * x + y * y);
        return r <= 0.66f + g && r >= 0.36f - g;
    }
    case SH_X: return (fabsf(x - y) <= 0.26f + g || fabsf(x + y) <= 0.26f + g) && ax <= 0.62f + g && ay <= 0.62f + g;    }
    return 0;
}

static int shapes_ready(void)
{
    if (g_shapes)
        return 1;
    int w = SHAPE_PX * SH_N, h = SHAPE_PX;
    uint32_t *img = calloc((size_t)w * (size_t)h, sizeof(uint32_t));
    if (!img)
        return 0;
    for (int sh = 0; sh < SH_N; sh++)
        for (int y = 0; y < SHAPE_PX; y++)
            for (int x = 0; x < SHAPE_PX; x++) {
                int fill = 0, edge = 0;
                for (int sy = 0; sy < SHAPE_SS; sy++)
                    for (int sx = 0; sx < SHAPE_SS; sx++) {
                        float px = ((float)x + ((float)sx + 0.5f) / SHAPE_SS) / SHAPE_PX * 2 - 1;
                        float py = ((float)y + ((float)sy + 0.5f) / SHAPE_SS) / SHAPE_PX * 2 - 1;
                        if (shape_in(sh, px, py, 0))
                            fill++;
                        else if (shape_in(sh, px, py, 0.17f))
                            edge++;
                    }
                float all = SHAPE_SS * SHAPE_SS, af = (float)fill / all, alpha = af + (float)edge / all;
                if (alpha <= 0)
                    continue;
                uint32_t g = (uint32_t)(20 + af / alpha * 235);
                img[(size_t)y * (size_t)w + (size_t)(sh * SHAPE_PX + x)] =
                    (uint32_t)(alpha * 255.0f + 0.5f) << 24 | g << 16 | g << 8 | g;
            }
    g_shapes = gbh_port_atlas_create(img, (uint32_t)w, (uint32_t)h);
    free(img);
    return g_shapes != NULL;
}

/* colours: A B G R (R in the low byte) */
#define RGB(r, g, b) (0xFF000000u | (uint32_t)(b) << 16 | (uint32_t)(g) << 8 | (uint32_t)(r))
#define C_MISSION RGB(255, 70, 255)
#define C_RED     RGB(255, 50, 50)
#define C_YELLOW  RGB(255, 220, 40)
#define C_GREEN   RGB(60, 225, 60)
#define C_CHURCH  RGB(255, 255, 255)
#define C_SPRAY   RGB(80, 160, 255)   /* garage block */
#define C_CRANE   RGB(175, 175, 175)
#define C_TOKEN   RGB(255, 205, 0)
#define C_WEAPON  RGB(255, 95, 60)
#define C_POWERUP RGB(70, 225, 255)
#define C_FRENZY  RGB(230, 25, 25)
#define C_POLICE  RGB(60, 110, 255)

/* GANG PHONES TRANSPARENCY (issue #24): a gang mark's colour with its alpha x (100 - 5 x choice) % */
static uint32_t gang_map_col(uint32_t c)
{
    int k = opt_get(OPT_GANG_MAP_ALPHA);
    uint32_t p = k > 0 && k <= 20 ? 100u - 5u * (uint32_t)k : 100u;
    return (c & 0x00FFFFFFu) | ((c >> 24) * p / 100u) << 24;
}

/* object models (docs/re/minimap.md 3.2; COLLECT_n = 200 + n, names after the GTA 2 script compiler's
 * list: 00..23 weapons incl. car weapons, 28..40 power-ups) */
#define M_PHONE_RED0 0xB0
#define M_PHONE_GREEN1 0xB5
#define M_GARAGE 130
#define M_CRANE 137
#define M_CRUSHER 143
#define M_WEAPON0 200
#define M_WEAPON1 223
#define M_POWERUP0 228
#define M_POWERUP1 240
#define M_TOKEN 266
/* the KILL_FRENZY badge (docs/re/minimap.md 3.3: every frenzy start command of wil/ste/bil is bound to a
 * model 286 object or to a parked car); GTA2_RADAR_KF_MODEL may override it for tests */
static int g_kf_model = -1;   /* -1 = not read yet */
#define M_KF 286
#define OP_KF_START 0x1A6
#define OP_PARKED_CAR 426

#define OBJ_POOL_PTR 0x00665784u
#define OBJ_N 3825
#define OBJ_SIZE 0x2C
#define HUD_PTR 0x00672F40u
#define ARROW_MGR 0x1F18
#define ARROW_N_GAME 17
#define ARROW_SIZE 0x7C
#define SCRIPT_PTR 0x006644BCu
#define CAR_POOL_PTR 0x005E4CA0u   /* +4 active list head, link car+0x4C, 306 cars */
#define CAR_N 306
#define OP_CHURCH 0x1B6

static float q14(uint32_t v) { return (float)(int32_t)v / 16384.0f; }

int gta2_radar_phone_near(float x, float y, float r)
{
    uint32_t pool = wr_rd32(OBJ_POOL_PTR);
    if (!pool || !wr_mem_valid(pool, 8 + OBJ_N * OBJ_SIZE))
        return 0;
    for (int k = 0; k < OBJ_N; k++) {
        uint32_t o = pool + 8 + (uint32_t)k * OBJ_SIZE, spr = wr_rd32(o + 4);
        int m = (int)wr_rd32(o + 0x18);
        if (!spr || m < M_PHONE_RED0 || m > M_PHONE_GREEN1 || !wr_mem_valid(spr, 0x20))
            continue;
        float dx = q14(wr_rd32(spr + 0x14)) - x, dy = q14(wr_rd32(spr + 0x18)) - y;
        if (dx * dx + dy * dy <= r * r)
            return 1;
    }
    return 0;
}

/* a car that is destroyed or going: damage s16 car+0x74 at its cap 32000 (blown up - the game's own test,
 * mission script 0x0047B834, police 0x004B139F) or car+0x88 5/6 (taken off the lists); docs/re/minimap.md 9.1b.
 * A wreck keeps its model. */
static int car_wrecked(uint32_t c)
{
    uint32_t st = wr_rd32(c + 0x88);
    return (int16_t)wr_rd16(c + 0x74) >= 0x7D00 || st == 5 || st == 6;
}

/* keep_on_edge: 0 only in the map; 1 on the rim when outside (not on the minimap: its arrow shows); 2 only on the rim;
 * 3 only in the map (the level exit); 4 always, on the rim when outside (the own waypoint) */
/* kind: the legend's line it belongs to (K_*), so the FULL SCREEN MAP can hide a kind; -1 never hidden (waypoint) */
typedef struct { float x, y, z; int shape; uint32_t colour; int keep_on_edge; float size; int frame; int kind; } blip;
#define MAX_BLIPS 512
static blip g_blips[MAX_BLIPS];
static int g_nblips;
/* the legend's lines (g_legend below, same order) */
enum { K_YOU, K_MISSION, K_PHONE, K_CHURCH, K_GARAGE, K_CRANE, K_TOKEN, K_WEAPON, K_POWERUP, K_FRENZY, K_POLICE, K_N };
static int g_kind_now = -1;     /* the kind add_blip gives (set before each group) */
static int g_collect_all;       /* FULL SCREEN MAP: every kind collected, the MINIMAP's ON / OFF per kind aside */
static uint32_t g_hide_kinds;   /* FULL SCREEN MAP: kinds hidden in its panel (bit per K_*), only while it draws */

/* POLICE: the HUD's wanted head (user sprite 14, the cop with the helmet; maintainer 2026-12-03) */
#define SYM_COP_HEAD (14 | 0x20000)

static void add_blip(float x, float y, float z, int shape, uint32_t colour, int edge, float size)
{
    if (g_nblips < MAX_BLIPS)
        g_blips[g_nblips++] = (blip){ x, y, z, shape, colour, edge, size, -1, g_kind_now };
}

/* OFFICIAL SYMBOLS (maintainer 2026-12-03: the game's own in place of ours, on the map and the minimap): an object
 * model's own sprite (a code object frame, as the game's pause list takes it: sub_004C6E30 = the model's info
 * [[0x665B40] + 0x87F4 + 4 * model], its frame at +0x1E); -1 if there is none */
static int model_frame(int m)
{
    uint32_t om = wr_rd32(0x00665B40u);
    if (!om || m < 0 || m >= 1024 || !wr_mem_valid(om + 0x87F4u + 4u * (uint32_t)m, 4))
        return -1;
    uint32_t info = wr_rd32(om + 0x87F4u + 4u * (uint32_t)m);
    if (!info || !wr_mem_valid(info + 0x1E, 2))
        return -1;
    int f = wr_rd16(info + 0x1E);
    return f < 2048 ? f : -1;
}

/* ---- OWN WAYPOINT (maintainer 2026-12-04) -----------------------------------------------------------------------
 * Set on the PAUSE MAP with a cursor (gta2_menu.c moves it, A / Enter sets or removes); shown on the minimap (on its
 * rim towards it when outside - the way to go) and the big map; gone when the player gets there or the district
 * changes. Blocks, as the map. */
#define C_WAYPOINT RGB(40, 255, 190)
#define C_WAYPOINT_DIM RGB(10, 120, 90)
#define WP_REACHED 2.5f   /* blocks */
static int g_wp_on;
static float g_wp_x, g_wp_y, g_cur_x, g_cur_y;
static char g_wp_gmp[256];

static void waypoint_blip(float pz)
{
    if (!g_wp_on)
        return;
    if (strcmp(g_wp_gmp, g_gmp)) {   /* another district */
        g_wp_on = 0;
        return;
    }
    uint32_t ped = gta2_player_ped();
    if (ped && wr_mem_valid(ped, 0x1B8)) {
        float dx = q14(wr_rd32(ped + 0x1AC)) - g_wp_x, dy = q14(wr_rd32(ped + 0x1B0)) - g_wp_y;
        if (dx * dx + dy * dy < WP_REACHED * WP_REACHED) {
            g_wp_on = 0;
            wr_log("waypoint: reached %.1f,%.1f", g_wp_x, g_wp_y);
            return;
        }
    }
    /* a blinking cross as the map's cursor (maintainer 2026-12-05), mint and a darker mint, so it is not the cursor */
    uint32_t c = (wr_time_ms() / 400u) % 2u ? C_WAYPOINT : C_WAYPOINT_DIM;
    /* 4: always shown, on the rim when outside (3 was that once; since issue #24 3 = the level exit's "only in the map",
     * and the waypoint vanished from the minimap whenever it lay outside it - Android #10, 2026-12-06) */
    add_blip(g_wp_x, g_wp_y, pz, SH_CROSS, c, 4, 1.6f);   /* the church's cross (maintainer 2026-12-05), mint */
}

/* the MAP page opens: the cursor on the waypoint, else on the player */
void gta2_radar_cursor_reset(void)
{
    uint32_t ped = gta2_control_ped()   /* an RC car: the car (issue Android #8) */;
    if (g_wp_on && !strcmp(g_wp_gmp, g_gmp)) {
        g_cur_x = g_wp_x, g_cur_y = g_wp_y;
    } else if (ped && wr_mem_valid(ped, 0x1B8)) {
        g_cur_x = q14(wr_rd32(ped + 0x1AC));
        g_cur_y = q14(wr_rd32(ped + 0x1B0));
    } else {
        g_cur_x = g_cur_y = MAP_N / 2.0f;
    }
}

void gta2_radar_cursor_move(float dx, float dy)
{
    g_cur_x = fminf(fmaxf(g_cur_x + dx, 0.5f), MAP_N - 0.5f);
    g_cur_y = fminf(fmaxf(g_cur_y + dy, 0.5f), MAP_N - 0.5f);
}

/* A / Enter on the map: on the waypoint (within 3 blocks) removes it, anywhere else sets it there; 1 = set */
int gta2_radar_waypoint_toggle(void)
{
    float dx = g_cur_x - g_wp_x, dy = g_cur_y - g_wp_y;
    if (g_wp_on && dx * dx + dy * dy < 9.0f) {
        g_wp_on = 0;
        wr_log("waypoint: removed");
        return 0;
    }
    g_wp_on = 1;
    g_wp_x = g_cur_x, g_wp_y = g_cur_y;
    snprintf(g_wp_gmp, sizeof g_wp_gmp, "%s", g_gmp);
    wr_log("waypoint: set at %.1f,%.1f", g_wp_x, g_wp_y);
    return 1;
}

static void add_blip_obj(float x, float y, float z, int shape, uint32_t colour, float size, int model)
{
    add_blip(x, y, z, shape, colour, 0, size);
    if (g_nblips)
        g_blips[g_nblips - 1].frame = model_frame(model);
}

/* NAVIGATION ARROWS (maintainer 2026-12-03): AT PLAYER / NEAR TARGET = the game's own around the player, ON MINIMAP =
 * on the minimap's rim instead (the default; with the MINIMAP off at the player), BOTH, OFF = none anywhere */
enum { NAV_OFF, NAV_PLAYER, NAV_NEAR, NAV_MAP, NAV_BOTH };
static int nav_on_map(void)
{
    int m = opt_get(OPT_NAV_ARROWS);
    return (m == NAV_MAP || m == NAV_BOTH) && opt_get(OPT_MINIMAP);
}

/* a gang arrow's colour as the game draws it (user sprites 1194..1196, capture 2026-12-02: Loonies green, Yakuza
 * blue-violet, Zaibatsu light grey); the gang's name is at gang+2 (logged 2026-12-03). The later districts' gangs
 * from their usual colours (not checked against the sprites yet). */
static uint32_t gang_colour(uint32_t g)
{
    char n[16] = { 0 };
    for (int k = 0; k < 15 && wr_mem_valid(g + 2u + (uint32_t)k, 1); k++)
        n[k] = (char)wr_rd8(g + 2u + (uint32_t)k);
    if (strstr(n, "loonie")) return RGB(90, 220, 90);
    if (strstr(n, "yakuza")) return RGB(140, 140, 255);
    if (strstr(n, "zaibatsu")) return RGB(225, 225, 225);
    if (strstr(n, "redneck")) return RGB(225, 140, 60);
    if (strstr(n, "russian")) return RGB(235, 60, 60);
    if (strstr(n, "krishna")) return RGB(255, 165, 40);
    if (strstr(n, "srs") || strstr(n, "scien")) return RGB(240, 240, 110);
    return C_MISSION;
}

/* issue #14: the first district's arrows to each gang's first phone (a gang arrow of the script colour 4 at a kept
 * coordinate - the phone being answered, docs/re/minimap.md 2.1; logged 2026-12-03: three, one per gang) */
static int arrow_hidden_tutorial(uint32_t a)
{
    return !opt_get(OPT_TUTORIAL_ARROWS) && wr_rd32(a + 0x28) && wr_rd32(a + 0x20) == 4;
}


static int arrow_is_exit(uint32_t a);
/* NAVIGATION ARROWS' mode as it works now: ON MINIMAP without a minimap = AT PLAYER */
static int nav_mode(void)
{
    int m = opt_get(OPT_NAV_ARROWS);
    return m == NAV_MAP && !opt_get(OPT_MINIMAP) ? NAV_PLAYER : m;
}
/* LEVEL EXIT ARROW (issue #24): the exit arrow on its own, whatever NAVIGATION ARROWS says - AT PLAYER, ON MINIMAP
 * (its rim, or its circle in the map; default), BOTH, OFF. Without a minimap ON MINIMAP = AT PLAYER. */
enum { EX_PLAYER, EX_MAP, EX_BOTH, EX_OFF };
static int exit_mode(void)
{
    int m = opt_get(OPT_EXIT_ARROW);
    return m == EX_MAP && !opt_get(OPT_MINIMAP) ? EX_PLAYER : m;
}
/* an arrow wanted at the player (rim 0) / on the minimap (rim 1) */
static int arrow_far(uint32_t a);
static int arrow_wanted(uint32_t a, int rim)
{
    if (arrow_is_exit(a)) {
        int e = exit_mode();
        return rim ? (e == EX_MAP || e == EX_BOTH) && opt_get(OPT_MINIMAP) : e == EX_PLAYER || e == EX_BOTH;
    }
    if (arrow_hidden_tutorial(a))
        return 0;
    int m = nav_mode();
    /* NEAR TARGET: the far ones on the minimap's rim as the game's arrows (maintainer 2026-12-06: not as dots - the
     * same colours and transparency as the arrows) */
    return rim ? (m == NAV_MAP || m == NAV_BOTH || (m == NAV_NEAR && arrow_far(a))) && opt_get(OPT_MINIMAP)
               : m == NAV_PLAYER || m == NAV_NEAR || m == NAV_BOTH;
}

/* churches: the level script's command 0x1B6 (trigger rect centre at cmd+0x0C / +0x10), read once per script */
static float g_church[16][2];
static int g_nchurch;
static uint32_t g_church_script;

/* frenzy cars: a frenzy start command (0x1A6) bound (+0x0C) to a parked-car entry (426); the made Car* is
 * kept at entry+8 [I, docs/re/minimap.md 3.3] */
static uint32_t g_kf_entry[16];
static int g_nkf_car;

static uint32_t script_cmd(uint32_t s, uint32_t i)
{
    if (!i || i >= 6000)
        return 0;
    uint32_t off = wr_rd16(s + 0x46C + 2 * i);
    if (!off)
        return 0;
    uint32_t cmd = s + 0x334C + off;
    return wr_mem_valid(cmd, 0x20) ? cmd : 0;
}

static void scan_churches(void)
{
    uint32_t s = wr_rd32(SCRIPT_PTR);
    if (s == g_church_script)
        return;
    g_church_script = s;
    g_nchurch = 0;
    g_nkf_car = 0;
    if (!s || !wr_mem_valid(s + 0x46C, 2 * 6000))
        return;
    for (uint32_t i = 1; i < 6000; i++) {
        uint32_t cmd = script_cmd(s, i);
        if (!cmd)
            continue;
        uint32_t op = wr_rd16(cmd + 2);
        if (op == OP_CHURCH && g_nchurch < 16) {
            if (wr_settings_get_int("radar_log", 0)) {   /* the command's words, to check the layout */
                char t[512];
                size_t n = 0;
                for (uint32_t k = 0; k < 0x30 && n < sizeof t - 16; k += 4)
                    n += (size_t)snprintf(t + n, sizeof t - n, " %08X", wr_rd32(cmd + k));
                uint32_t ped = gta2_player_ped();
                wr_log("radar: church cmd %u:%s; player %.2f,%.2f,%.2f", i, t,
                       ped ? q14(wr_rd32(ped + 0x1AC)) : 0.0f, ped ? q14(wr_rd32(ped + 0x1B0)) : 0.0f,
                       ped ? q14(wr_rd32(ped + 0x1B4)) : 0.0f);
            }
            g_church[g_nchurch][0] = q14(wr_rd32(cmd + 0x0C));
            g_church[g_nchurch][1] = q14(wr_rd32(cmd + 0x10));
            g_nchurch++;
        } else if (op == OP_KF_START && g_nkf_car < 16) {
            uint32_t e = script_cmd(s, wr_rd16(cmd + 0x0C));
            if (e && wr_rd16(e + 2) == OP_PARKED_CAR)
                g_kf_entry[g_nkf_car++] = e;
        }
    }
    wr_log("radar: %d church(es), %d frenzy car(s) in the level script", g_nchurch, g_nkf_car);
}

/* the arrow to the level's exit: a script arrow (no gang) whose target lies at one of the level's churches - the game
 * points there (flashing) once the score is reached, the exit being the church's other door (issue #24) */
#define EXIT_NEAR 8.0f   /* blocks from the church's trigger */
static int arrow_is_exit(uint32_t a)
{
    uint32_t t = wr_rd32(a + 0x78);
    if (wr_rd32(a + 0x28) || !t || !wr_mem_valid(t, 0x24))
        return 0;
    scan_churches();
    float x = q14(wr_rd32(t + 0x14)), y = q14(wr_rd32(t + 0x18));
    for (int i = 0; i < g_nchurch; i++) {
        float dx = x - g_church[i][0], dy = y - g_church[i][1];
        if (dx * dx + dy * dy <= EXIT_NEAR * EXIT_NEAR)
            return 1;
    }
    return 0;
}

/* a frenzy car still standing: its sprite place, 0 if the car is gone */
static int kf_car_place(uint32_t e, float *x, float *y, float *z)
{
    uint32_t car = wr_rd32(e + 8);
    if (!car || !wr_mem_valid(car, 0xBC) || car_wrecked(car))
        return 0;
    uint32_t spr = wr_rd32(car + 0x50);
    if (!spr || !wr_mem_valid(spr, 0x20))
        return 0;
    *x = q14(wr_rd32(spr + 0x14));
    *y = q14(wr_rd32(spr + 0x18));
    *z = q14(wr_rd32(spr + 0x1C));
    return *x > 0 && *y > 0 && *x < MAP_N && *y < MAP_N;
}

/* GTA2_RADAR_LOG=1: once per level, every model in the object pool with its count and first place */
static void log_models(uint32_t pool)
{
    static uint32_t logged_for;
    if (!wr_settings_get_int("radar_log", 0) || logged_for == pool)
        return;
    logged_for = pool;
    int count[1024] = { 0 };
    float fx[1024], fy[1024];
    char gl[2048];   /* garage triggers: x,y=obj+0x26 */
    size_t gn = 0;
    for (int k = 0; k < OBJ_N; k++) {
        uint32_t o = pool + 8 + (uint32_t)k * OBJ_SIZE, spr = wr_rd32(o + 4), m = wr_rd32(o + 0x18);
        if (!spr || m >= 1024 || !wr_mem_valid(spr, 0x20))
            continue;
        if (m == M_GARAGE && gn < sizeof gl - 32)
            gn += (size_t)snprintf(gl + gn, sizeof gl - gn, " %.1f,%.1f=%02X", q14(wr_rd32(spr + 0x14)),
                                   q14(wr_rd32(spr + 0x18)), wr_rd8(o + 0x26));
        if (!count[m]++) {
            fx[m] = q14(wr_rd32(spr + 0x14));
            fy[m] = q14(wr_rd32(spr + 0x18));
        }
    }
    char line[4096];   /* one line: the log folds lines that look alike */
    size_t n = 0;
    for (int m = 0; m < 1024 && n < sizeof line - 40; m++)
        if (count[m])
            n += (size_t)snprintf(line + n, sizeof line - n, " %d:x%d@%.0f,%.0f", m, count[m], fx[m], fy[m]);
    line[n < sizeof line ? n : sizeof line - 1] = 0;
    wr_log("radar: models (model:count@first x,y):%s", line);
    gl[gn < sizeof gl ? gn : sizeof gl - 1] = 0;
    wr_log("radar: garage triggers (x,y=obj+0x26):%s", gl);
}

static void collect_blips(float pz)
{
    g_nblips = 0;
    g_kind_now = -1;
    int all = g_collect_all;
    int missions = all || opt_get(OPT_BLIP_MISSIONS), places = all || opt_get(OPT_BLIP_PLACES);
    /* objects */
    uint32_t pool = wr_rd32(OBJ_POOL_PTR);
    if (pool && wr_mem_valid(pool, 8 + OBJ_N * OBJ_SIZE)) {
        log_models(pool);
        for (int k = 0; k < OBJ_N; k++) {
            uint32_t o = pool + 8 + (uint32_t)k * OBJ_SIZE, spr = wr_rd32(o + 4);
            if (!spr)
                continue;
            int m = (int)wr_rd32(o + 0x18);
            int shape = -1, on = 0;
            uint32_t col = 0;
            float size = 1.0f;
            if (m >= M_PHONE_RED0 && m <= M_PHONE_GREEN1) {
                static const uint32_t pc[3] = { C_RED, C_YELLOW, C_GREEN };
                on = missions, shape = SH_RING, col = gang_map_col(pc[(m - M_PHONE_RED0) / 2]), size = 1.15f;
                g_kind_now = K_PHONE;
            } else if (m == M_GARAGE) {
                /* a garage block: four doors side by side (log of wil: obj+0x26 = a respray colour, FA, FB,
                 * FE - the spray shop and three car-weapon shops), one blip per block */
                on = places, shape = SH_SQUARE, col = C_SPRAY, size = 1.1f, g_kind_now = K_GARAGE;
            } else if (m == M_CRANE || m == M_CRUSHER)
                on = places, shape = SH_SQUARE, col = C_CRANE, size = 1.1f, g_kind_now = K_CRANE;
            else if (m == M_TOKEN)
                on = all || opt_get(OPT_BLIP_TOKENS), shape = SH_DIAMOND, col = C_TOKEN, size = 0.8f, g_kind_now = K_TOKEN;
            else if (m >= M_WEAPON0 && m <= M_WEAPON1)
                on = all || opt_get(OPT_BLIP_WEAPONS), shape = SH_SQUARE, col = C_WEAPON, size = 0.7f, g_kind_now = K_WEAPON;
            else if (m >= M_POWERUP0 && m <= M_POWERUP1)
                on = all || opt_get(OPT_BLIP_BONUSES), shape = SH_CIRCLE, col = C_POWERUP, size = 0.75f,
                g_kind_now = K_POWERUP;
            else if (m == g_kf_model)
                on = all || opt_get(OPT_BLIP_FRENZY), shape = SH_X, col = C_FRENZY, size = 1.0f, g_kind_now = K_FRENZY;
            if (!on || shape < 0 || !wr_mem_valid(spr, 0x20))
                continue;
            if (m == M_GARAGE || m == M_CRANE || m == M_CRUSHER) {
                /* one garage / crane has several trigger objects (24 in Downtown): one blip per place */
                float x = q14(wr_rd32(spr + 0x14)), y = q14(wr_rd32(spr + 0x18));
                int dup = 0;   /* the doors of one block lie within 6 blocks */
                for (int i = 0; i < g_nblips && !dup; i++)
                    dup = g_blips[i].colour == col && fabsf(g_blips[i].x - x) < 7 && fabsf(g_blips[i].y - y) < 7;
                if (dup)
                    continue;
            }
            if (m == M_GARAGE || m == M_CRANE || m == M_CRUSHER)   /* triggers: no picture of their own */
                add_blip(q14(wr_rd32(spr + 0x14)), q14(wr_rd32(spr + 0x18)), q14(wr_rd32(spr + 0x1C)), shape, col, 0,
                         size);
            else   /* phones, tokens, weapons, power-ups, frenzies: the game's own picture of it */
                add_blip_obj(q14(wr_rd32(spr + 0x14)), q14(wr_rd32(spr + 0x18)), q14(wr_rd32(spr + 0x1C)), shape,
                             col, size, m);
        }
    }
    /* churches */
    scan_churches();
    g_kind_now = K_CHURCH;
    if (places)
        for (int i = 0; i < g_nchurch; i++)
            add_blip(g_church[i][0], g_church[i][1], pz, SH_CROSS, C_CHURCH, 0, 1.2f);
    /* frenzy cars - not while a frenzy runs ([[0x6644BC]+0xC1E2D]): then the player is in it or past it */
    uint32_t s = wr_rd32(SCRIPT_PTR);
    g_kind_now = K_FRENZY;
    if ((all || opt_get(OPT_BLIP_FRENZY)) && s && wr_mem_valid(s + 0xC1E2D, 1) && !wr_rd8(s + 0xC1E2D))
        for (int i = 0; i < g_nkf_car; i++) {
            float x, y, z;
            if (kf_car_place(g_kf_entry[i], &x, &y, &z))
                add_blip_obj(x, y, z, SH_X, C_FRENZY, 1.0f, g_kf_model);
        }
    /* POLICE (maintainer 2026-11-27: patrol cars and SWAT vans): the active car list (docs/re/minimap.md 9) -
     * cop car 12, SWAT van 52, special agent car 84 (the game's own police test sub_0041F6E0); the army
     * (22 / 54 / 3) is left out; each car checked on its own: no wrecks (car_wrecked); crewed (driver
     * car+0x54) bigger than parked */
    uint32_t cars = wr_rd32(CAR_POOL_PTR);
    g_kind_now = K_POLICE;
    if ((all || opt_get(OPT_BLIP_POLICE)) && cars && wr_mem_valid(cars, 8)) {
        uint32_t c = wr_rd32(cars + 4);
        for (int k = 0; c && k < CAR_N; k++, c = wr_rd32(c + 0x4C)) {
            if (!wr_mem_valid(c, 0xBC))
                break;
            uint32_t m = wr_rd32(c + 0x84);
            if ((m != 12 && m != 52 && m != 84) || car_wrecked(c))
                continue;
            uint32_t me = gta2_player_ped();
            if (me && wr_mem_valid(me, 0x170) && wr_rd32(me + 0x16C) == c)
                continue;   /* the player's own (a stolen cop car): the arrow is there (maintainer 2026-12-03) */
            uint32_t spr = wr_rd32(c + 0x50);
            if (!spr || !wr_mem_valid(spr, 0x20))
                continue;
            add_blip(q14(wr_rd32(spr + 0x14)), q14(wr_rd32(spr + 0x18)), q14(wr_rd32(spr + 0x1C)), SH_CIRCLE,
                     C_POLICE, 0, wr_rd32(c + 0x54) ? 0.85f : 0.55f);
            g_blips[g_nblips - 1].frame = SYM_COP_HEAD;
        }
    }
    /* mission targets: the game's own script arrows (gang arrows point at the phones drawn above) */
    uint32_t hud = wr_rd32(HUD_PTR);
    /* NAVIGATION ARROWS ON MINIMAP: every arrow the game shows - outside the map as an arrow on its rim (draw_blips);
     * gang phone arrows only there (in the map the phones are drawn above) */
    int on_map = all || nav_on_map(), nav = all || opt_get(OPT_NAV_ARROWS) != NAV_OFF;
    g_kind_now = K_MISSION;
    if ((missions || on_map) && nav && hud && wr_mem_valid(hud + ARROW_MGR, ARROW_N_GAME * ARROW_SIZE))
        for (int i = 0; i < ARROW_N_GAME; i++) {
            uint32_t a = hud + ARROW_MGR + (uint32_t)i * ARROW_SIZE;
            if (!wr_rd8(a + 0x2E) || !wr_rd8(a + 0x2D) || arrow_hidden_tutorial(a) || arrow_is_exit(a))
                continue;
            uint32_t col = wr_rd32(a + 0x20), gang = wr_rd32(a + 0x28);
            int phone = gang && col >= 1 && col <= 3;
            if (phone && !on_map)
                continue;
            uint32_t t = wr_rd32(a + 0x78);
            if (!t || !wr_mem_valid(t, 0x24) || !wr_rd32(t + 0x10))
                continue;
            uint32_t c = gang ? gang_colour(gang) : C_MISSION;   /* a gang's arrow in its colour, as the game's */
            if (col == 5 && (wr_time_ms() / 300u) % 2u)
                c = 0xFFFFFFFFu;   /* flashing */
            if (gang)
                c = gang_map_col(c);
            add_blip(q14(wr_rd32(t + 0x14)), q14(wr_rd32(t + 0x18)), q14(wr_rd32(t + 0x1C)), SH_CIRCLE, c,
                     phone ? 2 : 1, 1.35f);
        }
    /* LEVEL EXIT ARROW ON MINIMAP / BOTH: its circle in the map (outside, its arrow is on the rim: keep_on_edge 3) */
    if (hud && (all || (opt_get(OPT_MINIMAP) && (exit_mode() == EX_MAP || exit_mode() == EX_BOTH))) &&
        wr_mem_valid(hud + ARROW_MGR, ARROW_N_GAME * ARROW_SIZE))
        for (int i = 0; i < ARROW_N_GAME; i++) {
            uint32_t a = hud + ARROW_MGR + (uint32_t)i * ARROW_SIZE, t = wr_rd32(a + 0x78);
            if (!wr_rd8(a + 0x2E) || !wr_rd8(a + 0x2D) || !arrow_is_exit(a) || !t || !wr_mem_valid(t, 0x24) ||
                !wr_rd32(t + 0x10))
                continue;
            uint32_t c = wr_rd32(a + 0x20) == 5 && (wr_time_ms() / 300u) % 2u ? 0xFFFFFFFFu : C_MISSION;
            add_blip(q14(wr_rd32(t + 0x14)), q14(wr_rd32(t + 0x18)), q14(wr_rd32(t + 0x1C)), SH_CIRCLE, c, 3, 1.35f);
        }
    g_kind_now = -1;   /* the waypoint: never hidden */
    waypoint_blip(pz);
}

static int arrow_ready(void);
static wr_vk_texture *g_arrow;
#define ARROW_N  64      /* turns: 8 x 8 in a 384 x 384 texture */
/* the minimap as drawn this frame (gta2_radar_draw): the game's own arrows go to its rim (gta2_radar_arrows_hide) */
static view g_mm;
static uint64_t g_mm_frame = ~0ull;
/* the game's arrow on the HUD (480 lines high; measured 2026-12-03 at the default camera): about 15 long along its
 * direction, 7 wide; its edge RIM_GAP pixels inside the map (maintainer) */
#define ARROW_LONG 27.0f   /* (2026-12-03: 24 touched the rim, 30 too far in: half way) */
#define ARROW_WIDE 10.0f
#define RIM_GAP 3.0f

/* a target outside the minimap: the place for its arrow, on the line from the map's middle towards the target, the
 * arrow (turned that way) RIM_GAP pixels inside the rim; 0 = the target is on the map */
static int rim_point(const view *v, float tx, float ty, float *sx, float *sy)
{
    float dx = tx - v->cx, dy = ty - v->cy, m = fmaxf(fabsf(dx), fabsf(dy));
    if ((v->round ? sqrtf(dx * dx + dy * dy) : m) < v->r || !g_gfx.h)
        return 0;
    float l = sqrtf(dx * dx + dy * dy), ux = dx / l, uy = dy / l, px = (float)g_gfx.h / 480.0f;
    if (v->round) {   /* ROUND: on the circle, the arrow's length inside it - it glides along as the direction turns */
        if (l < v->r)
            return 0;
        float t = v->s / 2 - 0.5f * px * ARROW_LONG - RIM_GAP;
        if (opt_get(OPT_ARROW_PLACE) == 1) {
            float f = (l - v->r) / (3.0f * v->r);
            f = f < 0 ? 0 : f > 1 ? 1 : f;
            t *= 0.45f + 0.55f * f;
        }
        *sx = v->x + v->s / 2 + ux * t;
        *sy = v->y + v->s / 2 + uy * t;
        return 1;
    }
    /* the turned arrow's half size across x and y, in pixels */
    float ex = 0.5f * px * hypotf(ux * ARROW_LONG, uy * ARROW_WIDE);   /* an arrowhead, not a box: rounder */
    float ey = 0.5f * px * hypotf(uy * ARROW_LONG, ux * ARROW_WIDE);
    float hx = v->s / 2 - ex - RIM_GAP, hy = v->s / 2 - ey - RIM_GAP, mx = v->x + v->s / 2, my = v->y + v->s / 2;
    if (v->clip) {   /* WIDE: inside its own rounded rectangle, not the square (maintainer 2026-12-18, screenshot) */
        hx = (v->cl_x1 - v->cl_x0) / 2 - ex - RIM_GAP;
        hy = (v->cl_y1 - v->cl_y0) / 2 - ey - RIM_GAP;
        mx = (v->cl_x0 + v->cl_x1) / 2, my = (v->cl_y0 + v->cl_y1) / 2;
    }
    float t = fminf(fabsf(ux) > 1e-4f ? hx / fabsf(ux) : 1e9f, fabsf(uy) > 1e-4f ? hy / fabsf(uy) : 1e9f);
    if (v->clip && v->rad > 0) {   /* in a rounded corner: on the corner's arc, as far in as on the edges */
        float ri = fmaxf(0.0f, v->rad - fminf(ex, ey) - RIM_GAP), qx = ux * t, qy = uy * t;
        float kx = hx - ri, ky = hy - ri;
        if (ri > 0 && fabsf(qx) > kx && fabsf(qy) > ky) {
            /* the ray's meeting with the circle of radius ri round (sx*kx, sy*ky) */
            float ccx = copysignf(kx, ux), ccy = copysignf(ky, uy), b = ux * ccx + uy * ccy;
            float c = ccx * ccx + ccy * ccy - ri * ri, disc = b * b - c;
            if (disc >= 0)
                t = b + sqrtf(disc);
        }
    }
    if (opt_get(OPT_ARROW_PLACE) == 1) {
        /* BY DISTANCE (maintainer 2026-12-03, to try): a near target's arrow further in (from 45 % of the way out
         * just outside the map), a far one's at the rim (4 x the map's reach and more) - it slides as you get near */
        float f = (m - v->r) / (3.0f * v->r);
        f = f < 0 ? 0 : f > 1 ? 1 : f;
        t *= 0.45f + 0.55f * f;
    }
    *sx = mx + ux * t;
    *sy = my + uy * t;
    return 1;
}

/* the official symbols: the code object frames met so far, drawn from the level's .sty into an atlas of our own
 * (8 x 8 cells) - not through the game's HUD sprite list, which hundreds of map symbols ran over (crash 2026-12-03) */
#define SYM_CELL 32
#define SYM_MAX 64
static wr_vk_texture *g_sym;
static int g_sym_frame[SYM_MAX], g_nsym, g_sym_dirty;
static char g_sym_sty[256];

static int sym_cell(int frame)
{
    if (strcmp(g_sym_sty, g_sty)) {   /* a new level: its own style */
        snprintf(g_sym_sty, sizeof g_sym_sty, "%s", g_sty);
        g_nsym = 0;
        g_sym_dirty = 1;
    }
    for (int i = 0; i < g_nsym; i++)
        if (g_sym_frame[i] == frame)
            return i;
    if (g_nsym >= SYM_MAX)
        return -1;
    g_sym_frame[g_nsym] = frame;
    g_sym_dirty = 1;
    return g_nsym++;
}

static int sym_ready(void)
{
    if (!g_sym_dirty)
        return g_sym != NULL;
    g_sym_dirty = 0;
    char hs[1200];
    if (!g_sty[0] || !wr_path_resolve_read(g_sty, hs, sizeof hs))
        return 0;
    int fr[SYM_MAX];
    for (int i = 0; i < SYM_MAX; i++)
        fr[i] = i < g_nsym ? g_sym_frame[i] : -1;
    uint32_t *img = gta2_radar_build_sprites(hs, fr, SYM_MAX, SYM_CELL);
    if (!img)
        return 0;
    if (g_sym)
        gbh_port_atlas_free(g_sym);
    g_sym = gbh_port_atlas_create(img, 8 * SYM_CELL, 8 * SYM_CELL);
    free(img);
    return g_sym != NULL;
}

/* an object's own picture centred at (sx, sy), d pixels across; 0 if it has none */
static int draw_official(int frame, float sx, float sy, float d, uint32_t alpha)
{
    int k = frame >= 0 ? sym_cell(frame) : -1;
    if (k < 0 || !sym_ready())
        return 0;
    float u0 = (float)(k % 8) / 8.0f, v0 = (float)(k / 8) / 8.0f;
    gbh_port_atlas_quad(g_sym, sx - d / 2, sy - d / 2, d, d, u0, v0, u0 + 0.125f, v0 + 0.125f, 0x00FFFFFFu | (alpha & 0xFF000000u), 0);
    return 1;
}

static void draw_blips(X86Ctx *ctx, const view *v, float pz)
{
    if (!g_nblips || !shapes_ready())
        return;
    /* as the minimap grows; the PAUSE MAP keeps the LARGE minimap's size */
    float base = fmaxf(7.0f, fminf(v->s, (float)g_gfx.h * 0.36f) / 20.0f);
    for (int pass = 0; pass < 2; pass++)   /* pickups first, mission targets on top */
        for (int i = 0; i < g_nblips; i++) {
            const blip *b = &g_blips[i];
            if ((b->keep_on_edge != 0) != pass)
                continue;
            if (b->kind >= 0 && (g_hide_kinds >> b->kind & 1u))
                continue;   /* FULL SCREEN MAP: this kind switched off in its panel */
            float sx, sy;
            int in = to_screen(v, b->x, b->y, &sx, &sy);
            float d = base * b->size;
            if (in && b->keep_on_edge == 2)
                continue;   /* only on the rim (a gang phone arrow: the phone itself is drawn) */
            if (!in && b->keep_on_edge == 3)
                continue;   /* only in the map (the level exit: outside, the game's own arrow is on the rim) */
            if (!in && b->keep_on_edge == 1 && v == &g_mm)
                continue;   /* outside the minimap: its arrow is shown (on the rim or at the player) - no dot as
                             * well (maintainer 2026-12-06) */
            if (!in) {
                if (!b->keep_on_edge)
                    continue;
                /* outside: on the rim, towards it */
                float h = d / 2;
                if (v->round) {
                    float cx = v->x + v->s / 2, cy = v->y + v->s / 2, dx = sx - cx, dy = sy - cy;
                    float l = sqrtf(dx * dx + dy * dy), k = l > 1e-3f ? (v->s / 2 - h) / l : 0;
                    sx = cx + dx * k;
                    sy = cy + dy * k;
                } else if (v->clip) {   /* FULL SCREEN MAP: on the screen's edge */
                    sx = fminf(fmaxf(sx, v->cl_x0 + h), v->cl_x1 - h);
                    sy = fminf(fmaxf(sy, v->cl_y0 + h), v->cl_y1 - h);
                } else {
                    sx = fminf(fmaxf(sx, v->x + h), v->x + v->s - h);
                    sy = fminf(fmaxf(sy, v->y + h), v->y + v->s - h);
                }
            }
            if (b->frame >= 0 && draw_official(b->frame, sx, sy, d * 1.6f, b->colour))   /* the game's own picture */
                continue;
            int shape = b->shape;
            if (b->keep_on_edge) {   /* height: above / below the player by more than one floor */
                if (b->z > pz + 1.2f)
                    shape = SH_UP;
                else if (b->z < pz - 1.2f)
                    shape = SH_DOWN;
            }
            float u0 = (float)shape / SH_N;
            gbh_port_atlas_quad(g_shapes, sx - d / 2, sy - d / 2, d, d, u0, 0, u0 + 1.0f / SH_N, 1, b->colour, 0);
        }
}

/* ---- NAVIGATION ARROWS ------------------------------------------------------------------------ */

#define NEAR_BLOCKS 14.0f   /* NEAR TARGET: an arrow shows within about two screens of its target */

/* NEAR TARGET: the arrow's target further than NEAR_BLOCKS from the player (or its car / RC car) */
static int arrow_far(uint32_t a)
{
    uint32_t t = wr_rd32(a + 0x78), ped = gta2_control_ped();
    if (!t || !wr_mem_valid(t, 0x24) || !ped || !wr_mem_valid(ped, 0x1B8))
        return 0;
    float px = q14(wr_rd32(ped + 0x1AC)), py = q14(wr_rd32(ped + 0x1B0));
    uint32_t car = wr_rd32(ped + 0x16C);
    if (car && wr_mem_valid(car, 0x54)) {
        uint32_t spr = wr_rd32(car + 0x50);
        if (spr && wr_mem_valid(spr, 0x20)) {
            px = q14(wr_rd32(spr + 0x14));
            py = q14(wr_rd32(spr + 0x18));
        }
    }
    float dx = q14(wr_rd32(t + 0x14)) - px, dy = q14(wr_rd32(t + 0x18)) - py;
    return dx * dx + dy * dy > NEAR_BLOCKS * NEAR_BLOCKS;
}

/* ON MINIMAP (maintainer 2026-12-03: the game's own arrows - their see-through texture and colours): each arrow the game
 * shows is moved for this draw to the minimap's rim, on the line from the map's middle (the player) towards its target;
 * the game's angle already points that way. A target inside the minimap: no arrow (its circle is on the map). The
 * HUD's places are Q14 on a 480 lines high screen (docs/re/widescreen.md), the minimap in pixels. */
static uint32_t g_moved, g_moved_xy[32][2];
static uint32_t arrows_to_rim(uint32_t mgr)
{
    if (g_mm_frame != g_gfx.frames || !g_gfx.h || !wr_mem_valid(mgr, ARROW_N_GAME * ARROW_SIZE))
        return 0xFFFFFFFFu;   /* no minimap this frame (a subtitle over it): none */
    float k = 480.0f / (float)g_gfx.h;   /* pixels -> HUD units */
    const view *v = &g_mm;
    uint32_t hidden = 0;
    for (int i = 0; i < ARROW_N_GAME; i++) {
        uint32_t a = mgr + (uint32_t)i * ARROW_SIZE, t = wr_rd32(a + 0x78);
        if (!wr_rd8(a + 0x2D))
            continue;
        if (!arrow_wanted(a, 1) || !t || !wr_mem_valid(t, 0x24)) {
            wr_wr8(a + 0x2D, 0);
            hidden |= 1u << i;
            continue;
        }
        float sx, sy;
        if (!rim_point(v, q14(wr_rd32(t + 0x14)), q14(wr_rd32(t + 0x18)), &sx, &sy)) {   /* on the map */
            wr_wr8(a + 0x2D, 0);
            hidden |= 1u << i;
            continue;
        }
        g_moved_xy[i][0] = wr_rd32(a);
        g_moved_xy[i][1] = wr_rd32(a + 4);
        g_moved |= 1u << i;
        wr_wr32(a, (uint32_t)(int32_t)lroundf(sx * k * 16384.0f));
        wr_wr32(a + 4, (uint32_t)(int32_t)lroundf(sy * k * 16384.0f));
    }
    return hidden;
}

/* ARROW DISTANCE (issue #24, maintainer 2026-12-06: one slider instead of SCREEN EDGE / AROUND PLAYER): the arrows
 * drawn at the player pushed out along their own direction - 0 % = the game's own distance, 100 % = at the screen's
 * edge, in between in steps. The player's screen place comes from the game's own projection sub_004B90E0 (thiscall
 * render camera [0x5E3CC4], (x, y, z Q14, int *sx, int *sy), ret 20 - the one the arrow code uses), so it is in the
 * arrows' units: raw game pixels (480 lines), Q14. */
#define EDGE_GAP 3.0f   /* game pixels between the arrow and the screen's edge */
void gta2_radar_arrows_push(X86Ctx *ctx, uint32_t mgr)
{
    static uint32_t out;
    int c = opt_get(OPT_ARROW_DIST);
    if (c <= 0 || !g_gfx.h || !wr_mem_valid(mgr, ARROW_N_GAME * ARROW_SIZE))
        return;
    uint32_t cam = wr_rd32(0x005E3CC4u), ped = gta2_control_ped();   /* an RC car: the car (issue Android #8) */
    if (!cam || !wr_mem_valid(cam, 0xB0) || !ped || !wr_mem_valid(ped, 0x1B8))
        return;
    if (!out && !(out = wr_galloc(8)))
        return;
    uint32_t wx = wr_rd32(ped + 0x1AC), wy = wr_rd32(ped + 0x1B0), wz = wr_rd32(ped + 0x1B4);
    uint32_t car = wr_rd32(ped + 0x16C);
    if (car && wr_mem_valid(car, 0x54)) {
        uint32_t spr = wr_rd32(car + 0x50);
        if (spr && wr_mem_valid(spr, 0x20)) {
            wx = wr_rd32(spr + 0x14);
            wy = wr_rd32(spr + 0x18);
            wz = wr_rd32(spr + 0x1C);
        }
    }
    uint32_t args[5] = { wx, wy, wz, out, out + 4 }, ecx = ctx->r_ecx, eax = ctx->r_eax;
    ctx->r_ecx = cam;
    wr_call_guest(ctx, 0x004B90E0u, 5, args);
    ctx->r_ecx = ecx;
    ctx->r_eax = eax;
    float px = q14(wr_rd32(out)), py = q14(wr_rd32(out + 4));
    float H = 480.0f, W = 480.0f * (float)g_gfx.w / (float)g_gfx.h, f = 0.05f * (float)c;
    float m = 0.5f * ARROW_LONG + EDGE_GAP;   /* the turned arrow inside the screen */
    float cx = fminf(fmaxf(px, m), W - m), cy = fminf(fmaxf(py, m), H - m);
    for (int i = 0; i < ARROW_N_GAME; i++) {
        uint32_t a = mgr + (uint32_t)i * ARROW_SIZE;
        if (!wr_rd8(a + 0x2D) || (g_moved & (1u << i)))
            continue;
        float ax = q14(wr_rd32(a)), ay = q14(wr_rd32(a + 4)), dx = ax - px, dy = ay - py, l = sqrtf(dx * dx + dy * dy);
        if (l < 1e-3f)
            continue;
        float ux = dx / l, uy = dy / l;
        /* the screen's edge along (ux, uy), from the player kept inside the inset screen */
        float s = fminf(fabsf(ux) > 1e-4f ? ((ux > 0 ? W - m : m) - cx) / ux : 1e9f,
                        fabsf(uy) > 1e-4f ? ((uy > 0 ? H - m : m) - cy) / uy : 1e9f);
        float ex = cx + ux * s, ey = cy + uy * s;
        float sx = ax + (ex - ax) * f, sy = ay + (ey - ay) * f;
        g_moved_xy[i][0] = wr_rd32(a);
        g_moved_xy[i][1] = wr_rd32(a + 4);
        g_moved |= 1u << i;
        wr_wr32(a, (uint32_t)(int32_t)lroundf(sx * 16384.0f));
        wr_wr32(a + 4, (uint32_t)(int32_t)lroundf(sy * 16384.0f));
    }
}

/* the arrows wanted on the minimap's rim, moved there for this draw (0xFFFFFFFF = none) */
uint32_t gta2_radar_arrows_rim(uint32_t mgr)
{
    int m = nav_mode(), e = exit_mode();
    if (!opt_get(OPT_MINIMAP) || !(m == NAV_MAP || m == NAV_BOTH || m == NAV_NEAR || e == EX_MAP || e == EX_BOTH))
        return 0xFFFFFFFFu;
    return arrows_to_rim(mgr);
}

/* the arrows wanted at the player, the others hidden for this draw (bit i; 0xFFFFFFFF = none wanted, nothing changed) */
uint32_t gta2_radar_arrows_hide(uint32_t mgr)
{
    if (!wr_mem_valid(mgr, ARROW_N_GAME * ARROW_SIZE))
        return 0xFFFFFFFFu;
    int near = nav_mode() == NAV_NEAR;
    float px = 0, py = 0;
    if (near) {
        uint32_t ped = gta2_control_ped();   /* an RC car: the car (issue Android #8) */
        if (!ped || !wr_mem_valid(ped, 0x1B8))
            near = 0;
        else {
            px = q14(wr_rd32(ped + 0x1AC));
            py = q14(wr_rd32(ped + 0x1B0));
            uint32_t car = wr_rd32(ped + 0x16C);
            if (car && wr_mem_valid(car, 0x54)) {
                uint32_t spr = wr_rd32(car + 0x50);
                if (spr && wr_mem_valid(spr, 0x20)) {
                    px = q14(wr_rd32(spr + 0x14));
                    py = q14(wr_rd32(spr + 0x18));
                }
            }
        }
    }
    uint32_t hidden = 0, shown = 0;
    for (int i = 0; i < ARROW_N_GAME; i++) {
        uint32_t a = mgr + (uint32_t)i * ARROW_SIZE, t = wr_rd32(a + 0x78);
        if (!wr_rd8(a + 0x2D))
            continue;
        int want = arrow_wanted(a, 0);
        if (want && near && !arrow_is_exit(a) && t && wr_mem_valid(t, 0x24)) {   /* NEAR TARGET */
            float dx = q14(wr_rd32(t + 0x14)) - px, dy = q14(wr_rd32(t + 0x18)) - py;
            want = dx * dx + dy * dy <= NEAR_BLOCKS * NEAR_BLOCKS;
        }
        if (want)
            shown |= 1u << i;
        else {
            wr_wr8(a + 0x2D, 0);
            hidden |= 1u << i;
        }
    }
    if (!shown) {   /* nothing to draw at the player: put the flags back */
        for (int i = 0; i < ARROW_N_GAME; i++)
            if (hidden & (1u << i))
                wr_wr8(mgr + (uint32_t)i * ARROW_SIZE + 0x2D, 1);
        return 0xFFFFFFFFu;
    }
    return hidden;
}

/* GANG ARROWS (issue #24): the visible gang arrows (bit i), for a second draw of their own at their own strength */
uint32_t gta2_radar_arrows_gang(uint32_t mgr)
{
    uint32_t m = 0;
    if (!wr_mem_valid(mgr, ARROW_N_GAME * ARROW_SIZE))
        return 0;
    for (int i = 0; i < ARROW_N_GAME; i++) {
        uint32_t a = mgr + (uint32_t)i * ARROW_SIZE;
        if (wr_rd8(a + 0x2D) && wr_rd32(a + 0x28))
            m |= 1u << i;
    }
    return m;
}

/* arrows moved to the minimap's rim this draw: drawn twice (maintainer 2026-12-03: the game's see-through grey Zaibatsu
 * arrow was hardly seen on the map) */
int gta2_radar_arrows_on_rim(void) { return g_moved != 0; }

/* the moved arrows shifted by (dx, dy) pixels (their outline, drawn shifted in black; 0, 0 = back) */
void gta2_radar_arrows_shift(uint32_t mgr, float dx, float dy)
{
    static float sx, sy;
    int32_t ox = (int32_t)lroundf((dx - sx) * 480.0f / (float)g_gfx.h * 16384.0f);
    int32_t oy = (int32_t)lroundf((dy - sy) * 480.0f / (float)g_gfx.h * 16384.0f);
    sx = dx;
    sy = dy;
    for (int i = 0; i < ARROW_N_GAME; i++)
        if (g_moved & (1u << i)) {
            uint32_t a = mgr + (uint32_t)i * ARROW_SIZE;
            wr_wr32(a, wr_rd32(a) + (uint32_t)ox);
            wr_wr32(a + 4, wr_rd32(a + 4) + (uint32_t)oy);
        }
}

/* the visible arrows that stay where the game put them (at the player): held like moved ones, so the outline's shifts
 * and the restore work the same for every place (maintainer 2026-12-06: all arrows drawn alike) */
void gta2_radar_arrows_hold(uint32_t mgr)
{
    if (!wr_mem_valid(mgr, ARROW_N_GAME * ARROW_SIZE))
        return;
    for (int i = 0; i < ARROW_N_GAME; i++) {
        uint32_t a = mgr + (uint32_t)i * ARROW_SIZE;
        if (!wr_rd8(a + 0x2D) || (g_moved & (1u << i)))
            continue;
        g_moved_xy[i][0] = wr_rd32(a);
        g_moved_xy[i][1] = wr_rd32(a + 4);
        g_moved |= 1u << i;
    }
}

void gta2_radar_arrows_restore(uint32_t mgr, uint32_t hidden)
{
    for (int i = 0; i < ARROW_N_GAME; i++)
        if (g_moved & (1u << i)) {
            wr_wr32(mgr + (uint32_t)i * ARROW_SIZE, g_moved_xy[i][0]);
            wr_wr32(mgr + (uint32_t)i * ARROW_SIZE + 4, g_moved_xy[i][1]);
        }
    g_moved = 0;
    for (int i = 0; i < ARROW_N_GAME; i++)
        if (hidden & (1u << i))
            wr_wr8(mgr + (uint32_t)i * ARROW_SIZE + 0x2D, 1);
}

/* ---- the player's arrow: drawn here once, ARROW_N turns side by side in one texture ----------- */

#define ARROW_PX 48      /* one turn's square */
#define ARROW_SS 4       /* supersampling per axis */

static int in_tri(float x, float y, const float *t)   /* t: 3 points */
{
    float d0 = (t[2] - t[0]) * (y - t[1]) - (t[3] - t[1]) * (x - t[0]);
    float d1 = (t[4] - t[2]) * (y - t[3]) - (t[5] - t[3]) * (x - t[2]);
    float d2 = (t[0] - t[4]) * (y - t[5]) - (t[1] - t[5]) * (x - t[4]);
    return (d0 >= 0 && d1 >= 0 && d2 >= 0) || (d0 <= 0 && d1 <= 0 && d2 <= 0);
}

/* an arrowhead pointing up (-y) with a notch at the back, in units of the square (-1..1) */
static int arrow_shape(float x, float y, float grow)
{
    float tip = -0.80f - grow, back = 0.62f + grow, wing = 0.62f + grow, notch = 0.28f + grow * 0.3f;
    float l[6] = { 0, tip, -wing, back, 0, notch };
    float r[6] = { 0, tip, wing, back, 0, notch };
    return in_tri(x, y, l) || in_tri(x, y, r);
}

static int arrow_ready(void)
{
    if (g_arrow)
        return 1;
    int cols = 8, w = ARROW_PX * cols;
    uint32_t *img = calloc((size_t)w * (size_t)w, sizeof(uint32_t));
    if (!img)
        return 0;
    for (int n = 0; n < ARROW_N; n++) {
        float a = (float)n * 6.2831853f / ARROW_N, ca = cosf(a), sa = sinf(a);
        int ox = n % cols * ARROW_PX, oy = n / cols * ARROW_PX;
        for (int y = 0; y < ARROW_PX; y++)
            for (int x = 0; x < ARROW_PX; x++) {
                int fill = 0, edge = 0;
                for (int sy = 0; sy < ARROW_SS; sy++)
                    for (int sx = 0; sx < ARROW_SS; sx++) {
                        float px = ((float)x + ((float)sx + 0.5f) / ARROW_SS) / ARROW_PX * 2 - 1;
                        float py = ((float)y + ((float)sy + 0.5f) / ARROW_SS) / ARROW_PX * 2 - 1;
                        /* turn the sample back by a: the arrow turns clockwise on screen by a */
                        float qx = px * ca + py * sa, qy = -px * sa + py * ca;
                        if (arrow_shape(qx, qy, 0))
                            fill++;
                        else if (arrow_shape(qx, qy, 0.16f))
                            edge++;
                    }
                int all = ARROW_SS * ARROW_SS;
                float af = (float)fill / all, ae = (float)edge / all;
                float alpha = af + ae;
                if (alpha <= 0)
                    continue;
                /* white fill, near-black edge, mixed at the boundary */
                float c = af / alpha;
                uint32_t g = (uint32_t)(20 + c * 235);
                uint32_t A = (uint32_t)(alpha * 255.0f + 0.5f);
                img[(size_t)(oy + y) * (size_t)w + (size_t)(ox + x)] = A << 24 | g << 16 | g << 8 | g;
            }
    }
    g_arrow = gbh_port_atlas_create(img, (uint32_t)w, (uint32_t)w);
    free(img);
    return g_arrow != NULL;
}

/* The player's heading as sub_004361B0 reads it (docs/re/gameplay_input_pause.md §3): on foot the ped
 * object's u16 at [ped+0x168]+0x40, in a car the car sprite's u16 at [car+0x50]+0. Ang16 0..1439,
 * 0 = screen down (+y), counter-clockwise on screen. Returned: radians clockwise from north. */
static float player_angle(uint32_t ped)
{
    uint32_t a = 0, obj = wr_rd32(ped + 0x168), car = wr_rd32(ped + 0x16C);
    if (obj && wr_mem_valid(obj, 0x44))
        a = wr_rd16(obj + 0x40);
    else if (car && wr_mem_valid(car, 0x54)) {
        uint32_t spr = wr_rd32(car + 0x50);
        if (spr && wr_mem_valid(spr, 2))
            a = wr_rd16(spr);
    }
    return 3.14159265f - (float)(a % 1440) * (6.2831853f / 1440.0f);
}

/* angle: radians, clockwise on screen from north (up) */
static void draw_player(const view *v, float bx, float by, float angle)
{
    float sx, sy;
    to_screen(v, bx, by, &sx, &sy);
    float d = fmaxf(12.0f, v->s / 9.0f);
    if (!arrow_ready()) {
        gbh_port_rect(sx - d / 6, sy - d / 6, d / 3, d / 3, 0xFFFFFFFFu);
        return;
    }
    float t = angle / 6.2831853f;
    t -= floorf(t);
    int n = (int)lroundf(t * ARROW_N) % ARROW_N;
    float u0 = (float)(n % 8) / 8.0f, v0 = (float)(n / 8) / 8.0f;
    gbh_port_atlas_quad(g_arrow, sx - d / 2, sy - d / 2, d, d, u0, v0, u0 + 0.125f, v0 + 0.125f, 0xFFFFFFFFu, 0);
}

/* the player's ped and place (in a car: the car's sprite, docs/re/minimap.md 5); 0 = not in play */
static uint32_t player_place(float *px, float *py, float *pz)
{
    uint32_t ped = gta2_control_ped()   /* an RC car: the car (issue Android #8) */;
    if (!ped || !wr_mem_valid(ped, 0x1B8) || !picture_ready())
        return 0;
    *px = q14(wr_rd32(ped + 0x1AC));
    *py = q14(wr_rd32(ped + 0x1B0));
    *pz = q14(wr_rd32(ped + 0x1B4));
    uint32_t car = wr_rd32(ped + 0x16C);
    if (car && wr_mem_valid(car, 0x54)) {
        uint32_t spr = wr_rd32(car + 0x50);
        if (spr && wr_mem_valid(spr, 0x20)) {
            *px = q14(wr_rd32(spr + 0x14));
            *py = q14(wr_rd32(spr + 0x18));
            *pz = q14(wr_rd32(spr + 0x1C));
        }
    }
    if (g_kf_model == -1)
        g_kf_model = wr_settings_get_int("radar_kf_model", M_KF);
    return ped;
}

/* ---- PAUSE MAP legend --------------------------------------------------------------------------- */

/* model: the object whose own picture stands for the kind (OFFICIAL SYMBOLS), -1 none, -2 the frenzy's model */
typedef struct { const char *label; int opt; int shape; uint32_t colour; int model; } legend_item;
#define SH_PLAYER (-1)
static const legend_item g_legend[] = {
    { "YOU", -1, SH_PLAYER, 0xFFFFFFFFu, -1 },
    { "MISSION", OPT_BLIP_MISSIONS, SH_CIRCLE, C_MISSION, -1 },
    { "GANG PHONE", OPT_BLIP_MISSIONS, SH_RING, C_YELLOW, M_PHONE_RED0 },
    { "CHURCH", OPT_BLIP_PLACES, SH_CROSS, C_CHURCH, -1 },
    { "GARAGE", OPT_BLIP_PLACES, SH_SQUARE, C_SPRAY, -1 },
    { "CRANE", OPT_BLIP_PLACES, SH_SQUARE, C_CRANE, -1 },
    { "TOKEN", OPT_BLIP_TOKENS, SH_DIAMOND, C_TOKEN, M_TOKEN },
    { "WEAPON", OPT_BLIP_WEAPONS, SH_SQUARE, C_WEAPON, M_WEAPON0 },
    { "POWER-UP", OPT_BLIP_BONUSES, SH_CIRCLE, C_POWERUP, M_POWERUP0 },
    { "KILL FRENZY", OPT_BLIP_FRENZY, SH_X, C_FRENZY, -2 },
    { "POLICE", OPT_BLIP_POLICE, SH_CIRCLE, C_POLICE, -3 },
};

/* how many lines the legend has (the switched-off kinds left out) */
int gta2_radar_legend_count(void)
{
    int n = 0;
    for (size_t i = 0; i < sizeof g_legend / sizeof g_legend[0]; i++)
        if (g_legend[i].opt < 0 || opt_get(g_legend[i].opt))
            n++;
    return n;
}

const char *gta2_radar_legend(X86Ctx *ctx, int n, float x, float y, float d)
{
    for (size_t i = 0; i < sizeof g_legend / sizeof g_legend[0]; i++) {
        const legend_item *it = &g_legend[i];
        if (it->opt >= 0 && !opt_get(it->opt))
            continue;
        if (n-- > 0)
            continue;
        int f = it->model == -2 ? model_frame(g_kf_model) : it->model == -3 ? SYM_COP_HEAD
                : it->model >= 0 ? model_frame(it->model) : -1;
        if (f >= 0 && it->model == M_WEAPON0)
            f |= 0x10000;   /* the weapon lies (maintainer 2026-12-03) */
        if (f >= 0 && draw_official(f, x, y, d * 1.6f, 0xFFFFFFFFu))
            return it->label;
        if (it->shape == SH_PLAYER) {
            if (arrow_ready())
                gbh_port_atlas_quad(g_arrow, x - d * 0.75f, y - d * 0.75f, d * 1.5f, d * 1.5f, 0, 0, 0.125f, 0.125f,
                                    0xFFFFFFFFu, 0);
        } else if (shapes_ready()) {
            float u0 = (float)it->shape / SH_N;
            gbh_port_atlas_quad(g_shapes, x - d / 2, y - d / 2, d, d, u0, 0, u0 + 1.0f / SH_N, 1, it->colour, 0);
        }
        return it->label;
    }
    return NULL;
}

/* PAUSE MAP: the whole district in the square (x, y, s) of the game screen; 0 if there is none */
int gta2_radar_draw_full(X86Ctx *ctx, float x, float y, float s)
{
    float px, py, pz;
    uint32_t ped = player_place(&px, &py, &pz);
    if (!ped)
        return 0;
    view v = { x, y, s, MAP_N / 2.0f, MAP_N / 2.0f, MAP_N / 2.0f };
    collect_blips(pz);
    draw_map(&v);
    draw_blips(ctx, &v, pz);
    float keep = v.s;   /* the arrow and blips as big as on a LARGE minimap */
    v.s = fminf(keep, (float)g_gfx.h * 0.36f);
    float sx, sy;
    to_screen(&(view){ x, y, keep, v.cx, v.cy, v.r }, px, py, &sx, &sy);
    view pv = { sx - v.s / 2, sy - v.s / 2, v.s, px, py, v.r };
    draw_player(&pv, px, py, player_angle(ped));
    v.s = keep;
    /* the waypoint cursor: a cross, blinking a little so it stands out from the symbols */
    if (shapes_ready()) {
        float cx, cy, d = fmaxf(12.0f, v.s / 22.0f);   /* a little bigger than the marker */
        to_screen(&v, g_cur_x, g_cur_y, &cx, &cy);
        uint32_t c = (wr_time_ms() / 350u) % 2u ? 0xFFFFFFFFu : C_WAYPOINT;
        float u0 = (float)SH_CROSS / SH_N;
        gbh_port_atlas_quad(g_shapes, cx - d / 2, cy - d / 2, d, d, u0, 0, u0 + 1.0f / SH_N, 1, c, 0);
    }
    draw_frame(&v);
    return 1;
}

/* ---- FULL SCREEN MAP (MAP STYLE FULL SCREEN, maintainer 2026-12-18) ------------------------------------------------
 * The whole screen is the map; its middle is the cursor (the map moves under it), r = blocks from the middle to the
 * top edge (the zoom). Every kind is collected (the MINIMAP's ON / OFF per kind is for the minimap); hide = the kinds
 * switched off in its panel. */
int gta2_radar_draw_screen(X86Ctx *ctx, float x, float y, float w, float h, float r, uint32_t hide)
{
    float px, py, pz;
    uint32_t ped = player_place(&px, &py, &pz);
    if (!ped || !picture_ready())
        return 0;
    float s = fmaxf(w, h), rs = r * s / h;   /* a square around the screen, the same scale */
    /* the view stays on the district (maintainer 2026-12-18: in 16:9 it stuck to the right edge): where the screen
     * shows less than the district its middle is kept far enough in that no edge shows, where it shows more the
     * district is centred; the cursor then moves over the screen instead of staying in its middle */
    float hx = r * w / h, hy = r;   /* blocks from the middle to the screen's side / top */
    float cx = hx * 2 >= MAP_N ? MAP_N / 2.0f : fminf(fmaxf(g_cur_x, hx), MAP_N - hx);
    float cy = hy * 2 >= MAP_N ? MAP_N / 2.0f : fminf(fmaxf(g_cur_y, hy), MAP_N - hy);
    view v = { x + w / 2 - s / 2, y + h / 2 - s / 2, s, cx, cy, rs, 0, 1, x, y, x + w, y + h };
    gbh_port_rect(x, y, w, h, 0xFF0C0E12u);   /* beyond the district's edge */
    g_collect_all = 1;
    collect_blips(pz);
    g_collect_all = 0;
    draw_map(&v);
    g_hide_kinds = hide;
    draw_blips(ctx, &v, pz);
    g_hide_kinds = 0;
    if (!(hide >> K_YOU & 1u)) {   /* the player's arrow as big as on a LARGE minimap */
        float sx, sy, ps = h * 0.36f;
        to_screen(&v, px, py, &sx, &sy);
        if (sx > x - ps && sx < x + w + ps && sy > y - ps && sy < y + h + ps) {
            view pv = { sx - ps / 2, sy - ps / 2, ps, px, py, 16.0f };
            draw_player(&pv, px, py, player_angle(ped));
        }
    }
    /* the cursor: a ring, blinking a little (in the middle unless the view stops at the district's edge) */
    if (shapes_ready()) {
        float d = fmaxf(14.0f, h / 28.0f), ccx, ccy;
        to_screen(&v, g_cur_x, g_cur_y, &ccx, &ccy);
        uint32_t c = (wr_time_ms() / 400u) % 2u ? 0xFFFFFFFFu : C_WAYPOINT;
        float u0 = (float)SH_RING / SH_N;
        gbh_port_atlas_quad(g_shapes, ccx - d / 2, ccy - d / 2, d, d, u0, 0, u0 + 1.0f / SH_N, 1, c, 0);
    }
    return 1;
}

void gta2_radar_cursor_get(float *x, float *y) { *x = g_cur_x, *y = g_cur_y; }

void gta2_radar_cursor_to_player(void)
{
    float px, py, pz;
    if (player_place(&px, &py, &pz))
        g_cur_x = px, g_cur_y = py;
}

/* the panel's lines: every kind (the MINIMAP's switches aside), its symbol at (x, y) d wide, dimmed when off */
int gta2_radar_kind_count(void) { return K_N; }

const char *gta2_radar_kind(X86Ctx *ctx, int i, float x, float y, float d, int dim)
{
    (void)ctx;
    if (i < 0 || i >= K_N)
        return NULL;
    const legend_item *it = &g_legend[i];
    uint32_t tint = dim ? 0x60FFFFFFu : 0xFFFFFFFFu;
    int f = it->model == -2 ? model_frame(g_kf_model) : it->model == -3 ? SYM_COP_HEAD
            : it->model >= 0 ? model_frame(it->model) : -1;
    if (f >= 0 && it->model == M_WEAPON0)
        f |= 0x10000;
    if (f >= 0 && draw_official(f, x, y, d * 1.6f, tint))
        return it->label;
    if (it->shape == SH_PLAYER) {
        if (arrow_ready())
            gbh_port_atlas_quad(g_arrow, x - d * 0.75f, y - d * 0.75f, d * 1.5f, d * 1.5f, 0, 0, 0.125f, 0.125f, tint, 0);
    } else if (shapes_ready()) {
        float u0 = (float)it->shape / SH_N;
        uint32_t c = dim ? (it->colour & 0x00FFFFFFu) | 0x60000000u : it->colour;
        gbh_port_atlas_quad(g_shapes, x - d / 2, y - d / 2, d, d, u0, 0, u0 + 1.0f / SH_N, 1, c, 0);
    }
    return it->label;
}

/* a subtitle (pager / speaker message) up this frame: [HUD+0xE4 +0x6F8] != 0, HUD = sub_004CA440's ecx (see below);
 * the time it was last seen - the autosave takes a job brief at a phone as the job's start (gta2_saveany.c) */
uint32_t g_gta2_subtitle_ms;   /* wr_time_ms(); 0 = never */

void gta2_radar_draw(X86Ctx *ctx)
{
    uint32_t hud0 = ctx->r_ecx;
    if (hud0 && wr_mem_valid(hud0 + 0xE4 + 0x6F8, 4) && wr_rd32(hud0 + 0xE4 + 0x6F8))
        g_gta2_subtitle_ms = wr_time_ms() | 1;
    if (!opt_get(OPT_MINIMAP))
        return;
    float px, py, pz;
    uint32_t ped = player_place(&px, &py, &pz);
    if (!ped)
        return;
    static const float size[] = { 0.22f, 0.28f, 0.36f };     /* of the screen height */
    static const float half[] = { 10.0f, 16.0f, 26.0f };     /* blocks from the middle to the edge */
    float sw = (float)g_gfx.w, sh = (float)g_gfx.h;
    view v = { 0 };
    v.s = floorf(sh * size[opt_get(OPT_MINIMAP_SIZE)]);
    /* POSITION X / Y: 0..100 % of the free room; at 0 / 100 % it sits in the corner, only its frame
     * (drawn outside the square) kept on screen (maintainer 2026-11-27: "ins letzte Eck") */
    float m = fmaxf(1.0f, v.s / 90.0f);
    float fx = (float)opt_get(OPT_MINIMAP_X) / 40.0f, fy = (float)opt_get(OPT_MINIMAP_Y) / 40.0f;
    v.x = floorf(m + (sw - v.s - 2 * m) * fx);
    v.y = floorf(m + (sh - v.s - 2 * m) * fy);
    /* v0.9.1 (maintainer 2026-11-28): hidden while a subtitle (the pager / speaker message with its portrait, along the
     * bottom of the screen) is up - sub_004C9430 draws it only while [HUD+0xE4 +0x6F8] != 0 (0x004C9434); HUD = this
     * call's ecx (sub_004CA440). Only when the minimap reaches into the bottom part; kept hidden 0.5 s after the
     * message so it does not blink between two of them. */
    static uint32_t hide_until;
    uint32_t hud = ctx->r_ecx, now = wr_time_ms();
    if (hud && wr_mem_valid(hud + 0xE4 + 0x6F8, 4) && wr_rd32(hud + 0xE4 + 0x6F8))
        hide_until = now + 500;
    if ((int32_t)(hide_until - now) > 0 && v.y + v.s > sh * 0.70f)
        return;
    v.cx = px;
    v.cy = py;
    v.round = opt_get(OPT_MINIMAP_SHAPE) == 1;
    v.r = half[opt_get(OPT_MINIMAP_ZOOM)];
    float S = v.s;   /* the square's size: the player's arrow keeps it in every shape */
    if (opt_get(OPT_MINIMAP_SHAPE) == 2) {
        /* WIDE (maintainer 2026-12-18): a wide rectangle with rounded corners, about the square's area; the same
         * scale as the square (blocks per pixel), so it shows more to the sides and a little less up and down */
        float rw = floorf(S * 1.45f), rh = floorf(S * 0.80f);
        float x0 = floorf(m + (sw - rw - 2 * m) * fx), y0 = floorf(m + (sh - rh - 2 * m) * fy);
        float k = v.r / (S / 2);   /* blocks per pixel */
        v.s = rw;
        v.r = k * rw / 2;
        v.x = x0;
        v.y = y0 + rh / 2 - rw / 2;
        v.clip = 1;
        v.cl_x0 = x0, v.cl_y0 = y0, v.cl_x1 = x0 + rw, v.cl_y1 = y0 + rh;
        v.rad = floorf(rh * 0.12f);
        if ((int32_t)(hide_until - now) > 0 && y0 + rh > sh * 0.70f)
            return;
    }
    g_mm = v;
    g_mm_frame = g_gfx.frames;
    collect_blips(pz);
    draw_map(&g_mm);
    draw_blips(ctx, &g_mm, pz);
    if (g_mm.clip) {   /* WIDE: the arrow as big as on the square */
        view pv = { px, py, S, px, py, v.r };
        to_screen(&g_mm, px, py, &pv.x, &pv.y);
        pv.x -= S / 2, pv.y -= S / 2;
        pv.r = S / 2 * (v.r / (v.s / 2));
        draw_player(&pv, px, py, player_angle(ped));
    } else
        draw_player(&g_mm, px, py, player_angle(ped));
    draw_frame(&g_mm);
}
