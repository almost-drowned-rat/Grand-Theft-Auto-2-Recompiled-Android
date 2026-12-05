/*
 * GTA 2 recomp - CONTROLLER LAYOUT (CONTROLS page, maintainer 2026-11-26; the pads' pictures 2026-12-05): the pad of
 * the kind plugged in - PlayStation = DualShock, Nintendo = the Joy-Con grip, Xbox / any other = Xbox 360 (assets/ui,
 * CC0, embedded by tools/make_ui_pics.py) - with lines from each control to its label. The labels are drawn live by
 * the menu (gta2_menu.c) from gta2_pad_function, so they follow the scheme and ON FOOT / IN A CAR; their buttons'
 * symbols follow the pad kind.
 */
#include "gta2_padview.h"
#include "render/gta2_render.h"
#include "gta2_uipads.h"
#include "wr.h"

#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>

/* each control's point, 0..1 of the trimmed picture (measured on the pictures) */
static const float k_anchor[PV_PAD_KINDS][PV_N][2] = {
    [PV_PAD_XBOX] = {
        [PV_LT] = { 0.17f, 0.01f }, [PV_LB] = { 0.25f, 0.04f }, [PV_LSTICK] = { 0.218f, 0.212f },
        [PV_L3] = { 0.218f, 0.26f }, [PV_DPAD] = { 0.353f, 0.446f }, [PV_SELECT] = { 0.40f, 0.235f },
        [PV_RT] = { 0.83f, 0.01f }, [PV_RB] = { 0.75f, 0.04f }, [PV_Y] = { 0.788f, 0.127f },
        [PV_B] = { 0.86f, 0.231f }, [PV_A] = { 0.788f, 0.331f }, [PV_X] = { 0.716f, 0.231f },
        [PV_RSTICK] = { 0.647f, 0.45f }, [PV_R3] = { 0.647f, 0.50f }, [PV_START] = { 0.606f, 0.235f },
    },
    [PV_PAD_PS] = {
        [PV_LT] = { 0.16f, 0.03f }, [PV_LB] = { 0.24f, 0.09f }, [PV_LSTICK] = { 0.35f, 0.60f },
        [PV_L3] = { 0.35f, 0.66f }, [PV_DPAD] = { 0.20f, 0.36f }, [PV_SELECT] = { 0.408f, 0.394f },
        [PV_RT] = { 0.84f, 0.03f }, [PV_RB] = { 0.76f, 0.09f }, [PV_Y] = { 0.795f, 0.249f },
        [PV_B] = { 0.868f, 0.37f }, [PV_A] = { 0.795f, 0.486f }, [PV_X] = { 0.722f, 0.37f },
        [PV_RSTICK] = { 0.645f, 0.60f }, [PV_R3] = { 0.645f, 0.66f }, [PV_START] = { 0.583f, 0.394f },
    },
    [PV_PAD_NIN] = {
        [PV_LT] = { 0.22f, 0.04f }, [PV_LB] = { 0.25f, 0.10f }, [PV_LSTICK] = { 0.27f, 0.32f },
        [PV_L3] = { 0.27f, 0.37f }, [PV_DPAD] = { 0.27f, 0.586f }, [PV_SELECT] = { 0.325f, 0.152f },
        [PV_RT] = { 0.78f, 0.04f }, [PV_RB] = { 0.75f, 0.10f }, [PV_Y] = { 0.733f, 0.246f },
        [PV_B] = { 0.775f, 0.316f }, [PV_A] = { 0.733f, 0.385f }, [PV_X] = { 0.69f, 0.316f },
        [PV_RSTICK] = { 0.725f, 0.586f }, [PV_R3] = { 0.725f, 0.636f }, [PV_START] = { 0.675f, 0.152f },
    },
};

static void *g_tex[PV_PAD_KINDS];
static float g_aspect[PV_PAD_KINDS];
static int g_failed[PV_PAD_KINDS];

void *gta2_pad_picture(int kind, float *aspect)
{
    if (kind < 0 || kind >= PV_PAD_KINDS)
        kind = PV_PAD_XBOX;
    if (!g_tex[kind] && !g_failed[kind]) {
        static const struct { const uint8_t *d; size_t n; } k[PV_PAD_KINDS] = {
            { k_pad_xbox_png, sizeof k_pad_xbox_png },
            { k_pad_playstation_png, sizeof k_pad_playstation_png },
            { k_pad_nintendo_png, sizeof k_pad_nintendo_png },
        };
        SDL_IOStream *io = SDL_IOFromConstMem(k[kind].d, k[kind].n);
        SDL_Surface *s = io ? SDL_LoadPNG_IO(io, true) : NULL;
        SDL_Surface *c = s ? SDL_ConvertSurface(s, SDL_PIXELFORMAT_RGBA32) : NULL;
        if (s)
            SDL_DestroySurface(s);
        uint32_t *img = c ? malloc((size_t)c->w * (size_t)c->h * 4) : NULL;
        if (img) {
            for (int y = 0; y < c->h; y++)
                memcpy(img + (size_t)y * (size_t)c->w, (const uint8_t *)c->pixels + (size_t)y * (size_t)c->pitch,
                       (size_t)c->w * 4);
            g_tex[kind] = gbh_port_atlas_create(img, (uint32_t)c->w, (uint32_t)c->h);
            g_aspect[kind] = (float)c->w / (float)c->h;
            free(img);
        }
        if (c)
            SDL_DestroySurface(c);
        if (!g_tex[kind]) {
            g_failed[kind] = 1;
            wr_log("menu: the pad picture %d did not load (%s)", kind, SDL_GetError());
        }
    }
    if (aspect)
        *aspect = g_aspect[kind];
    return g_tex[kind];
}

void gta2_pad_anchor(int kind, int id, float *x, float *y)
{
    if (kind < 0 || kind >= PV_PAD_KINDS)
        kind = PV_PAD_XBOX;
    *x = id >= 0 && id < PV_N ? k_anchor[kind][id][0] : 0.5f;
    *y = id >= 0 && id < PV_N ? k_anchor[kind][id][1] : 0.5f;
}

int gta2_pad_right(int id)
{
    return !(id == PV_LT || id == PV_LB || id == PV_LSTICK || id == PV_L3 || id == PV_DPAD || id == PV_SELECT);
}
