/*
 * GTA 2 Recompiled - the mod loader (maintainer 2026-11-28 / 2026-12-03, issue #1; docs/mods.md).
 *
 * Every folder in <root>/mods is one mod (winrecomp's wr_path_add_mod_dirs reads its files before the game's own;
 * "_" or "." at the start of the name = off). A mod.ini in it gives the mod a line under RECOMP OPTIONS > MODS:
 *
 *     name = RTX REMIX
 *     version = 1.0.0
 *     author = ...
 *     description = one or more lines (description2 = ..., description3 = ...)
 *     plugin.windows = gta2_rtx_remix.dll
 *     plugin.linux = libgta2_example.so
 *
 * A mod with a plugin for this system brings code: it is loaded only when the player has switched it ON on its
 * page (settings.ini mod_<folder> = 1; off by default), from the next start. The plugin's entry gets the host
 * table (gta2_mod_api.h) and returns its own; a refusal or a version it does not speak only costs a log line.
 * Mods without a plugin are data only and need no switch here (their files are read anyway).
 */
#include "gta2_mods.h"
#include "wr.h"
#include "platform/wr_platform.h"

#include <SDL3/SDL.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#define MOD_PLATFORM "windows"
#elif defined(__ANDROID__)
#define MOD_PLATFORM "android"
#else
#define MOD_PLATFORM "linux"
#endif

#define MAX_MODS 64
#define MAX_OPTS 32
#define MAX_DESC 4

typedef struct mod_opt {
    gta2mod_option def;
    int value, at_start;
} mod_opt;

typedef struct mod {
    char folder[128];
    char name[48], version[24], author[48];
    char desc[MAX_DESC][48];
    char plugin[128];             /* this system's plugin file, "" = none */
    int other_system;             /* a plugin for another system only (RTX Remix: Windows) */
    char dir[1100], key[160];     /* <root>/mods/<folder>, settings key mod_<folder> */
    int on_at_start;
    SDL_SharedObject *so;
    const gta2mod_plugin *p;
    char status[48];
    gta2mod_host host;
    mod_opt opts[MAX_OPTS];
    int nopts;
} mod;

static mod g_mods[MAX_MODS];
static int g_nmods;
static mod *g_entering;           /* the mod whose entry runs (option_add) */
static mod *g_rmod;               /* the renderer mod that took the window */
const gta2mod_renderer *g_mod_r;
static char g_root[1100], g_data[1100], g_gamedata[1100];

/* ---- host side --------------------------------------------------------------------------------------------- */

#define MAX_CODE_MODS 8   /* mods with code at once (one set of host functions each, below) */
static mod *g_slot[MAX_CODE_MODS];

#define HOST_FN(n) \
    static void n##_log(const char *line) { wr_log("mod %s: %s", g_slot[n]->folder, line ? line : ""); } \
    static int n##_opt_add(const gta2mod_option *o) { return opt_add(g_slot[n], o); } \
    static int n##_opt_get(int i) { return i >= 0 && i < g_slot[n]->nopts ? g_slot[n]->opts[i].value : 0; }

static int opt_add(mod *m, const gta2mod_option *o)
{
    if (m != g_entering || !o || !o->label || !o->key || o->count < 1 || !o->choices || m->nopts >= MAX_OPTS) {
        wr_log("mod %s: option_add refused (%s)", m->folder, o && o->label ? o->label : "no option");
        return -1;
    }
    mod_opt *t = &m->opts[m->nopts];
    t->def = *o;
    int d = o->def >= 0 && o->def < o->count ? o->def : 0;
    int v = wr_settings_get_int(o->key, d);
    t->value = t->at_start = v >= 0 && v < o->count ? v : d;
    return m->nopts++;
}

/* one log / option function set per mod slot: the mod gets plain C function pointers without a context */
#define HOST_FNS8(a) HOST_FN(a) HOST_FN(a##1) HOST_FN(a##2) HOST_FN(a##3) HOST_FN(a##4) HOST_FN(a##5) HOST_FN(a##6) \
    HOST_FN(a##7)
enum { s0, s01, s02, s03, s04, s05, s06, s07 };
HOST_FNS8(s0)
static void (*const k_log[MAX_CODE_MODS])(const char *) = { s0_log, s01_log, s02_log, s03_log, s04_log, s05_log,
                                                            s06_log, s07_log };
static int (*const k_opt_add[MAX_CODE_MODS])(const gta2mod_option *) = { s0_opt_add, s01_opt_add, s02_opt_add,
    s03_opt_add, s04_opt_add, s05_opt_add, s06_opt_add, s07_opt_add };
static int (*const k_opt_get[MAX_CODE_MODS])(int) = { s0_opt_get, s01_opt_get, s02_opt_get, s03_opt_get, s04_opt_get,
                                                      s05_opt_get, s06_opt_get, s07_opt_get };

/* A mod walks the game's lists and follows what it finds. wr_mem_valid answers for whole fixed ranges, and the heap
 * arena is one of them though it is committed only as it grows (60plus, 2026-11-27: a stray 0x0F000000 passed it
 * and faulted). So below the VirtualAlloc area the host pages are asked too. */
static int host_mem_valid(uint32_t va, uint32_t size)
{
    if (!wr_mem_valid(va, size))
        return 0;
    if (va >= WR_VMEM_LO)
        return 1;
#ifdef _WIN32
    static const uint8_t *ok_lo, *ok_hi;
    const uint8_t *p = (const uint8_t *)wr_ptr(va), *end = p + (size ? size : 1);
    if (p >= ok_lo && end <= ok_hi)
        return 1;
    while (p < end) {
        MEMORY_BASIC_INFORMATION mbi;
        if (!VirtualQuery(p, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT ||
            (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) || !mbi.Protect)
            return 0;
        ok_lo = (const uint8_t *)mbi.BaseAddress;
        ok_hi = ok_lo + mbi.RegionSize;
        p = ok_hi;
    }
#endif
    return 1;
}

/* a call into the game from inside a hook: the game's registers kept */
static uint32_t host_call_guest(uint32_t va, uint32_t this_ptr, int n, const uint32_t *args)
{
    X86Ctx *ctx = g_wr_main_ctx;
    if (!ctx)
        return 0;
    uint32_t r[7] = { ctx->r_eax, ctx->r_ecx, ctx->r_edx, ctx->r_ebx, ctx->r_esi, ctx->r_edi, ctx->r_ebp };
    if (this_ptr)
        ctx->r_ecx = this_ptr;
    uint32_t ret = wr_call_guest(ctx, va, n, args);
    ctx->r_eax = r[0]; ctx->r_ecx = r[1]; ctx->r_edx = r[2]; ctx->r_ebx = r[3];
    ctx->r_esi = r[4]; ctx->r_edi = r[5]; ctx->r_ebp = r[6];
    return ret;
}

static void host_input_captured(int on) { g_wr_input_captured = on; }
static int host_get_int(const char *key, int def) { return key ? wr_settings_get_int(key, def) : def; }
static void host_set_int(const char *key, int value) { if (key) wr_settings_set_int(key, value); }

/* ---- mod.ini ----------------------------------------------------------------------------------------------- */

static void trim(char *s)
{
    size_t n = strlen(s);
    while (n && isspace((unsigned char)s[n - 1]))
        s[--n] = 0;
    size_t k = 0;
    while (s[k] && isspace((unsigned char)s[k]))
        k++;
    memmove(s, s + k, n - k + 1);
}

/* the game's font: upper case letters, digits and a few marks; the rest becomes a space */
static void menu_text(char *dst, size_t cap, const char *src)
{
    size_t k = 0;
    for (; *src && k + 1 < cap; src++) {
        unsigned char c = (unsigned char)*src;
        char o = c < 0x80 && (isalnum(c) || strchr(".:-,'/!?()+", c)) ? (char)toupper(c) : ' ';
        if (o == ' ' && (!k || dst[k - 1] == ' '))
            continue;
        dst[k++] = o;
    }
    while (k && dst[k - 1] == ' ')
        k--;
    dst[k] = 0;
}

static int read_ini(mod *m, const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f)
        return 0;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        char *eq = strchr(line, '=');
        if (line[0] == '#' || line[0] == ';' || line[0] == '[' || !eq)
            continue;
        *eq = 0;
        char *k = line, *v = eq + 1;
        trim(k);
        trim(v);
        for (char *p = k; *p; p++)
            *p = (char)tolower((unsigned char)*p);
        if (!strcmp(k, "name"))
            menu_text(m->name, sizeof m->name, v);
        else if (!strcmp(k, "version"))
            menu_text(m->version, sizeof m->version, v);
        else if (!strcmp(k, "author"))
            menu_text(m->author, sizeof m->author, v);
        else if (!strncmp(k, "description", 11)) {
            int i = k[11] ? atoi(k + 11) - 1 : 0;
            if (i >= 0 && i < MAX_DESC)
                menu_text(m->desc[i], sizeof m->desc[i], v);
        } else if (!strcmp(k, "plugin." MOD_PLATFORM))
            snprintf(m->plugin, sizeof m->plugin, "%s", v);
        else if (!strncmp(k, "plugin.", 7) && *v)
            m->other_system = 1;
    }
    fclose(f);
    if (!m->name[0])
        menu_text(m->name, sizeof m->name, m->folder);
    return 1;
}

/* ---- loading ----------------------------------------------------------------------------------------------- */

static void load_plugin(mod *m, int slot)
{
    if (strchr(m->plugin, '/') || strchr(m->plugin, '\\') || strstr(m->plugin, "..")) {
        snprintf(m->status, sizeof m->status, "BAD PLUGIN NAME");
        wr_log("mod %s: plugin %s must be a file in the mod's folder", m->folder, m->plugin);
        return;
    }
    char path[1300];
    snprintf(path, sizeof path, "%s/%s", m->dir, m->plugin);
#ifdef _WIN32
    /* its own folder first for what the plugin needs beside it (a runtime DLL) */
    for (char *p = path; *p; p++)
        if (*p == '/')
            *p = '\\';
    HMODULE h = LoadLibraryExA(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    m->so = (SDL_SharedObject *)h;
    gta2mod_entry_fn entry = h ? (gta2mod_entry_fn)(void *)GetProcAddress(h, GTA2MOD_ENTRY) : NULL;
    if (!h)
        wr_log("mod %s: cannot load %s (error %lu)", m->folder, path, (unsigned long)GetLastError());
#else
    m->so = SDL_LoadObject(path);
    gta2mod_entry_fn entry = m->so ? (gta2mod_entry_fn)SDL_LoadFunction(m->so, GTA2MOD_ENTRY) : NULL;
    if (!m->so)
        wr_log("mod %s: cannot load %s (%s)", m->folder, path, SDL_GetError());
#endif
    if (!m->so) {
        snprintf(m->status, sizeof m->status, "COULD NOT LOAD: SEE GTA2.LOG");
        return;
    }
    if (!entry) {
        snprintf(m->status, sizeof m->status, "NOT A GTA 2 MOD PLUGIN");
        wr_log("mod %s: %s has no %s", m->folder, m->plugin, GTA2MOD_ENTRY);
        return;
    }
    g_slot[slot] = m;
    gta2mod_host *h2 = &m->host;
    h2->version = GTA2MOD_API_VERSION;
    h2->guest_base = (uint8_t *)wr_ptr(0);
    h2->platform = MOD_PLATFORM;
    h2->mod_dir = m->dir;
    h2->root_dir = g_root;
    h2->data_dir = g_data;
    h2->game_data_dir = g_gamedata;
    h2->log = k_log[slot];
    h2->mem_valid = host_mem_valid;
    h2->call_guest = host_call_guest;
    h2->set_input_captured = host_input_captured;
    h2->setting_get_int = host_get_int;
    h2->setting_set_int = host_set_int;
    h2->option_add = k_opt_add[slot];
    h2->option_get = k_opt_get[slot];
    g_entering = m;
    const gta2mod_plugin *p = entry(GTA2MOD_API_VERSION, h2);
    g_entering = NULL;
    if (!p) {
        snprintf(m->status, sizeof m->status, "REFUSED TO START: SEE GTA2.LOG");
        wr_log("mod %s: the plugin refused to start", m->folder);
        m->nopts = 0;
        return;
    }
    m->p = p;
    snprintf(m->status, sizeof m->status, "RUNNING");
    wr_log("mod %s: %s %s up (plugin %s, API %u)%s", m->folder, m->name, m->version, m->plugin, p->version,
           p->renderer ? ", draws the game" : "");
}

static int cmp_folder(const void *a, const void *b)
{
    return SDL_strcasecmp(((const mod *)a)->folder, ((const mod *)b)->folder);
}

static SDL_EnumerationResult SDLCALL add_one(void *ud, const char *dirname, const char *fname)
{
    (void)ud;
    if (g_nmods >= MAX_MODS || fname[0] == '.' || fname[0] == '_' || !SDL_strcasecmp(fname, "textures"))
        return SDL_ENUM_CONTINUE;
    mod *m = &g_mods[g_nmods];
    memset(m, 0, sizeof *m);
    snprintf(m->folder, sizeof m->folder, "%s", fname);
    snprintf(m->dir, sizeof m->dir, "%s%s", dirname, fname);
    size_t n = strlen(m->dir);
    if (n && (m->dir[n - 1] == '/' || m->dir[n - 1] == '\\'))
        m->dir[n - 1] = 0;
    char ini[1200];
    snprintf(ini, sizeof ini, "%s/mod.ini", m->dir);
    if (read_ini(m, ini))
        g_nmods++;
    return SDL_ENUM_CONTINUE;
}

void gta2_mods_init(void)
{
    snprintf(g_root, sizeof g_root, "%s", g_wr_paths.root);
    snprintf(g_data, sizeof g_data, "%s", g_wr_paths.data);
    snprintf(g_gamedata, sizeof g_gamedata, "%s/data", g_wr_paths.game);
    char dir[1100];
    snprintf(dir, sizeof dir, "%s/mods", g_wr_paths.root);
    SDL_EnumerateDirectory(dir, add_one, NULL);
    qsort(g_mods, (size_t)g_nmods, sizeof g_mods[0], cmp_folder);
    int slots = 0, renderer = 0;
    for (int i = 0; i < g_nmods; i++) {
        mod *m = &g_mods[i];
        snprintf(m->key, sizeof m->key, "mod_%s", m->folder);
        m->on_at_start = wr_settings_get_int(m->key, 0) != 0;
        if (!m->plugin[0]) {
            snprintf(m->status, sizeof m->status, "%s",
                     m->other_system ? "NOT AVAILABLE ON THIS SYSTEM" : "DATA ONLY: ALWAYS ON");
            continue;
        }
        if (!m->on_at_start) {
            snprintf(m->status, sizeof m->status, "OFF");
            continue;
        }
        if (slots >= MAX_CODE_MODS) {
            snprintf(m->status, sizeof m->status, "TOO MANY MODS WITH CODE");
            wr_log("mod %s: not loaded, at most %d mods with code", m->folder, MAX_CODE_MODS);
            continue;
        }
        load_plugin(m, slots++);
        if (m->p && m->p->renderer && renderer++) {
            snprintf(m->status, sizeof m->status, "ANOTHER MOD DRAWS THE GAME");
            wr_log("mod %s: draws the game too - only the first by folder name does", m->folder);
        }
    }
    wr_log("mods: %d with a mod.ini, %d with code running", g_nmods, slots);
}

void gta2_mods_shutdown(void)
{
    if (g_rmod && g_mod_r && g_mod_r->stop)
        g_mod_r->stop();
    g_mod_r = NULL;
    g_rmod = NULL;
    for (int i = 0; i < g_nmods; i++)
        if (g_mods[i].p && g_mods[i].p->shutdown) {
            g_mods[i].p->shutdown();
            g_mods[i].p = NULL;
        }
}

static void *native_window(SDL_Window *win)
{
    SDL_PropertiesID pr = SDL_GetWindowProperties(win);
#ifdef _WIN32
    return SDL_GetPointerProperty(pr, SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
#else
    return (void *)(uintptr_t)SDL_GetNumberProperty(pr, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
#endif
}

int gta2_mods_renderer_start(void)
{
    static int tried;
    if (g_mod_r || tried)
        return g_mod_r != NULL;
    tried = 1;
    SDL_Window *win = wr_main_window();
    for (int i = 0; i < g_nmods; i++) {
        mod *m = &g_mods[i];
        if (!m->p || !m->p->renderer)
            continue;
        if (!win) {
            wr_log("mod %s: no window yet, the port's renderer draws", m->folder);
            return 0;
        }
        m->host.sdl_window = win;
        int w = 0, h = 0;
        SDL_GetWindowSizeInPixels(win, &w, &h);
        if (!m->p->renderer->start || !m->p->renderer->start(native_window(win), w, h)) {
            snprintf(m->status, sizeof m->status, "COULD NOT DRAW: SEE GTA2.LOG");
            wr_log("mod %s: its renderer did not start, the port's renderer draws", m->folder);
            return 0;
        }
        g_rmod = m;
        g_mod_r = m->p->renderer;
        wr_log("mod %s: draws the game (the port's renderer stays off)", m->folder);
        return 1;
    }
    return 0;
}

int gta2_mods_max_fps(void) { return g_mod_r ? g_mod_r->max_fps : 0; }

/* ---- hooks ------------------------------------------------------------------------------------------------- */

static int g_any_hooks = -1;
int gta2_mods_any_hooks(void)
{
    if (g_any_hooks < 0) {
        g_any_hooks = 0;
        for (int i = 0; i < g_nmods; i++)
            if (g_mods[i].p && (g_mods[i].p->object_draw || g_mods[i].p->hud_draw || g_mods[i].p->ped_death))
                g_any_hooks = 1;
    }
    return g_any_hooks;
}

void gta2_mods_object_draw(uint32_t s)
{
    for (int i = 0; i < g_nmods; i++)
        if (g_mods[i].p && g_mods[i].p->object_draw)
            g_mods[i].p->object_draw(s);
}

void gta2_mods_hud_draw(int begin)
{
    for (int i = 0; i < g_nmods; i++)
        if (g_mods[i].p && g_mods[i].p->hud_draw)
            g_mods[i].p->hud_draw(begin);
}

void gta2_mods_ped_death(uint32_t ped)
{
    for (int i = 0; i < g_nmods; i++)
        if (g_mods[i].p && g_mods[i].p->ped_death)
            g_mods[i].p->ped_death(ped);
}

/* ---- the MODS page ----------------------------------------------------------------------------------------- */

int gta2_mods_count(void) { return g_nmods; }
const char *gta2_mods_name(int m) { return m >= 0 && m < g_nmods ? g_mods[m].name : ""; }

const char *gta2_mods_info(int m, int line)
{
    static char b[64];
    if (m < 0 || m >= g_nmods)
        return NULL;
    const mod *d = &g_mods[m];
    int k = 0;
    if (d->version[0] && line == k++) {
        snprintf(b, sizeof b, "VERSION %s", d->version);
        return b;
    }
    if (d->author[0] && line == k++) {
        snprintf(b, sizeof b, "BY %s", d->author);
        return b;
    }
    for (int i = 0; i < MAX_DESC; i++)
        if (d->desc[i][0] && line == k++)
            return d->desc[i];
    return NULL;
}

int gta2_mods_has_code(int m) { return m >= 0 && m < g_nmods && g_mods[m].plugin[0]; }
int gta2_mods_on(int m) { return m >= 0 && m < g_nmods && wr_settings_get_int(g_mods[m].key, 0) != 0; }
void gta2_mods_set_on(int m, int on) { if (m >= 0 && m < g_nmods) wr_settings_set_int(g_mods[m].key, on ? 1 : 0); }
int gta2_mods_on_at_start(int m) { return m >= 0 && m < g_nmods && g_mods[m].on_at_start; }

const char *gta2_mods_status(int m)
{
    static char b[64];
    if (m < 0 || m >= g_nmods)
        return "";
    const mod *d = &g_mods[m];
    if (d->plugin[0] && gta2_mods_on(m) != d->on_at_start)
        return gta2_mods_on(m) ? "STARTS AT THE NEXT START" : "OFF FROM THE NEXT START";
    if (d->p && d->p->status) {
        const char *s = d->p->status();
        if (s && *s) {
            menu_text(b, sizeof b, s);
            return b;
        }
    }
    return d->status;
}

int gta2_mods_restart_pending(void)
{
    for (int i = 0; i < g_nmods; i++) {
        if (g_mods[i].plugin[0] && gta2_mods_on(i) != g_mods[i].on_at_start)
            return 1;
        for (int o = 0; o < g_mods[i].nopts; o++)
            if (g_mods[i].opts[o].def.restart && g_mods[i].opts[o].value != g_mods[i].opts[o].at_start)
                return 1;
    }
    return 0;
}

int gta2_mods_opt_count(int m) { return m >= 0 && m < g_nmods ? g_mods[m].nopts : 0; }

const char *gta2_mods_opt_label(int m, int o)
{
    static char b[48];
    if (o < 0 || o >= gta2_mods_opt_count(m))
        return "";
    menu_text(b, sizeof b, g_mods[m].opts[o].def.label);
    return b;
}

const char *gta2_mods_opt_choice(int m, int o)
{
    static char b[48];
    if (o < 0 || o >= gta2_mods_opt_count(m))
        return "";
    const mod_opt *t = &g_mods[m].opts[o];
    const char *c = t->def.choices[t->value];
    menu_text(b, sizeof b, c ? c : "");
    return b;
}

static void opt_set(int m, int o, int v)
{
    mod *d = &g_mods[m];
    mod_opt *t = &d->opts[o];
    if (v == t->value)
        return;
    t->value = v;
    wr_settings_set_int(t->def.key, v);
    if (!t->def.restart && d->p && d->p->option_changed)
        d->p->option_changed(o, v);
}

void gta2_mods_opt_step(int m, int o, int d)
{
    if (o < 0 || o >= gta2_mods_opt_count(m))
        return;
    int n = g_mods[m].opts[o].def.count;
    opt_set(m, o, (g_mods[m].opts[o].value + d + n) % n);
}

void gta2_mods_opt_default(int m, int o)
{
    if (o < 0 || o >= gta2_mods_opt_count(m))
        return;
    const gta2mod_option *def = &g_mods[m].opts[o].def;
    opt_set(m, o, def->def >= 0 && def->def < def->count ? def->def : 0);
}
