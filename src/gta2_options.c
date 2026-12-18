/*
 * GTA 2 Recompiled - RECOMP OPTIONS as data (see gta2_options.h).
 */
#include "gta2_options.h"
#include "wr.h"
#include "vk/wr_vk.h"
#include "platform/wr_platform.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void wr_reg_set_dword(const char *key, const char *name, uint32_t value);
void wr_miles_set_half_stereo_rate(int on);
void gfx_apply_window(void);
void gfx_apply_vsync(int on);

#define REG_SCREEN "HKEY_LOCAL_MACHINE\\SOFTWARE\\DMA Design Ltd\\GTA2\\Screen"

typedef struct {
    const char *label;
    const char *key;               /* settings.ini key (NULL: special) */
    int n;
    const char *const *values;     /* stored values */
    const char *const *labels;     /* shown */
    int def;
    void (*apply)(int c);
} optdef;

static const char *const v_display[] = { "windowed", "borderless", "fullscreen" };
static const char *const l_display[] = { "WINDOWED", "BORDERLESS", "FULLSCREEN" };
static const char *const v_lighting[] = { "original", "enhanced" };
static const char *const l_lighting[] = { "ORIGINAL", "ENHANCED" };
static const char *const v_res[] = { "native", "480", "720", "1080", "1440", "2160" };
static const char *const l_res[] = { "NATIVE", "480P", "720P", "1080P", "1440P", "2160P" };
static const char *const v_aspect[] = { "4:3", "16:9", "16:10", "21:9", "AUTO" };
#if defined(__ANDROID__)
#define ASPECT_DEF 4   /* AUTO: phones are 18:9 .. 21:9 (GTA 2 Android issue #5) */
#else
#define ASPECT_DEF 0
#endif
/* the controller layout a new player starts on: MODERN, on Android MODERN 2 (maintainer 2026-12-05) */
#ifdef __ANDROID__
#define SCHEME_DEF SCHEME_MODERN2
#else
#define SCHEME_DEF SCHEME_MODERN
#endif
static const char *const v_filter[] = { "original", "nearest", "bilinear" };
static const char *const l_filter[] = { "ORIGINAL", "NEAREST", "BILINEAR" };
/* the logic stays at 30 ticks; 60 / 120 draw interpolated frames in between (maintainer 2026-11-26) */
static const char *const v_rate[] = { "30", "60", "120" };
static const char *const l_rate[] = { "30", "60 INTERPOLATED", "120 INTERPOLATED" };
/* modern = keyboard only (the pad layout); custom = the keyboard's CUSTOM MAPPING by situation (maintainer 2026-11-27) */
static const char *const v_kscheme[] = { "classic", "modern", "mouse", "custom" };
static const char *const l_kscheme[] = { "CLASSIC", "MODERN", "KEYBOARD + MOUSE", "CUSTOM" };
static const char *const v_scheme[] = { "classic", "modern", "modern2", "custom" };   /* PR #7's ANALOGUE: the switches below */
static const char *const l_scheme[] = { "CLASSIC", "MODERN", "MODERN 2", "CUSTOM" };
static const char *const v_movement[] = { "classic", "modern" };   /* CUSTOM's MOVEMENT (labels: l_scheme's first two) */
/* ANALOGUE SETTINGS (the page under CONTROLS): the car steering of the ANALOGUE scheme (gta2_feel.c turns the index into the number) */
static const char *const v_spreset[] = { "smooth", "snappy", "heavy", "custom" };
static const char *const l_spreset[] = { "SMOOTH", "SNAPPY", "HEAVY", "CUSTOM" };
static const char *const v_sdead[] = { "0.04", "0.06", "0.08", "0.10", "0.12", "0.14", "0.16", "0.20" };
static const char *const v_scurve[] = { "1.0", "1.2", "1.4", "1.6", "1.8", "2.0", "2.4", "3.0" };
static const char *const v_shold[] = { "1", "2", "3", "4" };
static const char *const v_pdead[] = { "0", "5", "10", "15", "20" };
static const char *const l_pdead[] = { "0%", "5%", "10%", "15%", "20%" };
static const char *const v_pfull[] = { "70", "75", "80", "85", "90", "95", "100" };
static const char *const l_pfull[] = { "70%", "75%", "80%", "85%", "90%", "95%", "100%" };
static const char *const v_wpreset[] = { "smooth", "snappy", "heavy" };
static const char *const l_wpreset[] = { "SMOOTH", "SNAPPY", "HEAVY" };
static const char *const v_wdead[] = { "0.10", "0.14", "0.18", "0.22", "0.26", "0.30" };
static const char *const v_spreset2[] = { "1", "2" };   /* SPRINT > PRESET */
static const char *const l_spreset2[] = { "PRESET 1", "PRESET 2" };
static const char *const v_factor[] = { "1", "2", "3", "4" };
static const char *const l_factor[] = { "1X", "2X", "3X", "4X" };
static const char *const v_onoff[] = { "0", "1" };
static const char *const l_onoff[] = { "OFF", "ON" };
/* GORE's chances in 5 % steps (maintainer 2026-12-03); the values of before (0 / 25 / 50 / 75 / 100) stay valid */
static const char *const v_chance[] = { "0", "5", "10", "15", "20", "25", "30", "35", "40", "45", "50", "55", "60", "65",
                                        "70", "75", "80", "85", "90", "95", "100" };
static const char *const l_chance[] = { "OFF", "5%", "10%", "15%", "20%", "25%", "30%", "35%", "40%", "45%", "50%",
                                        "55%", "60%", "65%", "70%", "75%", "80%", "85%", "90%", "95%", "ALWAYS" };
static const char *const v_tlen[] = { "random", "short", "medium", "long" };
static const char *const l_tlen[] = { "RANDOM", "SHORT", "MEDIUM", "LONG" };
static const char *const v_size[] = { "small", "medium", "large" };
static const char *const l_size[] = { "SMALL", "MEDIUM", "LARGE" };
static const char *const v_zoom[] = { "near", "medium", "far" };
static const char *const l_zoom[] = { "NEAR", "MEDIUM", "FAR" };
/* MINIMAP POSITION X / Y in 2.5 % steps (maintainer 2026-11-27); the 5 % values of before stay valid */
static const char *const v_pct[] = {
    "0", "2.5", "5", "7.5", "10", "12.5", "15", "17.5", "20", "22.5", "25", "27.5", "30", "32.5",
    "35", "37.5", "40", "42.5", "45", "47.5", "50", "52.5", "55", "57.5", "60", "62.5", "65", "67.5",
    "70", "72.5", "75", "77.5", "80", "82.5", "85", "87.5", "90", "92.5", "95", "97.5", "100" };
static const char *const l_pct[] = {
    "0%", "2.5%", "5%", "7.5%", "10%", "12.5%", "15%", "17.5%", "20%", "22.5%", "25%", "27.5%", "30%", "32.5%",
    "35%", "37.5%", "40%", "42.5%", "45%", "47.5%", "50%", "52.5%", "55%", "57.5%", "60%", "62.5%", "65%", "67.5%",
    "70%", "72.5%", "75%", "77.5%", "80%", "82.5%", "85%", "87.5%", "90%", "92.5%", "95%", "97.5%", "100%" };
static const char *const v_arrows[] = { "0", "1", "near", "map", "both" };
/* 0.6X / 0.8X closer (issue #13): MANUAL CAMERA's fixed height makes 1.0X higher than the game's own view; 0.6X
 * is about the original on foot. Index CAM_DIST_1X = 1.0X (gta2_options.h). */
static const char *const v_camdist[] = { "0.6", "0.8", "1", "1.25", "1.5", "1.75", "2" };
static const char *const l_camdist[] = { "0.6X", "0.8X", "1.0X", "1.25X", "1.5X", "1.75X", "2.0X" };
/* DISTANCE AT SPEED (issue #18): index c > 0 = the same factor as v_camdist[c] */
/* ZOOM SPEED (maintainer 2026-12-05): the camera's zoom glide this many times as fast */
static const char *const v_zoomspd[] = { "0.25", "0.5", "0.75", "1", "1.5", "2", "3", "4", "5" };
static const char *const l_zoomspd[] = { "0.25X", "0.5X", "0.75X", "1.0X", "1.5X", "2.0X", "3.0X", "4.0X", "5.0X" };
/* CAR CAMERA (issues #25, #30): the game's own lead / the car in the middle / our lead by speed */
static const char *const v_carcam[] = { "original", "centred", "lookahead" };
static const char *const l_carcam[] = { "ORIGINAL", "CENTRED", "LOOK-AHEAD" };
static const char *const v_lookahead[] = { "short", "medium", "far" };
static const char *const l_lookahead[] = { "SHORT", "MEDIUM", "FAR" };
/* FOOTPRINTS (maintainer 2026-12-18: one line, who prints) */
static const char *const v_feet[] = { "off", "player", "npc", "all" };
static const char *const l_feet[] = { "OFF", "PLAYER", "NPC", "ALL" };
static const char *const v_cloud[] = { "off", "original", "mushroom", "plume", "random" };
static const char *const l_cloud[] = { "OFF", "ORIGINAL", "MUSHROOM", "PLUME", "RANDOM" };
/* MAP STYLE (maintainer 2026-12-18): the old map with its legend, or the whole screen with zoom and a panel */
/* MENU STYLE (maintainer 2026-12-18): the pause menu as before, or a panel at the left over the dimmed game */
static const char *const v_menust[] = { "original", "modern" };
static const char *const l_menust[] = { "CLASSIC", "MODERN" };   /* (maintainer 2026-12-18: MODERN; the release notes name its inspiration) */
static const char *const v_mapst[] = { "classic", "fullscreen" };
static const char *const l_mapst[] = { "CLASSIC", "FULL SCREEN" };
static const char *const v_debris[] = { "off", "few", "many" };
static const char *const l_debris[] = { "OFF", "FEW", "MANY" };
/* BUTTON STYLE (maintainer 2026-12-18): the symbols of the pad the player prefers, or AUTO by the pad plugged in */
static const char *const v_btnstyle[] = { "auto", "xbox", "playstation", "nintendo" };
static const char *const l_btnstyle[] = { "AUTO", "XBOX", "PLAYSTATION", "NINTENDO" };
static const char *const v_radiostyle[] = { "knob", "list" };
static const char *const l_radiostyle[] = { "TUNE KNOB", "LIST" };
static const char *const v_camspeed[] = { "off", "0.8", "1", "1.25", "1.5", "1.75", "2" };
static const char *const l_camspeed[] = { "OFF", "0.8X", "1.0X", "1.25X", "1.5X", "1.75X", "2.0X" };
static const char *const v_pback[] = { "dark", "clear", "blurred" };   /* BORDER dropped (maintainer 2026-12-03) */
static const char *const l_pback[] = { "DARK", "CLEAR", "BLURRED" };
/* WIDE (maintainer 2026-12-18): a wide rectangle with rounded corners */
static const char *const v_shape[] = { "square", "round", "wide" };
static const char *const l_shape[] = { "SQUARE", "ROUND", "WIDE" };
static const char *const v_aplace[] = { "rim", "distance" };
static const char *const l_aplace[] = { "RIM", "BY DISTANCE" };
/* LEVEL EXIT ARROW / GANG ARROWS (issue #24) */
static const char *const v_wmode[] = { "always", "random", "by_time" };
static const char *const l_wmode[] = { "ALWAYS", "RANDOM", "BY TIME OF DAY" };
static const char *const v_fog[] = { "light", "medium", "thick" };
static const char *const l_fog[] = { "LIGHT", "MEDIUM", "THICK" };
static const char *const v_wkind[] = { "clear", "fog" };
static const char *const l_wkind[] = { "CLEAR", "FOG" };
static const char *const v_exitarrow[] = { "player", "minimap", "both", "off" };
static const char *const l_exitarrow[] = { "AT PLAYER", "ON MINIMAP", "BOTH", "OFF" };
static const char *const v_galpha[] = { "100", "95", "90", "85", "80", "75", "70", "65", "60", "55", "50", "45", "40", "35", "30", "25", "20", "15", "10", "5", "0" };
/* shown as the TRANSPARENCY (maintainer 2026-12-06), stored as the strength: 100 = as the game draws them */
static const char *const l_galpha[] = { "OFF", "5%", "10%", "15%", "20%", "25%", "30%", "35%", "40%", "45%", "50%", "55%", "60%", "65%", "70%", "75%", "80%", "85%", "90%", "95%", "100%" };
/* ARROW DISTANCE: 0 % = the game's own, 100 % = the screen's edge, 5 percent steps (issue #24) */
static const char *const v_adist[] = { "0", "5", "10", "15", "20", "25", "30", "35", "40", "45", "50", "55", "60", "65", "70", "75", "80", "85", "90", "95", "100" };
static const char *const l_adist[] = { "0%", "5%", "10%", "15%", "20%", "25%", "30%", "35%", "40%", "45%", "50%", "55%", "60%", "65%", "70%", "75%", "80%", "85%", "90%", "95%", "100%" };
static const char *const l_arrows[] = { "OFF", "AT PLAYER", "NEAR TARGET", "ON MINIMAP", "BOTH" };
/* DAY / NIGHT > PRESET by length, the shortest first (maintainer 2026-12-04): 12 / 24 / 48 / 96 minutes (12 = issue
 * #21, the default for new players); a saved choice stays. Stored as the minutes; the "1" / "2" / "3" of before (24 / 48 / 96) are translated once in opt_load_all */
static const char *const v_dpreset[] = { "12min", "24min", "48min", "96min", "custom" };
static const char *const l_dpreset[] = { "PRESET 1", "PRESET 2", "PRESET 3", "PRESET 4", "CUSTOM" };
#define DN_SECS_MAX 7200   /* a phase: up to 7200 s */
/* A phase's length (maintainer 2026-11-28): the choice index is OFF (0: the phase is skipped), then 0 (1: the cycle stays
 * in this phase for good), then 1 .. DN_SECS_MAX seconds (index = seconds + 1). Stored in settings.ini as off / 0 / <s>
 * under day_len / sunset_len / night_len / sunrise_len (the old *_secs keys counted 0 as "skipped": read once). */
#define DN_OFF 0
#define DN_ALWAYS 1
#define DN_IDX(secs) ((secs) + 1)   /* seconds >= 1 -> choice index */
static int is_dn(int id) { return id >= OPT_DAY_SECS && id <= OPT_SUNRISE_SECS; }

static int g_val[OPT_COUNT];

static void apply_window(int c) { (void)c; gfx_apply_window(); }
static void apply_vsync(int c) { gfx_apply_vsync(c); }
static void apply_radio(int c) { wr_miles_set_half_stereo_rate(c); }
extern int g_gta2_peds_pending;
static void apply_peds(int c) { (void)c; g_gta2_peds_pending = 1; }   /* live in a game (gta2_gameplay.c) */
void gta2_keys_apply(void);
static void apply_keys(int c) { (void)c; gta2_keys_apply(); }
static void apply_nothing(int c) { (void)c; }   /* read by the renderer each frame */

/* ANALOGUE SETTINGS presets: the indexes of dead zone / curve / smoothing in the three tables below */
static const int k_spreset[3][3] = { { 3, 3, 1 },    /* SMOOTH: 0.10, 1.6, 2 */
                                     { 2, 1, 0 },    /* SNAPPY: 0.08, 1.2, 1 */
                                     { 4, 5, 1 } };  /* HEAVY:  0.12, 2.0, 2 */
static int g_steer_busy;
static void apply_steer_preset(int c)
{
    if (c < 0 || c > 2)
        return;   /* CUSTOM: the numbers stay as they are */
    g_steer_busy = 1;
    opt_set(OPT_STEER_DEAD, k_spreset[c][0]);
    opt_set(OPT_STEER_CURVE, k_spreset[c][1]);
    opt_set(OPT_STEER_HOLD, k_spreset[c][2]);
    g_steer_busy = 0;
}
static void apply_steer_value(int c)   /* a number was changed by hand: the preset it now equals, else CUSTOM */
{
    (void)c;
    if (g_steer_busy)
        return;
    int p = 3;
    for (int i = 0; i < 3; i++)
        if (opt_get(OPT_STEER_DEAD) == k_spreset[i][0] && opt_get(OPT_STEER_CURVE) == k_spreset[i][1] &&
            opt_get(OPT_STEER_HOLD) == k_spreset[i][2])
            p = i;
    opt_set(OPT_STEER_PRESET, p);   /* its apply sees CUSTOM or the same numbers again: nothing more happens */
}

/* DAY / NIGHT presets (maintainer 2026-11-28): the DAY LENGTHs of before, 24 / 48 / 96 minutes a day, in the cycle's
 * proportions DAY 9 : SUNSET 4 : NIGHT 7.5 : SUNRISE 3.5 (the hours of gta2_daynight.c); 12 minutes added in front */
static const int k_dpreset[DPRESET_CUSTOM][4] = { { 270, 120, 225, 105 }, { 540, 240, 450, 210 },
                                                  { 1080, 480, 900, 420 }, { 2160, 960, 1800, 840 } };
static int g_day_busy;
/* the 0 rule's state (apply_day_secs): the lengths kept while a phase is 0, and which phase that is */
static int g_dn_kept[4], g_dn_have_kept = 0, g_dn_zero = -1;
static void apply_day_preset(int c)
{
    if (c < 0 || c >= DPRESET_CUSTOM)
        return;   /* CUSTOM: the lengths stay */
    g_day_busy = 1;
    g_dn_have_kept = 0;
    g_dn_zero = -1;
    for (int i = 0; i < 4; i++)
        opt_set(OPT_DAY_SECS + i, DN_IDX(k_dpreset[c][i]));
    g_day_busy = 0;
}
static int g_dn_changing = -1, g_dn_prev;   /* the phase opt_set is changing and its value before (apply_day_secs) */
/* a length changed by hand (maintainer 2026-11-28): only one phase can be 0 - a 0 turns the others OFF (their lengths kept
 * and back when that phase leaves 0); turning the third phase OFF makes the last one 0; changing another phase while one
 * is 0 gives that one its kept length again (else OFF). Then the preset the four equal, else CUSTOM. */
static void apply_day_secs(int c)
{
    if (g_day_busy)
        return;
    int me = g_dn_changing;
    g_day_busy = 1;
    if (me >= 0 && c == DN_ALWAYS) {   /* this phase for good: the others OFF */
        if (!g_dn_have_kept)
            for (int i = 0; i < 4; i++)
                g_dn_kept[i] = i == me ? g_dn_prev : opt_get(OPT_DAY_SECS + i);
        g_dn_have_kept = 1;
        g_dn_zero = me;
        for (int i = 0; i < 4; i++)
            if (i != me)
                opt_set(OPT_DAY_SECS + i, DN_OFF);
    } else if (me >= 0 && me == g_dn_zero) {   /* the 0 phase moved on: the others come back */
        for (int i = 0; g_dn_have_kept && i < 4; i++)
            if (i != me)
                opt_set(OPT_DAY_SECS + i, g_dn_kept[i] > DN_ALWAYS ? g_dn_kept[i] : DN_OFF);
        g_dn_have_kept = 0;
        g_dn_zero = -1;
    } else if (me >= 0 && g_dn_zero >= 0) {   /* another phase changed while one is 0: that one gets its length back */
        int z = g_dn_zero;
        opt_set(OPT_DAY_SECS + z, g_dn_have_kept && g_dn_kept[z] > DN_ALWAYS ? g_dn_kept[z] : DN_OFF);
        g_dn_have_kept = 0;
        g_dn_zero = -1;
    } else if (me >= 0 && c == DN_OFF) {   /* the third one OFF: the last one stays for good (0) */
        int off = 0, r = -1;
        for (int i = 0; i < 4; i++) {
            if (opt_get(OPT_DAY_SECS + i) == DN_OFF)
                off++;
            else
                r = i;
        }
        if (off == 3 && r >= 0) {
            for (int i = 0; i < 4; i++)
                g_dn_kept[i] = opt_get(OPT_DAY_SECS + i);
            g_dn_have_kept = 1;
            g_dn_zero = r;
            opt_set(OPT_DAY_SECS + r, DN_ALWAYS);
        }
    }
    g_day_busy = 0;
    int p = DPRESET_CUSTOM;
    for (int k = 0; k < DPRESET_CUSTOM && p == DPRESET_CUSTOM; k++) {
        int same = 1;
        for (int i = 0; i < 4; i++)
            same &= opt_get(OPT_DAY_SECS + i) == DN_IDX(k_dpreset[k][i]);
        if (same)
            p = k;
    }
    opt_set(OPT_DAY_PRESET, p);
}

static void apply_perf(int c)
{
    (void)c;
    int m = (g_val[OPT_PERF_FPS] ? WR_PERF_FPS : 0) | (g_val[OPT_PERF_FRAMETIME] ? WR_PERF_FRAMETIME : 0) |
            (g_val[OPT_PERF_SPEED] ? WR_PERF_SPEED : 0);
    wr_overlay_set(m);
}

/* ASPECT RATIO: the window's shape now, the gameplay width (the game's own
 * Screen\full_width, 480 lines high) from the next game start on. */
extern int g_gta2_aspect_pending;
static void apply_aspect(int c)
{
    (void)c;
    uint32_t w = (uint32_t)lround(480.0 * opt_aspect_ratio());
    w &= ~1u;
    wr_reg_set_dword(REG_SCREEN, "full_width", w);
    wr_reg_set_dword(REG_SCREEN, "full_height", 480);
    gfx_apply_window();
    g_gta2_aspect_pending = 1;   /* in a game: the mode switches at the next loop step (gta2_menu.c) */
}

int g_gta2_aspect_pending;

static const optdef g_def[OPT_COUNT] = {
    [OPT_DISPLAY_MODE]   = { "DISPLAY MODE", "display_mode", 3, v_display, l_display, 1, apply_window },
    [OPT_RENDER_RES]     = { "RENDER RESOLUTION", "render_resolution", 6, v_res, l_res, 0, apply_nothing },
    [OPT_ASPECT]         = { "ASPECT RATIO", "aspect_ratio", 5, v_aspect, v_aspect, ASPECT_DEF, apply_aspect },
    [OPT_TEXTURE_FILTER] = { "TEXTURE FILTERING", "texture_filter", 3, v_filter, l_filter, 0, apply_nothing },
    [OPT_FRAME_RATE]     = { "FRAME RATE", "frame_rate", 3, v_rate, l_rate, 0, apply_nothing },
    [OPT_VSYNC]          = { "V-SYNC", "vsync", 2, v_onoff, l_onoff, 1, apply_vsync },
    [OPT_PERF_FPS]       = { "FPS", NULL, 2, v_onoff, l_onoff, 0, apply_perf },
    [OPT_PERF_FRAMETIME] = { "FRAME TIME", NULL, 2, v_onoff, l_onoff, 0, apply_perf },
    [OPT_PERF_SPEED]     = { "GAME SPEED", NULL, 2, v_onoff, l_onoff, 0, apply_perf },
    [OPT_RADIO_HALF_RATE] = { "RADIO RATE FIX", "radio_half_rate", 2, v_onoff, l_onoff, 1, apply_radio },
    [OPT_CONTROL_SCHEME] = { "CONTROLLER", "control_scheme", 4, v_scheme, l_scheme, SCHEME_DEF, apply_nothing },
    [OPT_MOVEMENT]       = { "MOVEMENT", "custom_movement", 2, v_movement, l_scheme, 1, apply_nothing },   /* CUSTOM only */
    [OPT_RUMBLE]         = { "RUMBLE", "rumble", 2, v_onoff, l_onoff, 1, apply_nothing },
    [OPT_DEBRIS]         = { "DEBRIS", "blast_debris", 3, v_debris, l_debris, 1, apply_nothing },
    [OPT_BLAST_SMOKE]    = { "SMOKE AFTER A BLAST", "blast_smoke", 2, v_onoff, l_onoff, 1, apply_nothing },
    [OPT_BLAST_CLOUD]    = { "BLAST CLOUD", "blast_cloud_kind", 5, v_cloud, l_cloud, 4, apply_nothing },
    [OPT_SCORCH]         = { "SCORCH MARKS", "blast_scorch", 2, v_onoff, l_onoff, 1, apply_nothing },
    [OPT_FOOTPRINTS]     = { "FOOTPRINTS", "blood_footprints", 4, v_feet, l_feet, 3, apply_nothing },
    [OPT_MAP_STYLE]      = { "MAP STYLE", "map_style", 2, v_mapst, l_mapst, 1, apply_nothing },
    [OPT_MENU_STYLE]     = { "PAUSE MENU STYLE", "menu_style", 2, v_menust, l_menust, 1, apply_nothing },
    [OPT_OPTS_STYLE]     = { "OPTIONS STYLE", "options_style", 2, v_menust, l_menust, 1, apply_nothing },
    [OPT_RUMBLE_BLAST]   = { "  EXPLOSIONS", "rumble_explosions", 2, v_onoff, l_onoff, 1, apply_nothing },
    [OPT_RUMBLE_DAMAGE]  = { "  DAMAGE", "rumble_damage", 2, v_onoff, l_onoff, 1, apply_nothing },
    [OPT_RUMBLE_RUNOVER] = { "  RUN OVER", "rumble_run_over", 2, v_onoff, l_onoff, 1, apply_nothing },
    [OPT_BUTTON_STYLE]   = { "BUTTON STYLE", "button_style", 4, v_btnstyle, l_btnstyle, 0, apply_nothing },
    [OPT_KEY_SCHEME]     = { "KEYBOARD", "keyboard_scheme", 4, v_kscheme, l_kscheme, 0, apply_keys },
    [OPT_PEDESTRIANS]    = { "PEDESTRIANS", "pedestrians", 4, v_factor, l_factor, 0, apply_peds },
    [OPT_TRAFFIC]        = { "TRAFFIC", "traffic", 4, v_factor, l_factor, 0, apply_peds },
    /* the stamina sprint in every scheme (maintainer 2026-11-28; its numbers: OPT_SPRINT_PRESET) */
    [OPT_SPRINT]         = { "SPRINT", "sprint", 2, v_onoff, l_onoff, 1, apply_nothing },
    /* on by default (maintainer 2026-12-02) */
    [OPT_MORE_BLOOD]     = { "LONGER BLOOD", "more_blood", 2, v_onoff, l_onoff, 1, apply_nothing },
    /* GORE page (maintainer 2026-12-03): MORE BLOOD's parts apart, all on as MORE BLOOD was; the tracks: NPC cars
     * always, the player's car one in four */
    [OPT_KEEP_BODIES]    = { "KEEP BODIES", "keep_bodies", 2, v_onoff, l_onoff, 1, apply_nothing },
    [OPT_BIG_POOLS]      = { "BIGGER POOLS", "bigger_pools_pct", 21, v_chance, l_chance, 5, apply_nothing },   /* 25 % */
    [OPT_TRACKS_NPC]     = { "TRACKS NPC CARS", "blood_tracks_npc", 21, v_chance, l_chance, 20, apply_nothing },
    [OPT_TRACKS_PLAYER]  = { "TRACKS YOUR CAR", "blood_tracks_player", 21, v_chance, l_chance, 5, apply_nothing },
    [OPT_DRIFT_BLOOD]    = { "DRIFT NPC CARS", "blood_drift_npc", 21, v_chance, l_chance, 20, apply_nothing },
    [OPT_DRIFT_PLAYER]   = { "DRIFT YOUR CAR", "blood_drift_player", 21, v_chance, l_chance, 5, apply_nothing },
    [OPT_TRACKS_LEN]     = { "TRACK LENGTH", "blood_tracks_length", 4, v_tlen, l_tlen, 0, apply_nothing },
    /* its own switch, on by default (maintainer 2026-12-02) */
    [OPT_BLOOD_TRACKS]   = { "BLOOD TRACKS", "blood_tracks", 2, v_onoff, l_onoff, 1, apply_nothing },
    /* no menu line: the camera buttons step it, MANUAL CAMERA off means 1.0X (maintainer 2026-11-27) */
    /* defaults 0.6X on foot and in a car, 2.0X at speed, MANUAL CAMERA on (maintainer 2026-12-04, from his test drive) */
    [OPT_CAMERA_DISTANCE] = { "DISTANCE ON FOOT", "camera_distance", 7, v_camdist, l_camdist, 0, apply_nothing },
    /* issues #17 / #18: the car's own distance, the camera changes to it when the player gets in and out */
    [OPT_CAMERA_DISTANCE_CAR] = { "DISTANCE IN A CAR", "camera_distance_car", 7, v_camdist, l_camdist, 0,
                                  apply_nothing },
    /* on by default since 2026-12-04 (maintainer; was off since 11-27) */
    [OPT_MANUAL_CAMERA]  = { "MANUAL CAMERA", "manual_camera", 2, v_onoff, l_onoff, 1, apply_nothing },
    [OPT_MINIMAP]        = { "MINIMAP", "minimap", 2, v_onoff, l_onoff, 1, apply_nothing },
    [OPT_MINIMAP_SIZE]   = { "SIZE", "minimap_size", 3, v_size, l_size, 0, apply_nothing },   /* SMALL (maintainer) */
    [OPT_MINIMAP_ZOOM]   = { "ZOOM", "minimap_zoom", 3, v_zoom, l_zoom, 0, apply_nothing },   /* NEAR */
    /* ROUND by default from 2026-12-03, WIDE from v1.4.0 (maintainer 2026-12-18: everyone should get to see it) */
    [OPT_MINIMAP_SHAPE]  = { "SHAPE", "minimap_shape", 3, v_shape, l_shape, 2, apply_nothing },   /* WIDE (v1.4.0) */
    /* defaults = the maintainer's own settings (2026-11-27): 2.5 % from the left, 97.5 % down */
    [OPT_MINIMAP_X]      = { "POSITION X", "minimap_x", 41, v_pct, l_pct, 1, apply_nothing },
    [OPT_MINIMAP_Y]      = { "POSITION Y", "minimap_y", 41, v_pct, l_pct, 39, apply_nothing },
    [OPT_PAUSE_MAP]      = { "PAUSE MAP", "minimap_pause_map", 2, v_onoff, l_onoff, 1, apply_nothing },
    /* DARK as before; CLEAR: the game undimmed, no panel; BORDER: a black frame round the lines (maintainer 2026-12-03) */
    /* issue #18 (parabolee): a second distance for fast driving, the view glides there with the speed - no swing */
    /* INSTANT ZOOM (maintainer 2026-12-05): its button (CUSTOM MAPPING, no default) glides to this and back */
    [OPT_RADIO_DOUBLE]   = { "DOUBLE PRESS NEXT STATION", "radio_double_click", 2, v_onoff, l_onoff, 1, apply_nothing },
    [OPT_RADIO_STYLE]    = { "RADIO TUNING", "radio_style", 2, v_radiostyle, l_radiostyle, 1, apply_nothing },   /* LIST (maintainer 2026-12-05) */
    [OPT_RADIO_REMEMBER] = { "REMEMBER RADIO STATION", "radio_remember", 2, v_onoff, l_onoff, 0, apply_nothing },
    /* issue #27 (maintainer 2026-12-13): RADIO OFF in the stations - the radio, a tap, REMEMBER all know it;
       ON by default (maintainer 2026-12-18) */
    [OPT_RADIO_OFF]      = { "TURN RADIO OFF", "radio_off", 2, v_onoff, l_onoff, 1, apply_nothing },
    [OPT_ZOOM_SPEED]     = { "ZOOM SPEED", "zoom_speed", 9, v_zoomspd, l_zoomspd, 5, apply_nothing },
    /* issues #25 / #30 (maintainer 2026-12-18): one camera setting for driving; CENTRED = the camera until now */
    [OPT_CAR_CAMERA]     = { "CAR CAMERA", "car_camera", 3, v_carcam, l_carcam, 1, apply_nothing },
    [OPT_LOOKAHEAD]      = { "LOOK-AHEAD DISTANCE", "car_camera_lookahead", 3, v_lookahead, l_lookahead, 1, apply_nothing },
    [OPT_IZOOM]          = { "ZOOM TO FACTOR ON FOOT", "zoom_to_factor", 7, v_camdist, l_camdist, 6, apply_nothing },
    [OPT_IZOOM_CAR]      = { "ZOOM TO FACTOR IN A CAR", "zoom_to_factor_car", 7, v_camdist, l_camdist, 0, apply_nothing },
    [OPT_CAMERA_SPEED]   = { "DISTANCE AT SPEED", "camera_distance_speed", 7, v_camspeed, l_camspeed, 6, apply_nothing },
    /* BLURRED added and the default (maintainer 2026-12-18; was CLEAR since 2026-12-03) */
    [OPT_PAUSE_BACK]     = { "PAUSE BACKGROUND", "pause_background", 3, v_pback, l_pback, 2, apply_nothing },
    [OPT_NAV_ARROWS]     = { "NAVIGATION ARROWS", "minimap_arrows", 5, v_arrows, l_arrows, 3, apply_nothing },   /* ON MINIMAP (maintainer 2026-12-03) */
    [OPT_ARROW_PLACE]    = { "MINIMAP ARROWS", "minimap_arrow_place", 2, v_aplace, l_aplace, 0, apply_nothing },
    [OPT_TUTORIAL_ARROWS] = { "TUTORIAL ARROWS", "tutorial_arrows", 2, v_onoff, l_onoff, 1, apply_nothing },   /* issue #14 */
    [OPT_ARROW_DIST]     = { "ARROW DISTANCE", "arrow_distance", 21, v_adist, l_adist, 0, apply_nothing },   /* issue #24 */
    [OPT_EXIT_ARROW]     = { "LEVEL EXIT ARROW", "exit_arrow", 4, v_exitarrow, l_exitarrow, 1, apply_nothing },   /* issue #24 */
    [OPT_GANG_ARROW_ALPHA] = { "GANG ARROWS TRANSPARENCY", "gang_arrow_alpha", 21, v_galpha, l_galpha, 0, apply_nothing },   /* issue #24 */
    [OPT_GANG_MAP_ALPHA] = { "GANG PHONES TRANSPARENCY", "gang_map_alpha", 21, v_galpha, l_galpha, 0, apply_nothing },   /* issue #24 */
    /* ENHANCEMENTS > WEATHER (maintainer 2026-12-06, after v1.3.4): natural weather is ON by default, MODE RANDOM */
    [OPT_WEATHER]        = { "WEATHER", "weather", 2, v_onoff, l_onoff, 1, apply_nothing },
    [OPT_WEATHER_MODE]   = { "MODE", "weather_mode", 3, v_wmode, l_wmode, 1, apply_nothing },
    [OPT_WEATHER_FOG]    = { "FOG STRENGTH", "weather_fog", 3, v_fog, l_fog, 0, apply_nothing },
    [OPT_WEATHER_DAY]    = { "DAY", "weather_day", 2, v_wkind, l_wkind, 0, apply_nothing },
    [OPT_WEATHER_SUNSET] = { "SUNSET", "weather_sunset", 2, v_wkind, l_wkind, 0, apply_nothing },
    [OPT_WEATHER_NIGHT]  = { "NIGHT", "weather_night", 2, v_wkind, l_wkind, 1, apply_nothing },
    [OPT_WEATHER_SUNRISE] = { "SUNRISE", "weather_sunrise", 2, v_wkind, l_wkind, 1, apply_nothing },
    [OPT_BLIP_MISSIONS]  = { "MISSIONS", "minimap_missions", 2, v_onoff, l_onoff, 1, apply_nothing },
    [OPT_BLIP_PLACES]    = { "CHURCHES + GARAGES", "minimap_places", 2, v_onoff, l_onoff, 1, apply_nothing },
    /* all symbols on by default (maintainer 2026-12-03: "players can switch them off if they like") */
    [OPT_BLIP_TOKENS]    = { "TOKENS", "minimap_tokens", 2, v_onoff, l_onoff, 1, apply_nothing },
    [OPT_BLIP_WEAPONS]   = { "WEAPONS", "minimap_weapons", 2, v_onoff, l_onoff, 1, apply_nothing },
    [OPT_BLIP_BONUSES]   = { "POWER-UPS", "minimap_powerups", 2, v_onoff, l_onoff, 1, apply_nothing },
    [OPT_BLIP_FRENZY]    = { "KILL FRENZY", "minimap_frenzy", 2, v_onoff, l_onoff, 1, apply_nothing },
    [OPT_BLIP_POLICE]    = { "POLICE", "minimap_police", 2, v_onoff, l_onoff, 1, apply_nothing },
    /* ENHANCEMENTS (maintainer 2026-11-27): off by default - the original picture */
    [OPT_DAY_NIGHT]      = { "CYCLE", "day_night", 2, v_onoff, l_onoff, 0, apply_nothing },   /* DAY / NIGHT page */
    [OPT_DAY_PRESET]     = { "PRESET", "day_preset", DPRESET_CUSTOM + 1, v_dpreset, l_dpreset, 0, apply_day_preset },
    /* numeric (values NULL): the choice is the number of seconds, shown M:SS */
    [OPT_DAY_SECS]       = { "DAY", "day_len", DN_SECS_MAX + 2, NULL, NULL, DN_IDX(540), apply_day_secs },
    [OPT_SUNSET_SECS]    = { "SUNSET", "sunset_len", DN_SECS_MAX + 2, NULL, NULL, DN_IDX(240), apply_day_secs },
    [OPT_NIGHT_SECS]     = { "NIGHT", "night_len", DN_SECS_MAX + 2, NULL, NULL, DN_IDX(450), apply_day_secs },
    [OPT_SUNRISE_SECS]   = { "SUNRISE", "sunrise_len", DN_SECS_MAX + 2, NULL, NULL, DN_IDX(210), apply_day_secs },
    /* issue #6 (maintainer 2026-11-28: an ENHANCEMENTS switch - purists do not need it): off = church saves only;
     * on by default since 2026-12-04 (maintainer, with the 10 slots and the autosave) */
    [OPT_SAVE_ANYWHERE]  = { "SAVE ANYWHERE", "save_anywhere", 2, v_onoff, l_onoff, 1, apply_nothing },
    /* its own switch, on by default (maintainer 2026-12-04: "an option, not a must") */
    [OPT_AUTOSAVE]       = { "AUTOSAVE", "autosave", 2, v_onoff, l_onoff, 1, apply_nothing },
    /* PR #7 (maverick-hunter) as ENHANCEMENTS switches (maintainer 2026-11-28), off by default (the original); each
     * acts in single player only (its writes are local: in a network game they would desync the others) */
    /* v0.9.1 (maintainer 2026-11-28, issue #9): two switches, both ON by default - "we keep our layout, but everyone
     * has what they want as an option" */
    [OPT_ANALOGUE_STEERING] = { "ANALOGUE STEERING", "analogue_steering", 2, v_onoff, l_onoff, 1, apply_nothing },
    [OPT_ANALOGUE_TRIGGERS] = { "ANALOGUE TRIGGERS", "analogue_triggers", 2, v_onoff, l_onoff, 1, apply_nothing },
    /* ENHANCEMENTS > ANALOGUE (v0.9.1): the defaults are the numbers used before (pedal 5 % / 95 %, walking HEAVY 0.22) */
    [OPT_PEDAL_DEAD]     = { "DEAD ZONE", "pedal_dead", 5, v_pdead, l_pdead, 1, apply_nothing },
    [OPT_PEDAL_FULL]     = { "FULL AT", "pedal_full", 7, v_pfull, l_pfull, 5, apply_nothing },
    [OPT_WALK_PRESET]    = { "PRESET", "walk_preset", 3, v_wpreset, l_wpreset, 2, apply_nothing },
    [OPT_WALK_DEAD]      = { "DEAD ZONE", "walk_dead", 6, v_wdead, v_wdead, 3, apply_nothing },
    [OPT_PUNCH]          = { "PUNCH", "punch", 2, v_onoff, l_onoff, 1, apply_nothing },   /* on by default (maintainer 2026-12-05); X / Square on foot */
    /* off by default = the game's own jump; on: +15 % in the air (gta2_state.c gta2_sprint_factor; Android #10) */
    [OPT_JUMP_ASSIST]    = { "JUMP ASSIST", "jump_assist", 2, v_onoff, l_onoff, 0, apply_nothing },
    [OPT_CAMERA_PAN]     = { "CAMERA PAN", "camera_pan", 2, v_onoff, l_onoff, 1, apply_nothing },   /* on by default (maintainer 2026-12-05) */
    [OPT_STEER_PRESET]   = { "PRESET", "steer_preset", 4, v_spreset, l_spreset, 0, apply_steer_preset },
    [OPT_STEER_DEAD]     = { "DEAD ZONE", "steer_dead", 8, v_sdead, v_sdead, 3, apply_steer_value },
    [OPT_STEER_CURVE]    = { "CURVE", "steer_curve", 8, v_scurve, v_scurve, 3, apply_steer_value },
    [OPT_STEER_HOLD]     = { "SMOOTHING", "steer_hold", 4, v_shold, v_shold, 1, apply_steer_value },
    [OPT_ENDLESS_SPRINT] = { "ENDLESS SPRINTING", "cheat_endless_sprint", 2, v_onoff, l_onoff, 0, apply_nothing },
    /* 1: 2.5 s / refill after 2.5 s / full in 8 s (maintainer, default); 2: 3.5 / 0.5 / 3 (PR #7) */
    [OPT_SPRINT_PRESET]  = { "PRESET", "sprint_preset", 2, v_spreset2, l_spreset2, 0, apply_nothing },
    [OPT_SPRINT_BAR]     = { "SPRINT BAR", "sprint_bar", 2, v_onoff, l_onoff, 0, apply_nothing },   /* off (maintainer 2026-11-28) */
    /* defaults = the maintainer's own place (2026-11-28): 52.5 % across, 10 % down */
    [OPT_SPRINT_BAR_X]   = { "POSITION X", "sprint_bar_x", 41, v_pct, l_pct, 21, apply_nothing },
    [OPT_SPRINT_BAR_Y]   = { "POSITION Y", "sprint_bar_y", 41, v_pct, l_pct, 4, apply_nothing },
    [OPT_LIGHTING]       = { "LIGHTING", "lighting", 2, v_lighting, l_lighting, 1, apply_nothing },   /* ENHANCED by default (maintainer 2026-12-03) */
};

static int find_choice(int id, const char *v)
{
    if (!v)
        return g_def[id].def;
    if (is_dn(id)) {   /* off / 0 / seconds */
        if (!strcmp(v, "off"))
            return DN_OFF;
        char *end;
        long n = strtol(v, &end, 10);
        return end == v || n < 0 || n > DN_SECS_MAX ? g_def[id].def : n == 0 ? DN_ALWAYS : DN_IDX((int)n);
    }
    if (!g_def[id].values) {   /* numeric */
        char *end;
        long n = strtol(v, &end, 10);
        return end != v && n >= 0 && n < g_def[id].n ? (int)n : g_def[id].def;
    }
    for (int c = 0; c < g_def[id].n; c++)
        if (!strcmp(v, g_def[id].values[c]))
            return c;
    return g_def[id].def;
}

void opt_load_all(void)
{
    for (int id = 0; id < OPT_COUNT; id++)
        if (g_def[id].key)
            g_val[id] = find_choice(id, wr_settings_get(g_def[id].key, NULL));
    /* issue #12 (once, while custom_movement is not in the file yet): CONTROLLER CUSTOM of before walked the classic way
     * (its old FORWARD / BACKWARD list is gone); a MODERN with buttons of the player's own (mbind_<n>, any profile)
     * becomes CUSTOM with the modern walking - MODERN is a fixed layout now */
    if (!wr_settings_get("custom_movement", NULL)) {
        if (g_val[OPT_CONTROL_SCHEME] == SCHEME_CUSTOM)
            g_val[OPT_MOVEMENT] = 0;
        else if (g_val[OPT_CONTROL_SCHEME] == SCHEME_MODERN) {
            int own = 0;
            for (int pr = 1; pr <= 3 && !own; pr++)
                for (int i = 0; i < 40 && !own; i++) {
                    char k[24];
                    if (pr == 1)
                        snprintf(k, sizeof k, "mbind_%d", i);
                    else
                        snprintf(k, sizeof k, "p%d_mbind_%d", pr, i);
                    own = wr_settings_get(k, NULL) != NULL;
                }
            if (own) {
                g_val[OPT_CONTROL_SCHEME] = SCHEME_CUSTOM;
                g_val[OPT_MOVEMENT] = 1;
                wr_settings_set("control_scheme", v_scheme[SCHEME_CUSTOM]);
            }
        }
        wr_settings_set("custom_movement", v_movement[g_val[OPT_MOVEMENT]]);
    }
    /* the release of 2026-12-05 (maintainer: "everyone once back on the new MODERN"): CONTROLLER MODERN with its updated
     * layout (LOOK AROUND on L3, OPEN MAP on Select) and CAMERA PAN on, once for every player; CUSTOM's own buttons and
     * the profiles stay stored - switching back finds them */
    if (!wr_settings_get("controls_reset_20261205", NULL)) {
        g_val[OPT_CONTROL_SCHEME] = SCHEME_DEF;   /* Android: MODERN 2 */
        g_val[OPT_CAMERA_PAN] = 1;
        wr_settings_set("control_scheme", v_scheme[SCHEME_DEF]);
        wr_settings_set("camera_pan", v_onoff[1]);
        wr_settings_set("controls_reset_20261205", "done");
        wr_log("options: controller reset once to MODERN, CAMERA PAN on (release 2026-12-05)");
    }
    /* v1.3.1 (maintainer 2026-12-05: the new standards for everyone, once): the controller back on its scheme's default
     * (MODERN; Android MODERN 2) and every camera and RADIO option on its default; CUSTOM's own buttons and the
     * profiles stay stored - switching back finds them */
    if (!wr_settings_get("settings_reset_131", NULL)) {
        static const int k_reset[] = { OPT_CONTROL_SCHEME, OPT_MANUAL_CAMERA, OPT_CAMERA_DISTANCE, OPT_CAMERA_DISTANCE_CAR,
                                       OPT_CAMERA_SPEED, OPT_ZOOM_SPEED, OPT_IZOOM, OPT_IZOOM_CAR, OPT_CAMERA_PAN,
                                       OPT_RADIO_STYLE, OPT_RADIO_REMEMBER, OPT_RADIO_DOUBLE };
        for (size_t i = 0; i < sizeof k_reset / sizeof k_reset[0]; i++) {
            int id = k_reset[i];
            g_val[id] = id == OPT_CONTROL_SCHEME ? SCHEME_DEF : g_def[id].def;
            wr_settings_set(g_def[id].key, g_def[id].values[g_val[id]]);
        }
        wr_settings_set("settings_reset_131", "done");
        wr_log("options: controller, camera and RADIO reset once to the new defaults (v1.3.1)");
    }
    /* v1.4.0 (maintainer 2026-12-18: the WIDE minimap for everyone, so all get to see it): once, also for stored
     * settings; switching back to ROUND or SQUARE stays */
    if (!wr_settings_get("settings_reset_140", NULL)) {
        g_val[OPT_MINIMAP_SHAPE] = g_def[OPT_MINIMAP_SHAPE].def;
        wr_settings_set(g_def[OPT_MINIMAP_SHAPE].key, g_def[OPT_MINIMAP_SHAPE].values[g_val[OPT_MINIMAP_SHAPE]]);
        wr_settings_set("settings_reset_140", "done");
        wr_log("options: minimap SHAPE set once to WIDE (v1.4.0)");
    }
    /* DAY / NIGHT: the DAY LENGTH of before (24 / 48 / 96), and the PRESET "1" / "2" / "3" of v1.1.0 (the same three),
     * become the presets of those lengths (index 1 / 2 / 3; 0 = the new 12 minutes); a preset sets the four lengths */
    {
        const char *dp = wr_settings_get("day_preset", NULL), *old = wr_settings_get("day_length", NULL);
        if (!dp)
            g_val[OPT_DAY_PRESET] = !old ? 0 : !strcmp(old, "48") ? 2 : !strcmp(old, "96") ? 3 : 1;   /* none: 12 */
        else if (dp[0] >= '1' && dp[0] <= '3' && !dp[1])
            g_val[OPT_DAY_PRESET] = dp[0] - '0';
    }
    for (int i = 0; i < 4; i++) {   /* the old *_secs keys (0 = skipped) once, when the new one is not there yet */
        static const char *const old_key[4] = { "day_secs", "sunset_secs", "night_secs", "sunrise_secs" };
        const char *o = wr_settings_get(old_key[i], NULL);
        if (!wr_settings_get(g_def[OPT_DAY_SECS + i].key, NULL) && o) {
            long n = strtol(o, NULL, 10);
            g_val[OPT_DAY_SECS + i] = n <= 0 ? DN_OFF : DN_IDX(n > DN_SECS_MAX ? DN_SECS_MAX : (int)n);
        }
    }
    if (g_val[OPT_DAY_PRESET] < DPRESET_CUSTOM)
        for (int i = 0; i < 4; i++)
            g_val[OPT_DAY_SECS + i] = DN_IDX(k_dpreset[g_val[OPT_DAY_PRESET]][i]);
    g_dn_zero = -1;   /* a 0 read from the file: the others OFF, as the menu would have left them */
    for (int i = 0; i < 4; i++)
        if (g_val[OPT_DAY_SECS + i] == DN_ALWAYS && g_dn_zero < 0)
            g_dn_zero = i;
    for (int i = 0; g_dn_zero >= 0 && i < 4; i++)
        if (i != g_dn_zero)
            g_val[OPT_DAY_SECS + i] = DN_OFF;
    int m = wr_overlay_parse(wr_settings_get("performance_overlay", "off"));
    g_val[OPT_PERF_FPS] = !!(m & WR_PERF_FPS);
    g_val[OPT_PERF_FRAMETIME] = !!(m & WR_PERF_FRAMETIME);
    g_val[OPT_PERF_SPEED] = !!(m & WR_PERF_SPEED);
    /* the game's gameplay width follows ASPECT RATIO before the game reads it */
    uint32_t w = (uint32_t)lround(480.0 * opt_aspect_ratio()) & ~1u;
    wr_reg_set_dword(REG_SCREEN, "full_width", w);
    wr_reg_set_dword(REG_SCREEN, "full_height", 480);
    wr_miles_set_half_stereo_rate(g_val[OPT_RADIO_HALF_RATE]);
    apply_perf(0);
    gta2_keys_apply();
    wr_log("options: display %s, resolution %s, aspect %s, filter %s, vsync %d",
           v_display[g_val[OPT_DISPLAY_MODE]], v_res[g_val[OPT_RENDER_RES]], v_aspect[g_val[OPT_ASPECT]],
           v_filter[g_val[OPT_TEXTURE_FILTER]], g_val[OPT_VSYNC]);
}

const char *opt_label(int id) { return id >= 0 && id < OPT_COUNT ? g_def[id].label : ""; }
int opt_count(int id) { return id >= 0 && id < OPT_COUNT ? g_def[id].n : 0; }
int opt_default(int id) { return id >= 0 && id < OPT_COUNT ? g_def[id].def : 0; }
int opt_get(int id) { return id >= 0 && id < OPT_COUNT ? g_val[id] : 0; }

const char *opt_choice_label(int id, int c)
{
    if (id < 0 || id >= OPT_COUNT || c < 0 || c >= g_def[id].n)
        return "";
    if (!g_def[id].labels) {   /* numeric: a phase's seconds - OFF, 0 (this phase for good), 1 .. (a few buffers) */
        static char buf[4][16];
        static int k;
        char *b = buf[k++ & 3];
        if (is_dn(id) && c == DN_OFF)
            return "OFF";
        if (is_dn(id) && g_val[OPT_DAY_PRESET] == DPRESET_CUSTOM)   /* CUSTOM: minutes and seconds, 0 = that phase for good */
            snprintf(b, 16, "%d MIN %d S", (c - 1) / 60, (c - 1) % 60);
        else {   /* PRESET 1 / 2 / 3: M:SS as before (maintainer 2026-11-28) */
            int secs = is_dn(id) ? c - 1 : c;
            snprintf(b, 16, "%d:%02d", secs / 60, secs % 60);
        }
        return b;
    }
    return g_def[id].labels[c];
}

int opt_is_numeric(int id) { return id >= 0 && id < OPT_COUNT && !g_def[id].values; }

void opt_set(int id, int c)
{
    if (id < 0 || id >= OPT_COUNT || c < 0 || c >= g_def[id].n || g_val[id] == c)
        return;
    int old_c = g_val[id];
    g_val[id] = c;
    if (is_dn(id)) {
        char v[16];
        if (c == DN_OFF)
            snprintf(v, sizeof v, "off");
        else
            snprintf(v, sizeof v, "%d", c - 1);
        wr_settings_set(g_def[id].key, v);
        int was = g_dn_changing, was_prev = g_dn_prev;
        g_dn_changing = id - OPT_DAY_SECS;
        g_dn_prev = old_c;
        g_def[id].apply(c);
        g_dn_changing = was;
        g_dn_prev = was_prev;
        return;
    }
    if (g_def[id].key && !g_def[id].values) {
        char v[16];
        snprintf(v, sizeof v, "%d", c);
        wr_settings_set(g_def[id].key, v);
    } else if (g_def[id].key) {
        wr_settings_set(g_def[id].key, g_def[id].values[c]);
    } else {   /* the PERFORMANCE switches: one value */
        char v[48];
        int m = (g_val[OPT_PERF_FPS] ? WR_PERF_FPS : 0) | (g_val[OPT_PERF_FRAMETIME] ? WR_PERF_FRAMETIME : 0) |
                (g_val[OPT_PERF_SPEED] ? WR_PERF_SPEED : 0);
        wr_overlay_format(m, v, sizeof v);
        wr_settings_set("performance_overlay", v);
    }
    g_def[id].apply(c);
}

int opt_visible(int id)
{
#if defined(__ANDROID__)
    if (id == OPT_DISPLAY_MODE)
        return 0;   /* always full screen on Android */
#endif
    return id >= 0 && id < OPT_COUNT;
}

/* the display's size; Android: from the activity (GTA2_DISPLAY_SIZE) - the options are read before SDL knows the
 * display, wr_display_size would say 1920x1080 then */
static void display_wh(int *w, int *h)
{
    const char *e = getenv("GTA2_DISPLAY_SIZE");
    if (!e || sscanf(e, "%dx%d", w, h) != 2 || *w <= 0 || *h <= 0)
        wr_display_size(w, h);
}

int opt_aspect_is_auto(void) { return g_val[OPT_ASPECT] == 4; }

double opt_aspect_ratio(void)
{
    switch (g_val[OPT_ASPECT]) {
    case 1: return 16.0 / 9.0;
    case 2: return 16.0 / 10.0;
    case 3: {   /* 21:9 = the display's own ratio when it is an ultrawide, else 64:27 */
        int dw = 0, dh = 0;
        display_wh(&dw, &dh);
        double r = dh > 0 ? (double)dw / dh : 0;
        return r >= 2.30 && r <= 2.42 ? r : 64.0 / 27.0;
    }
    case 4: {   /* AUTO: 4:3 while an Android device shows portrait (issue #18: the picture on top, touch below) */
        extern int g_gta2_portrait;
        if (g_gta2_portrait)
            return 4.0 / 3.0;
        /* else the display's own shape (20:9, 19.5:9, 18:9 ...; GTA 2 Android issue #5), from 4:3 to the
                 * widest the game is made for (21:9 above: pillarboxed) */
        int dw = 0, dh = 0;
        display_wh(&dw, &dh);
        int lo = dw < dh ? dw : dh, hi = dw < dh ? dh : dw;
        double r = lo > 0 ? (double)hi / lo : 16.0 / 9.0;
        return r < 4.0 / 3.0 ? 4.0 / 3.0 : r > 2.42 ? 2.42 : r;
    }
    default: return 4.0 / 3.0;
    }
}

int opt_render_height(void)
{
    static const int h[] = { 0, 480, 720, 1080, 1440, 2160 };
    return h[g_val[OPT_RENDER_RES]];
}

int opt_texture_filter(void) { return g_val[OPT_TEXTURE_FILTER] - 1; }
int opt_display_mode(void) { return g_val[OPT_DISPLAY_MODE]; }
