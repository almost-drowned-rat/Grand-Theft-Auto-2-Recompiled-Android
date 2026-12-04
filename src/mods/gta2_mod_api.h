/*
 * GTA 2 Recompiled - the interface for mods that bring their own code (docs/mods.md).
 *
 * A mod is a folder mods/<folder>/ with a mod.ini and, for code, a plugin: a .dll (Windows) or a .so (Linux)
 * named in mod.ini. The port lists every mod under RECOMP OPTIONS > MODS; a mod's code is loaded only once the
 * player has switched it ON there (from the next start). The plugin exports one C function, GTA2MOD_ENTRY:
 *
 *     const gta2mod_plugin *gta2mod_entry(uint32_t version, const gta2mod_host *host);
 *
 * It is called once at start, before the game's window exists. It returns the mod's table, or NULL to refuse
 * (a version it does not speak, a missing runtime: say why through host->log). Everything in the tables may be
 * NULL where the mod has nothing to do.
 *
 * The game is 32-bit code running in its own memory: a guest address va is at host->guest_base + va, and
 * pointers stored in game memory are 32-bit guest addresses, never host pointers. All calls come on the game's
 * thread. Plain C; no allocation crosses the boundary. GTA2MOD_API_VERSION goes up on any change.
 */
#ifndef GTA2_MOD_API_H
#define GTA2_MOD_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GTA2MOD_API_VERSION 1
#define GTA2MOD_ENTRY "gta2mod_entry"

/* gta2mod_renderer.fx_light kinds */
#define GTA2MOD_FX_FIRE 0          /* flames (a burning person): flickering */
#define GTA2MOD_FX_EMBER 1         /* a glowing ember */

/* A line on the mod's own page under RECOMP OPTIONS > MODS: a list of choices, stored in saves/settings.ini
 * under key. Keys are the mod's own: start them with the mod's folder name or another prefix of its own. */
typedef struct gta2mod_option {
    const char *label;            /* the line's name, upper case (the game's font: A-Z 0-9 and . : - , ' / space) */
    const char *key;
    int count;                    /* number of choices */
    const char *const *choices;   /* their labels, upper case */
    int def;                      /* the default choice */
    int restart;                  /* 1: works from the next start (the menu offers RESTART NOW / LATER) */
} gta2mod_option;

typedef struct gta2mod_host {
    uint32_t version;             /* GTA2MOD_API_VERSION of the port */
    uint8_t *guest_base;          /* host address of guest address 0 */
    const char *platform;         /* "windows", "linux" */
    const char *mod_dir;          /* <root>/mods/<folder>: the mod's own files */
    const char *root_dir;         /* the game folder: data/, game/, saves/, mods/ */
    const char *data_dir;         /* <root>/data: gta2.log; a mod's own log goes here too */
    const char *game_data_dir;    /* <root>/game/data: the game's .gmp / .sty / .gxt */
    void (*log)(const char *line);                    /* one line into data/gta2.log, prefixed with the mod's folder */
    int  (*mem_valid)(uint32_t va, uint32_t size);    /* va .. va+size-1 is mapped, readable game memory */
    /* a call into the game's code: thiscall (ecx = this_ptr) or stdcall / cdecl (this_ptr = 0) with n 32-bit
     * stack arguments; the game's registers are kept. Only from inside a hook (the game's thread). */
    uint32_t (*call_guest)(uint32_t va, uint32_t this_ptr, int n, const uint32_t *args);
    void (*set_input_captured)(int on);               /* 1: the game gets no keys (the mod's own panel is open) */
    int  (*setting_get_int)(const char *key, int def);   /* saves/settings.ini */
    void (*setting_set_int)(const char *key, int value);
    /* during gta2mod_entry only: a line on the mod's page, in the order added. Returns its index (for
     * option_get and option_changed) or -1. The port keeps the pointers: keep the strings alive. */
    int  (*option_add)(const gta2mod_option *opt);
    int  (*option_get)(int index);                    /* the current choice */
    void *sdl_window;             /* SDL_Window *, once the window exists (renderer->start); NULL before */
} gta2mod_host;

/* A mod that draws the game itself (RTX Remix): the port then starts no renderer of its own and hands it every
 * call of the game's renderer (gbh_*) and video (Vid_*) interfaces, with the game's own arguments (guest
 * addresses). One renderer mod at a time: the first one ON (by folder name) wins, the log names the others. */
typedef struct gta2mod_renderer {
    /* the window exists: native = HWND (Windows) or the X11 Window (Linux; 0 under Wayland), w / h its pixels.
     * 1 = this mod draws from now on; 0 = the port's own renderer starts as usual. */
    int  (*start)(void *native_window, int w, int h);
    void (*stop)(void);
    void (*window_resized)(int w, int h);
    /* gbh_*: ret = the guest return address of the call (tells the object draw's world sprites from 2D) */
    void (*gbh_init)(void);
    void (*begin_scene)(void);
    void (*end_scene)(void);                       /* draw and present the frame */
    void (*begin_level)(void);
    void (*end_level)(void);
    void (*set_camera)(float min_x, float min_y, float max_x, float max_y);
    void (*set_window)(float l, float t, float r, float b);
    void (*draw_quad)(uint32_t flags, uint32_t tex, uint32_t verts, uint32_t shade, uint32_t ret);
    void (*draw_tile)(uint32_t flags, uint32_t tex, uint32_t verts, uint32_t shade);
    void (*draw_triangle)(uint32_t flags, uint32_t tex, uint32_t verts, uint32_t shade);
    void (*draw_flat_rect)(uint32_t verts, uint32_t argb);
    void (*draw_line)(int x1, int y1, int x2, int y2, uint32_t colour);
    void (*register_palette)(int index, uint32_t pal);
    void (*free_palette)(int index);
    void (*free_texture)(uint32_t tex);            /* before the port frees the record */
    void (*unlock_texture)(uint32_t tex);
    void (*reset_lights)(void);
    void (*add_light)(uint32_t light);
    void (*set_ambient)(float ambient);
    void (*init_image_table)(int count);
    void (*free_image_table)(void);
    int  (*load_image)(uint32_t tga);              /* the index gbh_LoadImage returns */
    int  (*blit_image)(int image, int sx1, int sy1, int sx2, int sy2, int dx, int dy);
    /* Vid_* */
    void (*set_mode)(int w, int h);                /* the game's screen size (its own pixels) */
    void (*screen_clear)(void);                    /* Vid_ClearScreen */
    void (*flip)(void);                            /* Vid_FlipBuffers */
    void (*movie_frame)(const void *bgrx, int w, int h, int pitch);   /* a movie frame, shown at once */
    /* the port's own 2D (menus, minimap, texts) in the game's screen pixels; rgba: R in the low byte */
    void  (*port_rect)(float x, float y, float w, float h, uint32_t rgba);
    void *(*port_atlas_create)(const uint32_t *rgba, uint32_t w, uint32_t h);
    void  (*port_atlas_quad)(void *atlas, float x, float y, float w, float h, float u0, float v0, float u1,
                             float v1, uint32_t rgba, int additive);
    void  (*port_image)(const uint32_t *rgba, uint32_t iw, uint32_t ih, float x, float y, float w, float h);
    void  (*port_atlas_free)(void *atlas);         /* one from port_atlas_create (the minimap of the last level) */
    /* the port's own world effects (ENHANCEMENTS: GORE, ENHANCED LIGHTING), in map coordinates (blocks: x east,
     * y south, z up), for this frame only; rgba: R in the low byte */
    void (*fx_light)(float x, float y, float z, float r, float g, float b, float radius, int kind); /* kind: FX_* */
    void (*fx_ground_strip)(float ax, float ay, float az, float bx, float by, float bz, float width, float v0,
                            float v1, int stage, uint32_t rgba);   /* a bloody tyre track: skid sprite 1067+stage */
    void (*fx_puff)(float x, float y, float z, float size, float rot, uint32_t rgba);   /* smoke, alpha blended */
    void (*fx_streak)(float ax, float ay, float az, float bx, float by, float bz, float width, uint32_t rgba); /* added */
    /* F12: the frame as the player sees it to a .png at path; 1 = written */
    int (*screenshot)(const char *path);
    int max_fps;                  /* the FRAME RATE it draws at most (RTX Remix: 30); 0 = any */
} gta2mod_renderer;

typedef struct gta2mod_plugin {
    uint32_t version;             /* GTA2MOD_API_VERSION the mod was built with */
    void (*shutdown)(void);       /* the game ends */
    const char *(*status)(void);  /* a short line for the mod's page (upper case), or NULL */
    void (*option_changed)(int index, int value);   /* a line of the mod's page changed (not restart ones) */
    /* hooks in the game's own code, every mod ON gets them */
    void (*object_draw)(uint32_t sprite_object);    /* a sprite object is about to be drawn (0x004BE060); 0 after */
    void (*hud_draw)(int begin);                    /* the HUD is drawn (0x004CA440): 1 before, 0 after */
    void (*ped_death)(uint32_t ped);                /* a pedestrian dies (0x004411B0, before the game's handler) */
    const gta2mod_renderer *renderer;               /* NULL: the mod does not draw the game */
} gta2mod_plugin;

typedef const gta2mod_plugin *(*gta2mod_entry_fn)(uint32_t version, const gta2mod_host *host);

#ifdef __cplusplus
}
#endif

#endif
