/*
 * GTA 2 Recompiled - the smallest mod with code (docs/mods.md): one line on its page, the three game hooks counted
 * and written to data/gta2.log. Builds as hello.dll (Windows) and libhello.so (Linux):
 *
 *     cc -shared -fPIC -O2 -I../../../src/mods hello.c -o libhello.so          (Linux)
 *     clang -shared -O2 -I../../../src/mods hello.c -o hello.dll               (Windows, llvm-mingw)
 *
 * Copy it with mod.ini to <game folder>/mods/hello/ and switch it ON under RECOMP OPTIONS > MODS > HELLO.
 */
#include "gta2_mod_api.h"

#include <stdio.h>

#ifdef _WIN32
#define EXPORT __declspec(dllexport)
#else
#define EXPORT __attribute__((visibility("default")))
#endif

static const gta2mod_host *H;
static int g_report, g_report_opt;
static unsigned g_objects, g_huds, g_deaths;
static char g_status[48];

static const char *const k_report[] = { "OFF", "EVERY 10 S", "EVERY 60 S" };

/* the HUD is drawn once a frame: count frames there, write the counts now and then */
static void hud_draw(int begin)
{
    if (!begin)
        return;
    g_huds++;
    unsigned every = g_report == 1 ? 300 : g_report == 2 ? 1800 : 0;   /* 30 frames a second */
    if (every && g_huds % every == 0) {
        char line[128];
        snprintf(line, sizeof line, "%u frames: %u sprite objects drawn, %u pedestrians died", g_huds, g_objects,
                 g_deaths);
        H->log(line);
    }
}

static void object_draw(uint32_t s) { if (s) g_objects++; }   /* 0: the draw is over */

static void ped_death(uint32_t ped)
{
    g_deaths++;
    if (g_report) {
        char line[64];
        snprintf(line, sizeof line, "a pedestrian died (0x%08X)", ped);
        H->log(line);
    }
}

static void option_changed(int index, int value)
{
    if (index == g_report_opt)
        g_report = value;
}

static const char *status(void)
{
    snprintf(g_status, sizeof g_status, "RUNNING: %u DEATHS SEEN", g_deaths);
    return g_status;
}

static void shutdown(void) { H->log("goodbye"); }

static const gta2mod_plugin k_plugin = {
    .version = GTA2MOD_API_VERSION,
    .shutdown = shutdown,
    .status = status,
    .option_changed = option_changed,
    .object_draw = object_draw,
    .hud_draw = hud_draw,
    .ped_death = ped_death,
};

EXPORT const gta2mod_plugin *gta2mod_entry(uint32_t version, const gta2mod_host *host)
{
    if (version != GTA2MOD_API_VERSION || !host)
        return NULL;
    H = host;
    static const gta2mod_option report = { "REPORT", "hello_report", 3, k_report, 1, 0 };
    g_report_opt = H->option_add(&report);
    g_report = H->option_get(g_report_opt);
    char line[160];
    snprintf(line, sizeof line, "hello on %s, mod folder %s", H->platform, H->mod_dir);
    H->log(line);
    return &k_plugin;
}
