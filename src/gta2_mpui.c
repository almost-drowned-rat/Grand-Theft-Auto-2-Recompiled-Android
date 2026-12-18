/*
 * GTA 2 Recompiled - the MULTIPLAYER screens (maintainer 2026-12-05): a full-screen UI of its own instead of the
 * frontend's right-hand list. Two columns (what to do on the left, details on the right), the game's artwork
 * blurred and dark behind, the port's own font (Noto Sans, gta2_uifont_data.h). The flow: choose everything first,
 * confirm at the end (CREATE GAME / the eighth symbol / the code), then a waiting screen.
 *
 * Pages: MAIN (host, join with symbols / with a code, the games on the network, the name), HOST (the settings, then
 * CREATE GAME), SYMBOLS (8 of 31 pictures, wr_net_sym_*), CODE (the letter code or an address), WAIT (connecting /
 * the lobby: who is in, the join code, START for the host). The network side stays in gta2_mp.c.
 */
#include "wr.h"
#include "render/gta2_render.h"
#include "gta2_mp.h"
#include "gta2_osk.h"
#include "gta2_menu.h"
#include "gta2_radar_map.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "overlay/third_party/stb/stb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif
#include "gta2_uifont_data.h"

#define FE_SOUND 0x005EAF50u
enum { SND_UP = 1, SND_DOWN = 2, SND_VALUE = 3, SND_SELECT = 5, SND_BACK = 6 };

/* colours: R in the low byte */
#define C_WHITE  0xFFF0F0F0u
#define C_GREY   0xFFB2AAA5u
#define C_DIM    0xFF7A746Fu
#define C_RED    0xFF2820D6u
#define C_GOLD   0xFF46BEECu
#define C_PANEL  0xC8100C0Au
#define C_EDGE   0x30FFFFFFu
#define C_SEL    0xE02820D6u
#define C_CELL   0x16FFFFFFu

/* the screen: the frontend's 640 x 480 */
#define SW 640.0f
#define SH 480.0f

/* special characters in our strings (bytes the game's text never uses) */
#define CH_LT  "\x01"   /* < (a value can change) */
#define CH_GT  "\x02"
#define CH_ELL "\x03"   /* ... */
#define CH_DASH "\x04"
#define CH_DOT "\x05"   /* a middle dot */

/* ---- the font ------------------------------------------------------------------------------------------------ */

typedef struct { uint16_t x, y, w, h; int16_t xo, yo; float adv; } ugl;
typedef struct {
    int bold;
    float size, dev;   /* logical px (em), device px per logical px */
    void *atlas;
    int aw, ah;
    float asc;         /* device px */
    ugl g[256];
} ufont;
static ufont g_uf[8];
static int g_nuf;

static float dev_scale(void)
{
    return g_gfx.th && g_gfx.h ? (float)g_gfx.th / (float)g_gfx.h : 2.25f;
}

static int byte_cp(int b)
{
    switch (b) {
    case 1: return 0x2039;
    case 2: return 0x203A;
    case 3: return 0x2026;
    case 4: return 0x2014;
    case 5: return 0x00B7;
    default: return b >= 0x20 && (b < 0x7F || b >= 0xA0) ? b : 0;
    }
}

static int font_build(ufont *u)
{
    stbtt_fontinfo fi;
    const unsigned char *ttf = u->bold ? k_ui_font_bold : k_ui_font_medium;
    if (!stbtt_InitFont(&fi, ttf, stbtt_GetFontOffsetForIndex(ttf, 0)))
        return 0;
    float sc = stbtt_ScaleForMappingEmToPixels(&fi, u->size * u->dev);
    int asc, desc, gap;
    stbtt_GetFontVMetrics(&fi, &asc, &desc, &gap);
    u->asc = (float)asc * sc;
    int aw = 1024, px = 1, py = 1, rowh = 0;
    int box[256][4];
    memset(u->g, 0, sizeof u->g);
    for (int b = 1; b < 256; b++) {   /* the boxes, shelf packed */
        int cp = byte_cp(b);
        box[b][0] = box[b][1] = box[b][2] = box[b][3] = 0;
        if (!cp)
            continue;
        int adv, lsb, x0, y0, x1, y1;
        stbtt_GetCodepointHMetrics(&fi, cp, &adv, &lsb);
        stbtt_GetCodepointBitmapBox(&fi, cp, sc, sc, &x0, &y0, &x1, &y1);
        ugl *g = &u->g[b];
        g->adv = (float)adv * sc;
        int w = x1 - x0, h = y1 - y0;
        if (w <= 0 || h <= 0)
            continue;
        if (px + w + 1 > aw) {
            px = 1;
            py += rowh + 1;
            rowh = 0;
        }
        g->x = (uint16_t)px, g->y = (uint16_t)py, g->w = (uint16_t)w, g->h = (uint16_t)h;
        g->xo = (int16_t)x0, g->yo = (int16_t)y0;
        box[b][0] = cp;
        px += w + 1;
        if (h > rowh)
            rowh = h;
    }
    int ah = py + rowh + 1;
    uint32_t *rgba = calloc((size_t)aw * (size_t)ah, 4);
    unsigned char *m = malloc((size_t)aw * (size_t)ah);
    if (!rgba || !m) {
        free(rgba);
        free(m);
        return 0;
    }
    memset(m, 0, (size_t)aw * (size_t)ah);
    for (int b = 1; b < 256; b++) {
        ugl *g = &u->g[b];
        if (!box[b][0] || !g->w)
            continue;
        stbtt_MakeCodepointBitmap(&fi, m + (size_t)g->y * aw + g->x, g->w, g->h, aw, sc, sc, box[b][0]);
    }
    for (size_t i = 0; i < (size_t)aw * (size_t)ah; i++)
        rgba[i] = 0x00FFFFFFu | (uint32_t)m[i] << 24;
    free(m);
    if (u->atlas)
        gbh_port_atlas_free(u->atlas);
    u->atlas = gbh_port_atlas_create(rgba, (uint32_t)aw, (uint32_t)ah);
    free(rgba);
    u->aw = aw, u->ah = ah;
    return u->atlas != NULL;
}

static ufont *font_get(int bold, float size)
{
    float dev = dev_scale();
    for (int i = 0; i < g_nuf; i++) {
        ufont *u = &g_uf[i];
        if (u->bold == bold && u->size == size) {
            if (fabsf(u->dev - dev) > 0.01f || !u->atlas) {   /* the window changed size: again, sharp */
                u->dev = dev;
                font_build(u);
            }
            return u->atlas ? u : NULL;
        }
    }
    if (g_nuf == 8)
        return NULL;
    ufont *u = &g_uf[g_nuf++];
    memset(u, 0, sizeof *u);
    u->bold = bold, u->size = size, u->dev = dev;
    font_build(u);
    return u->atlas ? u : NULL;
}

enum { T_TITLE, T_HEAD, T_BODY, T_SMALL, T_BIG };
static ufont *style_font(int st)
{
    switch (st) {
    case T_TITLE: return font_get(1, 20.0f);
    case T_HEAD: return font_get(1, 11.0f);
    case T_SMALL: return font_get(0, 9.0f);
    case T_BIG: return font_get(1, 17.0f);
    default: return font_get(0, 11.0f);
    }
}

static float text_w(int st, const char *s)
{
    ufont *u = style_font(st);
    if (!u)
        return 0;
    float w = 0;
    for (const unsigned char *c = (const unsigned char *)s; *c; c++)
        w += u->g[*c].adv;
    return w / u->dev;
}

/* y = the top of the line (logical); align 0 left, 1 right (x = the right end), 2 centred */
static void text(int st, float x, float y, const char *s, uint32_t col, int align)
{
    ufont *u = style_font(st);
    if (!u || !s)
        return;
    if (align == 1)
        x -= text_w(st, s);
    else if (align == 2)
        x -= text_w(st, s) / 2;
    float d = u->dev;
    float pen = roundf(x * d), base = roundf(y * d + u->asc);
    for (const unsigned char *c = (const unsigned char *)s; *c; c++) {
        const ugl *g = &u->g[*c];
        if (g->w) {
            float gx = roundf(pen) + g->xo, gy = base + g->yo;
            gbh_port_atlas_quad(u->atlas, gx / d, gy / d, g->w / d, g->h / d, (float)g->x / u->aw,
                                (float)g->y / u->ah, (float)(g->x + g->w) / u->aw, (float)(g->y + g->h) / u->ah,
                                col, 0);
        }
        pen += g->adv;
    }
}

/* the port's font for other overlays (RADIO): size in screen units of the moment, colour R in the low byte, align
 * 0 left / 1 right / 2 centred, y = the line's top */
float gta2_ui_text_w(int bold, float size, const char *s)
{
    ufont *u = font_get(bold, size);
    if (!u || !s)
        return 0;
    float w = 0;
    for (const unsigned char *c = (const unsigned char *)s; *c; c++)
        w += u->g[*c].adv;
    return w / u->dev;
}
void gta2_ui_text(int bold, float size, float x, float y, const char *s, uint32_t col, int align)
{
    ufont *u = font_get(bold, size);
    if (!u || !s)
        return;
    if (align == 1)
        x -= gta2_ui_text_w(bold, size, s);
    else if (align == 2)
        x -= gta2_ui_text_w(bold, size, s) / 2;
    float d = u->dev, pen = roundf(x * d), base = roundf(y * d + u->asc);
    for (const unsigned char *c = (const unsigned char *)s; *c; c++) {
        const ugl *g = &u->g[*c];
        if (g->w)
            gbh_port_atlas_quad(u->atlas, (roundf(pen) + g->xo) / d, (base + g->yo) / d, g->w / d, g->h / d,
                                (float)g->x / u->aw, (float)g->y / u->ah, (float)(g->x + g->w) / u->aw,
                                (float)(g->y + g->h) / u->ah, col, 0);
        pen += g->adv;
    }
}

/* "FRAGS" -> "Frags", "10 MIN" -> "10 min": the network side's values in the screens' spelling */
static void nice(char *s)
{
    int start = 1;
    for (char *c = s; *c; c++) {
        if (SDL_isalpha((unsigned char)*c)) {
            *c = (char)(start ? SDL_toupper((unsigned char)*c) : SDL_tolower((unsigned char)*c));
            start = 0;
        } else {
            start = *c == ' ' || *c == '-' || *c == '(';
        }
    }
    char *m = strstr(s, " Min");
    if (m)
        m[1] = 'm';
}

/* ---- boxes, pictures ----------------------------------------------------------------------------------------- */

/* the panels end above the key hints (the menus' own, bottom right, about y 425) */
#define PANEL_H 358.0f
#define PANEL_END (60.0f + PANEL_H)

static void panel(float x, float y, float w, float h)
{
    gbh_port_rect(x, y, w, h, C_PANEL);
    gbh_port_rect(x, y, w, 0.6f, C_EDGE);
    gbh_port_rect(x, y + h - 0.6f, w, 0.6f, C_EDGE);
    gbh_port_rect(x, y, 0.6f, h, C_EDGE);
    gbh_port_rect(x + w - 0.6f, y, 0.6f, h, C_EDGE);
}

/* the artwork behind a page: data\frontend\<name>.tga, cut to cover the screen, small, blurred and dark (the GPU's
 * linear filter makes it smooth again) */
#define BG_W 160
#define BG_H 120
typedef struct { char name[24]; void *atlas; int tried; float aspect; } bgpic;   /* aspect: the light form's w / h */
#define BG_N 16   /* (was 6: the RECOMP OPTIONS' tabs filled it, MODS and CHEATS stayed black, 2026-12-18) */
static bgpic g_bg[BG_N];

static uint32_t *tga_load(const char *guest, int *w, int *h)
{
    char host[1200];
    if (!wr_path_resolve_read(guest, host, sizeof host))
        return NULL;
    FILE *f = fopen(host, "rb");
    if (!f)
        return NULL;
    unsigned char hd[18];
    uint32_t *img = NULL;
    if (fread(hd, 1, 18, f) == 18 && hd[2] == 2 && (hd[16] == 16 || hd[16] == 24 || hd[16] == 32)) {
        int iw = hd[12] | hd[13] << 8, ih = hd[14] | hd[15] << 8, bp = hd[16] / 8, top = hd[17] & 0x20;
        fseek(f, 18 + hd[0], SEEK_SET);
        unsigned char *raw = malloc((size_t)iw * ih * bp);
        img = raw ? malloc((size_t)iw * ih * 4) : NULL;
        if (img && fread(raw, (size_t)bp, (size_t)iw * ih, f) == (size_t)iw * ih) {
            for (int y = 0; y < ih; y++)
                for (int x = 0; x < iw; x++) {
                    const unsigned char *p = raw + ((size_t)y * iw + x) * bp;
                    uint32_t r, g, b;
                    if (bp == 2) {
                        uint32_t v = p[0] | p[1] << 8;
                        r = (v >> 10 & 31) * 255 / 31, g = (v >> 5 & 31) * 255 / 31, b = (v & 31) * 255 / 31;
                    } else {
                        b = p[0], g = p[1], r = p[2];
                    }
                    int oy = top ? y : ih - 1 - y;
                    img[(size_t)oy * iw + x] = 0xFF000000u | b << 16 | g << 8 | r;
                }
            *w = iw, *h = ih;
        } else {
            free(img);
            img = NULL;
        }
        free(raw);
    }
    fclose(f);
    return img;
}

/* the RECOMP OPTIONS' form (maintainer 2026-12-18): the whole picture, uncut, 240 lines high, a little darker; its
 * width / height to *aspect */
static void *bg_make_whole(const char *name, float *aspect)
{
    char guest[64];
    snprintf(guest, sizeof guest, "data\\frontend\\%s.tga", name);
    int iw = 0, ih = 0;
    uint32_t *src = tga_load(guest, &iw, &ih);
    if (!src || iw <= 0 || ih <= 0) {
        free(src);
        return NULL;
    }
    int oh = ih < 240 ? ih : 240, ow = (int)((float)iw * (float)oh / (float)ih + 0.5f);
    if (ow < 1)
        ow = 1;
    uint32_t *out = malloc((size_t)ow * (size_t)oh * 4);
    if (!out) {
        free(src);
        return NULL;
    }
    for (int y = 0; y < oh; y++)
        for (int x = 0; x < ow; x++) {   /* box average of the source pixels under this one */
            int x0 = x * iw / ow, x1 = (x + 1) * iw / ow, y0 = y * ih / oh, y1 = (y + 1) * ih / oh;
            if (x1 <= x0) x1 = x0 + 1;
            if (y1 <= y0) y1 = y0 + 1;
            float r = 0, g = 0, b = 0;
            int n = 0;
            for (int yy = y0; yy < y1 && yy < ih; yy++)
                for (int xx = x0; xx < x1 && xx < iw; xx++, n++) {
                    uint32_t c = src[(size_t)yy * iw + xx];
                    r += c & 255, g += c >> 8 & 255, b += c >> 16 & 255;
                }
            n = n ? n : 1;
            uint32_t R = (uint32_t)(r / n * 0.55f), G = (uint32_t)(g / n * 0.55f), B = (uint32_t)(b / n * 0.55f);
            out[(size_t)y * ow + x] = 0xFF000000u | B << 16 | G << 8 | R;
        }
    free(src);
    void *a = gbh_port_atlas_create(out, (uint32_t)ow, (uint32_t)oh);
    free(out);
    *aspect = (float)iw / (float)ih;
    return a;
}

/* light: only the small size's own softness, brighter; else the MULTIPLAYER screens' strong blur */
static void *bg_make(const char *name, int light)
{
    char guest[64];
    snprintf(guest, sizeof guest, "data\\frontend\\%s.tga", name);
    int iw = 0, ih = 0;
    uint32_t *src = tga_load(guest, &iw, &ih);
    if (!src)
        return NULL;
    /* cover: the source part with the screen's shape, averaged down to BG_W x BG_H */
    float s = fmaxf((float)BG_W / iw, (float)BG_H / ih);
    float cw = BG_W / s, ch = BG_H / s, cx = (iw - cw) / 2, cy = (ih - ch) / 2;
    static float acc[BG_H][BG_W][3];
    for (int y = 0; y < BG_H; y++)
        for (int x = 0; x < BG_W; x++) {
            int x0 = (int)(cx + x * cw / BG_W), x1 = (int)(cx + (x + 1) * cw / BG_W);
            int y0 = (int)(cy + y * ch / BG_H), y1 = (int)(cy + (y + 1) * ch / BG_H);
            if (x1 <= x0) x1 = x0 + 1;
            if (y1 <= y0) y1 = y0 + 1;
            float r = 0, g = 0, b = 0;
            int n = 0;
            for (int yy = y0; yy < y1 && yy < ih; yy++)
                for (int xx = x0; xx < x1 && xx < iw; xx++, n++) {
                    uint32_t c = src[(size_t)yy * iw + xx];
                    r += c & 255, g += c >> 8 & 255, b += c >> 16 & 255;
                }
            n = n ? n : 1;
            acc[y][x][0] = r / n, acc[y][x][1] = g / n, acc[y][x][2] = b / n;
        }
    free(src);
    static float tmp[BG_H][BG_W][3];
    for (int pass = 0; pass < (light ? 0 : 3); pass++) {   /* box blur, radius 2, three times (about a Gaussian) */
        for (int y = 0; y < BG_H; y++)
            for (int x = 0; x < BG_W; x++)
                for (int k = 0; k < 3; k++) {
                    float t = 0;
                    for (int d = -2; d <= 2; d++)
                        t += acc[y][SDL_clamp(x + d, 0, BG_W - 1)][k];
                    tmp[y][x][k] = t / 5;
                }
        for (int y = 0; y < BG_H; y++)
            for (int x = 0; x < BG_W; x++)
                for (int k = 0; k < 3; k++) {
                    float t = 0;
                    for (int d = -2; d <= 2; d++)
                        t += tmp[SDL_clamp(y + d, 0, BG_H - 1)][x][k];
                    acc[y][x][k] = t / 5;
                }
    }
    uint32_t *out = malloc(BG_W * BG_H * 4);
    if (!out)
        return NULL;
    float dim = light ? 0.55f : 0.32f;
    for (int y = 0; y < BG_H; y++)
        for (int x = 0; x < BG_W; x++) {
            uint32_t r = (uint32_t)(acc[y][x][0] * dim), g = (uint32_t)(acc[y][x][1] * dim),
                     b = (uint32_t)(acc[y][x][2] * dim);
            out[y * BG_W + x] = 0xFF000000u | b << 16 | g << 8 | r;
        }
    void *a = gbh_port_atlas_create(out, BG_W, BG_H);
    free(out);
    return a;
}

static void background(const char *name);

/* OPTIONS STYLE MODERN (maintainer 2026-12-18): the MULTIPLAYER screens' blurred, darkened picture of the game's own
 * frontend art (data\frontend\<name>.tga from the player's files) behind the RECOMP OPTIONS, W x H at (0, 0) */
static void background_at(const char *name, float W, float H, int light);
void gta2_mpui_background(const char *name, float W, float H) { background_at(name, W, H, 1); }
/* less zoomed (CONTROLS, maintainer 2026-12-18): the whole picture showing about three quarters of its height, the
 * strongly blurred form fills the sides */
void gta2_mpui_background_wide(const char *name, float W, float H) { background_at(name, W, H, 2); }

static void background(const char *name) { background_at(name, SW, SH, 0); }

static void background_at(const char *name, float W, float H, int light)
{
    if (light == 2)
        background_at(name, W, H, 0);   /* the sides: the MULTIPLAYER screens' strong blur */
    bgpic *p = NULL;
    char key[24];   /* each form a picture of its own: "~" light, "=" whole */
    snprintf(key, sizeof key, "%s%s", light == 2 ? "=" : light ? "~" : "", name);
    for (int i = 0; i < BG_N && !p; i++)
        if (!strcmp(g_bg[i].name, key))
            p = &g_bg[i];
    for (int i = 0; i < BG_N && !p; i++)
        if (!g_bg[i].name[0]) {
            p = &g_bg[i];
            SDL_strlcpy(p->name, key, sizeof p->name);
        }
    if (p && !p->atlas && !p->tried) {
        p->tried = 1;
        p->atlas = light == 2 ? bg_make_whole(name, &p->aspect) : bg_make(name, light);
    }
    if (light == 2) {
        if (p && p->atlas && p->aspect > 0) {
            float dh = H / 0.75f, dw = dh * p->aspect;
            if (dw > W)   /* a wide picture: as wide as the screen */
                dw = W, dh = W / p->aspect;
            gbh_port_atlas_quad(p->atlas, (W - dw) / 2, (H - dh) / 2, dw, dh, 0, 0, 1, 1, 0xFFFFFFFFu, 0);
        }
        return;
    }
    /* one pixel past every edge: at most window sizes the screen's edge falls inside a pixel, and the game's own
     * brighter frontend picture showed through there (a thin line down one side, maintainer 2026-12-05) */
    gbh_port_rect(-1, -1, W + 2, H + 2, 0xFF000000u);
    if (p && p->atlas) {   /* cover: the picture's 4:3 cut to the screen's shape */
        float u0 = 0.5f / BG_W, v0 = 0.5f / BG_H, u1 = 1 - u0, v1 = 1 - v0, a = W / H / (SW / SH);
        if (a > 1.0f) {
            float k = (v1 - v0) * (1 - 1 / a) / 2;
            v0 += k, v1 -= k;
        } else if (a < 1.0f) {
            float k = (u1 - u0) * (1 - a) / 2;
            u0 += k, u1 -= k;
        }
        gbh_port_atlas_quad(p->atlas, -1, -1, W + 2, H + 2, u0, v0, u1, v1, 0xFFFFFFFFu, 0);
    }
}

/* the map of an area (as the minimap makes it), 256 x 256; made once the choice rests a moment */
static struct { int map; void *atlas; int want; uint32_t want_ms; } g_mp_pic = { -1, NULL, -1, 0 };

static void map_preview(int map, float x, float y, float s)
{
    gbh_port_rect(x, y, s, s, 0xFF1A1C1Au);
    if (map != g_mp_pic.want) {
        g_mp_pic.want = map;
        g_mp_pic.want_ms = wr_time_ms();
    }
    if (map != g_mp_pic.map && map >= 0 && wr_time_ms() - g_mp_pic.want_ms > 250) {
        char gmp[80], sty[80], hg[1200], hs[1200];
        g_mp_pic.map = map;
        if (g_mp_pic.atlas)
            gbh_port_atlas_free(g_mp_pic.atlas);
        g_mp_pic.atlas = NULL;
        if (gta2_mp_map_info(map, NULL, 0, NULL, gmp, sizeof gmp, sty, sizeof sty) && gmp[0] && sty[0] &&
            wr_path_resolve_read(gmp, hg, sizeof hg) && wr_path_resolve_read(sty, hs, sizeof hs)) {
            uint32_t *img = gta2_radar_build_picture(hg, hs, 1);
            if (img) {
                g_mp_pic.atlas = gbh_port_atlas_create(img, 256, 256);
                free(img);
            }
        }
    }
    if (map == g_mp_pic.map && g_mp_pic.atlas)
        gbh_port_atlas_quad(g_mp_pic.atlas, x, y, s, s, 0, 0, 1, 1, 0xFFFFFFFFu, 0);
    else
        text(T_SMALL, x + s / 2, y + s / 2 - 6, map >= 0 ? CH_ELL : "", C_DIM, 2);
    gbh_port_rect(x, y, s, 0.6f, C_EDGE);
    gbh_port_rect(x, y + s - 0.6f, s, 0.6f, C_EDGE);
    gbh_port_rect(x, y, 0.6f, s, C_EDGE);
    gbh_port_rect(x + s - 0.6f, y, 0.6f, s, C_EDGE);
}

/* the 31 join symbols (maintainer's choice 2026-12-05, from the game's own sprites in wil.sty). The ORDER is the
 * code: never change it. | 0x20000 = a HUD sprite, else a code object. */
static const int k_sym_frames[WR_NET_SYM_COUNT] = {
    151, 159, 167, 175, 183, 191, 199, 207, 215, 223, 231, 239, 247,       /* the 13 power-up coins */
    0x20000 | 22, 0x20000 | 28, 0x20000 | 31, 0x20000 | 43,               /* faces */
    0x20000 | 152, 0x20000 | 16, 0x20000 | 17, 0x20000 | 49, 0x20000 | 64, /* mask, $, X, skull, smiley */
    0x20000 | 65, 0x20000 | 66, 0x20000 | 68, 0x20000 | 69, 0x20000 | 70, /* yen, Z, badge, flower, star */
    8,                                                                      /* dynamite */
    0x20000 | 144, 0x20000 | 145, 0x20000 | 113,                          /* armour, key, heart */
};
#define SYM_CELL 64
static void *g_sym_atlas;
static int g_sym_tried;

static void symbol(int k, float x, float y, float s)
{
    if (!g_sym_atlas && !g_sym_tried) {
        char hs[1200];
        g_sym_tried = 1;
        if (wr_path_resolve_read("data\\wil.sty", hs, sizeof hs)) {
            uint32_t *img = gta2_radar_build_sprites(hs, k_sym_frames, WR_NET_SYM_COUNT, SYM_CELL);
            if (img) {
                g_sym_atlas = gbh_port_atlas_create(img, 8 * SYM_CELL, 4 * SYM_CELL);
                free(img);
            }
        }
    }
    if (!g_sym_atlas || k < 0 || k >= WR_NET_SYM_COUNT)
        return;
    float u0 = (float)(k % 8) / 8.0f, v0 = (float)(k / 8) / 4.0f;
    gbh_port_atlas_quad(g_sym_atlas, x, y, s, s, u0, v0, u0 + 0.125f, v0 + 0.25f, 0xFFFFFFFFu, 0);
}

/* the eight symbols as two fours with a dash between (maintainer 2026-12-05, as the letter code's fours) */
static float sym_x(float x0, int k, float step, float dash_w)
{
    return x0 + (float)k * step + (k >= WR_NET_SYM_PLACES / 2 ? dash_w : 0);
}

static void sym_dash(float x0, float step, float dash_w, float y, float h)
{
    float gap_l = x0 + (float)(WR_NET_SYM_PLACES / 2) * step;   /* the space after the fourth cell's step */
    float w = dash_w * 0.6f;
    gbh_port_rect(gap_l + (dash_w - w) / 2 - 1.5f, y + h / 2 - 1.5f, w, 3, C_GREY);
}

/* ---- the pages ----------------------------------------------------------------------------------------------- */

enum { PG_MAIN, PG_HOST, PG_SYMS, PG_CODE, PG_WAIT };
enum { R_NONE, R_HOST, R_JOINSYM, R_JOINCODE, R_LAN, R_SEARCH, R_NAME, R_BACK,
       R_SET, R_CREATE, R_CANCEL, R_START, R_WAITHOST, R_LEAVE, R_GAP };
typedef struct { int kind, arg; } row;

static int g_page, g_sel;
static uint8_t g_sym[WR_NET_SYM_PLACES];
static int g_nsym, g_symcur;
static wr_net_lan_entry g_lan[8];
static int g_nlan;
static char g_status[96];
static uint32_t g_status_ms;

static void status(const char *s)
{
    SDL_strlcpy(g_status, s, sizeof g_status);
    g_status_ms = wr_time_ms();
}

static const int k_settings[] = { MPL_MAP, MPL_TYPE, MPL_LIMIT, MPL_TIME, MPL_SPEED, MPL_COPS };

static int rows(row *r, int max)
{
    int n = 0;
#define ADD(k, a) do { if (n < max) r[n++] = (row){ (k), (a) }; } while (0)
    switch (g_page) {
    case PG_MAIN:
        ADD(R_HOST, 0);
        ADD(R_JOINSYM, 0);
        ADD(R_JOINCODE, 0);
        ADD(R_GAP, 0);
        for (int i = 0; i < g_nlan; i++)
            ADD(R_LAN, i);
        if (!g_nlan)
            ADD(R_SEARCH, 0);
        ADD(R_GAP, 0);
        ADD(R_NAME, 0);
        ADD(R_BACK, 0);
        break;
    case PG_HOST:
        for (size_t i = 0; i < sizeof k_settings / sizeof k_settings[0]; i++)
            ADD(R_SET, k_settings[i]);
        ADD(R_GAP, 0);
        ADD(R_CREATE, 0);
        ADD(R_CANCEL, 0);
        break;
    case PG_WAIT:
        if (gta2_mp_state() == MP_LOBBY)
            ADD(gta2_mp_is_host() ? R_START : R_WAITHOST, 0);
        ADD(R_LEAVE, 0);
        break;
    default: break;
    }
#undef ADD
    return n;
}

static int selectable(const row *r)
{
    return r->kind != R_GAP && r->kind != R_SEARCH && r->kind != R_WAITHOST && r->kind != R_NONE;
}

static void sel_fix(const row *r, int n, int dir)
{
    if (n <= 0) {
        g_sel = 0;
        return;
    }
    if (g_sel >= n)
        g_sel = n - 1;
    if (g_sel < 0)
        g_sel = 0;
    for (int t = 0; t < n && !selectable(&r[g_sel]); t++)
        g_sel = (g_sel + (dir < 0 ? n - 1 : 1)) % n;
}

static void go_page(int p)
{
    g_page = p;
    g_sel = 0;
    if (p == PG_SYMS) {
        g_nsym = 0;
        g_symcur = 0;
    }
}

/* MULTIPLAYER as a teaser (maintainer 2026-12-05): the first page shows, under an UNDER CONSTRUCTION tape, and only
 * BACK works - no network search either. GTA2_MP_FULL=1 opens it for testing; GTA2_MP_TEASER 0 at build time ends it. */
#ifndef GTA2_MP_TEASER
#define GTA2_MP_TEASER 1
#endif
static int teaser(void)
{
    static int t = -1;
    if (t < 0) {
        const char *e = getenv("GTA2_MP_FULL");
        t = GTA2_MP_TEASER && !(e && *e && *e != '0');
    }
    return t && g_page == PG_MAIN && gta2_mp_state() == MP_IDLE;
}

void gta2_mpui_open(void)
{
    g_page = gta2_mp_state() != MP_IDLE ? PG_WAIT : PG_MAIN;
    g_sel = 0;
    g_status[0] = 0;
}

/* the network state decides between WAIT and the others */
static void follow_state(void)
{
    int st = gta2_mp_state();
    if (st != MP_IDLE && g_page != PG_WAIT && !gta2_mp_editing())
        go_page(PG_WAIT);
    else if (st == MP_IDLE && g_page == PG_WAIT)
        go_page(PG_MAIN);
}

static int host_ok(char *why, size_t cap)
{
    int n = gta2_mp_count(), cur = gta2_mp_map_cur(), maxp = 0;
    gta2_mp_map_info(cur, NULL, 0, &maxp, NULL, 0, NULL, 0);
    if (n < 2) {
        snprintf(why, cap, "Needs a second player");
        return 0;
    }
    if (maxp && n > maxp) {
        snprintf(why, cap, "This area is for %d", maxp);
        return 0;
    }
    why[0] = 0;
    return 1;
}

static void sym_try(void)
{
    char addr[64];
    if (wr_net_sym_parse(g_sym, addr, sizeof addr)) {
        gta2_mp_join_addr(addr);
        wr_wr32(FE_SOUND, SND_SELECT);
    } else {
        status("These symbols are not a game " CH_DASH " check them");
        wr_wr32(FE_SOUND, SND_BACK);
    }
}

int gta2_mpui_input(X86Ctx *ctx, const uint8_t *dik, int left, int right, int up, int down, int enter, int esc,
                    int del)
{
    (void)ctx;
    gta2_mp_tick();
    if (gta2_mp_editing()) {   /* the name or the letter code is typed */
        gta2_mp_edit_step(dik, left, right, up, down, enter, esc);
        if (enter || esc)
            wr_wr32(FE_SOUND, esc ? SND_BACK : SND_SELECT);
        if (!gta2_mp_editing() && g_page == PG_CODE && gta2_mp_state() == MP_IDLE)
            go_page(PG_MAIN);
        follow_state();
        return 0;
    }
    follow_state();
    if (teaser()) {
        g_nlan = 0;
        if (esc) {
            wr_wr32(FE_SOUND, SND_BACK);
            return 1;
        }
        return 0;
    }
    g_nlan = g_page == PG_MAIN ? gta2_mp_lan(g_lan, 8) : 0;
    if (g_page == PG_SYMS) {
        if (esc) {
            go_page(PG_MAIN);
            wr_wr32(FE_SOUND, SND_BACK);
        } else if (del) {
            if (g_nsym)
                g_nsym--;
            wr_wr32(FE_SOUND, SND_BACK);
        } else if (left || right) {
            g_symcur = (g_symcur + (right ? 1 : WR_NET_SYM_COUNT - 1)) % WR_NET_SYM_COUNT;
            wr_wr32(FE_SOUND, right ? SND_DOWN : SND_UP);
        } else if (up || down) {
            int c = g_symcur + (down ? 8 : -8);
            if (c < 0)
                c += 32;
            if (c >= 32)
                c -= 32;
            g_symcur = SDL_min(c, WR_NET_SYM_COUNT - 1);
            wr_wr32(FE_SOUND, down ? SND_DOWN : SND_UP);
        } else if (enter) {
            if (g_nsym < WR_NET_SYM_PLACES)
                g_sym[g_nsym++] = (uint8_t)g_symcur;
            wr_wr32(FE_SOUND, SND_SELECT);
            if (g_nsym == WR_NET_SYM_PLACES)
                sym_try();
        }
        return 0;
    }
    row r[24];
    int n = rows(r, 24);
    sel_fix(r, n, 1);
    if (esc) {
        wr_wr32(FE_SOUND, SND_BACK);
        if (g_page == PG_MAIN)
            return 1;
        if (g_page == PG_WAIT)
            gta2_mp_back();
        go_page(PG_MAIN);
        return 0;
    }
    if (up || down) {
        g_sel = (g_sel + (down ? 1 : n - 1)) % (n ? n : 1);
        sel_fix(r, n, down ? 1 : -1);
        wr_wr32(FE_SOUND, down ? SND_DOWN : SND_UP);
        return 0;
    }
    if (n <= 0)
        return 0;
    const row *c = &r[g_sel];
    if ((left || right) && c->kind == R_SET) {
        if (gta2_mp_line_change(c->arg, right ? 1 : -1))
            wr_wr32(FE_SOUND, SND_VALUE);
        return 0;
    }
    if (!enter)
        return 0;
    switch (c->kind) {
    case R_HOST: go_page(PG_HOST); break;
    case R_JOINSYM: go_page(PG_SYMS); break;
    case R_JOINCODE:
        go_page(PG_CODE);
        gta2_mp_code_clear();
        gta2_mp_edit_begin(2);
        break;
    case R_LAN:
        if (g_lan[c->arg].build != gta2_mp_netver()) {   /* another network version: who has to update */
            char t[128];
            const char *hv = g_lan[c->arg].ver[0] ? g_lan[c->arg].ver : "an older version";
            snprintf(t, sizeof t, g_lan[c->arg].build > gta2_mp_netver() ? "That game has %s " CH_DASH " please update"
                                                                         : "That game has %s " CH_DASH " the host needs to update",
                     hv);
            status(t);
            wr_wr32(FE_SOUND, SND_BACK);
            return 0;
        }
        if (g_lan[c->arg].started) {
            status("That game is already running");
            wr_wr32(FE_SOUND, SND_BACK);
            return 0;
        }
        gta2_mp_join_addr(g_lan[c->arg].addr);
        break;
    case R_NAME: gta2_mp_edit_begin(1); break;
    case R_BACK: wr_wr32(FE_SOUND, SND_BACK); return 1;
    case R_SET: gta2_mp_line_change(c->arg, 1); wr_wr32(FE_SOUND, SND_VALUE); return 0;
    case R_CREATE:
        if (!gta2_mp_line_enter(MPL_HOST)) {
            wr_wr32(FE_SOUND, SND_BACK);
            return 0;
        }
        break;
    case R_CANCEL: go_page(PG_MAIN); wr_wr32(FE_SOUND, SND_BACK); return 0;
    case R_START: {
        char why[64];
        if (!host_ok(why, sizeof why) || !gta2_mp_line_enter(MPL_START)) {
            status(why[0] ? why : "Cannot start yet");
            wr_wr32(FE_SOUND, SND_BACK);
            return 0;
        }
        break;
    }
    case R_LEAVE: gta2_mp_back(); go_page(PG_MAIN); wr_wr32(FE_SOUND, SND_BACK); return 0;
    default: return 0;
    }
    wr_wr32(FE_SOUND, SND_SELECT);
    follow_state();
    return 0;
}

void gta2_mpui_hints(const char *label[4])
{
    label[0] = "SELECT";
    label[1] = "BACK";
    label[2] = label[3] = NULL;
    if (teaser())
        label[0] = NULL;
    else if (gta2_mp_editing()) {
        label[0] = g_page == PG_CODE ? "JOIN" : "DONE";
        label[1] = g_page == PG_CODE ? "BACK" : "DONE";
        label[2] = "DELETE";   /* typing: Backspace / Delete / Square */
    } else if (g_page == PG_SYMS) {
        label[0] = "ADD";
        label[2] = "DELETE";
    } else if (g_page == PG_WAIT) {
        label[1] = "LEAVE";
    }
}

/* ---- drawing ------------------------------------------------------------------------------------------------- */

#define ROW_H 20.0f

static void row_box(float x, float y, float w, int sel)
{
    if (sel)
        gbh_port_rect(x - 6, y - 2, w + 12, ROW_H - 2, C_SEL);
}

static void caret(char *v, size_t cap)
{
    if ((wr_time_ms() / 400) & 1)
        SDL_strlcat(v, "_", cap);
}

static void frame(const char *title, const char *art)
{
    background(art);
    text(T_TITLE, 24, 14, title, C_WHITE, 0);
    gbh_port_rect(24, 46, 592, 1.5f, C_RED);
    char who[64];
    snprintf(who, sizeof who, "Player:  %s", gta2_mp_name());
    text(T_BODY, 616, 24, who, C_GREY, 1);   /* no dark strip under the footer (maintainer 2026-12-05) */
}

static void footer(const char *s)
{
    const char *m = gta2_mp_message();
    char b[96];
    if (g_status[0] && wr_time_ms() - g_status_ms < 6000)
        s = g_status;
    else if (m) {
        SDL_strlcpy(b, m, sizeof b);
        nice(b);
        s = b;
    }
    text(T_SMALL, 24, 455, s, C_GOLD, 0);
}

static void setting_line(int id, char *label, size_t lcap, char *val, size_t vcap)
{
    const char *l = "";
    switch (id) {
    case MPL_MAP: l = "Area"; break;
    case MPL_TYPE: l = "Game type"; break;
    case MPL_LIMIT: l = NULL; break;
    case MPL_TIME: l = "Time limit"; break;
    case MPL_SPEED: l = "Game speed"; break;
    case MPL_COPS: l = "Cops"; break;
    default: break;
    }
    if (l)
        SDL_strlcpy(label, l, lcap);
    else {
        SDL_strlcpy(label, gta2_mp_line_label(id), lcap);
        nice(label);
    }
    gta2_mp_line_value(id, val, vcap);
    if (id != MPL_MAP)
        nice(val);
    if (!strcmp(val, "None"))
        SDL_strlcpy(val, "No limit", vcap);
}

static void settings_list(float x, float y, float w)
{
    for (size_t i = 0; i < sizeof k_settings / sizeof k_settings[0]; i++) {
        char l[48], v[64];
        setting_line(k_settings[i], l, sizeof l, v, sizeof v);
        text(T_SMALL, x, y, l, C_GREY, 0);
        text(T_SMALL, x + w, y, v, C_WHITE, 1);
        y += 16;
    }
}

static void para(float x, float y, const char *const *lines)
{
    for (int i = 0; lines[i]; i++)
        text(T_SMALL, x, y + 15.0f * i, lines[i], C_GREY, 0);
}

static void draw_main(void)
{
    frame("Multiplayer", "1_Play");
    panel(24, 60, 210, PANEL_H);
    panel(246, 60, 370, PANEL_H);
    row r[24];
    int n = rows(r, 24);
    sel_fix(r, n, 1);
    float y = 74;
    int lan_head = 0;
    for (int i = 0; i < n; i++) {
        const row *c = &r[i];
        int s = i == g_sel;
        char v[64] = "";
        const char *l = "";
        uint32_t col = C_WHITE;
        switch (c->kind) {
        case R_HOST: l = "Host a game"; break;
        case R_JOINSYM: l = "Join with symbols"; break;
        case R_JOINCODE: l = "Join with a code"; break;
        case R_GAP:
            y += 8;
            continue;
        case R_LAN:
        case R_SEARCH:
            if (!lan_head) {
                text(T_HEAD, 36, y, "GAMES ON YOUR NETWORK", C_GOLD, 0);
                y += ROW_H;
                lan_head = 1;
            }
            if (c->kind == R_SEARCH) {
                l = "Searching" CH_ELL;
                col = C_DIM;
            } else {
                l = g_lan[c->arg].name;
                if (g_lan[c->arg].build != gta2_mp_netver()) {
                    snprintf(v, sizeof v, g_lan[c->arg].build > gta2_mp_netver() ? "newer" : "older");
                    col = C_DIM;
                } else if (g_lan[c->arg].started)
                    snprintf(v, sizeof v, "playing");
                else
                    snprintf(v, sizeof v, "%d / %d", g_lan[c->arg].players, g_lan[c->arg].max_players);
            }
            break;
        case R_NAME:
            l = "Your name";
            SDL_strlcpy(v, gta2_mp_name(), sizeof v);
            if (gta2_mp_editing())
                caret(v, sizeof v);
            break;
        case R_BACK: l = "Back"; break;
        default: break;
        }
        row_box(36, y, 186, s);
        text(T_BODY, 36, y, l, col, 0);
        if (v[0])
            text(T_BODY, 222, y, v, col, 1);
        y += ROW_H;
    }
    footer(g_nlan ? "" : "Searching your network for games" CH_ELL);
    /* the right side: about the line under the cursor */
    const row *c = n ? &r[g_sel] : NULL;
    float rx = 260, ry = 74;
    if (c && c->kind == R_LAN) {
        const wr_net_lan_entry *e = &g_lan[c->arg];
        text(T_HEAD, rx, ry, "A GAME ON YOUR NETWORK", C_GOLD, 0);
        text(T_BIG, rx, ry + 20, e->name, C_WHITE, 0);
        char t[96];
        snprintf(t, sizeof t, "%d of %d players in", e->players, e->max_players);
        text(T_BODY, rx, ry + 50, t, C_GREY, 0);
        if (e->build != gta2_mp_netver()) {   /* another network version */
            snprintf(t, sizeof t, "%s %s", e->ver[0] ? e->ver : "Another version",
                     e->build > gta2_mp_netver() ? CH_DASH " newer than yours: please update"
                                                 : CH_DASH " older than yours: the host needs to update");
            text(T_BODY, rx, ry + 68, t, C_GOLD, 0);
            return;
        }
        text(T_BODY, rx, ry + 68, e->started ? "Already playing " CH_DASH " wait for the next round" :
                                               "Select to join; the host chooses the area and the rules", C_GREY, 0);
        return;
    }
    if (c && c->kind == R_JOINSYM) {
        text(T_HEAD, rx, ry, "JOIN WITH SYMBOLS", C_GOLD, 0);
        static const char *const t[] = { "The host's waiting screen shows eight pictures.",
                                         "Pick the same eight, in the same order - that is all.",
                                         "Works in your home network and over the internet.", NULL };
        para(rx, ry + 22, t);
        for (int k = 0; k < WR_NET_SYM_PLACES; k++)
            symbol((k * 5 + 3) % WR_NET_SYM_COUNT, sym_x(rx, k, 34, 16), ry + 80, 30);
        sym_dash(rx, 34, 16, ry + 80, 30);
        return;
    }
    if (c && c->kind == R_JOINCODE) {
        text(T_HEAD, rx, ry, "JOIN WITH A CODE", C_GOLD, 0);
        static const char *const t[] = { "Type the letter code from the host's waiting screen",
                                         "(like 9Z4Q-K77Z-BXN2), or an address like 192.168.1.20.",
                                         "Ctrl+V pastes a code someone sent you.", NULL };
        para(rx, ry + 22, t);
        return;
    }
    if (c && c->kind == R_NAME) {
        text(T_HEAD, rx, ry, "YOUR NAME", C_GOLD, 0);
        static const char *const t[] = { "The others see this name in the lobby and in the game.", NULL };
        para(rx, ry + 22, t);
        return;
    }
    int cur = gta2_mp_map_cur();
    char desc[64] = "";
    int maxp = 0;
    gta2_mp_map_info(cur, desc, sizeof desc, &maxp, NULL, 0, NULL, 0);
    text(T_HEAD, rx, ry, "HOST A GAME", C_GOLD, 0);
    static const char *const t[] = { "Choose the area and the rules, then create the game.",
                                     "Others in your network see it in their list; friends", "elsewhere join with your symbols or code.", NULL };
    para(rx, ry + 22, t);
    map_preview(cur, rx, ry + 82, 200);
    char lt[96];
    snprintf(lt, sizeof lt, "Last time: %s", desc);
    text(T_SMALL, rx, ry + 290, lt, C_GREY, 0);
}

static void draw_host(void)
{
    frame("Host a game", "2_Level2");
    panel(24, 60, 270, PANEL_H);
    panel(306, 60, 310, PANEL_H);
    row r[24];
    int n = rows(r, 24);
    sel_fix(r, n, 1);
    float y = 74;
    for (int i = 0; i < n; i++) {
        const row *c = &r[i];
        int s = i == g_sel;
        if (c->kind == R_GAP) {
            y += 12;
            continue;
        }
        row_box(36, y, 246, s);
        if (c->kind == R_SET) {
            char l[48], v[64], vv[80];
            setting_line(c->arg, l, sizeof l, v, sizeof v);
            text(T_BODY, 36, y, l, C_WHITE, 0);
            if (s)
                snprintf(vv, sizeof vv, CH_LT "  %s  " CH_GT, v);
            else
                SDL_strlcpy(vv, v, sizeof vv);
            text(T_BODY, 282, y, vv, C_WHITE, 1);
        } else {
            text(c->kind == R_CREATE ? T_HEAD : T_BODY, 36, y,
                 c->kind == R_CREATE ? "Create game" : "Cancel", C_WHITE, 0);
        }
        y += ROW_H;
    }
    int cur = gta2_mp_map_cur(), maxp = 0;
    char desc[64] = "";
    gta2_mp_map_info(cur, desc, sizeof desc, &maxp, NULL, 0, NULL, 0);
    text(T_HEAD, 320, 74, desc, C_GOLD, 0);
    map_preview(cur, 320, 96, 220);
    char t[64];
    snprintf(t, sizeof t, "Up to %d players", maxp);
    text(T_SMALL, 320, 324, t, C_GREY, 0);
    footer("Nothing is open to others until you choose Create game");
}

static void draw_syms(void)
{
    frame("Join with symbols", "2_Bonus1");
    panel(24, 60, 592, PANEL_H);
    text(T_HEAD, 40, 72, "THE HOST'S EIGHT SYMBOLS", C_GOLD, 0);
    float sx = 40, sy = 96, ss = 44, gap = 54, dw = 26;   /* two fours with a dash (maintainer 2026-12-05) */
    sym_dash(sx, gap, dw, sy, ss + 4);
    for (int k = 0; k < WR_NET_SYM_PLACES; k++) {
        float x = sym_x(sx, k, gap, dw);
        gbh_port_rect(x, sy, ss + 4, ss + 4, k == g_nsym ? 0x50FFFFFFu : C_CELL);
        if (k < g_nsym)
            symbol(g_sym[k], x + 2, sy + 2, ss);
        else
            text(T_BIG, x + (ss + 4) / 2, sy + 12, k == g_nsym && (wr_time_ms() / 400) & 1 ? "_" : "", C_GREY, 2);
    }
    text(T_HEAD, 40, 172, "PICK THEM IN ORDER", C_GOLD, 0);
    float gx = 40, gy = 192, cs = 52, cg = 70;   /* 4 rows end at 406, above the key hints */
    for (int k = 0; k < WR_NET_SYM_COUNT; k++) {
        float x = gx + (k % 8) * cg, y = gy + (k / 8) * (cs + 2);
        int s = k == g_symcur;
        gbh_port_rect(x, y, cs, cs - 2, s ? C_SEL : C_CELL);
        symbol(k, x + 5, y + 4, cs - 10);
    }
    footer("The symbols are on the host's waiting screen");
}

static void draw_code(void)
{
    frame("Join with a code", "2_Bonus1");
    panel(24, 60, 592, PANEL_H);
    text(T_HEAD, 40, 74, "CODE OR ADDRESS", C_GOLD, 0);
    char v[64];
    SDL_strlcpy(v, gta2_mp_code_text(), sizeof v);
    if (gta2_mp_editing())
        caret(v, sizeof v);
    gbh_port_rect(40, 96, 560, 36, C_CELL);
    text(T_BIG, 52, 102, v, C_WHITE, 0);
    /* the keys are the hints in the corner (the device's own symbols); no key names here (maintainer 2026-12-05) */
    static const char *const t[] = { "The 12 letters and digits from the host's screen; the dashes come by themselves.",
                                     "An address works too: 192.168.1.20 or 203.0.113.7:27821.",
                                     "A copied code can be pasted (Ctrl+V).", NULL };
    para(40, 146, t);
    footer("");
}

static void draw_wait(void)
{
    int st = gta2_mp_state(), host = gta2_mp_is_host();
    char title[64];
    if (st == MP_JOINING)
        snprintf(title, sizeof title, "Joining" CH_ELL);
    else if (host)
        snprintf(title, sizeof title, "%s's game", gta2_mp_name());
    else
        snprintf(title, sizeof title, "Waiting for the host");
    frame(title, "2_Bonus3");
    panel(24, 60, 270, PANEL_H);
    panel(306, 60, 310, PANEL_H);
    if (st == MP_JOINING) {
        static const char *const sp[] = { "|", "/", "-", "\\" };
        text(T_HEAD, 36, 74, "CONNECTING", C_GOLD, 0);
        text(T_BODY, 36, 96, "Asking the host's game to let you in", C_GREY, 0);
        text(T_BIG, 36, 124, sp[(wr_time_ms() / 150) & 3], C_WHITE, 0);
    } else {
        int ids[8], rtt[8], maxp = 0;
        char names[8][WR_NET_NAME];
        int np = gta2_mp_players(ids, names, rtt, 8);
        gta2_mp_map_info(gta2_mp_map_cur(), NULL, 0, &maxp, NULL, 0, NULL, 0);
        char h[48];
        snprintf(h, sizeof h, "PLAYERS  %d / %d", np, maxp ? maxp : 6);
        text(T_HEAD, 36, 74, h, C_GOLD, 0);
        float y = 96;
        for (int i = 0; i < np; i++) {
            char v[32] = "";
            if (ids[i] == 1)
                snprintf(v, sizeof v, ids[i] == gta2_mp_self() ? "host " CH_DOT " you" : "host");
            else if (ids[i] == gta2_mp_self())
                snprintf(v, sizeof v, "you");
            else if (rtt[i] >= 0)
                snprintf(v, sizeof v, "%d ms", rtt[i]);
            text(T_BODY, 36, y, names[i], C_WHITE, 0);
            text(T_SMALL, 282, y + 2, v, ids[i] == 1 ? C_GOLD : C_GREY, 1);
            y += ROW_H;
        }
        for (int i = np; i < (maxp ? maxp : 2) && i < 8; i++) {
            text(T_BODY, 36, y, CH_DASH " free " CH_DASH, C_DIM, 0);
            y += ROW_H;
        }
    }
    row r[8];
    int n = rows(r, 8);
    sel_fix(r, n, 1);
    float y = PANEL_END - 10 - ROW_H * n;
    for (int i = 0; i < n; i++) {
        const row *c = &r[i];
        int s = i == g_sel;
        row_box(36, y, 246, s);
        if (c->kind == R_START) {
            char why[64];
            int ok = host_ok(why, sizeof why);
            text(T_HEAD, 36, y, "Start game", ok || s ? C_WHITE : C_DIM, 0);
            if (!ok)
                text(T_SMALL, 282, y + 2, why, s ? C_WHITE : C_DIM, 1);
        } else if (c->kind == R_WAITHOST) {
            text(T_BODY, 36, y, "The host starts the game", C_GREY, 0);
        } else {
            text(T_BODY, 36, y, st == MP_JOINING ? "Cancel" : "Leave", C_WHITE, 0);
        }
        y += ROW_H;
    }
    /* right: how others get in (host), the rules, the area */
    float rx = 320, ry = 74;
    if (host && st == MP_LOBBY) {
        char addr[64];
        int open = 0, lan_only = 0;
        text(T_HEAD, rx, ry, "FRIENDS JOIN WITH", C_GOLD, 0);
        if (!gta2_mp_invite(addr, sizeof addr, &open, &lan_only)) {
            text(T_SMALL, rx, ry + 20, "Asking your router" CH_ELL, C_GREY, 0);
        } else {
            uint8_t sym[WR_NET_SYM_PLACES];
            char code[24];
            if (wr_net_sym_make(addr, sym)) {
                for (int k = 0; k < WR_NET_SYM_PLACES; k++) {
                    gbh_port_rect(sym_x(rx, k, 31, 16), ry + 20, 28, 28, C_CELL);
                    symbol(sym[k], sym_x(rx, k, 31, 16) + 1.5f, ry + 21.5f, 25);
                }
                sym_dash(rx, 31, 16, ry + 20, 28);
            } else {
                text(T_SMALL, rx, ry + 26, "Your router changes the port: use the code below", C_GREY, 0);
            }
            if (wr_net_code_make(addr, code, sizeof code)) {
                char t[64];
                snprintf(t, sizeof t, "or the code  %s", code);
                text(T_BODY, rx, ry + 60, t, C_WHITE, 0);
            }
            text(T_SMALL, rx, ry + 80, lan_only ? "Home network only " CH_DASH " the router did not open a port" :
                                                  "Home network and internet", C_GREY, 0);
        }
        ry += 108;
    }
    if (st == MP_LOBBY) {
        text(T_HEAD, rx, ry, "THE RULES", C_GOLD, 0);
        settings_list(rx, ry + 20, 282);
        map_preview(gta2_mp_map_cur(), rx, ry + 124, host ? 108 : 180);   /* the host's ends at 414 */
    }
    if (st == MP_JOINING)
        footer("Connecting" CH_ELL);
    else if (host) {
        char why[64], t[96];
        if (host_ok(why, sizeof why))
            snprintf(t, sizeof t, "Everyone is in " CH_DASH " start when you are ready");
        else
            snprintf(t, sizeof t, "Waiting for players (%d in)", gta2_mp_count());
        footer(t);
    } else {
        footer("Waiting for the host to start the game");
    }
}

static void osk_text(void *u, const char *s, float cx, float cy, int hi, int off)
{
    (void)u;
    (void)hi;
    text(T_BODY, cx, cy - 9, s, off ? 0x40FFFFFFu : C_WHITE, 2);
}

/* the on-screen keyboard over the bottom of the panel (gta2_osk.c) */
static void osk_draw(void)
{
    float kh = 32, w = 512, x = (SW - w) / 2, y = PANEL_END - kh * GTA2_OSK_ROWS - 14;
    gbh_port_rect(x - 10, y - 10, w + 20, kh * GTA2_OSK_ROWS + 20, 0xF0101010u);
    gta2_osk_draw(gta2_mp_edit_kind() == 2 ? GTA2_OSK_CODE : GTA2_OSK_NAME, x, y, w, kh, osk_text, gbh_port_rect, NULL,
                  C_CELL, C_SEL);
}

/* the UNDER CONSTRUCTION tape across the teaser, bottom left to top right, a little shadow under it */
static void tape_quad(void *atlas, float s0, float s1, float t0, float t1, float u0, float v0, float u1, float v1,
                      uint32_t col)
{
    const float dx = 0.8f, dy = -0.6f, nx = 0.6f, ny = 0.8f, cx = SW / 2, cy = SH / 2 + 10;   /* along, across */
    float xy[8] = { cx + dx * s0 + nx * t0, cy + dy * s0 + ny * t0, cx + dx * s1 + nx * t0, cy + dy * s1 + ny * t0,
                    cx + dx * s1 + nx * t1, cy + dy * s1 + ny * t1, cx + dx * s0 + nx * t1, cy + dy * s0 + ny * t1 };
    gbh_port_atlas_quad4(atlas, xy, u0, v0, u1, v1, col);
}

static void tape(void)
{
    const float L = 460, T = 54, e = T * 0.07f;   /* half length (past the corners), thickness, black edge */
    const uint32_t YEL = 0xFF15CCFAu, INK = 0xFF141414u;
    float sh[8] = { 0 };
    if (!gbh_port_atlas_quad4(NULL, sh, 0, 0, 0, 0, 0)) {   /* a renderer mod: a plain band */
        gbh_port_rect(0, SH / 2 - T / 2, SW, T, YEL);
        text(T_BIG, SW / 2, SH / 2 - 11, "UNDER CONSTRUCTION", INK, 2);
        return;
    }
    tape_quad(NULL, -L + 6, L + 6, -T / 2 + 9, T / 2 + 9, 0, 0, 0, 0, 0x70000000u);   /* shadow */
    tape_quad(NULL, -L, L, -T / 2, T / 2, 0, 0, 0, 0, YEL);
    for (float s = -L + 30; s < L; s += 96)   /* a little crumpled */
        tape_quad(NULL, s, s + 34, -T / 2, T / 2, 0, 0, 0, 0, 0x18FFFFFFu);
    tape_quad(NULL, -L, L, -T / 2, -T / 2 + e, 0, 0, 0, 0, INK);
    tape_quad(NULL, -L, L, T / 2 - e, T / 2, 0, 0, 0, 0, INK);
    ufont *u = font_get(1, 25.0f);
    if (!u)
        return;
    static const char word[] = "UNDER CONSTRUCTION";
    const ugl *cap = &u->g['U'];
    float d = u->dev, base = -(cap->yo + cap->h / 2.0f);   /* capitals centred on the tape */
    float ww = 0;
    for (const char *c = word; *c; c++)
        ww += u->g[(unsigned char)*c].adv / d;
    float gap = 46, step = ww + gap;
    for (float s0 = -L - step * 0.35f; s0 < L; s0 += step) {
        float pen = s0 * d;
        for (const char *c = word; *c; c++) {
            const ugl *g = &u->g[(unsigned char)*c];
            if (g->w) {
                float a = (roundf(pen) + g->xo) / d, b = (base + g->yo) / d;
                if (a > -L && a + g->w / d < L)
                    tape_quad(u->atlas, a, a + g->w / d, b, b + g->h / d, (float)g->x / u->aw, (float)g->y / u->ah,
                              (float)(g->x + g->w) / u->aw, (float)(g->y + g->h) / u->ah, INK);
            }
            pen += g->adv;
        }
        float m = s0 + ww + gap / 2, r = 6;   /* a diamond between the words */
        const float dx = 0.8f, dy = -0.6f, nx = 0.6f, ny = 0.8f, cx = SW / 2, cy = SH / 2 + 10;
        float px = cx + dx * m, py = cy + dy * m;
        float xy[8] = { px + dx * -r, py + dy * -r, px + nx * -r, py + ny * -r, px + dx * r, py + dy * r,
                        px + nx * r, py + ny * r };
        if (m > -L && m < L)
            gbh_port_atlas_quad4(NULL, xy, 0, 0, 0, 0, INK);
    }
}

void gta2_mpui_draw(X86Ctx *ctx)
{
    (void)ctx;
    switch (g_page) {
    case PG_HOST: draw_host(); break;
    case PG_SYMS: draw_syms(); break;
    case PG_CODE: draw_code(); break;
    case PG_WAIT: draw_wait(); break;
    default: draw_main(); break;
    }
    if (teaser())
        tape();
    if (gta2_mp_editing() && gta2_menu_osk_visible())   /* typing with a controller: the on-screen keyboard */
        osk_draw();
}
