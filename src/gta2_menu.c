/*
 * GTA 2 Recompiled - the OPTIONS menu inside the game's own frontend
 * (docs/re/frontend.md). GTA 2's OPTIONS line started the external
 * "GTA2 Manager"; it now opens the game's unused page 12, which the port
 * fills with its own pages:
 *
 * The main menu reads PLAY / RECOMP OPTIONS / EXIT GAME (maintainer 2026-11-26).
 *
 *   RECOMP OPTIONS RENDERING / PERFORMANCE / SOUND / LANGUAGE / CONTROLS / GAMEPLAY / CHEATS
 *               (GTA 2 has no separate RECOMP OPTIONS page: the maintainer's
 *               decision 2026-11-26 - every line sits in OPTIONS)
 *   SOUND       MUSIC VOLUME, EFFECTS VOLUME (the game's own registry values)
 *   RENDERING   display mode, resolution, texture filtering, aspect
 *   PERFORMANCE V-SYNC, FPS, FRAME TIME, GAME SPEED
 *   LANGUAGE    the game's languages, RESTART NOW / LATER
 *   CHEATS      the game's cheats as ON/OFF switches + UNLOCK ALL AREAS
 *
 * One game page holds them all: the port keeps the page it shows, handles
 * every key on page 12 itself (Esc there would quit the game) and draws the
 * lines with the game's text function, fonts and highlight, over the game's
 * options picture. The game's own item list holds one blank line only, so
 * its page-entry check is satisfied.
 */
#include "gta2_menu.h"
#include "gta2_options.h"
#include "gta2_state.h"
#include "gta2_saveany.h"
#include "gta2_profiles.h"
#include "gta2_osk.h"
#include "render/gta2_render.h"
#include "gta2_input.h"
#include "gta2_padview.h"
#include <math.h>
#include "gta2_daynight.h"
#include "gta2_mixtape.h"
#include "gta2_radar.h"
#include <ctype.h>
#include "gta2_shaders.h"
#include "gta2_gameplay.h"
#include "mods/gta2_mods.h"
#include "platform/wr_platform.h"
#include "wr.h"
#include "gta2_prompts.h"   /* the button / key symbols (Kenney's Input Prompts, CC0) */
#include "gta2_mp.h"
#include <SDL3/SDL.h>

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FE_PTR        0x005EB160u   /* [ ] = the frontend object */
#define FE_PAGE       0x11Eu        /* u16 current page */
#define FE_FONT       0x11Cu        /* u16 normal menu font */
#define FE_PAGES      0x122u        /* Page[17], 0xBCA bytes each */
#define FE_EDGE       0xC9B8u       /* left, right, up, down, enter, esc, delete */
#define FE_BG         0xEDF4u       /* u8 background index */
#define FONT_HILITE   0x0067064Cu   /* u16 highlight font */
#define FE_SOUND      0x005EAF50u   /* frontend sound this frame */
#define PAGE_SIZE     0xBCAu
#define PORT_PAGE     12u

enum { SND_UP = 1, SND_DOWN = 2, SND_VALUE = 3, SND_SELECT = 5, SND_BACK = 6 };

#define FN_GOTO_PAGE  0x004587B0u   /* thiscall fe, u16 page */
#define FN_DRAW_TEXT  0x004539F0u   /* (u16 *s, Q14 x, Q14 y, u16 font, Q14 scale) */
#define FN_TEXT_W     0x004CB0C0u   /* (u16 *s, u16 font) -> pixels */
#define FN_MUSIC_VOL  0x00410600u   /* thiscall 0x5D85A0, v */
#define FN_SFX_VOL    0x004105C0u
#define AUDIO_OBJ     0x005D85A0u
#define FN_UNLOCK_ALL 0x004A8B00u   /* thiscall [0x66B404] */
#define PROFILES_PTR  0x0066B404u
#define FN_READ_CONTROLS 0x0044BF30u   /* reads Control\\0..11 again */

#define REG_GTA2 "HKEY_LOCAL_MACHINE\\SOFTWARE\\DMA Design Ltd\\GTA2"

/* ---- pages -------------------------------------------------------------------------------- */

enum { VP_ROOT, VP_SOUND, VP_DISPLAY, VP_PERF, VP_LANG, VP_CONTROLS, VP_CHEATS, VP_EXIT, VP_PAUSE, VP_QUIT, VP_RESTART,
       VP_QUITPROG, VP_MAPPING, VP_GAMEPLAY, VP_SHADERS, VP_SHBROWSE, VP_SHPARAMS, VP_OVERVIEW, VP_PADVIEW, VP_SOUNDTRACK,
       VP_MINIMAP, VP_MAP, VP_ANALOGUE, VP_SPRINTBAR, VP_DAYNIGHT, VP_NEWS, VP_GORE, VP_CAMERA, VP_RADIO,
       VP_MODS, VP_MOD, VP_MODRESTART, VP_SAVESLOTS, VP_OVERWRITE, VP_LOADSLOTS, VP_MP, VP_MPLOBBY,
       VP_PROFILES, VP_PROFILE, VP_NEWGAME, VP_RENAME, VP_DELPROF, VP_PLAY, VP_WEATHER, VP_BLAST, VP_COUNT };
enum { L_PAGE, L_OPT, L_VOL, L_CHEAT, L_LANG, L_ACTION, L_BACK, L_DEVICE, L_BIND, L_SHON, L_SHPRESET, L_SHITEM, L_SHRES, L_SHPARAMS, L_SHPARAM, L_OVR, L_PADVIEW, L_MTSRC, L_MTMODE, L_PROFILE, L_SUBPAGE /* a page entered from a line of its own: drawn at the right edge with a ">" */,
       L_HEAD /* a heading or an empty line: not chosen, the cursor passes over it */,
       L_SAVE /* SAVE GAME (issue #6): its value is why not, if a save is refused now */,
       L_MODENT /* MODS: a mod (arg = its index), opens its page */, L_MODON /* the mod's ON / OFF (code mods) */,
       L_MODOPT /* a line of the mod's own (arg = mod << 8 | option) */,
       L_SLOTSAVE /* SAVE GAME > a manual slot (arg 1..10) */, L_SLOTLOAD /* LOAD GAME > a slot (arg 0 = AUTOSAVE) */,
       L_MP /* MULTIPLAYER: a line of gta2_mp.c (arg = MPL_*) */,
       L_PROF /* LOAD GAME: a profile (arg = slot) */, L_AREA /* a profile: start an area (arg = area << 4 | bonus) */,
       L_CHURCH /* a profile: its church save */, L_NAMEEDIT /* NEW GAME / RENAME: the name being typed */ };
enum { ACT_UNLOCK_AREAS = 1, ACT_RESTART_NOW, ACT_RESTART_LATER, ACT_EXIT_NO, ACT_EXIT_YES, ACT_RESUME, ACT_QUIT_YES,
       ACT_RESTART_YES, ACT_NO, ACT_QUITPROG_YES, ACT_TEST_PICTURE, ACT_DEBUG_SINK, ACT_DEBUG_BACK, ACT_OVERWRITE_YES,
       ACT_NEW_START, ACT_RENAME, ACT_RENAME_DONE, ACT_DELETE, ACT_DELETE_YES, ACT_PLAY_RESUME, ACT_PLAY_NEW,
       ACT_PLAY_LOAD, ACT_PLAY_SCORES };
enum { VOL_MUSIC, VOL_SFX };
enum { HOST_FRONTEND, HOST_PAUSE };
static int g_host = HOST_FRONTEND;   /* where the menu is drawn: the frontend's page 12 or the pause menu */

typedef struct { const char *label; int kind, arg; } mline;
typedef struct { const char *title; int parent; const mline *l; int n; } mpage;

/* the game's cheats (docs/re/frontend.md 9.2/9.3/10): flag bytes. The menu
 * only exists in the frontend, so every flag is set before a level starts;
 * the level-start ones (lives, respect, cash, score, jail card) are applied
 * by the game at each level start while on. */
typedef struct { const char *label; const char *key; uint32_t flag; int def; } cheat;
static const cheat g_cheats[] = {
    { "INVULNERABLE",        "cheat_invulnerable", 0x005EAD71u },
    { "ALL WEAPONS",         "cheat_all_weapons", 0x005EAD74u },
    { "KEEP WEAPONS",        "cheat_keep_weapons", 0x005EAD9Eu },
    { "INFINITE LIVES",      "cheat_infinite_lives", 0x005EAD61u },
    { "99 LIVES",            "cheat_99_lives", 0x005EAD8Fu },
    { "NO POLICE",           "cheat_no_police", 0x005EAD5Eu },
    { "MAX RESPECT",         "cheat_max_respect", 0x005EAD8Au },
    { "200000 CASH",         "cheat_cash", 0x005EAD97u },
    { "9999999 POINTS",      "cheat_points", 0x005EADA6u },
    { "JAIL FREE CARD",      "cheat_jail_card", 0x005EAD83u },
    { "DOUBLE DAMAGE",       "cheat_double_damage", 0x005EAD65u },
    { "INVISIBILITY",        "cheat_invisibility", 0x005EAD8Eu },
    { "FREE SHOPPING",       "cheat_free_shopping", 0x005EAD84u },
    { "ENDLESS ELECTROGUN",  "cheat_electrogun", 0x005EAD70u },
    { "ENDLESS FLAMETHROWER", "cheat_flamethrower", 0x005EAD9Bu },
    { "BLOOD",               "cheat_blood", 0x005EAD51u, 1 },   /* blood pools under the dead: on by default */
    { "ELVIS PEDS",          "cheat_elvis", 0x005EAD9Fu },
    { "NAKED PEDS",          "cheat_naked", 0x005EADA0u },
};
#define N_CHEATS ((int)(sizeof g_cheats / sizeof g_cheats[0]))
#define CHEAT_BLOOD 15   /* g_cheats' BLOOD: its line is on ENHANCEMENTS > GORE, not on CHEATS (maintainer 2026-12-03) */

/* Android: no DISPLAY MODE (always full screen; the maintainer's rule for every Android port); SHADERS there too
 * since 2026-11-26 (the APK carries librashader, packs come in through BACK > Settings > Shaders) */
static const mline l_root[] = {
    { "RENDERING", L_PAGE, VP_DISPLAY }, { "SHADERS", L_PAGE, VP_SHADERS },
    { "PERFORMANCE", L_PAGE, VP_PERF }, { "SOUND", L_PAGE, VP_SOUND },
    { "CONTROLS", L_PAGE, VP_CONTROLS }, { "ENHANCEMENTS", L_PAGE, VP_GAMEPLAY },
    /* MODS second to last, CHEATS last (maintainer 2026-12-03) */
    { "MODS", L_PAGE, VP_MODS },   /* mods/<folder>/mod.ini; code mods switched ON here (src/mods/gta2_mods.c) */
    { "CHEATS", L_PAGE, VP_CHEATS },
};
static const mline l_sound[] = {
    { "MUSIC VOLUME", L_VOL, VOL_MUSIC }, { "EFFECTS VOLUME", L_VOL, VOL_SFX },
    { "CUSTOM SOUNDTRACK", L_PAGE, VP_SOUNDTRACK },
};
/* the MIXTAPE radio station's music (maintainer 2026-11-26) */
static const mline l_soundtrack[] = { { "SOURCE", L_MTSRC, 0 }, { "PLAYBACK MODE", L_MTMODE, 0 } };
static const mline l_display[] = {
#ifndef __ANDROID__
    { NULL, L_OPT, OPT_DISPLAY_MODE },
#endif
    { NULL, L_OPT, OPT_RENDER_RES }, { NULL, L_OPT, OPT_TEXTURE_FILTER },
    { NULL, L_OPT, OPT_FRAME_RATE }, { NULL, L_OPT, OPT_ASPECT },   /* FRAME RATE before ASPECT RATIO (maintainer 2026-11-26) */
    { NULL, L_OPT, OPT_PAUSE_BACK }, { NULL, L_OPT, OPT_MENU_STYLE },
    { NULL, L_OPT, OPT_OPTS_STYLE },
};
static const mline l_perf[] = {
    { NULL, L_OPT, OPT_VSYNC }, { NULL, L_OPT, OPT_PERF_FPS }, { NULL, L_OPT, OPT_PERF_FRAMETIME },
    { NULL, L_OPT, OPT_PERF_SPEED },
};
static mline l_cheats[N_CHEATS + 4];
static mline l_controls[14];   /* built by controls_sync */
/* ENHANCEMENTS > ANALOGUE STEERING (PR #7's car steering, maintainer 2026-11-28: a switch with his choices) */
static const mline l_analogue[] = {   /* ENHANCEMENTS > ANALOGUE (v0.9.1): steering, pedals, walking */
    { "STEERING", L_HEAD, 0 },
    { NULL, L_OPT, OPT_ANALOGUE_STEERING },
    { NULL, L_OPT, OPT_STEER_PRESET }, { NULL, L_OPT, OPT_STEER_DEAD }, { NULL, L_OPT, OPT_STEER_CURVE },
    { NULL, L_OPT, OPT_STEER_HOLD }, { "", L_HEAD, 0 },
    { "PEDALS", L_HEAD, 0 },
    { NULL, L_OPT, OPT_ANALOGUE_TRIGGERS }, { NULL, L_OPT, OPT_PEDAL_DEAD }, { NULL, L_OPT, OPT_PEDAL_FULL },
    { "", L_HEAD, 0 },
    { "WALKING", L_HEAD, 0 },
    { NULL, L_OPT, OPT_WALK_PRESET }, { NULL, L_OPT, OPT_WALK_DEAD },
};
/* ENHANCEMENTS > SPRINT (maintainer 2026-11-28: a page of its own as the minimap - SPRINT on / off, the PRESET, then the
 * bar: on / off and its position) */
static const mline l_sprintbar[] = {
    { NULL, L_OPT, OPT_SPRINT }, { NULL, L_OPT, OPT_SPRINT_PRESET },
    { NULL, L_OPT, OPT_SPRINT_BAR }, { NULL, L_OPT, OPT_SPRINT_BAR_X }, { NULL, L_OPT, OPT_SPRINT_BAR_Y },
};
/* ENHANCEMENTS > DAY / NIGHT (maintainer 2026-11-28): the cycle on / off, PRESET 1 / 2 / 3 / CUSTOM, then each phase's
 * length in seconds: OFF skips it, 0 keeps the game in that phase (the others go OFF; gta2_options.c) */
static const mline l_daynight[] = {
    { NULL, L_OPT, OPT_DAY_NIGHT }, { NULL, L_OPT, OPT_DAY_PRESET },
    { NULL, L_OPT, OPT_DAY_SECS }, { NULL, L_OPT, OPT_SUNSET_SECS }, { NULL, L_OPT, OPT_NIGHT_SECS },
    { NULL, L_OPT, OPT_SUNRISE_SECS },
};
/* (BUTTON STYLE on this page: SELECT steps it, maintainer 2026-12-18 - see gta2_menu_input) */
static const mline l_padview[] = { { "VIEW", L_PADVIEW, 0 } };

static int g_pv_car;   /* CONTROLLER LAYOUT shows IN A CAR */
static mline l_overview[32];
/* CUSTOM MAPPING (as option-p): DEVICE on top, then every function and its
 * button / key; Enter waits for the new one (5 s, keyboard Esc cancels) */
static mline l_mapping[48];   /* DEVICE, PROFILE, an empty line, the groups (gta2_bind_row) */
/* SHADERS (RetroArch slang; gta2_shaders.c) and its preset browser */
/* the N64 recomps' layout: Shader / Shader selection > / Shader resolution / Shader parameters > */
/* + TAKE TEST PICTURE in the pause menu only (the game's picture behind it; maintainer 2026-11-26: the test picture
 * comes from the player's own game, none is shipped) */
static const mline l_shaders[] = { { "SHADER", L_SHON, 0 }, { "SHADER SELECTION", L_SHPRESET, 0 },
                                   { "SHADER RESOLUTION", L_SHRES, 0 }, { "SHADER PARAMETERS", L_SHPARAMS, 0 },
                                   { "TAKE TEST PICTURE", L_ACTION, ACT_TEST_PICTURE } };
int g_gta2_test_grab;
static mline l_shparams[128];
static mline l_browse[1024];
static char g_browse_title[64] = "SHADER PACKS";
/* MODS (src/mods/gta2_mods.c): the list, then one mod's page (its switch, state, info lines, its own lines) */
static mline l_mods[66], l_mod[48];
static char g_mod_title[48] = "MOD", g_mod_state[64];
static int g_mod_sel;
static const gta2_shader_item *g_browse_items;
/* ENHANCEMENTS (was GAMEPLAY, renamed by the maintainer 2026-11-27; VP_GAMEPLAY keeps its name in the code) */
/* Its order (maintainer 2026-11-27): LANGUAGE, MINIMAP, MANUAL CAMERA, then the rest; no CAMERA DISTANCE line
 * (the camera buttons set it). LANGUAGE has no sub-page; leaving the page with a language other than the one
 * the game started with opens the pop-up RESTART? (RESTART NOW / RESTART LATER) - every time */
/* 2026-11-28 (maintainer): the lines with a page of their own first (after SPRINT), the other choices, then the ON / OFF
 * switches - "first the complicated options, then the on / off switches" */
/* ENHANCEMENTS > WEATHER (maintainer 2026-12-06): made of the game's own pictures; WEATHER ON / OFF, the MODE, the FOG's strength, then BY TIME OF DAY's
 * choice per phase; rain, snow, thunderstorm later */
static const mline l_weather[] = { { NULL, L_OPT, OPT_WEATHER }, { NULL, L_OPT, OPT_WEATHER_MODE }, { NULL, L_OPT, OPT_WEATHER_FOG },
                                   { NULL, L_OPT, OPT_WEATHER_DAY }, { NULL, L_OPT, OPT_WEATHER_SUNSET },
                                   { NULL, L_OPT, OPT_WEATHER_NIGHT }, { NULL, L_OPT, OPT_WEATHER_SUNRISE } };
static const mline l_gameplay[] = { { "LANGUAGE", L_LANG, 0 }, { "MINIMAP", L_PAGE, VP_MINIMAP },
                                    { "SPRINT", L_PAGE, VP_SPRINTBAR },
                                    { "DAY / NIGHT", L_PAGE, VP_DAYNIGHT },
                                    { "WEATHER", L_PAGE, VP_WEATHER },
                                    { "ANALOGUE", L_PAGE, VP_ANALOGUE },   /* PR #7: steering, pedals, walking */
                                    { "CAMERA", L_PAGE, VP_CAMERA },
                                    { "GORE", L_PAGE, VP_GORE },
                                    { "EXPLOSIONS", L_PAGE, VP_BLAST },   /* issue #30: debris, smoke, scorch (2026-12-18) */
                                    { "RADIO", L_PAGE, VP_RADIO },   /* the RADIO: TUNE KNOB / LIST, REMEMBER (2026-12-05) */
                                    { NULL, L_OPT, OPT_PEDESTRIANS }, { NULL, L_OPT, OPT_TRAFFIC },
                                    { NULL, L_OPT, OPT_LIGHTING },        /* ORIGINAL / ENHANCED (docs/re/lighting.md) */
                                    { NULL, L_OPT, OPT_SAVE_ANYWHERE },   /* SAVE GAME / LOAD GAME (issue #6) */
                                    { NULL, L_OPT, OPT_AUTOSAVE },        /* an autosave when a job starts */
                                    { NULL, L_OPT, OPT_PUNCH },           /* PR #7: X on foot, CUSTOM MAPPING */
                                    { NULL, L_OPT, OPT_JUMP_ASSIST },     /* a jump a little further (Android #10) */
                                    };
/* ENHANCEMENTS > CAMERA (maintainer 2026-12-03): MANUAL CAMERA (+ the fixed camera, issue #6), its distances on foot and
 * in a car (issues #17, #18; the camera buttons step the one of the moment), CAMERA PAN (PR #7: SPECIAL 2 + right stick) */
static const mline l_camera[] = { { NULL, L_OPT, OPT_MANUAL_CAMERA }, { NULL, L_OPT, OPT_CAMERA_DISTANCE },
                                  { NULL, L_OPT, OPT_CAMERA_DISTANCE_CAR }, { NULL, L_OPT, OPT_CAMERA_SPEED },
                                  { NULL, L_OPT, OPT_CAR_CAMERA }, { NULL, L_OPT, OPT_LOOKAHEAD },
                                  { NULL, L_OPT, OPT_ZOOM_SPEED }, { NULL, L_OPT, OPT_IZOOM },
                                  { NULL, L_OPT, OPT_IZOOM_CAR },
                                  { NULL, L_OPT, OPT_CAMERA_PAN } };
/* ENHANCEMENTS > RADIO (maintainer 2026-12-05): hold RADIO NEXT for the car radio - turning the TUNE KNOB or a LIST;
 * REMEMBER RADIO STATION */
static const mline l_radio[] = { { NULL, L_OPT, OPT_RADIO_STYLE }, { NULL, L_OPT, OPT_RADIO_REMEMBER },
                                 { NULL, L_OPT, OPT_RADIO_OFF }, { NULL, L_OPT, OPT_RADIO_DOUBLE } };
/* ENHANCEMENTS > GORE (maintainer 2026-12-03): the bodies, the pools, the tracks - each on its own */
/* BLOOD first: the game's own blood switch (do_blood); OFF = no blood at all, so no pools and no tracks either */
/* ENHANCEMENTS > EXPLOSIONS (issue #30, maintainer 2026-12-18; gta2_blast.c): only pictures, the game is untouched */
/* (maintainer 2026-12-18) in the order a blast shows them: its cloud, the smoke after it, the mark on the ground, the
 * pieces */
static const mline l_blast[] = { { NULL, L_OPT, OPT_BLAST_CLOUD }, { NULL, L_OPT, OPT_BLAST_SMOKE },
                                 { NULL, L_OPT, OPT_SCORCH }, { NULL, L_OPT, OPT_DEBRIS } };
static const mline l_gore[] = { { "BLOOD", L_CHEAT, CHEAT_BLOOD }, { NULL, L_OPT, OPT_KEEP_BODIES }, { NULL, L_OPT, OPT_BIG_POOLS },
                                { NULL, L_OPT, OPT_MORE_BLOOD }, { NULL, L_OPT, OPT_FOOTPRINTS },
                                { NULL, L_OPT, OPT_BLOOD_TRACKS },
                                { NULL, L_OPT, OPT_TRACKS_NPC }, { NULL, L_OPT, OPT_TRACKS_PLAYER }, { NULL, L_OPT, OPT_DRIFT_BLOOD }, { NULL, L_OPT, OPT_DRIFT_PLAYER },
                                { NULL, L_OPT, OPT_TRACKS_LEN } };
/* GAMEPLAY > MINIMAP (maintainer 2026-11-27): the radar's look, then an ON/OFF switch per element */
static const mline l_minimap[] = {
    { NULL, L_OPT, OPT_MINIMAP }, { NULL, L_OPT, OPT_MINIMAP_SIZE }, { NULL, L_OPT, OPT_MINIMAP_ZOOM }, { NULL, L_OPT, OPT_MINIMAP_SHAPE },
    { NULL, L_OPT, OPT_MINIMAP_X }, { NULL, L_OPT, OPT_MINIMAP_Y },
    { NULL, L_OPT, OPT_PAUSE_MAP }, { NULL, L_OPT, OPT_MAP_STYLE }, { NULL, L_OPT, OPT_NAV_ARROWS }, { NULL, L_OPT, OPT_ARROW_DIST }, { NULL, L_OPT, OPT_ARROW_PLACE }, { NULL, L_OPT, OPT_TUTORIAL_ARROWS },
    { NULL, L_OPT, OPT_EXIT_ARROW }, { NULL, L_OPT, OPT_GANG_ARROW_ALPHA }, { NULL, L_OPT, OPT_GANG_MAP_ALPHA },
    { NULL, L_OPT, OPT_BLIP_MISSIONS }, { NULL, L_OPT, OPT_BLIP_PLACES }, { NULL, L_OPT, OPT_BLIP_TOKENS },
    { NULL, L_OPT, OPT_BLIP_WEAPONS }, { NULL, L_OPT, OPT_BLIP_BONUSES }, { NULL, L_OPT, OPT_BLIP_FRENZY },
    { NULL, L_OPT, OPT_BLIP_POLICE },
};
static const mline l_lang_restart[] = { { "RESTART NOW", L_ACTION, ACT_RESTART_NOW },
                                        { "RESTART LATER", L_ACTION, ACT_RESTART_LATER } };
static int g_map_keyboard;          /* DEVICE: 0 controller, 1 keyboard */
static int g_wait = -1;             /* function waiting for a button / key */
static int g_name_editing;          /* NEW GAME / RENAME: a name is being typed */
#define KEY_K 0x25u                 /* DirectInput K */
/* A letter is typed now (a name, the letter code, the game's own name entry) or a key is being bound: K is then a key
 * like any other, not CONFIRM */
static int menu_typing(uint32_t f)
{
    return g_wait >= 0 || g_name_editing || gta2_mp_editing() ||
           (f && wr_mem_valid(f + 0x110u, 4) && wr_rd32(f + 0x110u) == 3);
}
static uint32_t g_wait_t0;
static uint64_t g_wait_pad_base;    /* held when the wait began */
static uint8_t g_wait_key_base[256];
static int g_wait_hold;   /* after a pad binding: ignore keys until released */
static int g_wait_first = -1;   /* the button held first: a second one makes a combination, its release alone a plain binding */
/* EXIT GAME? - B / Esc on the main menu and EXIT GAME ask first (maintainer
 * 2026-11-26; the game quit at once, through the credits) */
static const mline l_exit[] = { { "NO", L_ACTION, ACT_EXIT_NO }, { "YES", L_ACTION, ACT_EXIT_YES } };
/* v0.9.1 (maintainer 2026-11-28): a short pop-up the first time CUSTOM MAPPING is opened (settings.ini news_combos = 1
 * afterwards), instead of a hint on the page; OK / back go on to CUSTOM MAPPING */
static const mline l_news[] = { { "DID YOU KNOW YOU CAN NOW", L_HEAD, 0 }, { "USE BUTTON COMBINATIONS?", L_HEAD, 0 },
                                { "", L_HEAD, 0 }, { "OK", L_BACK, 0 } };
/* the pause menu over the game (START / Esc in play; maintainer 2026-11-26) */
/* + SAVE GAME under RESUME (save anywhere, issue #6; maintainer 2026-11-28: in the pause menu during play) */
static const mline l_pause[] = {
    { "RESUME", L_ACTION, ACT_RESUME }, { "SAVE GAME", L_SAVE, 0 }, { "RESTART AREA", L_PAGE, VP_RESTART },
    { "RECOMP OPTIONS", L_PAGE, VP_ROOT }, { "EXIT GAME", L_PAGE, VP_QUITPROG },   /* swapped (maintainer 2026-11-28) */
    { "EXIT TO MAIN MENU", L_PAGE, VP_QUIT },
};
/* ... with MINIMAP > PAUSE MAP on: MAP under RESUME, the whole district (maintainer 2026-11-27) */
static const mline l_pause_map[] = {
    { "RESUME", L_ACTION, ACT_RESUME }, { "SAVE GAME", L_SAVE, 0 }, { "MAP", L_PAGE, VP_MAP },
    { "RESTART AREA", L_PAGE, VP_RESTART },
    { "RECOMP OPTIONS", L_PAGE, VP_ROOT }, { "EXIT GAME", L_PAGE, VP_QUITPROG },
    { "EXIT TO MAIN MENU", L_PAGE, VP_QUIT },
};
static const mline l_map[] = { { "BACK", L_BACK, 0 } };
static const mline l_quitprog[] = { { "NO", L_ACTION, ACT_NO }, { "YES", L_ACTION, ACT_QUITPROG_YES } };
static const mline l_quit[] = { { "NO", L_ACTION, ACT_NO }, { "YES", L_ACTION, ACT_QUIT_YES } };
static const mline l_restart[] = { { "NO", L_ACTION, ACT_NO }, { "YES", L_ACTION, ACT_RESTART_YES } };
/* save slots (maintainer 2026-12-04): SAVE GAME opens SLOT 1-10 (a used one asks OVERWRITE?), LOAD GAME in the main
 * menu AUTOSAVE + SLOT 1-10, each loadable on its own; the values say EMPTY or the district and when */
static const mline l_saveslots[] = {
    { "SAVE 1", L_SLOTSAVE, 1 }, { "SAVE 2", L_SLOTSAVE, 2 }, { "SAVE 3", L_SLOTSAVE, 3 }, { "SAVE 4", L_SLOTSAVE, 4 },
    { "SAVE 5", L_SLOTSAVE, 5 }, { "SAVE 6", L_SLOTSAVE, 6 }, { "SAVE 7", L_SLOTSAVE, 7 }, { "SAVE 8", L_SLOTSAVE, 8 },
    { "SAVE 9", L_SLOTSAVE, 9 }, { "SAVE 10", L_SLOTSAVE, 10 },
};
static const mline l_overwrite[] = { { "NO", L_ACTION, ACT_NO }, { "YES", L_ACTION, ACT_OVERWRITE_YES } };
static const mline l_loadslots[] = {
    { "AUTOSAVE", L_SLOTLOAD, 0 },
    { "SAVE 1", L_SLOTLOAD, 1 }, { "SAVE 2", L_SLOTLOAD, 2 }, { "SAVE 3", L_SLOTLOAD, 3 }, { "SAVE 4", L_SLOTLOAD, 4 },
    { "SAVE 5", L_SLOTLOAD, 5 }, { "SAVE 6", L_SLOTLOAD, 6 }, { "SAVE 7", L_SLOTLOAD, 7 }, { "SAVE 8", L_SLOTLOAD, 8 },
    { "SAVE 9", L_SLOTLOAD, 9 }, { "SAVE 10", L_SLOTLOAD, 10 },
};
static int g_slot_pick;   /* OVERWRITE?: the slot asked about */
/* MULTIPLAYER (M9.3): the lines come from gta2_mp.c, rebuilt every frame (players come and go) */
static mline l_mp[48];
static int g_main_n = 3;   /* the main menu's lines: EXIT GAME is the last */
/* LOAD GAME > the profiles > a profile (areas, then saves); NEW GAME; RENAME; DELETE? (maintainer 2026-12-05: the PLAY
 * page dissolved; the game's own look) */
static mline l_profiles[GTA2_PROFILES + 2];
static mline l_profile[40];
static char g_prof_title[16], g_prof_names[GTA2_PROFILES][16], g_area_names[16][28];
static int g_prof_slot = -1;   /* the profile its page / RENAME / DELETE are about; NEW GAME's new slot */
static int g_profile_from_list;   /* the profile's page came from the profile list (else: the only profile) */
/* PLAY (maintainer 2026-12-05, back as a category): RESUME GAME (only with a save), NEW GAME, LOAD GAME */
static mline l_play[4];
static char g_name_buf[10];    /* NEW GAME / RENAME: the name being typed */
static const mline l_newgame[] = { { "NAME", L_NAMEEDIT, 0 }, { "START DOWNTOWN", L_ACTION, ACT_NEW_START },
                                   { "CANCEL", L_ACTION, ACT_NO } };
static const mline l_rename[] = { { "NAME", L_NAMEEDIT, 0 }, { "DONE", L_ACTION, ACT_RENAME_DONE },
                                  { "CANCEL", L_ACTION, ACT_NO } };
static const mline l_delprof[] = { { "NO", L_ACTION, ACT_NO }, { "YES", L_ACTION, ACT_DELETE_YES } };

static mpage g_pages[VP_COUNT] = {
    [VP_ROOT]    = { "RECOMP OPTIONS", -1, l_root, (int)(sizeof l_root / sizeof l_root[0]) },
    [VP_SOUND]   = { "SOUND", VP_ROOT, l_sound, (int)(sizeof l_sound / sizeof l_sound[0]) },
    [VP_SOUNDTRACK] = { "CUSTOM SOUNDTRACK", VP_SOUND, l_soundtrack, 2 },
    [VP_DISPLAY] = { "RENDERING", VP_ROOT, l_display, (int)(sizeof l_display / sizeof l_display[0]) },
    [VP_PERF]    = { "PERFORMANCE", VP_ROOT, l_perf, 4 },
    [VP_CONTROLS] = { "CONTROLS", VP_ROOT, l_controls, 6 },
    [VP_ANALOGUE] = { "ANALOGUE", VP_GAMEPLAY, l_analogue, (int)(sizeof l_analogue / sizeof l_analogue[0]) },
    [VP_SPRINTBAR] = { "SPRINT", VP_GAMEPLAY, l_sprintbar, (int)(sizeof l_sprintbar / sizeof l_sprintbar[0]) },
    [VP_DAYNIGHT] = { "DAY / NIGHT", VP_GAMEPLAY, l_daynight, (int)(sizeof l_daynight / sizeof l_daynight[0]) },
    [VP_WEATHER] = { "WEATHER", VP_GAMEPLAY, l_weather, (int)(sizeof l_weather / sizeof l_weather[0]) },
    [VP_CAMERA]  = { "CAMERA", VP_GAMEPLAY, l_camera, (int)(sizeof l_camera / sizeof l_camera[0]) },
    [VP_RADIO]   = { "RADIO", VP_GAMEPLAY, l_radio, (int)(sizeof l_radio / sizeof l_radio[0]) },
    [VP_BLAST]   = { "EXPLOSIONS", VP_GAMEPLAY, l_blast, (int)(sizeof l_blast / sizeof l_blast[0]) },
    [VP_GORE]    = { "GORE", VP_GAMEPLAY, l_gore, (int)(sizeof l_gore / sizeof l_gore[0]) },
    [VP_PADVIEW] = { "CONTROLLER LAYOUT", VP_CONTROLS, l_padview, 1 },
    [VP_OVERVIEW] = { "CONTROL OVERVIEW", VP_CONTROLS, l_overview, 0 },
    [VP_MAPPING] = { "CUSTOM MAPPING", VP_CONTROLS, l_mapping, 0 },
    [VP_GAMEPLAY] = { "ENHANCEMENTS", VP_ROOT, l_gameplay, (int)(sizeof l_gameplay / sizeof l_gameplay[0]) },
    [VP_MINIMAP] = { "MINIMAP", VP_GAMEPLAY, l_minimap, (int)(sizeof l_minimap / sizeof l_minimap[0]) },
    [VP_LANG]    = { "RESTART?", VP_ROOT, l_lang_restart, 2 },   /* the pop-up after GAMEPLAY */
    [VP_SHADERS] = { "SHADERS", VP_ROOT, l_shaders, 4 },
    [VP_SHPARAMS] = { "SHADER PARAMETERS", VP_SHADERS, l_shparams, 0 },
    [VP_SHBROWSE] = { g_browse_title, VP_SHADERS, l_browse, 0 },
    [VP_CHEATS]  = { "CHEATS", VP_ROOT, l_cheats, 0 },
    [VP_EXIT]    = { "EXIT GAME?", -1, l_exit, 2 },
    [VP_NEWS]    = { "NEW FEATURE!", VP_MAPPING, l_news, (int)(sizeof l_news / sizeof l_news[0]) },
    [VP_PAUSE]   = { "PAUSED", -1, l_pause, (int)(sizeof l_pause / sizeof l_pause[0]) },
    [VP_MAP]     = { "MAP", VP_PAUSE, l_map, 1 },
    [VP_QUITPROG] = { "EXIT GAME?", VP_PAUSE, l_quitprog, 2 },
    [VP_QUIT]    = { "EXIT TO MAIN MENU?", VP_PAUSE, l_quit, 2 },
    [VP_RESTART] = { "RESTART AREA?", VP_PAUSE, l_restart, 2 },
    [VP_MODS]    = { "MODS", VP_ROOT, l_mods, 0 },
    [VP_MOD]     = { g_mod_title, VP_MODS, l_mod, 0 },
    [VP_MODRESTART] = { "RESTART?", VP_MODS, l_lang_restart, 2 },   /* a mod switched: RESTART NOW / LATER */
    [VP_SAVESLOTS] = { "SAVE GAME", VP_PAUSE, l_saveslots, GTA2_SAVE_SLOTS },
    [VP_OVERWRITE] = { "OVERWRITE?", VP_SAVESLOTS, l_overwrite, 2 },
    [VP_LOADSLOTS] = { "LOAD GAME", -1, l_loadslots, GTA2_SAVE_SLOTS + 1 },
    [VP_MP]      = { "MULTIPLAYER", -1, l_mp, 0 },
    [VP_MPLOBBY] = { "MULTIPLAYER GAME", VP_MP, l_mp, 0 },
    [VP_PLAY]    = { "PLAY", -1, l_play, 0 },
    [VP_PROFILES] = { "LOAD GAME", VP_PLAY, l_profiles, 0 },
    [VP_PROFILE] = { g_prof_title, VP_PLAY, l_profile, 0 },   /* parent: the profiles, or PLAY with one profile */
    [VP_NEWGAME] = { "NEW GAME", VP_PLAY, l_newgame, 3 },
    [VP_RENAME]  = { "RENAME PROFILE", VP_PROFILE, l_rename, 3 },
    [VP_DELPROF] = { "DELETE PROFILE?", VP_PROFILE, l_delprof, 2 },
};

/* ---- state --------------------------------------------------------------------------------- */

#define VISIBLE 9   /* lines shown at once; longer pages scroll */

static int g_vp = VP_ROOT, g_cur, g_top;
static int g_cur_of[VP_COUNT];   /* the line to return to */
static uint16_t g_last_page = 0xFFFF;
static uint32_t g_strbuf;        /* guest u16 text buffer */

/* languages: the game's own gxt files (Option\language, first letter) */
/* + the translations pak's (p r c n: drawn by src/gta2_text.c); 'j' = the game's own kanji path, never offered
 * (it needs a kanji.dat no edition ships). Names in the game font's letters. */
/* b = Portuguese (Brazil), t = Portuguese (Portugal) - maintainer 2026-12-04, issue #20; k = Korean 2026-12-18 */
static const char g_lang_code[] = "efgispbtrnck";
#define N_LANG 12
static const char *const g_lang_name[] = { "ENGLISH", "FRANCAIS", "DEUTSCH", "ITALIANO", "ESPANOL", "POLSKI",
                                           "PORTUGUES BR", "PORTUGUES PT", "RUSSKIJ", "NIHONGO", "ZHONGWEN",
                                           "HANGUGEO" };
static int g_lang_have[N_LANG], g_lang_start = -1, g_lang_sel;

static uint32_t fe(void) { return wr_rd32(FE_PTR); }
static uint32_t port_page(uint32_t f) { return f + FE_PAGES + PORT_PAGE * PAGE_SIZE; }

static uint32_t call_this(X86Ctx *ctx, uint32_t fn, uint32_t self, int n, const uint32_t *args)
{
    uint32_t ecx = ctx->r_ecx;
    ctx->r_ecx = self;
    uint32_t r = wr_call_guest(ctx, fn, n, args);
    ctx->r_ecx = ecx;
    return r;
}

/* ---- values ------------------------------------------------------------------------------- */

static uint32_t vol_get(int which)
{
    uint32_t v = 127;
    wr_reg_get_dword(REG_GTA2 "\\Sound", which == VOL_MUSIC ? "CDVol" : "SFXVol", &v);
    return v > 127 ? 127 : v;
}

static void vol_set(X86Ctx *ctx, int which, uint32_t v)
{
    wr_reg_set_dword(REG_GTA2 "\\Sound", which == VOL_MUSIC ? "CDVol" : "SFXVol", v);
    call_this(ctx, which == VOL_MUSIC ? FN_MUSIC_VOL : FN_SFX_VOL, AUDIO_OBJ, 1, &v);
}

static void lang_init(void)
{
    if (g_lang_start >= 0)
        return;
    char host[1200], name[32], cur[16] = "e";
    for (int i = 0; i < N_LANG; i++) {
        snprintf(name, sizeof name, "data\\%c.gxt", g_lang_code[i]);
        g_lang_have[i] = wr_path_resolve_read(name, host, sizeof host);
    }
    wr_reg_get_str(REG_GTA2 "\\Option", "language", cur, sizeof cur);
    g_lang_start = 0;
    for (int i = 0; i < N_LANG; i++)
        if (g_lang_code[i] == cur[0])
            g_lang_start = i;
    g_lang_sel = g_lang_start;
}

static void lang_step(int d)
{
    for (int k = 0; k < N_LANG; k++) {
        g_lang_sel = (g_lang_sel + d + N_LANG) % N_LANG;
        if (g_lang_have[g_lang_sel])
            break;
    }
    char v[2] = { g_lang_code[g_lang_sel], 0 };
    wr_reg_set_str(REG_GTA2 "\\Option", "language", v);
}

static int cheat_on(int i) { return wr_rd8(g_cheats[i].flag) != 0; }

/* the cheats are the profile's own (maintainer 2026-12-05: not carried from one profile to the next): settings.ini
 * prof<slot>_cheat_*; BLOOD (a GORE setting) stays one for all */
static void cheat_key(int i, char *out, size_t cap)
{
    if (i == CHEAT_BLOOD)
        snprintf(out, cap, "%s", g_cheats[i].key);
    else
        snprintf(out, cap, "prof%d_%s", gta2_prof_current(), g_cheats[i].key);
}

static void cheat_set(int i, int on)
{
    char key[48];
    cheat_key(i, key, sizeof key);
    wr_wr8(g_cheats[i].flag, (uint8_t)(on != 0));
    wr_settings_set_int(key, on != 0);
}

/* the SOURCE choice: -1 = ALL ALBUMS, else the album */
static int mt_source_index(void)
{
    const char *k = wr_settings_get("mixtape_source", "all");
    for (int i = 0; i < gta2_mixtape_album_count(); i++)
        if (!strcmp(k, gta2_mixtape_album_key(i)))
            return i;
    return -1;
}

/* what the game's font draws: upper case letters, digits, space, a few marks */
static void upper_text(const char *s, char *out, size_t cap)
{
    size_t k = 0;
    for (; *s && k + 1 < cap && k < 40; s++) {
        unsigned char c = (unsigned char)*s;
        char o = c < 0x80 && (isalnum(c) || c == '.' || c == ':' || c == '-' || c == ',' || c == '\'') ? (char)toupper(c) : ' ';
        if (o == ' ' && (!k || out[k - 1] == ' '))
            continue;
        out[k++] = o;
    }
    while (k && out[k - 1] == ' ')
        k--;
    out[k] = 0;
}

/* DAY / NIGHT, CUSTOM (maintainer 2026-11-28): a phase's length is entered as minutes, then seconds - OK on the line starts
 * with the minutes (they blink), OK again the seconds, OK again ends; left / right change the blinking part, B / up / down
 * end it too. Without it left / right step the length as before (down to 0 and OFF). */
static int g_dn_edit;   /* 0 = not editing, 1 = minutes, 2 = seconds (the current line) */
static int dn_custom_line(const mline *l)
{
    return l->kind == L_OPT && l->arg >= OPT_DAY_SECS && l->arg <= OPT_SUNRISE_SECS && opt_get(OPT_DAY_PRESET) == DPRESET_CUSTOM;
}
/* the page's hint: how long a whole day lasts (the four lengths added up); CUSTOM also how the lengths work */
static void dn_hint(const char **h0, const char **h1, const char **h2)
{
    static char b[40];
    int secs = 0, forever = 0;
    for (int i = 0; i < 4; i++) {
        int c = opt_get(OPT_DAY_SECS + i);   /* 0 = OFF, 1 = 0 (for good), k = k-1 s */
        forever |= c == 1;
        secs += c > 1 ? c - 1 : 0;
    }
    if (forever)
        snprintf(b, sizeof b, "ONE PHASE FOR GOOD");
    else if (!secs)
        snprintf(b, sizeof b, "ALWAYS DAY");
    else if (opt_get(OPT_DAY_PRESET) == DPRESET_CUSTOM)
        snprintf(b, sizeof b, "A DAY LASTS %d MIN %d S", secs / 60, secs % 60);
    else
        snprintf(b, sizeof b, "A DAY LASTS %d MINUTES", (secs + 30) / 60);
    *h0 = b;
    *h1 = *h2 = NULL;
    if (opt_get(OPT_DAY_PRESET) == DPRESET_CUSTOM) {
        *h1 = g_dn_edit == 2 ? "OK WHEN DONE" : g_dn_edit ? "OK FOR SECONDS" : "OK SETS MIN AND S";
        *h2 = "0 KEEPS THAT PHASE";
    }
}
static void dn_step(const mline *l, int d)
{
    static uint32_t last, start;   /* held: 5 at a time after 2 s */
    uint32_t now = wr_time_ms();
    if (now - last > 200)
        start = now;
    last = now;
    int step = now - start > 2000 ? 5 : 1;
    int c = opt_get(l->arg), secs = c <= 1 ? 0 : c - 1;   /* OFF counts as 0 */
    int m = secs / 60, sec = secs % 60;
    if (g_dn_edit == 1)
        m += d * step;
    else
        sec += d * step;
    m = m < 0 ? 0 : m > 120 ? 120 : m;
    sec = sec < 0 ? 0 : sec > 59 ? 59 : sec;
    if (m == 120)
        sec = 0;   /* 120 MIN at most */
    secs = m * 60 + sec;
    opt_set(l->arg, secs ? secs + 1 : 1);   /* 0 = that phase for good */
}

/* "LABEL" + value for a line */
static void line_value(const mline *l, char *v, size_t cap)
{
    v[0] = 0;
    switch (l->kind) {
    case L_OPT:
        if (g_dn_edit && dn_custom_line(l) && l == &g_pages[g_vp].l[g_cur]) {   /* the part being entered blinks */
            int c = opt_get(l->arg), secs = c <= 1 ? 0 : c - 1;
            int off = (wr_time_ms() / 300) & 1;
            char m[8], sc[8];
            snprintf(m, sizeof m, "%d", secs / 60);
            snprintf(sc, sizeof sc, "%d", secs % 60);
            if (off)
                for (char *q = g_dn_edit == 1 ? m : sc; *q; q++)
                    *q = ' ';
            snprintf(v, cap, "%s MIN %s S", m, sc);
            break;
        }
        snprintf(v, cap, "%s", opt_choice_label(l->arg, opt_get(l->arg)));
        break;
    case L_VOL: snprintf(v, cap, "%u", (vol_get(l->arg) * 10 + 63) / 127); break;
    case L_CHEAT: snprintf(v, cap, "%s", cheat_on(l->arg) ? "ON" : "OFF"); break;
    case L_LANG: snprintf(v, cap, "%s", g_lang_name[g_lang_sel]); break;
    case L_DEVICE: snprintf(v, cap, "%s", g_map_keyboard ? "KEYBOARD" : "CONTROLLER"); break;
    case L_PROFILE:
        if (gta2_bind_profile())
            snprintf(v, cap, "%d", gta2_bind_profile());
        else
            snprintf(v, cap, "STOCK");
        break;
    case L_SHON: snprintf(v, cap, "%s", gta2_shader_on() ? "ON" : "OFF"); break;
    case L_SHPRESET: gta2_shader_preset_name(v, cap); snprintf(v + strlen(v), cap - strlen(v), " >"); break;
    case L_SHRES: snprintf(v, cap, "%s", (const char *[]){ "ORIGINAL", "2X", "FULL" }[gta2_shader_resolution()]); break;
    case L_SHPARAMS: snprintf(v, cap, ">"); break;
    case L_SHPARAM: gta2_shader_param_value(l->arg, v, cap); break;
    case L_PADVIEW: snprintf(v, cap, "%s", g_pv_car ? "< IN A CAR >" : "< ON FOOT >"); break;
    case L_MTSRC: {
        if (!gta2_mixtape_album_count()) {
            snprintf(v, cap, "NO MUSIC IN MEDIA");
            break;
        }
        int a = mt_source_index();
        upper_text(a < 0 ? "ALL ALBUMS" : gta2_mixtape_album_name(a), v, cap);
        break;
    }
    case L_MTMODE:
        snprintf(v, cap, "%s", strcmp(wr_settings_get("mixtape_mode", "order"), "shuffle") ? "IN ORDER" : "SHUFFLE");
        break;
    case L_MODENT:   /* a mod with code: ON / OFF (as it will be at the next start); a data mod: just its page */
        snprintf(v, cap, "%s", gta2_mods_has_code(l->arg) ? (gta2_mods_on(l->arg) ? "ON" : "OFF") : ">");
        break;
    case L_MODON: snprintf(v, cap, "%s", gta2_mods_on(l->arg) ? "ON" : "OFF"); break;
    case L_MP: gta2_mp_line_value(l->arg, v, cap); break;
    case L_MODOPT: snprintf(v, cap, "%s", gta2_mods_opt_choice(l->arg >> 8, l->arg & 0xFF)); break;
    case L_SLOTSAVE:
    case L_SLOTLOAD: gta2_saveany_slot_info(l->arg, v, cap); break;
    case L_CHURCH: gta2_prof_church_info(g_prof_slot, v, cap); break;
    case L_NAMEEDIT:
        if (g_vp == VP_NEWGAME && g_prof_slot < 0)
            snprintf(v, cap, "ALL 8 PROFILES USED");
        else
            snprintf(v, cap, "%s%s", g_name_buf, g_name_editing && (wr_time_ms() / 400) & 1 ? "_" : "");
        break;
    case L_PROF: if (l->arg == gta2_prof_current()) snprintf(v, cap, "LAST PLAYED"); break;
    case L_SAVE: {   /* why a save is refused now (empty = allowed) */
        const char *why = gta2_saveany_refusal();
        snprintf(v, cap, "%s", why ? why : "");
        break;
    }
    case L_OVR:
        if (gta2_overview_is_head(l->arg))
            snprintf(v, cap, "CONTROLLER %s   |   %s%s", opt_choice_label(OPT_CONTROL_SCHEME, opt_get(OPT_CONTROL_SCHEME)),
                     opt_get(OPT_KEY_SCHEME) == 2 ? "" : "KEYBOARD ", opt_choice_label(OPT_KEY_SCHEME, opt_get(OPT_KEY_SCHEME)));
        else
            gta2_overview_value(l->arg, v, cap);
        break;
    case L_BIND: {
        /* two bindings per function (maintainer 2026-12-03): the second shows only when there is one; while waiting,
         * a press adds the second ("A / PRESS A BUTTON") or replaces them ("PRESS A BUTTON") */
        char b[2][48];
        for (int k = 0; k < 2; k++)
            gta2_bind_value(g_map_keyboard, l->arg, k, b[k], sizeof b[k]);
        const char *press = g_map_keyboard ? "PRESS A KEY" : "PRESS A BUTTON";
        char w[48];
        if (g_wait == l->arg && g_wait_first >= 0)
            snprintf(w, sizeof w, "%s + ?", wr_pad_control_name(g_wait_first));
        else
            snprintf(w, sizeof w, "%s", press);
        if (g_wait == l->arg)
            snprintf(v, cap, gta2_bind_column_get() ? "%s / %s" : "%.0s%s", b[0], w);
        else if (strcmp(b[1], "-"))
            snprintf(v, cap, "%s / %s", b[0], b[1]);
        else
            snprintf(v, cap, "%s", b[0]);
        break;
    }
    default: break;
    }
}

static void build_browse_page(void)
{
    int n = gta2_shader_browse(&g_browse_items);
    if (n > (int)(sizeof l_browse / sizeof l_browse[0]))
        n = (int)(sizeof l_browse / sizeof l_browse[0]);
    for (int i = 0; i < n; i++)
        l_browse[i] = (mline){ g_browse_items[i].label, L_SHITEM, i };
    if (!n)   /* no pack yet: one line saying so (an empty page crashed - the cursor went to -1) */
        l_browse[n++] = (mline){ "NO SHADER PACKS IN THE SHADER FOLDER", L_ACTION, 0 };
    g_pages[VP_SHBROWSE].n = n;
    gta2_shader_dir_title(g_browse_title, sizeof g_browse_title);
}

/* the preset's parameters; one line saying why when there are none */
static void build_params_page(void)
{
    int n = gta2_shader_params();
    if (n > (int)(sizeof l_shparams / sizeof l_shparams[0]))
        n = (int)(sizeof l_shparams / sizeof l_shparams[0]);
    for (int i = 0; i < n; i++)
        l_shparams[i] = (mline){ NULL, L_SHPARAM, i };
    if (!n)
        l_shparams[n++] = (mline){ gta2_shader_on() ? "NO PARAMETERS OR STILL LOADING" : "NO SHADER IN USE",
                                   L_ACTION, 0 };
    g_pages[VP_SHPARAMS].n = n;
}

static void build_mapping_page(void)
{
    int n = 0;
    l_mapping[n++] = (mline){ "DEVICE", L_DEVICE, 0 };
    if (!g_map_keyboard)   /* CUSTOM's walking, above the profile (maintainer 2026-11-28, issue #12) */
        l_mapping[n++] = (mline){ NULL, L_OPT, OPT_MOVEMENT };
    l_mapping[n++] = (mline){ "PROFILE", L_PROFILE, 0 };   /* STOCK, 1..3: a whole mapping each (maintainer 2026-11-27) */
    l_mapping[n++] = (mline){ "", L_HEAD, 0 };
    /* combinations (v0.9.1, maintainer 2026-11-28): the main menu's RECOMP OPTIONS shows the NEW FEATURE! pop-up once
     * (VP_NEWS), the pause menu a short hint on the page instead (two lines that fit its panel) */
    if (!g_map_keyboard && g_host == HOST_PAUSE) {
        l_mapping[n++] = (mline){ "BUTTON COMBINATIONS:", L_HEAD, 0 };
        l_mapping[n++] = (mline){ "HOLD ONE, PRESS ANOTHER", L_HEAD, 0 };
        l_mapping[n++] = (mline){ "", L_HEAD, 0 };
    }
    /* the functions in groups with headings and empty lines (maintainer 2026-11-27) */
    for (int r = 0; r < gta2_bind_rows(g_map_keyboard) && n < (int)(sizeof l_mapping / sizeof l_mapping[0]); r++) {
        int b;
        const char *head = gta2_bind_row(g_map_keyboard, r, &b);
        l_mapping[n++] = head ? (mline){ head, L_HEAD, 0 } : (mline){ NULL, L_BIND, b };
    }
    g_pages[VP_MAPPING].n = n;
}

static void build_overview_page(void)
{
    int n = gta2_overview_count();
    if (n > (int)(sizeof l_overview / sizeof l_overview[0]))
        n = (int)(sizeof l_overview / sizeof l_overview[0]);
    for (int i = 0; i < n; i++)
        l_overview[i] = (mline){ NULL, L_OVR, i };
    g_pages[VP_OVERVIEW].n = n;
}

/* MODS: one line per mod (none: a line saying where they go) */
static void build_mods_page(void)
{
    int n = 0, max = (int)(sizeof l_mods / sizeof l_mods[0]);
    for (int i = 0; i < gta2_mods_count() && n < max; i++)
        l_mods[n++] = (mline){ gta2_mods_name(i), L_MODENT, i };
    if (!n) {
        l_mods[n++] = (mline){ "NO MODS IN THE MODS FOLDER", L_ACTION, 0 };
        l_mods[n++] = (mline){ "ONE FOLDER PER MOD,", L_HEAD, 0 };
        l_mods[n++] = (mline){ "WITH A MOD.INI IN IT", L_HEAD, 0 };
    }
    g_pages[VP_MODS].n = n;
}

static void mod_state_line(void)
{
    snprintf(g_mod_state, sizeof g_mod_state, "%s", gta2_mods_status(g_mod_sel));
}

/* a mod's page: ON / OFF (mods with code for this system), its state, VERSION / BY / description, its own lines */
static void build_mod_page(int m)
{
    static char info[8][64];
    int n = 0, max = (int)(sizeof l_mod / sizeof l_mod[0]);
    g_mod_sel = m;
    snprintf(g_mod_title, sizeof g_mod_title, "%s", gta2_mods_name(m));
    mod_state_line();
    if (gta2_mods_has_code(m))
        l_mod[n++] = (mline){ "MOD", L_MODON, m };
    l_mod[n++] = (mline){ g_mod_state, L_HEAD, 0 };
    for (int k = 0; k < 8 && n < max; k++) {
        const char *s = gta2_mods_info(m, k);
        if (!s)
            break;
        snprintf(info[k], sizeof info[k], "%s", s);
        l_mod[n++] = (mline){ info[k], L_HEAD, 0 };
    }
    if (gta2_mods_opt_count(m) && n < max)
        l_mod[n++] = (mline){ "", L_HEAD, 0 };
    for (int o = 0; o < gta2_mods_opt_count(m) && n < max; o++)
        l_mod[n++] = (mline){ NULL, L_MODOPT, m << 8 | o };
    if (n == 1)   /* a data mod: only its state - one line to stand on */
        l_mod[n++] = (mline){ "BACK", L_BACK, 0 };
    g_pages[VP_MOD].n = n;
}

/* LOAD GAME: the profiles with a name */
static int build_profiles_page(void)
{
    int n = 0;
    for (int s = 0; s < GTA2_PROFILES; s++)
        if (gta2_prof_name(s, g_prof_names[s], sizeof g_prof_names[s]) > 0)
            l_profiles[n++] = (mline){ g_prof_names[s], L_PROF, s };
    int used = n;
    if (!n)
        l_profiles[n++] = (mline){ "NO PROFILES YET - NEW GAME", L_HEAD, 0 };
    g_pages[VP_PROFILES].n = n;
    return used;
}

/* a profile's page: the unlocked areas and bonus stages, then its saves. The profile becomes the
 * game's current one (the save lines and the areas read that slot) */
static void build_profile_page(X86Ctx *ctx, uint32_t f, int slot)
{
    static const char *const area[3] = { "DOWNTOWN", "RESIDENTIAL", "INDUSTRIAL" };
    int n = 0, k = 0, max = (int)(sizeof l_profile / sizeof l_profile[0]) - 6;
    g_prof_slot = slot;
    if (gta2_prof_current() != slot || wr_rd16(f + 0xD5E) != slot)
        gta2_prof_select(ctx, f, slot);
    gta2_prof_name(slot, g_prof_title, sizeof g_prof_title);
    l_profile[n++] = (mline){ "START AN AREA", L_HEAD, 0 };
    int na = gta2_prof_area_count(f);
    if (!na)
        na = 3;
    for (int a = 0; a < na && n < max; a++) {
        if (gta2_prof_unlocked(slot, a, 0) || a == 0)   /* DOWNTOWN is always open */
            l_profile[n++] = (mline){ area[a], L_AREA, a << 4 };
        for (int b = 1; b <= gta2_prof_bonus_count(f, a) && n < max && k < 16; b++)
            if (gta2_prof_unlocked(slot, a, b)) {
                snprintf(g_area_names[k], sizeof g_area_names[k], "%s BONUS %d", area[a], b);
                l_profile[n++] = (mline){ g_area_names[k++], L_AREA, a << 4 | b };
            }
    }
    l_profile[n++] = (mline){ "", L_HEAD, 0 };
    l_profile[n++] = (mline){ "SAVE GAMES", L_HEAD, 0 };
    int saves = 0;
    if (gta2_prof_church(slot)) {
        l_profile[n++] = (mline){ "CHURCH SAVE", L_CHURCH, 0 };
        saves++;
    }
    for (int s = 0; s <= GTA2_SAVE_SLOTS && n < max; s++)
        if (gta2_saveany_slot_used(s)) {
            l_profile[n++] = l_loadslots[s];
            saves++;
        }
    if (!saves)
        l_profile[n++] = (mline){ "NO SAVES YET", L_HEAD, 0 };
    /* RENAME / DELETE: on the LOAD GAME list with Y / Square now (maintainer 2026-12-05), not here any more */
    g_pages[VP_PROFILE].n = n;
}

/* NEW GAME / RENAME: letters and digits from the keyboard (DirectInput codes), Backspace; the pad: up / down change the
 * last letter, right adds one, left removes one. Returns 1 when Enter ended it, -1 Esc, 0 still typing. */
static void osk_filter(int mode, int *left, int *right, int *up, int *down, int *enter, int done,
                       void (*inject)(char));
static char g_name_inject;   /* a key of the on-screen keyboard, typed at the next step */
static void name_inject(char c) { g_name_inject = c; }

static int name_edit_step(const uint8_t *dik, int left, int right, int up, int down, int enter, int esc)
{
    static uint8_t prev[256];
    static const char k_row[] = "QWERTYUIOP", k_row2[] = "ASDFGHJKL", k_row3[] = "ZXCVBNM", k_dig[] = "1234567890";
    static const char k_pick[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    /* the letters from the keyboard itself (maintainer 2026-12-05): the menu's key state has W A S D as the arrows
     * (the walking keys), so W / S moved and A deleted. A letter key held: the arrows this step are its echo. Delete /
     * Backspace / the pad's Square (Delete in the menu's state) remove the last letter; Left no longer does. */
    static uint8_t rprev[256];
    uint8_t raw[256];
    wr_keys_keyboard_dik(raw);
    int n = (int)strlen(g_name_buf), cap = 8, letter_held = 0;
    char add = 0;
    for (int c = 0; c < 256; c++) {
        int is_letter = (c >= 0x10 && c < 0x1A) || (c >= 0x1E && c < 0x27) || (c >= 0x2C && c < 0x33) ||
                        (c >= 0x02 && c < 0x0C);
        if (is_letter && (raw[c] & 0x80))
            letter_held = 1;
        if (add || !(raw[c] & 0x80) || (rprev[c] & 0x80))
            continue;
        if (c >= 0x10 && c < 0x10 + 10) add = k_row[c - 0x10];
        else if (c >= 0x1E && c < 0x1E + 9) add = k_row2[c - 0x1E];
        else if (c >= 0x2C && c < 0x2C + 7) add = k_row3[c - 0x2C];
        else if (c >= 0x02 && c < 0x02 + 10) add = k_dig[c - 0x02];
    }
    memcpy(rprev, raw, 256);
    for (int c = 0x0E; dik && !add; c = 0xD3) {   /* Backspace, then Delete (the pad's Square too) */
        if ((dik[c] & 0x80) && !(prev[c] & 0x80) && !letter_held)   /* not J as the keyboard pad's Square */
            add = '\b';
        if (c == 0xD3)
            break;
    }
    /* Backspace / Delete straight from the keyboard: with KEYBOARD MODERN Backspace is the keyboard pad's BACK and
     * never reaches the menu's key state (maintainer 2026-12-05: deleting did nothing) */
    static int bs_prev;
    int nk = 0, bs = 0;
    const bool *ks = SDL_GetKeyboardState(&nk);
    if (ks)
        bs = (SDL_SCANCODE_BACKSPACE < nk && ks[SDL_SCANCODE_BACKSPACE]) ||
             (SDL_SCANCODE_DELETE < nk && ks[SDL_SCANCODE_DELETE]);
    if (bs && !bs_prev && !add)
        add = '\b';
    bs_prev = bs;
    if (g_name_inject) {   /* the on-screen keyboard's key (a controller) */
        if (!add)
            add = g_name_inject;
        g_name_inject = 0;
    }
    if (dik)
        memcpy(prev, dik, 256);
    if (letter_held)
        left = right = up = down = 0;
    (void)left;
    if (add == '\b') {
        if (n)
            g_name_buf[--n] = 0;
    } else if (add && n < cap) {
        g_name_buf[n++] = add;
        g_name_buf[n] = 0;
    } else if ((up || down) && n) {
        const char *p = strchr(k_pick, g_name_buf[n - 1]);
        int i = p ? (int)(p - k_pick) : 0, m = (int)sizeof k_pick - 1;
        g_name_buf[n - 1] = k_pick[(i + (up ? m - 1 : 1)) % m];
    } else if (right && n < cap) {
        g_name_buf[n++] = 'A';
        g_name_buf[n] = 0;
    }
    if (esc)
        return -1;
    return enter ? 1 : 0;
}

static const char *line_label(const mline *l)
{
    if (l->kind == L_MODOPT)
        return gta2_mods_opt_label(l->arg >> 8, l->arg & 0xFF);
    if (l->kind == L_OPT)
        return opt_label(l->arg);
    if (l->kind == L_BIND)
        return gta2_bind_label(g_map_keyboard, l->arg);
    if (l->kind == L_SHPARAM)
        return gta2_shader_param_label(l->arg);
    if (l->kind == L_OVR)
        return gta2_overview_label(l->arg);
    if (l->kind == L_MP)
        return gta2_mp_line_label(l->arg);
    return l->label;
}

/* ---- the game's page 12 --------------------------------------------------------------------- */

/* One blank, visible, selectable button: the game's page-entry check wants a
 * visible line; the port draws the real ones. */
static void prepare_page(uint32_t f)
{
    uint32_t p = port_page(f);
    memset(wr_ptr(p), 0, PAGE_SIZE);
    wr_wr16(p + 0, 1);                       /* one item */
    uint32_t it = p + 4;
    wr_wr8(it + 0, 1);                       /* button */
    wr_wr8(it + 1, 1);                       /* visible */
    wr_wr16(it + 2, 300);
    wr_wr16(it + 4, 210);
    wr_wr16(it + 6, ' ');
    wr_wr16(it + 0x6A, 0xFFFF);
    wr_wr16(it + 0x6C, 0xFFFF);
    wr_wr16(it + 0x80, PORT_PAGE);
    wr_wr16(p + 0xB8A, 280);                 /* slot 0 */
    wr_wr16(p + 0xB8C, 218);
    wr_wr8(p + 0xB8E, 1);
}

static void build_mapping_page(void);

static void controls_sync(void)
{
    int n = 0;
    l_controls[n++] = (mline){ NULL, L_OPT, OPT_CONTROL_SCHEME };   /* (ANALOGUE STEERING: ENHANCEMENTS, 2026-11-28) */
    l_controls[n++] = (mline){ NULL, L_OPT, OPT_KEY_SCHEME };
    l_controls[n++] = (mline){ NULL, L_OPT, OPT_RUMBLE };
    l_controls[n++] = (mline){ NULL, L_OPT, OPT_RUMBLE_BLAST };   /* each kind on its own (maintainer 2026-12-18) */
    l_controls[n++] = (mline){ NULL, L_OPT, OPT_RUMBLE_DAMAGE };
    l_controls[n++] = (mline){ NULL, L_OPT, OPT_RUMBLE_RUNOVER };
    l_controls[n++] = (mline){ "CUSTOM MAPPING", L_PAGE, VP_MAPPING };
    l_controls[n++] = (mline){ "CONTROLLER LAYOUT", L_PAGE, VP_PADVIEW };
    l_controls[n++] = (mline){ "CONTROL OVERVIEW", L_PAGE, VP_OVERVIEW };
    g_pages[VP_CONTROLS].n = n;
}

static void build_cheat_page(void)
{
    controls_sync();
    if (g_pages[VP_CHEATS].n)
        return;
    int n = 0;
    for (int i = 0; i < N_CHEATS; i++)
    {
        if (i == CHEAT_BLOOD)
            continue;   /* on the GORE page */
        l_cheats[n++] = (mline){ g_cheats[i].label, L_CHEAT, i };
        if (!strcmp(g_cheats[i].key, "cheat_flamethrower"))   /* port-only, with the other ENDLESS lines */
            l_cheats[n++] = (mline){ NULL, L_OPT, OPT_ENDLESS_SPRINT };
    }
    l_cheats[n++] = (mline){ "UNLOCK ALL AREAS", L_ACTION, ACT_UNLOCK_AREAS };
    if (wr_settings_get_int("debug_surface", 0)) {   /* issue #16 test lines, ini only */
        l_cheats[n++] = (mline){ "DEBUG: SINK 1 BLOCK", L_ACTION, ACT_DEBUG_SINK };
        l_cheats[n++] = (mline){ "DEBUG: BACK UP", L_ACTION, ACT_DEBUG_BACK };
    }
    g_pages[VP_CHEATS].n = n;
    build_mapping_page();
    build_overview_page();
}

static void open_vpage(int vp)
{
    controls_sync();
    if (vp == VP_MAPPING)
        build_mapping_page();   /* CUSTOM's functions by situation (issue #12) */
    if (vp == VP_MODS)
        build_mods_page();
    g_cur_of[g_vp] = g_cur;
    g_vp = vp;
    g_cur = 0;
    while (g_cur < g_pages[vp].n - 1 && g_pages[vp].l[g_cur].kind == L_HEAD)   /* not on a heading */
        g_cur++;
    g_top = 0;
    if (vp == VP_MAPPING && g_host != HOST_PAUSE && !wr_settings_get_int("news_combos", 0)) {   /* NEW FEATURE! once */
        wr_settings_set_int("news_combos", 1);
        open_vpage(VP_NEWS);
    }
}

/* an item's u16[50] text (upper-case ASCII; translations come later) */
static void set_item_text(uint32_t va, const char *t)
{
    int i = 0;
    for (; t[i] && i < 49; i++)
        wr_wr16(va + 2 * (uint32_t)i, (uint16_t)(unsigned char)t[i]);
    wr_wr16(va + 2 * (uint32_t)i, 0);
}

/* The main menu (page 0; maintainer 2026-12-05): PLAY, MULTIPLAYER, RECOMP OPTIONS, EXIT GAME - the game's own items:
 * copies of its PLAY item with their own text and action. 0x10F (PLAY) / 0x10D (MULTIPLAYER) do nothing in the game
 * (Enter on them is taken in gta2_menu_input); PLAY opens the port page VP_PLAY: RESUME GAME, NEW GAME, LOAD GAME,
 * HIGH SCORES (the game's page 5). The game's own PLAY page (1) is not used. Page 0: u16 count at fe+0x122, item i at
 * fe+0x126 + i*0x82 (+4 y, +6 text, +0x80 action), cursor markers at fe+0xCAC + 6*i (x, y, visible). Not in a network
 * game, not on the no-CD menu (action 9). */
#define ACT_MAIN_MP   0x10Du
#define ACT_MAIN_PLAY 0x10Fu
#define HISCORE_PAGE  5u
static uint8_t g_main_tmpl[0x82], g_main_quit[0x82];
static int g_main_have;

static void build_main(uint32_t f)
{
    uint32_t it = f + 0x126, mk = f + 0xCAC;
    if (wr_rd32(0x00673E2Cu))
        return;
    if (!g_main_have) {   /* the game's own three: PLAY (1), OPTIONS (now RECOMP OPTIONS), QUIT */
        if (wr_rd16(f + 0x122) != 3 || wr_rd16(it + 0x80) != 1 || wr_rd16(it + 0x82 + 0x80) != PORT_PAGE)
            return;
        memcpy(g_main_tmpl, wr_ptr(it), 0x82);
        memcpy(g_main_quit, wr_ptr(it + 2 * 0x82), 0x82);
        g_main_have = 1;
    }
    typedef struct { const char *t; uint16_t act; } mitem;
    mitem k[8];
    int n = 0;
    k[n++] = (mitem){ "PLAY", ACT_MAIN_PLAY };
    /* MULTIPLAYER dropped (maintainer 2026-12-18: dropped, but kept): off the menu, the code kept (its pages
     * may serve something else); dev GTA2_MP=1 shows it again */
    if ((getenv("GTA2_MP") && *getenv("GTA2_MP") == '1') || gta2_mp_auto_pending())
        k[n++] = (mitem){ "MULTIPLAYER", ACT_MAIN_MP };
    k[n++] = (mitem){ "RECOMP OPTIONS", PORT_PAGE };
    k[n++] = (mitem){ NULL, 0 };   /* EXIT GAME: the game's QUIT item */
    /* the lines where the port's pages have theirs (Y_FIRST, Y_STEP): PLAY and the others open in the same place
     * (maintainer 2026-12-05; the game's own were 250, 270, 290) */
    int y0 = 205, dy = 20;
    for (int i = 0; i < n; i++) {
        uint32_t a = it + (uint32_t)i * 0x82;
        if (k[i].t) {
            memcpy(wr_ptr(a), g_main_tmpl, 0x82);
            set_item_text(a + 6, k[i].t);
            wr_wr16(a + 0x80, k[i].act);
        } else {
            memcpy(wr_ptr(a), g_main_quit, 0x82);
            set_item_text(a + 6, "EXIT GAME");
        }
        uint16_t y = (uint16_t)(y0 + dy * i);
        wr_wr16(a + 4, y);
        wr_wr16(mk + 6 * (uint32_t)i, 280);
        wr_wr16(mk + 6 * (uint32_t)i + 2, (uint16_t)(y + 8));
        wr_wr8(mk + 6 * (uint32_t)i + 4, 1);
    }
    wr_wr16(f + 0x122, (uint16_t)n);
    if (wr_rd16(f + FE_PAGES + 0xBC6) >= n)
        wr_wr16(f + FE_PAGES + 0xBC6, 0);
    g_main_n = n;
}

/* PLAY: RESUME GAME only when the current profile has a save (church save, or a save-anywhere slot) */
static void build_play_page(void)
{
    int n = 0;
    if (gta2_prof_church(gta2_prof_current()) || (opt_get(OPT_SAVE_ANYWHERE) && gta2_saveany_any()))
        l_play[n++] = (mline){ "RESUME GAME", L_ACTION, ACT_PLAY_RESUME };
    l_play[n++] = (mline){ "NEW GAME", L_ACTION, ACT_PLAY_NEW };
    l_play[n++] = (mline){ "LOAD GAME", L_ACTION, ACT_PLAY_LOAD };
    l_play[n++] = (mline){ "HIGH SCORES", L_ACTION, ACT_PLAY_SCORES };
    g_pages[VP_PLAY].n = n;
}

/* Enter on a PLAY line. RESUME GAME: the newest save of the current profile (a slot newer than the church save, or
 * that one). NEW GAME: a free profile slot, its name typed at once. LOAD GAME: the profiles (one profile: its page at
 * once). HIGH SCORES: the game's own page. */
static int play_line_of(int act);
static void play_enter(X86Ctx *ctx, uint32_t f, int act)
{
    g_cur_of[VP_PLAY] = play_line_of(act);
    if (act == ACT_PLAY_RESUME) {
        int s = gta2_saveany_newest(), ok = s >= 0 ? gta2_saveany_load(ctx, f, s) : gta2_prof_load_church(ctx, f);
        if (getenv("WR_MENU_LOG"))
            wr_log("menu: RESUME GAME, newest slot %d, %s", s, ok ? "loaded" : "nothing to load");
        wr_wr32(FE_SOUND, ok ? SND_SELECT : SND_BACK);
        return;
    }
    if (act == ACT_PLAY_SCORES) {
        uint32_t a = HISCORE_PAGE;
        call_this(ctx, FN_GOTO_PAGE, f, 1, &a);
        wr_wr32(FE_SOUND, SND_SELECT);
        return;
    }
    g_cur = g_top = 0;
    if (act == ACT_PLAY_NEW) {
        g_prof_slot = gta2_prof_free();
        g_vp = VP_NEWGAME;
        g_name_buf[0] = 0;
        g_name_editing = g_prof_slot >= 0;
        if (g_prof_slot < 0)
            g_cur = 2;   /* all 8 used: only CANCEL (the line says so) */
    } else {
        int used = build_profiles_page();
        g_profile_from_list = used > 1;
        if (used == 1) {
            build_profile_page(ctx, f, l_profiles[0].arg);
            g_vp = VP_PROFILE;
            g_cur = 1;
        } else {
            g_vp = VP_PROFILES;
            for (int i = 0; i < used; i++)   /* the cursor on the current profile */
                if (l_profiles[i].arg == gta2_prof_current())
                    g_cur = i;
            g_top = g_cur >= VISIBLE ? g_cur - VISIBLE + 1 : 0;
        }
    }
    wr_wr32(FE_SOUND, SND_SELECT);
}

/* the PLAY line with this action (the cursor back on it) */
static int play_line_of(int act)
{
    for (int i = 0; i < g_pages[VP_PLAY].n; i++)
        if (l_play[i].arg == act)
            return i;
    return 0;
}

/* the main menu line with this action (the cursor back on the line that led to a page), else 0 */
static int main_line_of(uint32_t f, uint16_t act)
{
    for (int i = 0; i < g_main_n && i < 8; i++)
        if (wr_rd16(f + 0x126 + (uint32_t)i * 0x82 + 0x80) == act)
            return i;
    return 0;
}

/* Called by the game's frontend build (every frontend construction). */
void gta2_menu_frontend_built(uint32_t f)
{
    if (!f)
        return;
    build_cheat_page();
    gta2_menu_apply_cheats();   /* the current profile's own cheats (its slot is known by now) */
    /* main menu OPTIONS (page 0, item 1): the Manager launch -> page 12 */
    if (wr_rd16(f + 0x228) == 0x101) {
        wr_wr16(f + 0x228, PORT_PAGE);
        set_item_text(f + 0x1AE, "RECOMP OPTIONS");   /* item 1 text */
    }
    if (wr_rd16(f + 0x2AA) == 0x102 || wr_rd16(f + 0x2AA) == 9)   /* item 2: QUIT (credits, then quit) */
        set_item_text(f + 0x230, "EXIT GAME");
    build_main(f);
    prepare_page(f);
}

/* After the game picked the background: the options picture on page 12. */
void gta2_menu_background(void)
{
    uint32_t f = fe();
    if (f && wr_rd16(f + FE_PAGE) == PORT_PAGE)
        wr_wr8(f + FE_BG, 0);
}


/* Y (pad) / Home (keyboard): the marked line back to its default (maintainer 2026-11-28, v0.9.1: "not everything,
 * only the marked one" - before, Y reset the whole page, on CUSTOM MAPPING the whole layout) */
static void page_defaults(X86Ctx *ctx)
{
    const mpage *pg = &g_pages[g_vp];
    if (g_cur < 0 || g_cur >= pg->n)
        return;
    const mline *l = &pg->l[g_cur];
    switch (l->kind) {
    case L_OPT:
        if (dn_custom_line(l)) {   /* DAY / NIGHT CUSTOM: Y = OFF (maintainer 2026-11-28) */
            g_dn_edit = 0;
            opt_set(l->arg, 0);
            break;
        }
        opt_set(l->arg, opt_default(l->arg));
        if (l->arg == OPT_CONTROL_SCHEME)
            controls_sync();
        break;
    case L_VOL: vol_set(ctx, l->arg, 127); break;
    case L_CHEAT: if (cheat_on(l->arg) != g_cheats[l->arg].def) cheat_set(l->arg, g_cheats[l->arg].def); break;
    case L_SHPARAM: gta2_shader_param_reset(l->arg); break;   /* Y: the preset's value */
    case L_MODON: gta2_mods_set_on(l->arg, 0); mod_state_line(); break;   /* code mods are OFF by default */
    case L_MODOPT: gta2_mods_opt_default(l->arg >> 8, l->arg & 0xFF); mod_state_line(); break;
    case L_BIND:   /* this function's default buttons / keys (the one that had one gets this one's, as a binding does) */
        for (int k = 0; k < 2; k++) {
            gta2_bind_column(k);
            gta2_bind_default_one(g_map_keyboard, l->arg);
        }
        gta2_bind_column(0);
        if (g_map_keyboard)
            wr_call_guest(ctx, FN_READ_CONTROLS, 0, NULL);
        break;
    default: return;   /* a page, the language, an action: nothing to reset */
    }
    /* a page that shrank (CONTROLS loses ANALOGUE SETTINGS): the cursor stays on it (review 2026-11-28) */
    if (g_cur >= g_pages[g_vp].n)
        g_cur = g_pages[g_vp].n > 0 ? g_pages[g_vp].n - 1 : 0;
    if (g_top > g_cur)
        g_top = g_cur;
    wr_wr32(FE_SOUND, SND_VALUE);
}

static int g_post_cursor = -1, g_post_quit;

/* where the menu is shown: the frontend's page 12, or over the paused game */
static int g_pause_open;
static int is_confirm(int vp) { return vp == VP_QUITPROG || vp == VP_QUIT || vp == VP_RESTART; }   /* not VP_EXIT / VP_DELPROF: the main menu's pages keep the old look (maintainer 2026-12-05) */   /* EXIT GAME?: the box in the middle */
static int g_map_direct;
static int g_prof_direct;
static int g_rename_req;   /* F2 pressed this step (frontend): RENAME on the LOAD GAME list (maintainer 2026-12-05) */
static const char *g_north_key = "HOME";   /* the keyboard's key shown for the Y hint (F2 on the LOAD GAME list) */   /* RENAME / DELETE started on the LOAD GAME list: back to the list afterwards */   /* the MAP page was opened by OPEN MAP (not from the pause menu) */
static int g_after_quit;   /* 1: land on the main menu, 2: restart the area (page 11 REPLAY), 3: exit */

#define FN_PAUSE      0x0045A6E0u   /* thiscall game: state 2 (single player) */
#define FN_RESUME     0x0045BA60u   /* thiscall game: state 1, flushes input */
#define FN_END_GAME   0x0045A4B0u   /* thiscall game (delay, reason 2 = quit) */

static void pause_close(X86Ctx *ctx, int resume)
{
    uint32_t g = gta2_game();
    if (resume && g && wr_rd32(g) == 2)
        call_this(ctx, FN_RESUME, g, 0, NULL);
    g_pause_open = 0;
    g_host = HOST_FRONTEND;
    g_pages[VP_SHADERS].n = 4;   /* no game picture behind the main menu */
    g_wr_input_captured = 0;
}

int gta2_pause_open(void) { return g_pause_open; }
int gta2_pause_map_open(void) { return g_pause_open && g_vp == VP_MAP; }

/* ---- FULL SCREEN MAP (MAP STYLE FULL SCREEN, maintainer 2026-12-18) -----------------------------------------------
 * The whole screen is the map, the cursor stays in its middle and the map moves under it; LT / RT (Page Down / Page
 * Up) zoom in steps, Y (Home) back to the player, A (Enter) sets or removes the waypoint; L1 (L) slides in a panel:
 * every kind of symbol ON / OFF on this map, and the game's own progress lines. */
static const float g_fm_levels[] = { 128.0f, 72.0f, 40.0f, 22.0f, 12.0f };   /* blocks from the middle to the top */
#define FM_LEVELS ((int)(sizeof g_fm_levels / sizeof g_fm_levels[0]))
static int g_fm_panel, g_fm_sel;
/* the zoom as a level 0 .. FM_LEVELS-1 between the steps (the right stick glides, LT / RT jump a whole step) */
static float g_fm_zl = 1.0f, g_fm_r = 72.0f, g_fm_slide;
static float fm_level_r(float zl)   /* blocks for a level, between two steps evenly in the log */
{
    int i = (int)floorf(zl);
    if (i < 0)
        return g_fm_levels[0];
    if (i >= FM_LEVELS - 1)
        return g_fm_levels[FM_LEVELS - 1];
    float f = zl - (float)i;
    return expf(logf(g_fm_levels[i]) * (1.0f - f) + logf(g_fm_levels[i + 1]) * f);
}
static uint32_t g_fm_hide;   /* the kinds switched off (bit per legend line), kept while the game runs */
static uint32_t g_fm_t;      /* the last frame drawn (wr_time_ms) */

static void fullmap_input(const uint8_t *st, float vx, float vy, float dt, int enter, int up, int down, int left,
                          int right, int home)
{
    static uint64_t pprev;
    static uint8_t kprev[3];
    uint64_t pad = wr_pad_controls(), pe = pad & ~pprev;
    pprev = pad;
    uint8_t k[3] = { st[0xC9], st[0xD1], st[0x26] };   /* Page Up, Page Down, L */
    int kin = (k[0] & 0x80) && !(kprev[0] & 0x80), kout = (k[1] & 0x80) && !(kprev[1] & 0x80),
        kpanel = (k[2] & 0x80) && !(kprev[2] & 0x80);
    memcpy(kprev, k, sizeof kprev);
    if ((pe >> WR_PAD_LB & 1) || kpanel) {
        g_fm_panel = !g_fm_panel;
        wr_wr32(FE_SOUND, g_fm_panel ? SND_SELECT : SND_BACK);
        return;
    }
    if (g_fm_panel) {   /* the panel: up / down choose a kind (and ALL), A / left / right switch it */
        int n = gta2_radar_kind_count() + 1;   /* line 0 = ALL */
        if (up || down) {
            g_fm_sel = (g_fm_sel + (down ? 1 : n - 1)) % n;
            wr_wr32(FE_SOUND, down ? SND_DOWN : SND_UP);
        }
        if (enter || left || right) {
            uint32_t all = (1u << (n - 1)) - 1u;
            if (g_fm_sel == 0)
                g_fm_hide = g_fm_hide ? 0 : all & ~1u;   /* all off keeps YOU */
            else
                g_fm_hide ^= 1u << (g_fm_sel - 1);
            wr_wr32(FE_SOUND, SND_VALUE);
        }
        return;
    }
    /* LT / RT (Page Down / Up): a whole step; the right stick up / down: glides, faster the further it is pushed
     * (maintainer 2026-12-18: "zoom via rechten stick ohne harte übergänge, schultertasten können so bleiben") */
    int zin = (pe >> WR_PAD_RT & 1) || kin, zout = (pe >> WR_PAD_LT & 1) || kout;
    float top = (float)(FM_LEVELS - 1);
    if (zin && g_fm_zl < top - 0.01f)
        g_fm_zl = fminf(floorf(g_fm_zl + 0.01f) + 1.0f, top), wr_wr32(FE_SOUND, SND_VALUE);
    if (zout && g_fm_zl > 0.01f)
        g_fm_zl = fmaxf(ceilf(g_fm_zl - 0.01f) - 1.0f, 0.0f), wr_wr32(FE_SOUND, SND_VALUE);
    float rx, ry;
    if (wr_pad_stick_right(&rx, &ry) && fabsf(ry) > 0.15f) {
        float s = (fabsf(ry) - 0.15f) / 0.85f;
        g_fm_zl = fminf(fmaxf(g_fm_zl - (ry > 0 ? 1.0f : -1.0f) * s * s * 2.2f * dt, 0.0f), top);   /* up = in */
    }
    if (home) {
        /* Y: on the player, and near enough that the screen shows no edge of the district (maintainer 2026-12-18) */
        gta2_radar_cursor_to_player();
        float fit = 128.0f * fminf(1.0f, (float)g_gfx.h / fmaxf(1.0f, (float)g_gfx.w));   /* blocks to the top */
        int lv = 0;
        while (lv < FM_LEVELS - 1 && g_fm_levels[lv] > fit + 0.01f)
            lv++;
        if (g_fm_zl < (float)lv)
            g_fm_zl = (float)lv;
        wr_wr32(FE_SOUND, SND_SELECT);
    }
    /* the left stick as it is pushed (the keys / d-pad full speed); faster the further out */
    float ax, ay;
    if (wr_pad_stick(&ax, &ay) && ax * ax + ay * ay > 0.04f)
        vx = ax, vy = ay;
    static float hold;
    hold = vx != 0 || vy != 0 ? hold + dt : 0;
    float speed = g_fm_r * (0.9f + 1.3f * fminf(hold / 1.2f, 1.0f));   /* a screen's half height in about a second */
    gta2_radar_cursor_move(vx * speed * dt, vy * speed * dt);
    if (enter)
        wr_wr32(FE_SOUND, gta2_radar_waypoint_toggle() ? SND_SELECT : SND_BACK);
}

/* After the game's own input step (it rewrites the result and the cursor). */
void gta2_menu_after_input(void)
{
    uint32_t f = fe();
    if (!f)
        return;
    if (g_post_cursor >= 0) {
        wr_wr16(f + FE_PAGES + 0xBC6, (uint16_t)g_post_cursor);
        g_post_cursor = -1;
    }
    if (g_post_quit) {
        wr_wr32(f + 0x108, 1);   /* the frontend's result: quit the program */
        g_post_quit = 0;
    }
}

static void go_back(X86Ctx *ctx, uint32_t f)
{
    int parent = g_pages[g_vp].parent;
    if (g_vp == VP_GAMEPLAY && g_lang_start >= 0 && g_lang_sel != g_lang_start) {   /* the pop-up RESTART? */
        open_vpage(VP_LANG);
        wr_wr32(FE_SOUND, SND_SELECT);
        return;
    }
    if (g_vp == VP_MOD && gta2_mods_restart_pending()) {   /* a mod switched: RESTART? (asked again each time) */
        open_vpage(VP_MODRESTART);
        wr_wr32(FE_SOUND, SND_SELECT);
        return;
    }
    if (g_vp == VP_ROOT && g_host == HOST_PAUSE)
        parent = VP_PAUSE;
    wr_wr32(FE_SOUND, SND_BACK);
    if (parent < 0 && g_host == HOST_PAUSE) {   /* B / Esc on PAUSED: back to the game */
        pause_close(ctx, 1);
        return;
    }
    if ((g_vp == VP_RENAME || g_vp == VP_DELPROF) && g_prof_direct) {   /* started on the LOAD GAME list: back there */
        g_prof_direct = 0;
        g_name_editing = 0;
        build_profiles_page();
        g_vp = VP_PROFILES;
        g_cur = g_cur_of[VP_PROFILES];
        g_top = g_cur >= VISIBLE ? g_cur - VISIBLE + 1 : 0;
        return;
    }
    if (g_vp == VP_PROFILE && g_profile_from_list) {   /* a profile's page: back to the profiles */
        build_profiles_page();
        g_vp = VP_PROFILES;
        g_cur = g_cur_of[VP_PROFILES];
        g_top = 0;
        return;
    }
    if (parent < 0) {   /* leave to the main menu, cursor on the line that led here */
        uint32_t a = 0;
        build_main(f);
        call_this(ctx, FN_GOTO_PAGE, f, 1, &a);
        g_name_editing = 0;
        /* set after the game's input step: the line that led here */
        g_post_cursor = g_vp == VP_EXIT ? g_main_n - 1
                      : g_vp == VP_MP || g_vp == VP_MPLOBBY ? main_line_of(f, ACT_MAIN_MP)
                      : g_vp == VP_PLAY || g_vp == VP_LOADSLOTS ? main_line_of(f, ACT_MAIN_PLAY)
                      : main_line_of(f, PORT_PAGE);
        return;
    }
    g_name_editing = 0;
    if (parent == VP_PLAY) {   /* RESUME GAME comes and goes with the saves; the cursor on the line that led here */
        build_play_page();
        g_cur_of[VP_PLAY] = play_line_of(g_vp == VP_NEWGAME ? ACT_PLAY_NEW : ACT_PLAY_LOAD);
    }
    g_vp = parent;
    g_cur = g_cur_of[parent];
    g_top = g_cur >= VISIBLE ? g_cur - VISIBLE + 1 : 0;
}

/* SPRINT BAR > POSITION X / Y (maintainer 2026-11-28): after a change a full sample bar shows at the new place for 2 s
 * (the last 0.5 s fading), over the menu, wherever the menu is drawn */
static uint32_t g_bar_preview_ms;

static void sprint_bar_preview(void)
{
    if (!g_bar_preview_ms)
        return;
    uint32_t t = wr_time_ms() - g_bar_preview_ms;
    if (t >= 2000 || g_vp != VP_SPRINTBAR) {
        g_bar_preview_ms = 0;
        return;
    }
    gta2_sprint_bar_preview(t < 1500 ? 1.0f : (float)(2000 - t) / 500.0f);
}

static void change(X86Ctx *ctx, const mline *l, int d)
{
    switch (l->kind) {
    case L_OPT: {
        int n = opt_count(l->arg);
        if (opt_is_numeric(l->arg)) {
            /* seconds: held left / right count faster - 1 s, after 2 s 5 s, after 4 s 15 s, after 6 s 60 s steps;
             * no wrap-around (0:00 .. the top) */
            static uint32_t last, start;
            uint32_t now = wr_time_ms();
            if (now - last > 200)
                start = now;
            last = now;
            uint32_t held = now - start;
            int step = held > 6000 ? 60 : held > 4000 ? 15 : held > 2000 ? 5 : 1;
            /* the DAY / NIGHT lengths: index 0 = OFF, 1 = 0 s, k = k-1 s - counted in seconds for the round numbers */
            int sh = l->arg >= OPT_DAY_SECS && l->arg <= OPT_SUNRISE_SECS ? 1 : 0;
            int v = opt_get(l->arg) - sh + d * step;
            if (step > 1 && v > 0)
                v = v / step * step + (d < 0 && v % step ? step : 0);   /* on round numbers */
            v += sh;
            opt_set(l->arg, v < 0 ? 0 : v >= n ? n - 1 : v);
            break;
        }
        opt_set(l->arg, (opt_get(l->arg) + d + n) % n);
        if (l->arg == OPT_CONTROL_SCHEME)
            controls_sync();
        if (l->arg == OPT_MOVEMENT && opt_get(OPT_CONTROL_SCHEME) != SCHEME_CUSTOM)
            opt_set(OPT_CONTROL_SCHEME, SCHEME_CUSTOM), controls_sync();   /* CUSTOM's own: it switches to CUSTOM */
        if (l->arg == OPT_SPRINT_BAR_X || l->arg == OPT_SPRINT_BAR_Y)
            g_bar_preview_ms = wr_time_ms();   /* the sample bar at the new place (sprint_bar_preview) */
        break;
    }
    case L_VOL: {
        int v = (int)vol_get(l->arg) + d * 13;   /* 10 steps */
        v = v < 0 ? 0 : v > 127 ? 127 : v;
        if (v > 120 && d > 0) v = 127;
        vol_set(ctx, l->arg, (uint32_t)v);
        break;
    }
    case L_CHEAT: cheat_set(l->arg, !cheat_on(l->arg)); break;
    case L_MP:
        if (gta2_mp_line_change(l->arg, d))
            wr_wr32(FE_SOUND, SND_VALUE);
        break;
    case L_PADVIEW: g_pv_car = !g_pv_car; break;
    case L_MTSRC: {
        int n = gta2_mixtape_album_count();
        if (!n)
            break;
        int a = mt_source_index() + 1 + d;   /* 0 = ALL ALBUMS, k = album k-1 */
        a = ((a % (n + 1)) + n + 1) % (n + 1);
        wr_settings_set("mixtape_source", a ? gta2_mixtape_album_key(a - 1) : "all");
        gta2_mixtape_rebuild();
        break;
    }
    case L_MTMODE:
        wr_settings_set("mixtape_mode", strcmp(wr_settings_get("mixtape_mode", "order"), "shuffle") ? "shuffle" : "order");
        gta2_mixtape_rebuild();
        break;
    case L_LANG: lang_step(d); break;
    case L_DEVICE:
        g_map_keyboard = !g_map_keyboard;
        build_mapping_page();
        break;
    case L_PROFILE:
        gta2_bind_profile_set((gta2_bind_profile() + d + 4) % 4);   /* STOCK, 1, 2, 3 */
        wr_call_guest(ctx, FN_READ_CONTROLS, 0, NULL);   /* the keyboard's keys changed */
        break;
    case L_SHON: gta2_shader_set_on(!gta2_shader_on()); break;
    case L_SHRES: gta2_shader_set_resolution(gta2_shader_resolution() + d); break;
    case L_SHPARAM: gta2_shader_param_step(l->arg, d); break;
    case L_MODON:
        gta2_mods_set_on(l->arg, !gta2_mods_on(l->arg));   /* from the next start (the RESTART? on leaving) */
        mod_state_line();
        break;
    case L_MODOPT: gta2_mods_opt_step(l->arg >> 8, l->arg & 0xFF, d); mod_state_line(); break;
    default: return;
    }
    wr_wr32(FE_SOUND, d > 0 ? SND_VALUE : SND_VALUE + 1);
}

/* Waiting for the new button / key of a CUSTOM MAPPING line: 1 while it
 * waits (the menu's own keys are ignored meanwhile). */
static int poll_wait(X86Ctx *ctx)
{
    if (g_wait < 0)
        return 0;
    if (wr_time_ms() - g_wait_t0 > 5000) {   /* nothing pressed: cancel */
        gta2_bind_column(0);
        g_wait = -1;
        g_wait_first = -1;
        g_wait_hold = 1;   /* a button still held does not act in the menu */
        return 1;
    }
    if (g_map_keyboard) {
        uint8_t st[256];
        wr_keys_keyboard_dik(st);
        for (int k = 1; k < 256; k++) {
            if (!(st[k] & 0x80)) {
                g_wait_key_base[k] = 0;   /* released since the wait began */
                continue;
            }
            if (g_wait_key_base[k])
                continue;
            if (k != 0x01) {   /* Esc cancels */
                gta2_bind_set_key(g_wait, (uint8_t)k);
                gta2_bind_end(g_map_keyboard, g_wait);
                wr_call_guest(ctx, FN_READ_CONTROLS, 0, NULL);
            }
            gta2_bind_column(0);
            g_wait = -1;
            return 1;
        }
        return 1;
    }
    uint64_t now = wr_pad_controls();
    g_wait_pad_base &= now;   /* released ones may count again */
    uint64_t fresh = now & ~g_wait_pad_base;
    int c = -1;
    if (g_wait_first >= 0) {   /* combinations (v0.9.1): a second button while the first is held */
        uint64_t other = fresh & ~(1ull << g_wait_first);
        if (other) {
            int b = 0;
            while (!(other >> b & 1))
                b++;
            c = gta2_bind_combo(g_wait_first, b);
        } else if (!(now >> g_wait_first & 1))
            c = g_wait_first;   /* released alone: the button itself */
        else
            return 1;
    } else if (fresh) {
        int b = 0;
        while (!(fresh >> b & 1))
            b++;
        if (gta2_bind_can_modify(b)) {   /* wait: released alone = b, another one pressed = a combination */
            g_wait_first = b;
            g_wait_t0 = wr_time_ms();
            return 1;
        }
        c = b;
    }
    if (c >= 0) {
        /* a binding is CUSTOM's (issue #12): CLASSIC / MODERN switch to it (gta2_bind_set_pad), with the walking
         * of the scheme it came from */
        int was = opt_get(OPT_CONTROL_SCHEME);
        int ok = gta2_bind_set_pad(g_wait, c);
        if (ok)
            gta2_bind_end(0, g_wait);
        gta2_bind_column(0);
        if (ok && was != SCHEME_CUSTOM)
            controls_sync();
        g_wait = -1;
        g_wait_first = -1;
        g_wait_hold = 1;   /* the menu ignores keys until everything is released */
    }
    return 1;
}

/* Held arrows repeat (maintainer 2026-11-26): after 350 ms, every 90 ms,
 * after 1.5 s every 35 ms. held: the four DIK states. */
static void key_repeat(const uint8_t held[4], int *up, int *down, int *left, int *right)
{
    static uint32_t t0[4], next[4];
    int *e[4] = { up, down, left, right };
    uint32_t now = wr_time_ms();
    for (int i = 0; i < 4; i++) {
        if (!(held[i] & 0x80)) {
            t0[i] = 0;
            continue;
        }
        if (*e[i] || !t0[i]) {   /* the press itself */
            t0[i] = now;
            next[i] = now + 350;
            continue;
        }
        if ((int32_t)(now - next[i]) >= 0) {
            *e[i] = 1;
            next[i] = now + (now - t0[i] > 1500 ? 35 : 90);
        }
    }
}

/* One step of the port's menu (frontend page 12 or the pause menu). */
static int g_clear_req;   /* Delete / Backspace / pad Square pressed this step (set by the two callers) */
/* ---- OPTIONS STYLE MODERN (maintainer 2026-12-18)----------------------------------------------------------------
 * The RECOMP OPTIONS on one screen: a row of tabs (the sections on RECOMP OPTIONS' own list), L1 / R1 (Page Up / Page
 * Down) step through them; the page's lines on the left, the chosen line's choices (or a sub-page's lines) on the
 * right. The port's own colours (the pause panel's slate and amber), the game's fonts. */

/* the section a page belongs to (a page on RECOMP OPTIONS' list), VP_ROOT itself; -1 = not in the RECOMP OPTIONS */
static int opts_top(int vp)
{
    for (int k = 0; vp >= 0 && k < 8; k++) {
        if (vp == VP_ROOT)
            return VP_ROOT;
        if (g_pages[vp].parent == VP_ROOT)
            return vp;
        vp = g_pages[vp].parent;
    }
    return -1;
}

/* drawn in the new style: every page of the RECOMP OPTIONS but those with a picture or layout of their own */
static int opts_modern_page(int vp)
{
    if (!opt_get(OPT_OPTS_STYLE) || is_confirm(vp))
        return 0;
    /* SHADERS in it too (maintainer 2026-12-18: R1 opened its test picture page) */
    if (vp == VP_PADVIEW || vp == VP_SHBROWSE || vp == VP_SHPARAMS || vp == VP_OVERVIEW ||
        vp == VP_LANG || vp == VP_MODRESTART || vp == VP_NEWS)
        return 0;
    return opts_top(vp) >= 0;
}

/* the tab shown as chosen: on RECOMP OPTIONS' own list the line under the cursor, else the page's section */
static int opts_tab_now(void)
{
    const mpage *root = &g_pages[VP_ROOT];
    if (g_vp == VP_ROOT)
        return g_cur >= 0 && g_cur < root->n && root->l[g_cur].kind == L_PAGE ? root->l[g_cur].arg : -1;
    return opts_top(g_vp);
}

/* L1 / R1: the next / previous section, on its first line (B goes back to RECOMP OPTIONS' list on that section) */
static void opts_tab_step(int dir)
{
    const mpage *root = &g_pages[VP_ROOT];
    int top = opts_tab_now(), cur = -1;
    for (int i = 0; i < root->n; i++)
        if (root->l[i].kind == L_PAGE && root->l[i].arg == top)
            cur = i;
    if (cur < 0)
        return;
    /* leaving with another language chosen, or a mod switched: their RESTART? first, as B does */
    if (top == VP_GAMEPLAY && g_vp != VP_ROOT && g_lang_start >= 0 && g_lang_sel != g_lang_start) {
        open_vpage(VP_LANG);
        wr_wr32(FE_SOUND, SND_SELECT);
        return;
    }
    if (g_vp == VP_MOD && gta2_mods_restart_pending()) {
        open_vpage(VP_MODRESTART);
        wr_wr32(FE_SOUND, SND_SELECT);
        return;
    }
    int nx = cur;
    do
        nx = (nx + dir + root->n) % root->n;
    while (root->l[nx].kind != L_PAGE && nx != cur);
    g_vp = VP_ROOT;
    g_cur = nx;
    open_vpage(root->l[nx].arg);
    wr_wr32(FE_SOUND, dir > 0 ? SND_DOWN : SND_UP);
}

/* L1 / R1 (Page Up / Page Down) pressed this step on a page of the new style: 1 when the tab changed */
static int opts_tab_input(void)
{
    static uint64_t pprev;
    static uint8_t kprev[2];
    uint64_t pad = wr_pad_controls(), pe = pad & ~pprev;
    pprev = pad;
    uint8_t st[256];
    wr_keys_dik_state(st);
    int kl = (st[0xC9] & 0x80) && !(kprev[0] & 0x80), kr = (st[0xD1] & 0x80) && !(kprev[1] & 0x80);
    kprev[0] = st[0xC9], kprev[1] = st[0xD1];
    if (!opts_modern_page(g_vp) || g_name_editing || g_dn_edit)
        return 0;
    if ((pe >> WR_PAD_LB & 1) || kl) {
        opts_tab_step(-1);
        return 1;
    }
    if ((pe >> WR_PAD_RB & 1) || kr) {
        opts_tab_step(1);
        return 1;
    }
    return 0;
}

static void menu_keys(X86Ctx *ctx, uint32_t f, int left, int right, int up, int down, int enter, int esc,
                      int defaults)
{
    if (poll_wait(ctx))
        return;
    if (g_wait_hold) {
        if (wr_pad_controls())
            return;
        g_wait_hold = 0;
    }
    if (gta2_mp_editing()) {   /* MULTIPLAYER: a name / code being typed takes every key */
        g_clear_req = 0;
        osk_filter(gta2_mp_edit_kind() == 2 ? GTA2_OSK_CODE : GTA2_OSK_NAME, &left, &right, &up, &down, &enter,
                   defaults, gta2_mp_edit_inject);
        gta2_mp_edit_step((const uint8_t *)wr_ptr(f + 8), left, right, up, down, enter, esc);
        if (enter || esc)
            wr_wr32(FE_SOUND, SND_SELECT);
        return;
    }
    if (esc && g_vp == VP_MPLOBBY) {   /* B / Esc in a game's lobby: leave it */
        gta2_mp_back();
        wr_wr32(FE_SOUND, SND_BACK);
        return;
    }
    if (esc && g_vp == VP_MP)   /* a join still under way ends too; then back to the main menu */
        gta2_mp_back();
    if (opts_tab_input())   /* OPTIONS STYLE MODERN: L1 / R1 change the tab */
        return;
    const mpage *pg = &g_pages[g_vp];
    const mline *l = &pg->l[g_cur];
    /* Square / X (pad) or Delete / Backspace (keyboard) on a CUSTOM MAPPING line: on no button (maintainer 2026-12-05) */
    /* LOAD GAME: Y / F2 (Home too) renames the profile under the cursor, Square / Delete deletes it - without its page
     * (maintainer 2026-12-05) */
    int rename_req = g_rename_req;
    g_rename_req = 0;
    if ((g_clear_req || defaults || rename_req) && g_vp == VP_PROFILES && g_cur >= 0 && g_cur < pg->n &&
        l->kind == L_PROF) {
        int del = g_clear_req;
        g_clear_req = 0;
        g_prof_slot = l->arg;
        gta2_prof_name(g_prof_slot, g_prof_title, sizeof g_prof_title);
        g_cur_of[VP_PROFILES] = g_cur;
        g_prof_direct = 1;
        g_vp = del ? VP_DELPROF : VP_RENAME;
        g_cur = g_top = 0;   /* DELETE: NO first */
        if (!del) {
            snprintf(g_name_buf, sizeof g_name_buf, "%s", g_prof_title);
            g_name_editing = 1;
        }
        wr_wr32(FE_SOUND, SND_SELECT);
        return;
    }
    if (g_clear_req) {
        g_clear_req = 0;
        if (g_cur >= 0 && g_cur < pg->n && l->kind == L_BIND) {
            gta2_bind_clear(g_map_keyboard, l->arg);
            if (g_map_keyboard)
                wr_call_guest(ctx, FN_READ_CONTROLS, 0, NULL);
            wr_wr32(FE_SOUND, SND_BACK);
            return;
        }
    }
    if (g_dn_edit && !dn_custom_line(l))
        g_dn_edit = 0;
    if (g_dn_edit && (esc || enter || left || right)) {   /* DAY / NIGHT CUSTOM: entering minutes, then seconds */
        if (esc || enter) {
            g_dn_edit = esc || g_dn_edit == 2 ? 0 : 2;
            wr_wr32(FE_SOUND, esc || !g_dn_edit ? SND_BACK : SND_SELECT);
        } else {
            dn_step(l, right ? 1 : -1);
        }
        return;
    }
    if (up || down)
        g_dn_edit = 0;
    if (esc && g_vp == VP_SHBROWSE && gta2_shader_browse_up()) {   /* B: a folder up */
        build_browse_page();
        g_cur = g_top = 0;
        wr_wr32(FE_SOUND, SND_BACK);
    } else if (esc) {
        go_back(ctx, f);
    } else if (defaults) {
        page_defaults(ctx);
    } else if ((left || right) && is_confirm(g_vp)) {   /* EXIT GAME?: YES on the left, NO on the right */
        g_cur = left ? 1 : 0;   /* lines: 0 NO, 1 YES */
        wr_wr32(FE_SOUND, right ? SND_DOWN : SND_UP);
    } else if (up || down) {
        int tries = pg->n;
        do   /* past headings and empty lines */
            g_cur = (g_cur + (down ? 1 : pg->n - 1)) % pg->n;
        while (pg->l[g_cur].kind == L_HEAD && --tries > 0);
        wr_wr32(FE_SOUND, down ? SND_DOWN : SND_UP);
    } else if (enter) {
        if (l->kind == L_PAGE || l->kind == L_SUBPAGE) {
            open_vpage(l->arg);
            wr_wr32(FE_SOUND, SND_SELECT);
        } else if (l->kind == L_MODENT) {
            build_mod_page(l->arg);
            open_vpage(VP_MOD);
            wr_wr32(FE_SOUND, SND_SELECT);
        } else if (l->kind == L_BACK) {
            go_back(ctx, f);
        } else if (l->kind == L_ACTION && l->arg == ACT_EXIT_NO) {
            go_back(ctx, f);
        } else if (l->kind == L_ACTION && l->arg == ACT_EXIT_YES) {
            g_post_quit = 1;   /* the frontend's result, set after the game's input step */
        } else if (l->kind == L_ACTION && l->arg == ACT_TEST_PICTURE) {
            g_gta2_test_grab = 3;   /* the menu hidden for two frames, then the picture saved */
            wr_wr32(FE_SOUND, SND_SELECT);
        } else if (l->kind == L_ACTION && l->arg == ACT_RESTART_NOW) {
            wr_restart();
        } else if (l->kind == L_ACTION && l->arg == ACT_RESTART_LATER) {
            go_back(ctx, f);   /* asked again the next time GAMEPLAY is left */
        } else if (l->kind == L_SHPRESET) {
            gta2_shader_browse_open();
            build_browse_page();
            open_vpage(VP_SHBROWSE);
            wr_wr32(FE_SOUND, SND_SELECT);
        } else if (l->kind == L_SHPARAMS) {
            build_params_page();
            open_vpage(VP_SHPARAMS);
            wr_wr32(FE_SOUND, SND_SELECT);
        } else if (l->kind == L_SHITEM) {
            if (gta2_shader_pick(&g_browse_items[l->arg])) {   /* into a folder or up */
                build_browse_page();
                g_cur = g_top = 0;
            } else {
                go_back(ctx, f);   /* chosen: back to SHADERS */
            }
            wr_wr32(FE_SOUND, SND_SELECT);
        } else if (l->kind == L_BIND) {   /* the press: the second binding if there is one, else / when full the first */
            gta2_bind_begin(g_map_keyboard, l->arg);
            g_wait = l->arg;
            g_wait_first = -1;
            g_wait_t0 = wr_time_ms();
            g_wait_pad_base = wr_pad_controls();
            wr_keys_keyboard_dik(g_wait_key_base);
            wr_wr32(FE_SOUND, SND_SELECT);
        } else if (l->kind == L_ACTION && l->arg == ACT_RESUME) {
            pause_close(ctx, 1);
        } else if (l->kind == L_SAVE) {   /* SAVE GAME: the slot page; refused: the reason is on the line */
            if (gta2_saveany_refusal()) {
                wr_wr32(FE_SOUND, SND_BACK);
            } else {
                open_vpage(VP_SAVESLOTS);
                wr_wr32(FE_SOUND, SND_SELECT);
            }
        } else if (l->kind == L_SLOTSAVE || (l->kind == L_ACTION && l->arg == ACT_OVERWRITE_YES)) {
            int s = l->kind == L_SLOTSAVE ? l->arg : g_slot_pick;
            if (l->kind == L_SLOTSAVE && gta2_saveany_slot_used(s)) {   /* a used slot: OVERWRITE? (NO first) */
                g_slot_pick = s;
                open_vpage(VP_OVERWRITE);
                g_cur = 0;
                wr_wr32(FE_SOUND, SND_SELECT);
            } else if (gta2_saveany_save(ctx, s)) {   /* saved -> back into the game, the HUD says "saved" */
                pause_close(ctx, 1);
            } else {
                wr_wr32(FE_SOUND, SND_BACK);
            }
        } else if (l->kind == L_ACTION && (l->arg == ACT_PLAY_RESUME || l->arg == ACT_PLAY_NEW ||
                                           l->arg == ACT_PLAY_LOAD || l->arg == ACT_PLAY_SCORES)) {
            play_enter(ctx, f, l->arg);
        } else if (l->kind == L_PROF) {   /* LOAD GAME > a profile: its page */
            g_cur_of[VP_PROFILES] = g_cur;
            build_profile_page(ctx, f, l->arg);
            g_profile_from_list = 1;
            g_vp = VP_PROFILE;
            g_cur = 1;
            g_top = 0;
            wr_wr32(FE_SOUND, SND_SELECT);
        } else if (l->kind == L_AREA) {   /* the game starts there (the profile is the current one already) */
            gta2_prof_start(ctx, f, l->arg >> 4, l->arg & 15);
            wr_wr32(FE_SOUND, SND_SELECT);
        } else if (l->kind == L_CHURCH) {
            wr_wr32(FE_SOUND, gta2_prof_load_church(ctx, f) ? SND_SELECT : SND_BACK);
        } else if (l->kind == L_NAMEEDIT) {
            g_name_editing = g_vp != VP_NEWGAME || g_prof_slot >= 0;
            wr_wr32(FE_SOUND, SND_SELECT);
        } else if (l->kind == L_ACTION && l->arg == ACT_NEW_START) {   /* NEW GAME: the name, the slot, Downtown */
            if (g_prof_slot < 0 || !g_name_buf[0]) {
                g_cur = 0;
                g_name_editing = g_prof_slot >= 0;
                wr_wr32(FE_SOUND, SND_BACK);
            } else {
                gta2_prof_rename(ctx, f, g_prof_slot, g_name_buf);
                gta2_prof_start(ctx, f, 0, 0);
                wr_wr32(FE_SOUND, SND_SELECT);
            }
        } else if (l->kind == L_ACTION && l->arg == ACT_RENAME) {
            g_cur_of[VP_PROFILE] = g_cur;
            snprintf(g_name_buf, sizeof g_name_buf, "%s", g_prof_title);
            g_vp = VP_RENAME;
            g_cur = g_top = 0;
            g_name_editing = 1;
            wr_wr32(FE_SOUND, SND_SELECT);
        } else if (l->kind == L_ACTION && l->arg == ACT_RENAME_DONE && g_prof_direct) {   /* back to the list */
            if (g_name_buf[0])
                gta2_prof_rename(ctx, f, g_prof_slot, g_name_buf);
            g_prof_direct = 0;
            build_profiles_page();
            g_vp = VP_PROFILES;
            g_cur = g_cur_of[VP_PROFILES];
            g_top = g_cur >= VISIBLE ? g_cur - VISIBLE + 1 : 0;
            wr_wr32(FE_SOUND, g_name_buf[0] ? SND_SELECT : SND_BACK);
        } else if (l->kind == L_ACTION && l->arg == ACT_RENAME_DONE) {
            if (g_name_buf[0])
                gta2_prof_rename(ctx, f, g_prof_slot, g_name_buf);
            build_profile_page(ctx, f, g_prof_slot);
            g_vp = VP_PROFILE;
            g_cur = g_cur_of[VP_PROFILE];
            g_top = g_cur >= VISIBLE ? g_cur - VISIBLE + 1 : 0;
            wr_wr32(FE_SOUND, g_name_buf[0] ? SND_SELECT : SND_BACK);
        } else if (l->kind == L_ACTION && l->arg == ACT_DELETE) {
            g_cur_of[VP_PROFILE] = g_cur;
            g_vp = VP_DELPROF;
            g_cur = g_top = 0;   /* NO first */
            wr_wr32(FE_SOUND, SND_SELECT);
        } else if (l->kind == L_ACTION && l->arg == ACT_DELETE_YES) {   /* back to the profiles, or the main menu */
            g_prof_direct = 0;
            gta2_prof_delete(ctx, f, g_prof_slot);
            int used = build_profiles_page();
            for (int s = 0; s < GTA2_PROFILES; s++)   /* the current profile: one that is still there */
                if (gta2_prof_used(s)) {
                    gta2_prof_select(ctx, f, s);
                    break;
                }
            if (used) {
                g_vp = VP_PROFILES;
                g_cur = g_top = 0;
                wr_wr32(FE_SOUND, SND_BACK);
            } else {
                g_vp = VP_PROFILES;
                go_back(ctx, f);
            }
        } else if (l->kind == L_SLOTLOAD) {   /* an empty slot does nothing */
            if (gta2_saveany_load(ctx, f, l->arg))
                wr_wr32(FE_SOUND, SND_SELECT);
            else
                wr_wr32(FE_SOUND, SND_BACK);
        } else if (l->kind == L_ACTION && l->arg == ACT_NO) {
            go_back(ctx, f);
        } else if (l->kind == L_ACTION && (l->arg == ACT_QUIT_YES || l->arg == ACT_RESTART_YES)) {
            uint32_t g = gta2_game(), a2[2] = { 1, 2 };   /* end the game: reason 2 = quit (the prompt's yes) */
            if (g) {
                call_this(ctx, FN_END_GAME, g, 2, a2);
                g_after_quit = l->arg == ACT_QUIT_YES ? 1 : 2;
            }
            pause_close(ctx, 0);
        } else if (l->kind == L_ACTION && l->arg == ACT_QUITPROG_YES) {
            /* as EXIT TO MAIN MENU (the progress is stored), then the
             * frontend quits at once (reason 1 "close the window" crashes
             * from a running game) */
            uint32_t g = gta2_game(), a2[2] = { 1, 2 };
            if (g) {
                call_this(ctx, FN_END_GAME, g, 2, a2);
                g_after_quit = 3;
            }
            pause_close(ctx, 0);
        } else if (dn_custom_line(l)) {
            g_dn_edit = 1;   /* the minutes first */
            wr_wr32(FE_SOUND, SND_SELECT);
        } else if (l->kind == L_ACTION && (l->arg == ACT_DEBUG_SINK || l->arg == ACT_DEBUG_BACK)) {
            gta2_surface_debug(l->arg == ACT_DEBUG_SINK ? 1 : -1);   /* done once the pause menu is closed */
            wr_wr32(FE_SOUND, 9);
        } else if (l->kind == L_ACTION && l->arg == ACT_UNLOCK_AREAS) {
            call_this(ctx, FN_UNLOCK_ALL, wr_rd32(PROFILES_PTR), 0, NULL);
            wr_wr32(FE_SOUND, 9);   /* the game's "cheat accepted" sound */
        } else if (l->kind == L_MP) {
            int r = gta2_mp_line_enter(l->arg);
            if (!r && (l->arg == MPL_MAP || l->arg == MPL_TYPE || l->arg == MPL_SPEED || l->arg == MPL_COPS ||
                       l->arg == MPL_LIMIT || l->arg == MPL_TIME))
                r = gta2_mp_line_change(l->arg, 1);
            wr_wr32(FE_SOUND, r ? SND_SELECT : SND_BACK);
        } else {
            change(ctx, l, 1);
        }
    } else if ((left || right) && g_vp == VP_SHBROWSE) {
        g_cur += right ? 5 : -5;   /* five at a time (maintainer 2026-11-26) */
        if (g_cur >= pg->n) g_cur = pg->n - 1;
        if (g_cur < 0) g_cur = 0;
        wr_wr32(FE_SOUND, right ? SND_DOWN : SND_UP);
    } else if (left || right) {
        change(ctx, l, right ? 1 : -1);
    }
    pg = &g_pages[g_vp];
    if (g_cur >= pg->n)
        g_cur = pg->n - 1;
    if (g_cur < 0)   /* an empty page: never a line before the first */
        g_cur = 0;
    if (g_cur < g_top)
        g_top = g_cur;
    if (g_cur >= g_top + VISIBLE)
        g_top = g_cur - VISIBLE + 1;
    /* headings right above the cursor come into view with it (the cursor passes over them: back at the top the
     * first heading stayed hidden - maintainer 2026-12-05, a profile's START AN AREA) */
    while (g_top > 0 && g_top - 1 < pg->n && pg->l[g_top - 1].kind == L_HEAD && g_cur - (g_top - 1) < VISIBLE)
        g_top--;
}


/* The game's menu input step (sub_004597C0): on page 12 the port takes every
 * key; returns 1 when it did (the caller then runs the original with all
 * edge flags cleared). */
uint8_t g_gta2_fe_bg;   /* the frontend's last "start" value (fe+0xEDF4): 0x10 = a save is loaded (gta2_daynight.c) */
int gta2_menu_input(X86Ctx *ctx)
{
    uint32_t f = fe();
    if (!f)
        return 0;
    g_gta2_fe_bg = wr_rd8(f + FE_BG);
    uint16_t page = wr_rd16(f + FE_PAGE);
    /* typing a name: the keyboard is letters, not the KEYBOARD MODERN controller (maintainer 2026-12-05: K confirmed,
     * J deleted, L went back - a name ended after three letters) */
    wr_pad_keyboard_as_pad(opt_get(OPT_KEY_SCHEME) == 1 && !(menu_typing(f) && g_wait < 0));   /* binding: stays */
    {   /* K confirms too (maintainer 2026-12-05: Return is the pause key in play), in the game's pages and ours */
        static uint8_t kprev;
        uint8_t k = wr_rd8(f + 8 + KEY_K) & 0x80;
        if (k && !kprev && !menu_typing(f))
            wr_wr8(f + FE_EDGE + 4, 1);
        kprev = k;
    }
    {   /* CONTROLLER LAYOUT (maintainer 2026-12-18): SELECT (the pad's own Select / Back / Minus, whatever is mapped to it;
         * on the keyboard Tab) steps BUTTON STYLE - only on this page, shown on it */
        static int sprev;
        int s = (int)(wr_pad_controls() >> WR_PAD_BACK & 1) || (wr_rd8(f + 8 + 0x0F) & 0x80);   /* 0x0F: DIK_TAB */
        if (g_vp == VP_PADVIEW && s && !sprev) {
            opt_set(OPT_BUTTON_STYLE, (opt_get(OPT_BUTTON_STYLE) + 1) % 4);
            wr_wr32(FE_SOUND, SND_VALUE);
        }
        sprev = s;
    }
    if (getenv("WR_MENU_LOG")) {
        static int n;
        uint32_t e = wr_rd32(f + FE_EDGE) | wr_rd32(f + FE_EDGE + 4);
        if (e && n++ < 5000)
            wr_log("menu: page %u edges %08X %08X", page, wr_rd32(f + FE_EDGE), wr_rd32(f + FE_EDGE + 4));
    }
    uint16_t n0 = page == 0 ? wr_rd16(f + 0x122) : 0;
    uint16_t act0 = 0;   /* the main menu line's action under the cursor */
    if (n0 >= 3 && n0 <= 8 && wr_rd16(f + FE_PAGES + 0xBC6) < n0)
        act0 =wr_rd16(f + 0x126 + wr_rd16(f + FE_PAGES + 0xBC6) * 0x82u + 0x80);
    int mp_auto = n0 >= 3 && gta2_mp_auto_pending();   /* tests: GTA2_MP_AUTO */
    if ((act0 == 0x10D && wr_rd8(f + FE_EDGE + 4)) || mp_auto) {   /* Enter on MULTIPLAYER (M9.3) */
        if (getenv("WR_MENU_LOG"))
            wr_log("menu: main menu %u lines, MULTIPLAYER action at line %d", n0, main_line_of(f, ACT_MAIN_MP));
        wr_wr8(f + FE_EDGE + 4, 0);
        uint32_t a = PORT_PAGE;
        call_this(ctx, FN_GOTO_PAGE, f, 1, &a);
        lang_init();
        gta2_mp_open();
        gta2_mpui_open();
        g_vp = VP_MP;
        g_cur = g_top = 0;
        g_last_page = PORT_PAGE;
        wr_wr32(FE_SOUND, SND_SELECT);
        if (mp_auto)
            gta2_mp_auto_run();
        return 1;
    }
    if (page == 1 && g_main_have && !wr_rd32(0x00673E2Cu)) {   /* the game's PLAY page is not used: its way back (from
                                                                   * HIGH SCORES) lands on our PLAY, on HIGH SCORES */
        uint32_t a = PORT_PAGE;
        call_this(ctx, FN_GOTO_PAGE, f, 1, &a);
        for (int i = 0; i < 7; i++)
            wr_wr8(f + FE_EDGE + i, 0);
        lang_init();
        build_play_page();
        g_vp = VP_PLAY;
        g_cur = play_line_of(ACT_PLAY_SCORES);
        g_top = 0;
        g_last_page = PORT_PAGE;
        if (getenv("WR_MENU_LOG"))
            wr_log("menu: the game's PLAY page reached, back to our PLAY");
        return 1;
    }
    if (n0 && act0 == ACT_MAIN_PLAY && wr_rd8(f + FE_EDGE + 4)) {   /* Enter on PLAY: its page */
        wr_wr8(f + FE_EDGE + 4, 0);
        /* the last played profile (Player\plyrslot), once a run: the game sets it on its own PLAY page, which the port
         * does not use - until LOAD GAME picked a profile, profile 0 was current and RESUME GAME missing (2026-12-06,
         * the Android #10 reporter's saves: plyrslot 1) */
        static int last_profile_set;
        if (!last_profile_set) {
            uint32_t v;
            last_profile_set = 1;
            if (wr_reg_get_dword(REG_GTA2 "\\Player", "plyrslot", &v) && v < GTA2_PROFILES &&
                (int)v != gta2_prof_current() && gta2_prof_used((int)v))
                gta2_prof_select(ctx, f, (int)v);
        }
        uint32_t a = PORT_PAGE;
        call_this(ctx, FN_GOTO_PAGE, f, 1, &a);
        lang_init();
        build_play_page();
        g_vp = VP_PLAY;
        g_cur = g_top = 0;
        g_last_page = PORT_PAGE;
        wr_wr32(FE_SOUND, SND_SELECT);
        return 1;
    }
    if (n0 >= 3 && n0 <= 8) {   /* main menu: Esc, or Enter on EXIT GAME (the last line) */
        int esc0 = wr_rd8(f + FE_EDGE + 5);
        int exit0 = wr_rd8(f + FE_EDGE + 4) && wr_rd16(f + FE_PAGES + 0xBC6) == n0 - 1;
        if (esc0 || exit0) {
            wr_wr8(f + FE_EDGE + 4, 0);
            wr_wr8(f + FE_EDGE + 5, 0);
            uint32_t a = PORT_PAGE;
            call_this(ctx, FN_GOTO_PAGE, f, 1, &a);
            lang_init();
            g_vp = VP_EXIT;
            g_cur = g_top = 0;   /* NO */
            g_last_page = PORT_PAGE;
            wr_wr32(FE_SOUND, SND_SELECT);
            return 1;
        }
    }
    if (g_after_quit && getenv("WR_MENU_LOG")) {
        static uint16_t lp = 0xFFFF;
        if (page != lp)
            wr_log("menu: after quit, page %u", page);
        lp = page;
    }
    if (page == 11 && g_after_quit) {   /* PLAYER QUIT! after the pause menu's choice */
        if (g_after_quit == 1) {
            uint32_t a = 0;
            call_this(ctx, FN_GOTO_PAGE, f, 1, &a);
            for (int i = 0; i < 7; i++)   /* the YES press must not also choose PLAY on the main menu */
                wr_wr8(f + FE_EDGE + i, 0);
            g_post_cursor = 0;
        } else if (g_after_quit == 3) {
            g_post_quit = 1;   /* EXIT GAME: the frontend's result "quit" */
        } else {   /* REPLAY PREVIOUS AREA: the game's own restart */
            wr_wr16(f + FE_PAGES + 11 * PAGE_SIZE + 0xBC6, 1);
            wr_wr8(f + FE_EDGE + 4, 1);
        }
        g_after_quit = 0;
        g_last_page = page;
        return 0;
    }
    if (page != PORT_PAGE) {
        g_last_page = page;
        return 0;
    }
    if (g_last_page != PORT_PAGE) {   /* just entered from the main menu */
        lang_init();
        g_vp = VP_ROOT;
        g_cur = g_top = 0;
        g_last_page = PORT_PAGE;
    }
    int left = wr_rd8(f + FE_EDGE + 0), right = wr_rd8(f + FE_EDGE + 1), up = wr_rd8(f + FE_EDGE + 2),
        down = wr_rd8(f + FE_EDGE + 3), enter = wr_rd8(f + FE_EDGE + 4), esc = wr_rd8(f + FE_EDGE + 5);
    {
        uint8_t held[4] = { wr_rd8(f + 8 + 0xC8), wr_rd8(f + 8 + 0xD0), wr_rd8(f + 8 + 0xCB), wr_rd8(f + 8 + 0xCD) };
        key_repeat(held, &up, &down, &left, &right);
    }
    for (int i = 0; i < 7; i++)
        wr_wr8(f + FE_EDGE + i, 0);
    /* Home (pad Y): the game's menus have no edge flag for it */
    static uint8_t home_prev;
    uint8_t home = wr_rd8(f + 8 + 0xC7) & 0x80;
    int defaults = home && !home_prev;
    home_prev = home;
    static uint8_t del_prev;
    uint8_t del = (wr_rd8(f + 8 + 0xD3) | wr_rd8(f + 8 + 0x0E)) & 0x80;   /* Delete / Backspace (pad Square) */
    g_clear_req = del && !del_prev;
    del_prev = del;
    static uint8_t f2_prev;
    uint8_t f2 = wr_rd8(f + 8 + 0x3C) & 0x80;   /* F2: RENAME on the LOAD GAME list */
    g_rename_req = f2 && !f2_prev;
    f2_prev = f2;
    if (g_name_editing && (g_vp == VP_NEWGAME || g_vp == VP_RENAME)) {   /* the name being typed takes every key */
        g_clear_req = 0;
        g_rename_req = 0;
        osk_filter(GTA2_OSK_NAME, &left, &right, &up, &down, &enter, defaults, name_inject);
        int r = name_edit_step((const uint8_t *)wr_ptr(f + 8), left, right, up, down, enter, esc);
        if (r > 0) {   /* Enter: on to START / DONE */
            g_name_editing = 0;
            g_cur = 1;
            wr_wr32(FE_SOUND, g_name_buf[0] ? SND_SELECT : SND_BACK);
        } else if (r < 0) {
            g_name_editing = 0;
            go_back(ctx, f);
        }
        return 1;
    }
    if (g_vp == VP_MP || g_vp == VP_MPLOBBY) {   /* the MULTIPLAYER screens take every key (gta2_mpui.c) */
        int clear = g_clear_req;
        g_clear_req = 0;
        g_rename_req = 0;
        if (gta2_mp_editing())
            osk_filter(gta2_mp_edit_kind() == 2 ? GTA2_OSK_CODE : GTA2_OSK_NAME, &left, &right, &up, &down, &enter,
                       defaults, gta2_mp_edit_inject);
        if (!poll_wait(ctx) && gta2_mpui_input(ctx, (const uint8_t *)wr_ptr(f + 8), left, right, up, down, enter,
                                               esc, clear)) {
            g_vp = VP_MP;
            go_back(ctx, f);
        }
        return 1;
    }
    menu_keys(ctx, f, left, right, up, down, enter, esc, defaults);
    return 1;
}

/* ---- drawing -------------------------------------------------------------------------------- */

static void put_text(X86Ctx *ctx, const char *s, int x, int y, uint16_t font, uint32_t scale)
{
    if (!g_strbuf)
        g_strbuf = wr_galloc(256);
    int i = 0;
    for (; s[i] && i < 120; i++)
        wr_wr16(g_strbuf + 2 * (uint32_t)i, (uint16_t)(unsigned char)s[i]);
    wr_wr16(g_strbuf + 2 * (uint32_t)i, 0);
    uint32_t a[5] = { g_strbuf, (uint32_t)x << 14, (uint32_t)y << 14, font, scale };
    wr_call_guest(ctx, FN_DRAW_TEXT, 5, a);
}

static int text_w(X86Ctx *ctx, const char *s, uint16_t font, uint32_t scale)
{
    int i = 0;
    for (; s[i] && i < 120; i++)
        wr_wr16(g_strbuf + 2 * (uint32_t)i, (uint16_t)(unsigned char)s[i]);
    wr_wr16(g_strbuf + 2 * (uint32_t)i, 0);
    uint32_t a[2] = { g_strbuf, font };
    return (int)((uint64_t)wr_call_guest(ctx, FN_TEXT_W, 2, a) * scale >> 14);
}

/* text for the port's other overlays (WEAPON WHEEL): font 1, or the PAUSED font (hi), at screen pixel (x, y) */
void gta2_menu_put_text(X86Ctx *ctx, const char *s, int x, int y, int hi, uint32_t scale)
{
    if (!g_strbuf)
        g_strbuf = wr_galloc(256);
    put_text(ctx, s, x, y, hi ? 6 : 1, scale);
}
int gta2_menu_text_w(X86Ctx *ctx, const char *s, int hi, uint32_t scale)
{
    if (!g_strbuf)
        g_strbuf = wr_galloc(256);
    return text_w(ctx, s, hi ? 6 : 1, scale);
}

/* a CONTROL OVERVIEW row: function | controller | keyboard in three columns */
static void put_text(X86Ctx *ctx, const char *s, int x, int y, uint16_t font, uint32_t scale);
static void draw_overview_row(X86Ctx *ctx, const mline *l, const char *v, int x0, int xr, int y, uint16_t fo,
                              uint32_t sc)
{
    int w = xr - x0;
    put_text(ctx, line_label(l), x0, y, fo, sc);
    const char *bar = strstr(v, "   |   ");
    if (bar) {
        char a[64];
        size_t n = (size_t)(bar - v) < sizeof a - 1 ? (size_t)(bar - v) : sizeof a - 1;
        memcpy(a, v, n);
        a[n] = 0;
        put_text(ctx, a, x0 + w * 30 / 100, y, fo, sc);
        put_text(ctx, bar + 7, x0 + w * 66 / 100, y, fo, sc);
    }
}

/* CONTROLLER LAYOUT: the drawn pad over the whole screen (sw x sh), the labels at its lines */
static int text_w(X86Ctx *ctx, const char *s, uint16_t font, uint32_t scale);
enum { HD_KEYS, HD_XBOX, HD_PS, HD_NIN };
static int pr_ready(void);
static void pr_draw(int cell, float cx, float cy, float d);
static int pr_pad_cell(int kind, int c);
static int pad_kind(int *ps_gen);
static int hint_device(void);
static void draw_padview(X86Ctx *ctx, int sw, int sh, uint16_t font, uint16_t hi, uint32_t sc, uint32_t title_sc)
{
    /* the controls' buttons (-1 / -2 / -3: the left stick, the d-pad, the right stick: their names) */
    static const int k_ctl[PV_N] = {
        [PV_LT] = WR_PAD_LT, [PV_LB] = WR_PAD_LB, [PV_LSTICK] = -1, [PV_L3] = WR_PAD_LSTICK, [PV_DPAD] = -2,
        [PV_SELECT] = WR_PAD_BACK, [PV_RT] = WR_PAD_RT, [PV_RB] = WR_PAD_RB, [PV_Y] = WR_PAD_NORTH,
        [PV_B] = WR_PAD_EAST, [PV_A] = WR_PAD_SOUTH, [PV_X] = WR_PAD_WEST, [PV_RSTICK] = -3,
        [PV_R3] = WR_PAD_RSTICK, [PV_START] = WR_PAD_START,
    };
    float fx = (float)sw / 640.0f, fy = (float)sh / 480.0f;
    int hk = pad_kind(NULL);   /* the pad plugged in; none / unknown: Xbox */
    int kind = hk == HD_PS ? PV_PAD_PS : hk == HD_NIN ? PV_PAD_NIN : PV_PAD_XBOX;
    int sk = hk == HD_KEYS ? HD_XBOX : hk;   /* the symbols' kind */
    gbh_port_rect(0, 0, (float)sw, (float)sh, 0xFF141010u);
    put_text(ctx, "CONTROLLER LAYOUT", (int)(40 * fx), (int)(30 * fy), hi, title_sc);
    char t[64];
    snprintf(t, sizeof t, "CONTROLLER %s", opt_choice_label(OPT_CONTROL_SCHEME, opt_get(OPT_CONTROL_SCHEME)));
    put_text(ctx, t, (int)(40 * fx), (int)(62 * fy), font, sc);
    float th = (float)text_w(ctx, "M", font, sc) * 1.1f;
    int sym = pr_ready() && th >= 4;
    {   /* BUTTON STYLE (maintainer 2026-12-18): "[SELECT] CHANGE BUTTON STYLE: AUTO" - the pad's own Select symbol (on
         * the keyboard: TAB); the press is read in gta2_menu_input, on this page only, whatever the mapping */
        float y = 82.0f * fy, x = 40.0f * fx;
        int cell = sym && hint_device() != HD_KEYS ? pr_pad_cell(sk, WR_PAD_BACK) : -1;
        if (cell >= 0) {
            pr_draw(cell, x + th * 0.75f, y + th / 2, th * 1.5f);
            x += th * 1.5f + th * 0.5f;
        } else {
            put_text(ctx, "TAB", (int)x, (int)y, hi, sc);
            x += (float)text_w(ctx, "TAB", font, sc) + th * 0.5f;
        }
        snprintf(t, sizeof t, "CHANGE BUTTON STYLE: %s", opt_choice_label(OPT_BUTTON_STYLE, opt_get(OPT_BUTTON_STYLE)));
        put_text(ctx, t, (int)x, (int)y, font, sc);
    }
    /* each side's labels in the order of their points top to bottom (no crossing lines), rows round the middle */
    int ids[2][PV_N], cnt[2] = { 0, 0 };
    float rw[2][PV_N], wmax[2] = { 0, 0 };
    for (int side = 0; side < 2; side++) {
        int n = 0;
        float ay[PV_N];
        for (int i = 0; i < PV_N; i++)
            if (gta2_pad_right(i) == side) {
                float ax, a;
                gta2_pad_anchor(kind, i, &ax, &a);
                int k = n++;
                while (k > 0 && ay[k - 1] > a) {
                    ay[k] = ay[k - 1], ids[side][k] = ids[side][k - 1];
                    k--;
                }
                ay[k] = a, ids[side][k] = i;
            }
        cnt[side] = n;
    }
    /* the rows' widths first (maintainer 2026-12-18: long labels ran off the screen at both sides): the picture is
     * made narrower until the wider side fits between it and the screen's edge */
    char fns[2][PV_N][64];
    const char *nms[2][PV_N];
    int cells[2][PV_N];
    float d = th * 1.5f, gap = th * 0.5f;
    for (int side = 0; side < 2; side++)
        for (int r = 0; r < cnt[side]; r++) {
            int id = ids[side][r], c = k_ctl[id];
            char f[64];
            gta2_pad_function(id, g_pv_car, f, sizeof f);
            const char *fn = strstr(f, "  ");
            snprintf(fns[side][r], sizeof fns[side][r], "%s", fn ? fn + 2 : f);
            const char *nm = c == -1 ? "L-STICK" : c == -2 ? "D-PAD" : c == -3 ? "R-STICK" : NULL;
            int cell = !nm && sym ? pr_pad_cell(sk, c) : -1;
            if (!nm && cell < 0)
                nm = wr_pad_control_name(c);
            nms[side][r] = nm;
            cells[side][r] = cell;
            float lw = nm ? (float)text_w(ctx, nm, font, sc) : d;
            rw[side][r] = lw + gap + (float)text_w(ctx, fns[side][r], font, sc);
            if (rw[side][r] > wmax[side])
                wmax[side] = rw[side][r];
        }
    float asp = 1.6f;
    void *tex = gta2_pad_picture(kind, &asp);
    float pw = 290.0f * fx, ph = pw / asp;
    if (ph > 210.0f * fy)
        ph = 210.0f * fy, pw = ph * asp;
    float wide = wmax[0] > wmax[1] ? wmax[0] : wmax[1];
    float room = (float)sw - 2.0f * (12.0f * fx + 20.0f * fx + wide);   /* margin, line start, the wider side */
    if (pw > room) {
        pw = room > 120.0f * fx ? room : 120.0f * fx;
        ph = pw / asp;
    }
    float px = ((float)sw - pw) / 2, py = 232.0f * fy - ph / 2;
    if (tex)
        gbh_port_atlas_quad(tex, px, py, pw, ph, 0, 0, 1, 1, 0xFFFFFFFFu, 0);
    for (int side = 0; side < 2; side++) {
        int n = cnt[side];
        float step = 27.0f * fy, y0 = 232.0f * fy - step * (float)(n - 1) / 2;
        float edge = side ? (float)sw / 2 + pw / 2 + 14.0f * fx : (float)sw / 2 - pw / 2 - 14.0f * fx;
        for (int r = 0; r < n; r++) {
            int id = ids[side][r];
            float cy = y0 + step * (float)r;
            const char *fn = fns[side][r], *nm = nms[side][r];
            int cell = cells[side][r];
            float lw = nm ? (float)text_w(ctx, nm, font, sc) : d;
            float w = rw[side][r], x = side ? edge + 6.0f * fx : edge - 6.0f * fx - w;
            if (x < 4.0f)
                x = 4.0f;   /* even the narrowest picture leaves too little: keep the start on screen */
            if (nm)
                put_text(ctx, nm, (int)x, (int)(cy - th / 2), font, sc);
            else
                pr_draw(cell, x + d / 2, cy, d);
            put_text(ctx, fn, (int)(x + lw + gap), (int)(cy - th / 2), font, sc);
            /* the line: from the label's edge to the control, a dot there */
            float ax, a;
            gta2_pad_anchor(kind, id, &ax, &a);
            ax = px + ax * pw, a = py + a * ph;
            float lx = edge, ly = cy, dx = ax - lx, dy = a - ly, len = sqrtf(dx * dx + dy * dy);
            if (len > 1) {
                float hw = 0.8f * fy, nx = -dy / len * hw, ny = dx / len * hw;
                float q[8] = { lx + nx, ly + ny, ax + nx, a + ny, ax - nx, a - ny, lx - nx, ly - ny };
                gbh_port_atlas_quad4(NULL, q, 0, 0, 0, 0, 0xE078BEC8u);
            }
            gbh_port_rect(ax - 2.0f * fy, a - 2.0f * fy, 4.0f * fy, 4.0f * fy, 0xFF8CE1F0u);
        }
    }
    const char *v = g_pv_car ? "<  IN A CAR  >" : "<  ON FOOT  >";
    put_text(ctx, v, (sw - text_w(ctx, v, hi, title_sc)) / 2, (int)(410 * fy), hi, title_sc);
}

/* ---- KEY HINTS (maintainer 2026-12-05) ---------------------------------------------------------------------------
 * In every menu, at the bottom right: line 1 CONFIRM and BACK, line 2 (pages that have them) CLEAR and DEFAULT, the
 * symbols of a column one above the other. The device used last decides the symbols: the keyboard's keys, or the
 * pad's own buttons (Xbox A B X Y, PlayStation's four shapes, Nintendo's B A Y X - by their place on the pad). */
enum { HB_SOUTH, HB_EAST, HB_WEST, HB_NORTH };   /* CONFIRM, BACK, CLEAR, DEFAULT */
/* The symbols: Kenney's "Input Prompts" (CC0, www.kenney.nl) in one atlas, src/gta2_prompts.h (tools/make_prompts.py).
 * A cell's picture fills about 3/4 of it: drawn at SYM_D times the text's height, a symbol is a little taller than
 * the text, SYM_W of that is its room in a line. */
#define SYM_D 1.2f   /* maintainer 2026-12-05: smaller, room between the lines (was 1.75, then 1.45) */
#define SYM_W 0.8f
static void *g_pr_tex;
static int g_pr_failed;

static int pr_ready(void)
{
    if (g_pr_tex)
        return 1;
    if (g_pr_failed)
        return 0;
    SDL_IOStream *io = SDL_IOFromConstMem(k_pr_png, sizeof k_pr_png);
    SDL_Surface *s = io ? SDL_LoadPNG_IO(io, true) : NULL;
    SDL_Surface *c = s ? SDL_ConvertSurface(s, SDL_PIXELFORMAT_RGBA32) : NULL;
    if (s)
        SDL_DestroySurface(s);
    uint32_t *img = c ? malloc((size_t)c->w * (size_t)c->h * 4) : NULL;
    if (img) {
        for (int y = 0; y < c->h; y++)
            memcpy(img + (size_t)y * (size_t)c->w, (const uint8_t *)c->pixels + (size_t)y * (size_t)c->pitch,
                   (size_t)c->w * 4);
        g_pr_tex = gbh_port_atlas_create(img, (uint32_t)c->w, (uint32_t)c->h);
        free(img);
    }
    if (c)
        SDL_DestroySurface(c);
    if (!g_pr_tex) {
        g_pr_failed = 1;
        wr_log("menu: the button symbols did not load (%s) - text instead", SDL_GetError());
        return 0;
    }
    return 1;
}

static void pr_draw(int cell, float cx, float cy, float d)
{
    float u0 = (float)(cell % PR_COLS) / PR_COLS, v0 = (float)(cell / PR_COLS) / PR_ROWS;
    gbh_port_atlas_quad(g_pr_tex, cx - d / 2, cy - d / 2, d, d, u0, v0, u0 + 1.0f / PR_COLS, v0 + 1.0f / PR_ROWS,
                        0xFFFFFFFFu, 0);
}

/* a pad control's cell for this pad kind (the atlas: the same order for each kind); -1 = none (HOME / GUIDE) */
static int pr_pad_cell(int kind, int c)
{
    int base = kind == 2 /* HD_PS */ ? PR_P_SOUTH : kind == 3 /* HD_NIN */ ? PR_N_SOUTH : PR_X_SOUTH;
    switch (c) {
    case WR_PAD_SOUTH: return base + 0;
    case WR_PAD_EAST: return base + 1;
    case WR_PAD_WEST: return base + 2;
    case WR_PAD_NORTH: return base + 3;
    case WR_PAD_LB: return base + 4;
    case WR_PAD_RB: return base + 5;
    case WR_PAD_LT: return base + 6;
    case WR_PAD_RT: return base + 7;
    case WR_PAD_LSTICK: return base + 8;
    case WR_PAD_RSTICK: return base + 9;
    case WR_PAD_START: return base + 10;
    case WR_PAD_BACK: return base + 11;
    case WR_PAD_DPAD_UP: return base + 12;
    case WR_PAD_DPAD_DOWN: return base + 13;
    case WR_PAD_DPAD_LEFT: return base + 14;
    case WR_PAD_DPAD_RIGHT: return base + 15;
    case WR_PAD_LEFT_STICK_LEFT: return base + 16;
    case WR_PAD_LEFT_STICK_RIGHT: return base + 17;
    case WR_PAD_LEFT_STICK_UP: return base + 18;
    case WR_PAD_LEFT_STICK_DOWN: return base + 19;
    case WR_PAD_RIGHT_STICK_LEFT: return base + 20;
    case WR_PAD_RIGHT_STICK_RIGHT: return base + 21;
    case WR_PAD_RIGHT_STICK_UP: return base + 22;
    case WR_PAD_RIGHT_STICK_DOWN: return base + 23;
    case 62 /* CTL_RS_ANY: the right stick, any direction */: return base + 24;
    default: return -1;
    }
}

/* a key's cell by its name (wr_key_name, SDL's); -1 = none: drawn as a key cap with the name */
static int pr_key_cell(const char *name)
{
    for (int i = 0; i < (int)(sizeof k_pr_key_name / sizeof k_pr_key_name[0]); i++)
        if (!strcmp(name, k_pr_key_name[i]))
            return PR_K_0 + i;
    return -1;
}

/* the first pad's kind (HD_KEYS = none); *ps_gen: 3, 4 or 5 for a PlayStation pad */
static int pad_kind(int *ps_gen)
{
    int n = 0, kind = HD_KEYS, gen = 4;
    SDL_JoystickID *ids = SDL_GetGamepads(&n);
    if (ids && n > 0) {
        switch (SDL_GetGamepadTypeForID(ids[0])) {
        case SDL_GAMEPAD_TYPE_PS3: kind = HD_PS, gen = 3; break;
        case SDL_GAMEPAD_TYPE_PS4: kind = HD_PS, gen = 4; break;
        case SDL_GAMEPAD_TYPE_PS5: kind = HD_PS, gen = 5; break;
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT: case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
            kind = HD_NIN; break;
        default: kind = HD_XBOX; break;
        }
    }
    SDL_free(ids);
    /* BUTTON STYLE (maintainer 2026-12-18: the player picks, AUTO by default): a pad SDL does not know, or one passed
     * through as an Xbox pad (Steam Input, DS4Windows), showed Xbox symbols; a style picked shows its symbols */
    static const int k_style[] = { -1, HD_XBOX, HD_PS, HD_NIN };
    int st = opt_get(OPT_BUTTON_STYLE);
    if (kind != HD_KEYS && st > 0 && st < 4)
        kind = k_style[st];
    /* tests: GTA2_PROMPTS=xbox / ps / switch shows that kind's symbols whatever pad is in */
    const char *force = getenv("GTA2_PROMPTS");
    if (force && kind != HD_KEYS)
        kind = !strcmp(force, "ps") ? HD_PS : !strcmp(force, "switch") ? HD_NIN : !strcmp(force, "xbox") ? HD_XBOX : kind;
    if (ps_gen)
        *ps_gen = gen;
    return kind;
}

/* the device used last: a real key -> the keyboard, a pad's button or stick -> that pad's kind */
static int hint_device(void)
{
    static int dev = -1;
    int nk = 0;
    const bool *ks = SDL_GetKeyboardState(&nk);
    int key = 0;
    for (int i = 4; ks && i < nk && !key; i++)   /* 4: SDL_SCANCODE_A, the first real one */
        key = ks[i];
    if (dev < 0 && getenv("WR_INPUT") && *getenv("WR_INPUT"))   /* a scripted test run types on the keyboard: no OSK */
        dev = HD_KEYS;
    if (key)
        dev = HD_KEYS;
    else if (wr_pad_controls() || dev < 0) {
        int kind = pad_kind(NULL);
        if (kind != HD_KEYS || dev < 0)
            dev = kind;
    }
    return dev;
}

/* ---- the on-screen keyboard (gta2_osk.c): a name / the join code typed with a controller (maintainer 2026-12-05) -
 * A types the key, Square deletes (as before), Y finishes, B goes back; the key hints show them. A real key typed
 * hides it again. */
int gta2_menu_osk_visible(void)
{
    return (g_name_editing || gta2_mp_editing()) && hint_device() != HD_KEYS;
}

static void osk_filter(int mode, int *left, int *right, int *up, int *down, int *enter, int done,
                       void (*inject)(char))
{
    static int was;
    int vis = gta2_menu_osk_visible();
    if (vis && !was)
        gta2_osk_reset();
    was = vis;
    if (!vis)
        return;
    char k = gta2_osk_step(mode, *up, *down, *left, *right, *enter);
    if (*up || *down || *left || *right)
        wr_wr32(FE_SOUND, *down || *right ? SND_DOWN : SND_UP);
    *left = *right = *up = *down = *enter = 0;
    if (k)
        inject(k);
    if (done)
        *enter = 1;
}

typedef struct { X86Ctx *ctx; uint16_t font, hi; uint32_t sc; } osk_menu_ctx;

static void osk_menu_text(void *u, const char *s, float cx, float cy, int hi, int off)
{
    osk_menu_ctx *m = (osk_menu_ctx *)u;
    if (off)
        return;   /* '.' / ':' in a name: an empty key */
    int w = text_w(m->ctx, s, m->font, m->sc), th = text_w(m->ctx, "M", m->font, m->sc);
    put_text(m->ctx, s, (int)(cx - w / 2.0f), (int)(cy - th * 0.55f), hi ? m->hi : m->font, m->sc);
}

static void osk_draw_menu(X86Ctx *ctx, uint32_t f)
{
    osk_menu_ctx m = { ctx, wr_rd16(f + FE_FONT), wr_rd16(FONT_HILITE), 0x2800u };
    float x = 284, y = 300, w = 337, kh = 24;   /* the port pages' line column (X_LABEL 290 .. X_RIGHT 615) */
    gbh_port_rect(x - 6, y - 6, w + 12, kh * GTA2_OSK_ROWS + 12, 0xC0000000u);
    gta2_osk_draw(GTA2_OSK_NAME, x, y, w, kh, osk_menu_text, gbh_port_rect, &m, 0x20FFFFFFu, 0x60FFFFFFu);
}

/* the keyboard's four (SDL's names): CONFIRM, BACK, CLEAR, DEFAULT */
static const char *k_hint_key[4] = { "RETURN", "ESCAPE", "DELETE", "HOME" };   /* K confirms too, not shown (12-05) */

/* one symbol's room in the line (th = the text's height) */
static float hint_sym_w(float th) { return th * SYM_D * SYM_W; }

/* one symbol with its middle at (cx, cy); b = WR_PAD_SOUTH .. NORTH */
static void hint_sym(int dev, int b, float cx, float cy, float th)
{
    int cell = dev == HD_KEYS ? pr_key_cell(b == HB_NORTH ? g_north_key : k_hint_key[b]) : pr_pad_cell(dev, b);
    if (cell >= 0)
        pr_draw(cell, cx, cy, th * SYM_D);
}

/* the two lines in a W x H space; label[b] NULL = that one not shown (line 2 only when CLEAR or DEFAULT is) */
static void draw_hints(X86Ctx *ctx, float W, float H, uint16_t font, uint32_t sc, const char *const label[4],
                       int tight)
{
    if (!pr_ready())
        return;
    if (!g_strbuf)
        g_strbuf = wr_galloc(256);
    int dev = hint_device();
    float th = (float)text_w(ctx, "M", font, sc) * 1.1f;   /* the game font: about as high as an M is wide */
    if (th < 4)
        return;
    int two = label[HB_WEST] || label[HB_NORTH];
    /* tight: the MULTIPLAYER screens' corner, both rows below their panels (maintainer 2026-12-05) */
    float gap = th * 0.5f, colgap = th * 1.6f, rowh = th * (tight ? 1.55f : 1.9f), margin = th * (tight ? 0.45f : 1.0f);
    float symw[2] = { 0, 0 }, txtw[2] = { 0, 0 };
    for (int b = 0; b < 4; b++) {
        if (!label[b])
            continue;
        int c = b == HB_SOUTH || b == HB_WEST ? 0 : 1;
        symw[c] = fmaxf(symw[c], hint_sym_w(th));
        txtw[c] = fmaxf(txtw[c], (float)text_w(ctx, label[b], font, sc));
    }
    float colw[2] = { symw[0] + gap + txtw[0], symw[1] + gap + txtw[1] };
    float total = colw[0] + (colw[0] > 0 && colw[1] > 0 ? colgap : 0) + colw[1];
    float x0 = W - margin - total, ybot = H - margin - rowh / 2;
    float ytop = two ? ybot - rowh : ybot;
    (void)ytop;   /* keys and text only, no box behind them (maintainer 2026-12-05) */
    for (int b = 0; b < 4; b++) {
        if (!label[b])
            continue;
        int c = b == HB_SOUTH || b == HB_WEST ? 0 : 1;
        float xc = c ? x0 + colw[0] + (colw[0] > 0 ? colgap : 0) : x0;
        float cy = b == HB_SOUTH || b == HB_EAST ? ytop : ybot;
        hint_sym(dev, b, xc + symw[c] / 2, cy, th);
        put_text(ctx, label[b], (int)(xc + symw[c] + gap), (int)(cy - th / 2), font, sc);
    }
}

/* ---- CUSTOM MAPPING's bindings as the pad's own symbols (maintainer 2026-12-05) -----------------------------------
 * The value of a binding line ("LB + A / X") is drawn as symbols of the pad that is connected (no pad: Xbox), the
 * keyboard's keys as key caps; "/", "+", "-" and PRESS A BUTTON stay text. */
#define CTL_RSTICK_ANY 62   /* gta2_input.c's CTL_RS_ANY: "the right stick, any direction" */

/* a pad control by its name (wr_pad_control_name; "R-STICK" = any direction); -1 none */
static int ctl_by_name(const char *s, size_t n)
{
    if (n == 7 && !strncmp(s, "R-STICK", 7))
        return CTL_RSTICK_ANY;
    for (int c = 0; c < WR_PAD_N; c++) {
        const char *nm = wr_pad_control_name(c);
        if (strcmp(nm, "-") && strlen(nm) == n && !strncmp(s, nm, n))
            return c;
    }
    return -1;
}

/* a pad control's room: its symbol, or (HOME / GUIDE, none in the atlas) its name */
static float ctl_w(X86Ctx *ctx, int kind, int c, uint16_t font, uint32_t sc, float th)
{
    if (pr_pad_cell(kind, c) >= 0)
        return th * SYM_D * SYM_W;
    return (float)text_w(ctx, wr_pad_control_name(c), font, sc);
}

/* a pad control's symbol, its left edge at x */
static void ctl_draw(X86Ctx *ctx, int kind, int c, float x, float cy, uint16_t font, uint32_t sc, float th)
{
    int cell = pr_pad_cell(kind, c);
    if (cell >= 0)
        pr_draw(cell, x + th * SYM_D * SYM_W / 2, cy, th * SYM_D);
    else
        put_text(ctx, wr_pad_control_name(c), (int)x, (int)(cy - th / 2), font, sc);
}

/* a key: its symbol, else a key cap with its name (a light rim, dark inside) */
static float cap_w(X86Ctx *ctx, const char *s, uint16_t font, uint32_t sc, float th)
{
    if (pr_key_cell(s) >= 0)
        return th * SYM_D * SYM_W;
    return (float)text_w(ctx, s, font, sc) + th * 0.9f;
}
static void cap_draw(X86Ctx *ctx, const char *s, float x, float cy, uint16_t font, uint32_t sc, float th)
{
    int cell = pr_key_cell(s);
    if (cell >= 0) {
        pr_draw(cell, x + th * SYM_D * SYM_W / 2, cy, th * SYM_D);
        return;
    }
    float w = cap_w(ctx, s, font, sc, th), h = th * 1.2f;
    gbh_port_rect(x, cy - h / 2, w, h, 0xFFF0F0F0u);
    gbh_port_rect(x + 1.5f, cy - h / 2 + 1.5f, w - 3, h - 3, 0xFF303030u);
    put_text(ctx, s, (int)(x + th * 0.45f), (int)(cy - th / 2), font, sc);
}

/* a binding line's value, its right edge at xr, the line's top at y; two passes: measure, then draw */
static void bind_value_draw(X86Ctx *ctx, const char *v, int keyboard, float xr, int y, uint16_t font, uint32_t sc)
{
    if (!pr_ready()) {
        put_text(ctx, v, (int)xr - text_w(ctx, v, font, sc), y, font, sc);
        return;
    }
    int kind = pad_kind(NULL);
    if (kind == HD_KEYS)
        kind = HD_XBOX;   /* no pad: the Xbox names, as the text had them */
    float th = (float)text_w(ctx, "M", font, sc) * 1.1f, cy = (float)y + th / 2, sp = th * 0.3f;
    float total = 0, x = 0;
    for (int pass = 0; pass < 2; pass++) {
        if (pass)
            x = xr - total;
        const char *p = v;
        while (*p) {
            const char *sep = NULL, *q = p;
            for (; *q; q++)
                if (!strncmp(q, " / ", 3) || !strncmp(q, " + ", 3)) {
                    sep = q;
                    break;
                }
            size_t n = (size_t)(q - p);
            char tok[48];
            snprintf(tok, sizeof tok, "%.*s", (int)(n < sizeof tok - 1 ? n : sizeof tok - 1), p);
            int c = keyboard ? -1 : ctl_by_name(p, n);
            int is_text = !strcmp(tok, "-") || !strcmp(tok, "?") || strstr(tok, "PRESS ") == tok;
            float w;
            if (c >= 0)
                w = ctl_w(ctx, kind, c, font, sc, th);
            else if (keyboard && !is_text)
                w = cap_w(ctx, tok, font, sc, th);
            else
                w = (float)text_w(ctx, tok, font, sc);
            if (pass) {
                if (c >= 0)
                    ctl_draw(ctx, kind, c, x, cy, font, sc, th);
                else if (keyboard && !is_text)
                    cap_draw(ctx, tok, x, cy, font, sc, th);
                else
                    put_text(ctx, tok, (int)x, y, font, sc);
            }
            x += w;
            if (!sep)
                break;
            char s2[2] = { sep[1], 0 };   /* "/" or "+" with a little room around */
            float sw = (float)text_w(ctx, s2, font, sc);
            if (pass)
                put_text(ctx, s2, (int)(x + sp), y, font, sc);
            x += sw + 2 * sp;
            p = sep + 3;
        }
        if (!pass)
            total = x;
    }
}

/* the hints of the port page shown now: CLEAR on CUSTOM MAPPING, DEFAULT where a line can go back to its default */
static void page_hints(const char *label[4])
{
    label[HB_SOUTH] = "CONFIRM";
    label[HB_EAST] = "BACK";
    label[HB_WEST] = label[HB_NORTH] = NULL;
    g_north_key = "HOME";
    if (g_vp == VP_MAP) {
        label[HB_SOUTH] = "SET MARKER";
        return;
    }
    if (g_name_editing) {   /* typing a name: Backspace / Delete / Square remove the last letter */
        label[HB_WEST] = "DELETE";
        return;
    }
    if (g_vp == VP_PROFILES && g_pages[VP_PROFILES].n && g_pages[VP_PROFILES].l[0].kind == L_PROF) {
        label[HB_NORTH] = "RENAME";
        label[HB_WEST] = "DELETE";
        g_north_key = "F2";
        return;
    }
    const mpage *pg = &g_pages[g_vp];
    for (int i = 0; i < pg->n; i++)
        switch (pg->l[i].kind) {
        case L_BIND: label[HB_WEST] = "CLEAR"; /* fall through */
        case L_OPT: case L_VOL: case L_CHEAT: case L_SHPARAM: case L_MODON: case L_MODOPT:
            label[HB_NORTH] = "DEFAULT";
            break;
        default: break;
        }
}

#define X_LABEL 290
#define X_RIGHT 615
#define Y_FIRST 205
#define Y_STEP  20
#define SCALE   0x3000u   /* 0.75: label and value fit the right half */

/* After the game drew page 12 (its blank line): the port's lines. */
/* Android: the on-screen keyboard covers the PLAYER line while a name is typed (issue #4) - the name being typed is
 * shown above the keyboard, in the menu's own fonts */
static void name_entry_panel(X86Ctx *ctx, uint32_t f)
{
#if defined(__ANDROID__)
    if (!wr_mem_valid(f + 0x110u, 4) || wr_rd32(f + 0x110u) != 3 || !wr_mem_valid(f + 0xC98Cu, 20))
        return;
    char name[16], line[40];
    int n = 0;
    for (; n < 9; n++) {
        uint16_t c = wr_rd16(f + 0xC98Cu + 2u * (uint32_t)n);
        if (!c) break;
        name[n] = c < 0x80 ? (char)toupper((int)c) : '#';
    }
    name[n] = 0;
    if (!g_strbuf)   /* text_w writes into it (the menu's own draw allocates it only after this) */
        g_strbuf = wr_galloc(256);
    snprintf(line, sizeof line, "%s%s", name, ((wr_time_ms() / 400) & 1) ? "_" : " ");
    uint16_t font = wr_rd16(f + FE_FONT), hi = wr_rd16(FONT_HILITE);
    gbh_port_rect(120.0f, 116.0f, 400.0f, 58.0f, 0xC0000000u);   /* above the keyboard (it covers ~60 % from below) */
    const char *t = "ENTER NAME, THEN ENTER";
    put_text(ctx, t, (640 - text_w(ctx, t, font, 0x4000u)) / 2, 120, font, 0x4000u);
    put_text(ctx, line, (640 - text_w(ctx, name[0] ? name : "_", hi, 0x4000u)) / 2, 144, hi, 0x4000u);
#else
    (void)ctx; (void)f;
#endif
}

/* EXIT GAME? (maintainer 2026-12-05): a box in the middle of the screen, the question above, YES left and NO right */
static void draw_confirm(X86Ctx *ctx, int sw, int sh, uint16_t font, uint16_t hi, uint32_t tsc, uint32_t sc,
                         uint32_t hsc)
{
    const mpage *pg = &g_pages[g_vp];
    int bw = sw * 45 / 100, bh = sh * 26 / 100;
    if (bw < 300)
        bw = 300;
    int bx = (sw - bw) / 2, by = (sh - bh) / 2;
    if (opt_get(OPT_PAUSE_BACK) == 0 && g_host != HOST_PAUSE)   /* the main menu's question: DARK a box (in the pause
                                                                  * menu DARK darkens the whole screen, 2026-12-18) */
        gbh_port_rect((float)bx, (float)by, (float)bw, (float)bh, 0xC0201410u);
    int tw = text_w(ctx, pg->title, hi, tsc);
    if (tw > bw - 20 && tw > 0) {   /* a long question ("EXIT TO MAIN MENU?") smaller, inside the box */
        tsc = (uint32_t)((uint64_t)tsc * (uint32_t)(bw - 20) / (uint32_t)tw);
        tw = text_w(ctx, pg->title, hi, tsc);
    }
    put_text(ctx, pg->title, (sw - tw) / 2, by + bh / 5, hi, tsc);
    for (int i = 0; i < pg->n && i < 2; i++) {
        uint16_t fo = i == g_cur ? hi : font;
        uint32_t s = i == g_cur ? hsc : sc;
        int w = text_w(ctx, pg->l[i].label, fo, s), cx = sw / 2 + (i ? -1 : 1) * bw / 4;   /* line 1 YES left, line 0 NO right */
        put_text(ctx, pg->l[i].label, cx - w / 2, by + bh * 3 / 5, fo, s);
    }
}

static void menu_draw_page(X86Ctx *ctx, uint32_t f);
void gta2_menu_draw(X86Ctx *ctx)
{
    uint32_t f = fe();
    if (!f)
        return;
    name_entry_panel(ctx, f);
    int port = wr_rd16(f + FE_PAGE) == PORT_PAGE && g_last_page == PORT_PAGE;
    if (port)
        menu_draw_page(ctx, f);
    if (port && g_name_editing && gta2_menu_osk_visible())
        osk_draw_menu(ctx, f);
    /* KEY HINTS in every menu (maintainer 2026-12-05): the game's own pages CONFIRM / BACK, ours also CLEAR / DEFAULT */
    const char *label[4] = { "CONFIRM", "BACK", NULL, NULL };
    int mp = port && (g_vp == VP_MP || g_vp == VP_MPLOBBY);
    if (mp)
        gta2_mpui_hints(label);
    else if (port)
        page_hints(label);
    if (port && gta2_menu_osk_visible()) {   /* the on-screen keyboard's buttons */
        label[HB_SOUTH] = "SELECT";
        label[HB_EAST] = "BACK";
        label[HB_WEST] = "DELETE";
        label[HB_NORTH] = "DONE";
    }
    if (mp)   /* the MULTIPLAYER screens: no Rockstar badge - in the bottom right corner (maintainer 2026-12-05) */
        draw_hints(ctx, 640, 480, wr_rd16(f + FE_FONT), 0x2800u, label, 1);
    else
        draw_hints(ctx, 556, 471, wr_rd16(f + FE_FONT), 0x2800u, label, 0);   /* left of the Rockstar badge, its height */
}

/* OPTIONS STYLE MODERN (maintainer 2026-12-18), the frame: title, tabs (L1 / R1), the page's lines left with section
 * headings, a line's choice as "VALUE  2 / 3  < >", ON / OFF as a switch, a number range as a bar; on the right the
 * chosen line and its choices (or a sub-page's lines); "1 / 24" under the list. The port's own slate and amber, the
 * game's fonts. W x H: 640 x 480 in the main menu, the screen's pixels in the pause menu; row: a line's height. */
static int opt_onoff(int id)
{
    return opt_count(id) == 2 && !strcmp(opt_choice_label(id, 0), "OFF") && !strcmp(opt_choice_label(id, 1), "ON");
}

static void opts_switch(float x, float cy, float h, int on)
{
    float w = h * 1.9f;
    gbh_port_rect(x, cy - h / 2, w, h, on ? 0xFF30B0FFu : 0x60FFFFFFu);   /* track: amber when on */
    float k = h * 0.72f, kx = on ? x + w - k - (h - k) / 2 : x + (h - k) / 2;
    gbh_port_rect(kx, cy - k / 2, k, k, on ? 0xFFFFFFFFu : 0xFF2A2420u);
}

static void opts_bar(float x, float cy, float w, float h, float f)
{
    gbh_port_rect(x, cy - h / 2, w, h, 0x50FFFFFFu);
    gbh_port_rect(x, cy - h / 2, w * f, h, 0xFF30B0FFu);
    gbh_port_rect(x + w * f - 1, cy - h, 2, h * 2, 0xFFFFFFFFu);
}

/* the L1 / R1 marks beside the tabs: the pad's symbols, the keys' names on the keyboard */
static float opts_shoulder(X86Ctx *ctx, int right, float x, float cy, float d, uint16_t font, uint32_t sc)
{
    int dev = hint_device();
    if (dev == HD_KEYS || !pr_ready()) {
        const char *k = right ? "PGDN" : "PGUP";
        float w = (float)text_w(ctx, k, font, sc);
        put_text(ctx, k, (int)(right ? x : x - w), (int)(cy - d * 0.35f), font, sc);
        return w;
    }
    int cell = pr_pad_cell(dev, right ? WR_PAD_RB : WR_PAD_LB);
    if (cell >= 0)
        pr_draw(cell, right ? x + d / 2 : x - d / 2, cy, d);
    return d;
}

void gta2_mpui_background(const char *name, float W, float H);   /* gta2_mpui.c */

/* the tab's picture: the game's own frontend art from the player's files, as the MULTIPLAYER screens show it - blurred
 * and dark (maintainer 2026-12-18: not the standard background made for menus on the right) */
static const char *opts_tab_art(int tab)
{
    /* the maintainer's choice (2026-12-18), in the tabs' order */
    switch (tab) {
    case VP_DISPLAY: return "1_Options";
    case VP_SHADERS: return "1_Play";
    case VP_PERF: return "1_Quit";
    case VP_SOUND: return "2_Bonus1";
    case VP_CONTROLS: return "2_League";
    case VP_GAMEPLAY: return "2_Bonus3";
    case VP_MODS: return "2_Name";
    case VP_CHEATS: return "2_Level2";
    default: return "2_Restart";
    }
}

/* a heading: GTA 2's red (the highlight font) as it is - the first version (maintainer 2026-12-18) */
static void opts_head(X86Ctx *ctx, const char *t, float x, float y, uint16_t hi, uint32_t sc, float h)
{
    (void)h;
    put_text(ctx, t, (int)x, (int)y, hi, sc);
}

static void draw_opts_modern(X86Ctx *ctx, float W, float H, uint16_t font, uint16_t hi, uint32_t fsc, uint32_t hsc,
                             float row)
{
    const mpage *root = &g_pages[VP_ROOT], *pg = &g_pages[g_vp];
    gta2_mpui_background(opts_tab_art(opts_tab_now()), W, H);
    gbh_port_rect(0, 0, W, H, 0x50201A16u);   /* a light slate veil: the picture stays recognisable */
    float mx = W * 0.05f, y = H * 0.05f, th = row * 0.5f;
    opts_head(ctx, "RECOMP OPTIONS", mx, y, hi, hsc, row);
    /* tabs: all in one row as at first, the text smaller so they fit (maintainer 2026-12-18); the chosen tab in GTA 2's
     * red with the light text */
    float ty = y + row * 2.0f, tabh = row * 1.1f, pad = row * 0.4f, d = tabh * 0.9f;
    uint32_t tsc = fsc * 5 / 8;
    float sw0 = opts_shoulder(ctx, 0, -10000, 0, d, font, fsc * 3 / 4), avail = W - 2 * mx - 2 * (sw0 + pad), total = 0;
    for (int i = 0; i < root->n; i++)
        total += (float)text_w(ctx, root->l[i].label, font, tsc) + 2 * pad + 3;
    if (total > avail && total > 0) {   /* still too wide: smaller again */
        tsc = (uint32_t)((float)tsc * avail / total);
        pad *= avail / total;
    }
    int tab = opts_tab_now();
    float x = mx + sw0 + pad;
    opts_shoulder(ctx, 0, x - pad * 0.5f, ty + tabh / 2, d, font, fsc * 3 / 4);
    for (int i = 0; i < root->n; i++) {
        const char *t = root->l[i].label;
        float w = (float)text_w(ctx, t, font, tsc) + 2 * pad;
        int sel = root->l[i].kind == L_PAGE && root->l[i].arg == tab;
        gbh_port_rect(x, ty, w, tabh, sel ? 0xFF1414C8u : 0x40000000u);   /* GTA 2 red */
        put_text(ctx, t, (int)(x + pad), (int)(ty + tabh * 0.28f), font, tsc);
        x += w + 3;
    }
    opts_shoulder(ctx, 1, x + pad * 0.5f, ty + tabh / 2, d, font, fsc * 3 / 4);
    /* the list on the left */
    float lx0 = mx, lx1 = W * 0.54f, ly = ty + tabh + row * 1.0f;
    uint32_t lsc = fsc * 3 / 4, lhsc = hsc * 3 / 4;
    if (g_vp != VP_ROOT) {   /* the page's name heads the list */
        opts_head(ctx, pg->title, lx0, ly, hi, hsc * 7 / 8, row);
        ly += row * 1.5f;
    }
    int fit = (int)((H * 0.86f - ly) / row);
    if (fit < 3)
        fit = 3;
    if (g_cur < g_top)
        g_top = g_cur;
    if (g_cur >= g_top + fit)
        g_top = g_cur - fit + 1;
    char v[128];
    int nsel = 0, isel = 0;
    for (int i = 0; i < pg->n; i++)
        if (pg->l[i].kind != L_HEAD) {
            nsel++;
            if (i <= g_cur)
                isel = nsel;
        }
    for (int i = g_top; i < pg->n && i < g_top + fit; i++) {
        const mline *l = &pg->l[i];
        float yy = ly + (float)(i - g_top) * row, cy = yy + row * 0.32f;
        if (l->kind == L_HEAD) {   /* a section heading */
            if (l->label && l->label[0])
                opts_head(ctx, l->label, lx0, yy + row * 0.1f, hi, lhsc, row);
            continue;
        }
        int sel = i == g_cur;
        if (sel)
            gbh_port_rect(lx0 - 8, yy - row * 0.18f, lx1 - lx0 + 16, row * 0.95f, 0x34FFFFFFu);
        gbh_port_rect(lx0, yy + row * 0.78f, lx1 - lx0, 1, 0x22FFFFFFu);   /* the line under a row */
        uint16_t fo = sel ? hi : font;
        uint32_t sc = sel ? lhsc : lsc;
        put_text(ctx, line_label(l), (int)(lx0 + 6), (int)yy, fo, sc);
        float xr = lx1 - 6;
        if (l->kind == L_OPT && opt_visible(l->arg)) {
            int id = l->arg, n = opt_count(id), c = opt_get(id);
            if (opt_onoff(id)) {
                float h = row * 0.42f;
                opts_switch(xr - h * 1.9f, cy, h, c);
                put_text(ctx, c ? "ON" : "OFF", (int)(xr - h * 1.9f - 8 - (float)text_w(ctx, c ? "ON" : "OFF", fo, sc)),
                         (int)yy, fo, sc);
            } else if (opt_is_numeric(id) || n > 12) {
                line_value(l, v, sizeof v);
                float vw = (float)text_w(ctx, v, fo, sc), bw = (lx1 - lx0) * 0.22f;
                put_text(ctx, v, (int)(xr - vw), (int)yy, fo, sc);
                opts_bar(xr - vw - 10 - bw, cy, bw, row * 0.14f, n > 1 ? (float)c / (float)(n - 1) : 0);
            } else {   /* VALUE  < >  (no "2 / 3": the choices stand on the right, maintainer 2026-12-18) */
                const char *lab = opt_choice_label(id, c);
                float aw = (float)text_w(ctx, "< >", fo, sc);
                put_text(ctx, "< >", (int)(xr - aw), (int)yy, fo, sc);
                put_text(ctx, lab, (int)(xr - aw - 12 - (float)text_w(ctx, lab, fo, sc)), (int)yy, fo, sc);
            }
        } else if (l->kind == L_PAGE || l->kind == L_SUBPAGE) {
            put_text(ctx, ">", (int)(xr - (float)text_w(ctx, ">", fo, sc)), (int)yy, fo, sc);
        } else {
            line_value(l, v, sizeof v);
            if (v[0] && l->kind == L_BIND)
                bind_value_draw(ctx, v, g_map_keyboard, xr, (int)yy, fo, sc);
            else if (v[0])
                put_text(ctx, v, (int)(xr - (float)text_w(ctx, v, fo, sc)), (int)yy, fo, sc);
        }
    }
    {   /* "3 / 24" under the list */
        char cnt[24];
        snprintf(cnt, sizeof cnt, "%d / %d", isel, nsel);
        put_text(ctx, cnt, (int)lx0, (int)(H * 0.89f), font, lsc);
    }
    /* the chosen line on the right: only where there is something to show - its choices or a page's lines; an ON / OFF
     * line or a number shows nothing there (maintainer 2026-12-18) */
    if (g_cur < 0 || g_cur >= pg->n)
        return;
    const mline *l = &pg->l[g_cur];
    int choices = l->kind == L_OPT && opt_visible(l->arg) && !opt_onoff(l->arg) && !opt_is_numeric(l->arg) &&
                  opt_count(l->arg) <= 12;
    int page = (l->kind == L_PAGE || l->kind == L_SUBPAGE) && g_pages[l->arg].n > 0;
    if (!choices && !page)
        return;
    gbh_port_rect(W * 0.58f, ly - row * 0.3f, 2, H * 0.86f - ly, 0x30FFFFFFu);   /* the divider */
    float rx0 = W * 0.62f, rx1 = W - mx, ry = ly;
    const char *name = l->kind == L_PAGE || l->kind == L_SUBPAGE ? l->label : line_label(l);
    opts_head(ctx, name, rx0, ry, hi, lhsc, row);
    gbh_port_rect(rx0, ry + row * 0.95f, rx1 - rx0, 1, 0xFF30B0FFu);   /* amber rule under the name */
    ry += row * 1.4f;
    if (choices) {
        int id = l->arg, c = opt_get(id);
        for (int k = 0; k < opt_count(id) && ry < H * 0.86f; k++, ry += row * 0.9f) {
            if (k == c)
                gbh_port_rect(rx0, ry - row * 0.1f, 4, row * 0.7f, 0xFF30B0FFu);
            put_text(ctx, opt_choice_label(id, k), (int)(rx0 + 14), (int)ry, k == c ? hi : font, k == c ? lhsc : lsc);
        }
    } else if (l->kind == L_PAGE || l->kind == L_SUBPAGE) {   /* what the page holds */
        const mpage *sp = &g_pages[l->arg];
        for (int k = 0; k < sp->n && ry < H * 0.86f; k++, ry += row * 0.9f) {
            const mline *s = &sp->l[k];
            if (s->kind == L_HEAD) {
                if (s->label && s->label[0])
                    opts_head(ctx, s->label, rx0, ry, hi, lhsc * 7 / 8, row);
                continue;
            }
            put_text(ctx, s->kind == L_PAGE || s->kind == L_SUBPAGE ? s->label : line_label(s), (int)(rx0 + 14), (int)ry,
                     font, lsc * 7 / 8);
        }
    }
    (void)th;
}

static void menu_draw_page(X86Ctx *ctx, uint32_t f)
{
    if (!g_strbuf)
        g_strbuf = wr_galloc(256);
    uint16_t font = wr_rd16(f + FE_FONT), hi = wr_rd16(FONT_HILITE);
    const mpage *pg = &g_pages[g_vp];
    int xl = X_LABEL, xr = X_RIGHT;
    if (g_vp == VP_MP || g_vp == VP_MPLOBBY) {
        gta2_mpui_draw(ctx);
        return;
    }
    if (g_vp == VP_PADVIEW) {
        draw_padview(ctx, 640, 480, font, hi, 0x2400u, 0x3000u);
        return;
    }
    if (is_confirm(g_vp)) {
        draw_confirm(ctx, 640, 480, font, hi, 0x4000, SCALE, SCALE);
        return;
    }
    if (opts_modern_page(g_vp)) {   /* OPTIONS STYLE MODERN (maintainer 2026-12-18) */
        draw_opts_modern(ctx, 640, 480, font, hi, SCALE, SCALE, 22.0f);
        if (g_vp == VP_MOD)
            mod_state_line();
        sprint_bar_preview();
        return;
    }
    if (g_vp == VP_SHADERS || g_vp == VP_SHBROWSE || g_vp == VP_SHPARAMS) {
        /* the shader pages: a test picture behind, the lines centred and wide on a dark panel so
         * long preset names fit (maintainer 2026-11-26) */
        xl = 40;
        xr = 600;
        gbh_port_image(gta2_shader_test_picture(), 640, 480, 0, 0, 640, 480);
        int rows = pg->n - g_top < VISIBLE ? pg->n - g_top : VISIBLE;
        gbh_port_rect((float)(xl - 12), (float)(Y_FIRST - 48), (float)(xr - xl + 24),
                      (float)(48 + rows * Y_STEP + 30), 0xB0000000u);
    } else if (g_vp == VP_OVERVIEW) {   /* three columns: the whole width on a dark panel */
        xl = 24;
        xr = 616;
        int rows = pg->n - g_top < VISIBLE ? pg->n - g_top : VISIBLE;
        gbh_port_rect((float)(xl - 12), (float)(Y_FIRST - 48), (float)(xr - xl + 24),
                      (float)(48 + rows * Y_STEP + 30), 0xD0000000u);
    }
    put_text(ctx, pg->title, xl, Y_FIRST - 38, font, 0x4000);
    char v[128];
    for (int i = g_top; i < pg->n && i < g_top + VISIBLE; i++) {
        const mline *l = &pg->l[i];
        int y = Y_FIRST + (i - g_top) * Y_STEP;
        uint16_t fo = i == g_cur ? hi : font;
        line_value(l, v, sizeof v);
        if (l->kind == L_OVR) {
            draw_overview_row(ctx, l, v, xl, xr, y, fo, 0x2800u);
            continue;
        }
        if (l->kind == L_SUBPAGE) {   /* a page of its own: the same place and type as any line */
            put_text(ctx, l->label, xl, y, fo, SCALE);
            continue;
        }
        put_text(ctx, line_label(l), xl, y, fo, SCALE);
        if (v[0] && l->kind == L_BIND)   /* the pad's own symbols (maintainer 2026-12-05) */
            bind_value_draw(ctx, v, g_map_keyboard, (float)xr, y, fo, SCALE);
        else if (v[0])
            put_text(ctx, v, xr - text_w(ctx, v, fo, SCALE), y, fo, SCALE);
    }
    if (g_top > 0)
        put_text(ctx, "...", xl, Y_FIRST - 16, font, SCALE);
    if (g_top + VISIBLE < pg->n)
        put_text(ctx, "...", xl, Y_FIRST + VISIBLE * Y_STEP - 6, font, SCALE);
    if (g_vp == VP_SHADERS && gta2_shader_hint())
        put_text(ctx, gta2_shader_hint(), xl, Y_FIRST + 4 * Y_STEP, font, SCALE);
    if (g_vp == VP_DAYNIGHT) {
        const char *h0, *h1, *h2;   /* below the six lines: the day's length, then CUSTOM's two lines */
        dn_hint(&h0, &h1, &h2);
        put_text(ctx, h0, xl, Y_FIRST + (h1 ? 6 : 7) * Y_STEP, font, SCALE);
        if (h1)
            put_text(ctx, h1, xl, Y_FIRST + 7 * Y_STEP, font, SCALE);
        if (h2)
            put_text(ctx, h2, xl, Y_FIRST + 8 * Y_STEP, font, SCALE);
    }
    if (g_vp == VP_LANG || g_vp == VP_MODRESTART)
    {   /* two lines: one is too wide for the 4:3 page */
        put_text(ctx, g_vp == VP_LANG ? "THE NEW LANGUAGE" : "THE MOD CHANGE", xl, Y_FIRST + 3 * Y_STEP, font, SCALE);
        put_text(ctx, "NEEDS A RESTART", xl, Y_FIRST + 4 * Y_STEP, font, SCALE);
    }
    if (g_vp == VP_MOD)
        mod_state_line();   /* a running mod's own state follows at once */
    sprint_bar_preview();
}

/* After the game read its Debug flags at start, and whenever the profile changes: the profile's saved cheats */
void gta2_menu_apply_cheats(void)
{
    for (int i = 0; i < N_CHEATS; i++) {
        char key[48];
        cheat_key(i, key, sizeof key);
        wr_wr8(g_cheats[i].flag, (uint8_t)(wr_settings_get_int(key, g_cheats[i].def) != 0));
    }
}

/* ---- the pause menu over the game ----------------------------------------------------------- */

/* ASPECT RATIO changed during a game: the game's own WM_SETFOCUS sequence
 * (docs/re/enhancements.md §3) - re-read Screen\\full_width and set the mode
 * (sub_004CC5C0), refresh cameras + HUD (sub_004CB880), forced tick off -
 * at a loop-step boundary, not during a movie or with the surface locked. */
extern int g_gta2_aspect_pending;

static void apply_aspect_live(X86Ctx *ctx, uint32_t g)
{
    if (!g_gta2_aspect_pending)
        return;
    uint32_t vs = wr_rd32(0x00673D20u);
    if (!g || wr_rd8(0x00595018u) || wr_rd32(0x00673E2Cu) || !vs || (wr_rd32(vs + 4) & 2u))
        return;   /* not now (or not in a game: the next game reads it anyway) */
    if (wr_call_guest(ctx, 0x00481DD0u, 0, NULL))
        return;   /* a movie plays */
    g_gta2_aspect_pending = 0;
    uint32_t ecx = ctx->r_ecx;
    wr_call_guest(ctx, 0x004CC5C0u, 0, NULL);
    wr_call_guest(ctx, 0x004CB880u, 0, NULL);
    wr_wr8(0x006735A5u, 0);
    ctx->r_ecx = ecx;
    wr_log("aspect: switched in the game to %ux%u", g_gfx.w, g_gfx.h);
}

/* Between two game loop steps (before sub_00462A30): START / Esc opens the
 * menu (the game pauses itself, freeze.wav); while open the port reads the
 * keys and the game gets none. Only in single-player games. */
void gta2_pause_tick(X86Ctx *ctx)
{
    uint32_t g = gta2_game();
    int playing = g && wr_mem_valid(g, 0x40) && wr_rd8(g + 0x23) == 1 && !wr_rd32(0x00673E2Cu) &&
                  !wr_rd8(0x00595018u);
    /* Esc / START never reach the game in play: they open this menu (the
     * game's own "Is that it?" prompt is replaced by EXIT TO MAIN MENU) */
    g_wr_key_hidden[0x01] = (uint8_t)playing;
    g_wr_key_hidden[0x42] = 1;   /* F8: the game would minimise and start the GTA2 Manager (gone) */
    if (!playing) {
        if (g_pause_open)
            pause_close(ctx, 0);
        if (!g)
            g_gta2_aspect_pending = 0;   /* no game: the next one reads the new width at its start */
        return;
    }
    apply_aspect_live(ctx, g);
    gta2_peds_live(ctx);
    gta2_node_pool_tick(ctx);   /* issue #19: the 16-byte node pool at 0x005D85A0 ran empty in Penal Ties! */
    {   /* dev: WR_TEST_BLOOD=1 - one blood pool at the player after 12 s of play */
        static int done;
        static uint32_t t0;
        if (!done && getenv("WR_TEST_BLOOD") && gta2_player_ped()) {
            if (!t0)
                t0 = wr_time_ms();
            else if (wr_time_ms() - t0 > 12000) {
                uint32_t pp = gta2_player_ped(), a[3] = { wr_rd32(pp + 0x1AC), wr_rd32(pp + 0x1B0), wr_rd32(pp + 0x1B4) };
                uint32_t ecx = ctx->r_ecx;
                ctx->r_ecx = wr_rd32(0x00669E74u);
                wr_call_guest(ctx, 0x0048CC50u, 3, a);
                ctx->r_ecx = ecx;
                done = 1;
            }
        }
    }
    static uint8_t prev[256];
    uint8_t st[256];
    wr_keys_dik_state(st);
#define EDGE(k) ((st[k] & 0x80) && !(prev[k] & 0x80))
    int esc = EDGE(0x01), enter = EDGE(0x1C) || (EDGE(KEY_K) && !menu_typing(0)), up = EDGE(0xC8), down = EDGE(0xD0),
        left = EDGE(0xCB), right = EDGE(0xCD), home = EDGE(0xC7);   /* K confirms too (Return is the pause key) */
    g_clear_req = EDGE(0xD3) || EDGE(0x0E);   /* Delete / Backspace (pad Square): a CUSTOM MAPPING line on no button */
#undef EDGE
    memcpy(prev, st, sizeof prev);
    int mapkey = gta2_map_key_pressed();   /* OPEN MAP: straight to the MAP page (maintainer 2026-12-03) */
    if (g_pause_open) {
        uint8_t held[4] = { st[0xC8], st[0xD0], st[0xCB], st[0xCD] };
        key_repeat(held, &up, &down, &left, &right);
    }
    if (!g_pause_open) {
        uint32_t player = gta2_player();
        if ((!esc && !mapkey) || (player && wr_rd8(player + 0x78A)))
            return;
        if (wr_rd32(g) == 1)
            call_this(ctx, FN_PAUSE, g, 0, NULL);
        if (wr_rd32(g) != 2)
            return;   /* the game would not pause (a state change in progress) */
        lang_init();
        build_cheat_page();
        g_pause_open = 1;
        g_host = HOST_PAUSE;
        g_pages[VP_SHADERS].n = 5;   /* + TAKE TEST PICTURE */
        {   /* the lines by the switches: SAVE GAME with ENHANCEMENTS > SAVE ANYWHERE, MAP with MINIMAP > PAUSE MAP */
            static mline l_pause_now[8];
            int n = 0;
            l_pause_now[n++] = l_pause[0];   /* RESUME */
            if (opt_get(OPT_SAVE_ANYWHERE))
                l_pause_now[n++] = l_pause[1];   /* SAVE GAME */
            if (opt_get(OPT_MINIMAP) && opt_get(OPT_PAUSE_MAP))
                l_pause_now[n++] = l_pause_map[2];   /* MAP */
            for (int i = 2; i < (int)(sizeof l_pause / sizeof l_pause[0]); i++)
                l_pause_now[n++] = l_pause[i];   /* RESTART AREA ... EXIT TO MAIN MENU */
            g_pages[VP_PAUSE].l = l_pause_now;
            g_pages[VP_PAUSE].n = n;
        }
        g_wr_input_captured = 1;
        g_vp = mapkey && !esc ? VP_MAP : VP_PAUSE;
        g_map_direct = g_vp == VP_MAP;   /* opened by OPEN MAP: B / Esc or OPEN MAP again go straight back to the game */
        g_cur = g_top = 0;
        return;
    }
    /* OPEN MAP again on the MAP page closes it (from the pause menu's MAP line too); B / Esc on a map OPEN MAP opened
     * goes back to the game, not through the pause menu (maintainer 2026-12-05: the key did not close it, and leaving
     * showed the pause menu for a moment) */
    /* FULL SCREEN MAP: B / Esc first closes its panel */
    if (g_vp == VP_MAP && esc && g_fm_panel && opt_get(OPT_MAP_STYLE) == 1) {
        g_fm_panel = 0;
        wr_wr32(FE_SOUND, SND_BACK);
        return;
    }
    if (g_vp == VP_MAP && (mapkey || (esc && g_map_direct))) {
        g_map_direct = 0;
        pause_close(ctx, 1);
        wr_wr32(FE_SOUND, SND_BACK);
        return;
    }
    /* OWN WAYPOINT (maintainer 2026-12-04): on the MAP page the arrows / stick / d-pad move a cursor (faster the longer
     * they are held), A / Enter sets the marker there or removes it, B / Esc goes back */
    static int was_map;
    static uint32_t map_t;
    static float map_hold;
    if (g_vp == VP_MAP && !esc) {
        uint32_t now = wr_time_ms();
        if (!was_map) {
            gta2_radar_cursor_reset();
            map_t = now;
            map_hold = 0;
        }
        was_map = 1;
        float dt = (float)(now - map_t) / 1000.0f;
        map_t = now;
        if (dt > 0.1f)
            dt = 0.1f;
        float vx = (float)((st[0xCD] & 0x80) != 0) - (float)((st[0xCB] & 0x80) != 0);
        float vy = (float)((st[0xD0] & 0x80) != 0) - (float)((st[0xC8] & 0x80) != 0);
        if (opt_get(OPT_MAP_STYLE) == 1) {   /* FULL SCREEN MAP */
            fullmap_input(st, vx, vy, dt, enter, up, down, left, right, home);
            return;
        }
        map_hold = vx != 0 || vy != 0 ? map_hold + dt : 0;
        float speed = 10.0f + 70.0f * fminf(map_hold / 1.5f, 1.0f);   /* blocks per second */
        if (vx != 0 && vy != 0)
            speed *= 0.7071f;
        gta2_radar_cursor_move(vx * speed * dt, vy * speed * dt);
        if (enter)
            wr_wr32(FE_SOUND, gta2_radar_waypoint_toggle() ? SND_SELECT : SND_BACK);
        return;
    }
    was_map = 0;
    menu_keys(ctx, 0, left, right, up, down, enter, esc, home);
}

/* The game's PAUSED panel (sub_004C9FA0) stays hidden while the menu is open. */
/* the game's PAUSED panel stays on F6 (maintainer 2026-12-03), but never comes with Esc: hidden while this menu is
 * open, while the game is still paused from it (a close that does not resume), and 2 s after it closed (the panel
 * stays up a moment after a pause ends) */
int gta2_pause_hide_panel(void)
{
    static int from_menu;
    static uint32_t last_open;
    uint32_t now = wr_time_ms(), g = gta2_game();
    if (g_pause_open) {
        from_menu = 1;
        last_open = now;
        return 1;
    }
    if (from_menu && g && wr_mem_valid(g, 4) && wr_rd32(g) == 2)
        return 1;
    from_menu = 0;
    return now - last_open < 2000;
}

/* ---- the game's own pause pieces in the port's pause menu (maintainer 2026-12-03) ------------------------------
 * The game's PAUSED panel (sub_004C9FA0, F6 / F7 step its line) is hidden while the menu is open; two of its pieces
 * come into the menu instead: its red PAUSED badge in place of the white title, and its gang lines ("<gang> Jobs
 * Passed: n/m" with the gang's symbol) on the MAP page. Drawn with the game's own functions, so in every language. */
#define FN_HUD_SPRITE 0x004C71B0u   /* (type, frame, Q14 x, Q14 y, u16 scale, int *mode, 0, 0, 0): centred */
#define FN_GXT        0x004C23A0u   /* thiscall [0x671550] (const char *key) -> u16 * */
#define FN_WSPRINTF   0x004D6D5Bu   /* (u16 *dst, u16 *fmt, ...) */
#define FN_GANG_FIRST 0x0045DD60u   /* thiscall [0x5EB898] -> the first gang */
#define FN_GANG_NEXT  0x0045DDB0u   /* thiscall [0x5EB898] -> the next */
#define FN_GANG_NAME  0x0045DD20u   /* thiscall gang -> u16 * */
static uint32_t g_wbuf, g_kbuf, g_modebuf;

static void game_bufs(void)
{
    if (!g_wbuf) {
        g_wbuf = wr_galloc(512);
        g_kbuf = wr_galloc(16);
        g_modebuf = wr_galloc(16);
    }
}

static uint32_t gxt(X86Ctx *ctx, const char *key)
{
    game_bufs();
    int i = 0;
    for (; key[i] && i < 15; i++)
        wr_wr8(g_kbuf + (uint32_t)i, (uint8_t)key[i]);
    wr_wr8(g_kbuf + (uint32_t)i, 0);
    uint32_t a[1] = { g_kbuf }, tab = wr_rd32(0x00671550u);
    return tab ? call_this(ctx, FN_GXT, tab, 1, a) : 0;
}

static void put_wtext(X86Ctx *ctx, uint32_t s, int x, int y, uint16_t font, uint32_t scale)
{
    uint32_t a[5] = { s, (uint32_t)x << 14, (uint32_t)y << 14, font, scale };
    wr_call_guest(ctx, FN_DRAW_TEXT, 5, a);
}

static int wtext_w(X86Ctx *ctx, uint32_t s, uint16_t font, uint32_t scale)
{
    uint32_t a[2] = { s, font };
    return (int)((uint64_t)wr_call_guest(ctx, FN_TEXT_W, 2, a) * scale >> 14);
}

/* a HUD sprite (type 4 the objects', 6 the HUD's own) centred at (x, y) pixels of the game screen, scale Q14: the
 * HUD's places are on a 480 lines high screen (docs/re/widescreen.md), and the HUD draw moves an x by where it is on
 * a 640-wide one (gta2_manual.c hud_anchor), so the x handed in is the one that lands at x */
void gta2_hud_sprite(X86Ctx *ctx, uint32_t type, uint32_t frame, float x, float y, uint32_t scale)
{
    if (!g_gfx.h)
        return;
    game_bufs();
    float k = 480.0f / (float)g_gfx.h, hx = x * k, hy = y * k, extra = (float)g_gfx.w * k - 640.0f;
    if (extra > 0.5f) {
        float c = hx - extra / 2, r = hx - extra;
        hx = c >= 213.0f && c < 427.0f ? c : r >= 427.0f ? r : hx;
    }
    wr_wr32(g_modebuf, 2);
    uint32_t a[9] = { type, frame, (uint32_t)(int32_t)(hx * 16384.0f), (uint32_t)(int32_t)(hy * 16384.0f),
                      (uint32_t)((float)scale * k), g_modebuf, 0, 0, 0 };
    wr_call_guest(ctx, FN_HUD_SPRITE, 9, a);
}
#define hud_sprite(ctx, type, frame, x, y, scale) gta2_hud_sprite(ctx, type, frame, (float)(x), (float)(y), scale)

/* the game's red PAUSED badge (sub_004C9FA0: three pieces 0x86 0x88 0x87 of sprite type 6, its "pause" text in
 * font [0x672F20] over them), centred at (cx, cy), k times its size */
static void pause_badge(X86Ctx *ctx, int cx, int cy, float k)
{
    uint32_t sc = (uint32_t)((float)wr_rd16(0x00672F98u) * k);
    static const uint32_t piece[3] = { 0x86, 0x88, 0x87 };
    for (int i = 0; i < 3; i++)
        hud_sprite(ctx, 6, piece[i], cx + (int)((float)(i - 1) * 93.0f * k), cy, sc);
    uint32_t s = gxt(ctx, "pause");
    if (!s)
        return;
    uint16_t font = wr_rd16(0x00672F20u);
    uint32_t tsc = (uint32_t)(16384.0f * k);
    put_wtext(ctx, s, cx - wtext_w(ctx, s, font, tsc) / 2, cy - (int)(22.0f * k), font, tsc);
}

/* a pill (a rectangle with half-round ends) in one colour */
static void pill(float x, float y, float w, float h, uint32_t c)
{
    float r = h / 2;
    gbh_port_rect(x + r, y, w - 2 * r, h, c);
    gbh_port_atlas_disc(NULL, x + r, y + r, r, 0, 0, 0, c);
    gbh_port_atlas_disc(NULL, x + w - r, y + r, r, 0, 0, 0, c);
}

/* MENU STYLE MODERN: the red PAUSED badge drawn as its own pill (w wide, centred at cx, cy) with the game's "pause"
 * text on it - the game's sprite pieces are placed by the HUD's screen zones and came apart / vanished on the left
 * panel in 16:9 (maintainer 2026-12-18, screenshots) */
static void pause_badge_fixed(X86Ctx *ctx, int cx, int cy, float w)
{
    /* the game's own three pieces (left end 0x86, middle 0x88, right end 0x87) from the level's .sty, side by side in
     * their own sizes, scaled to w wide (maintainer 2026-12-18: the port's own drawn pill looked odd) */
    static const int piece[3] = { 0x86, 0x88, 0x87 };
    void *tex[3];
    int pw[3], ph[3], total = 0, hmax = 0, ok = 1;
    for (int i = 0; i < 3 && ok; i++) {
        tex[i] = gta2_radar_user_sprite(piece[i], &pw[i], &ph[i]);
        ok = tex[i] != NULL;
        if (ok) {
            total += pw[i];
            if (ph[i] > hmax)
                hmax = ph[i];
        }
    }
    float h = w * 0.30f;
    if (ok && total > 0) {
        float f = w / (float)total, x = (float)cx - w / 2;
        h = (float)hmax * f;
        for (int i = 0; i < 3; i++) {
            gbh_port_atlas_quad(tex[i], x, (float)cy - (float)ph[i] * f / 2, (float)pw[i] * f, (float)ph[i] * f, 0, 0,
                                1, 1, 0xFFFFFFFFu, 0);
            x += (float)pw[i] * f;
        }
    } else {   /* no style read: the port's own pill */
        float x = (float)cx - w / 2, y = (float)cy - h / 2;
        pill(x - 2, y - 2, w + 4, h + 4, 0xFFD8D8E0u);
        pill(x, y, w, h, 0xFF0000B0u);
    }
    uint32_t s = gxt(ctx, "pause");
    if (!s)
        return;
    uint16_t font = wr_rd16(0x00672F20u);
    uint32_t tsc = 16384;
    int tw = wtext_w(ctx, s, font, tsc);
    if (tw > 0)
        tsc = (uint32_t)((float)tsc * (w * 0.62f) / (float)tw);
    int th = (int)((float)wtext_w(ctx, s, font, tsc) * 0.16f);   /* the font about as high as a sixth of its width */
    put_wtext(ctx, s, cx - wtext_w(ctx, s, font, tsc) / 2, cy - th, font, tsc);
}

#define FN_HUD_FRAME  0x004C6E30u   /* thiscall [0x665B40] (id) -> a type 4 frame */
#define FN_BONUS      0x00453A80u   /* thiscall 0x5EC070 (0x32) -> the bonus count */

static uint32_t deref_or_0(uint32_t pp) { return pp && wr_mem_valid(pp, 4) ? wr_rd32(pp) : 0; }

/* line k (0..6) of the game's pause panel (sub_004C9FA0, F6 / F7 step through them) into g_wbuf, with its symbol
 * (sprite type and frame, type 0 = none): 0 score, 1..3 the gangs' jobs, 4 the missions, 5 the secrets ("psec"),
 * 6 the bonuses ("pbon"). 0 when the line has nothing to say (no such gang, no game). */
static int pause_line(X86Ctx *ctx, int k, uint32_t *type, uint32_t *frame)
{
    uint32_t p = wr_rd32(0x006644BCu);
    if (!p || !wr_mem_valid(p + 0x310, 0x30))
        return 0;
    game_bufs();
    *type = 0;
    uint32_t a[5] = { g_wbuf, 0, 0, 0, 0 };
    int n = 3;
    if (k == 0) {
        a[1] = gxt(ctx, "pscore");
        a[2] = wr_rd32(p + 0x310);
    } else if (k <= 3) {
        uint32_t gm = wr_rd32(0x005EB898u);
        if (!gm)
            return 0;
        uint32_t g = call_this(ctx, FN_GANG_FIRST, gm, 0, NULL);
        for (int i = 1; i < k && g; i++)
            g = call_this(ctx, FN_GANG_NEXT, gm, 0, NULL);
        if (!g || !wr_mem_valid(g + 0x138, 1))
            return 0;
        a[1] = gxt(ctx, "pgmiss");
        a[2] = call_this(ctx, FN_GANG_NAME, g, 0, NULL);
        a[3] = deref_or_0(wr_rd32(p + 0x32C + 4u * (uint32_t)(k - 1)));
        a[4] = wr_rd32(p + 0x31C + 4u * (uint32_t)(k - 1));
        n = 5;
        *type = 6;
        *frame = wr_rd8(g + 0x138) + 0x3Fu;
        if (!a[2])
            return 0;
    } else if (k == 4 || k == 5) {
        a[1] = gxt(ctx, k == 4 ? "pmiss" : "psec");
        a[2] = deref_or_0(wr_rd32(p + (k == 4 ? 0x328u : 0x338u)));
        a[3] = wr_rd32(p + (k == 4 ? 0x314u : 0x318u));
        n = 4;
        if (k == 5) {
            uint32_t ia[1] = { 0x11E }, hud = wr_rd32(0x00665B40u);
            *type = 4;
            *frame = hud ? call_this(ctx, FN_HUD_FRAME, hud, 1, ia) : 0;
        }
    } else if (k == 6) {
        uint32_t ba[1] = { 0x32 }, ia[1] = { 0x10A }, hud = wr_rd32(0x00665B40u);
        /* "Token " before the game's "Collected: %d/%d" (maintainer 2026-12-03: without the GTA2 logo beside it, what
         * is collected was not clear); the format put together in g_wbuf's back half */
        uint32_t src = gxt(ctx, "pbon"), fmt = g_wbuf + 256, o = 0;
        if (src) {
            for (const char *t = "Token "; *t; t++, o += 2)
                wr_wr16(fmt + o, (uint16_t)*t);
            for (uint32_t i = 0; o < 254; i += 2, o += 2) {
                uint16_t c = wr_rd16(src + i);
                wr_wr16(fmt + o, c);
                if (!c)
                    break;
            }
            wr_wr16(fmt + 254, 0);
            /* the game's word starts with a capital; after "Token " a small one reads better only in English: kept */
            src = fmt;
        }
        a[1] = src;
        a[2] = call_this(ctx, FN_BONUS, 0x005EC070u, 1, ba);
        a[3] = 0x32;   /* the 50 it asked about: sub_00453A80 leaves its argument on the stack, the format's total */
        n = 4;
        *type = 4;
        *frame = hud ? call_this(ctx, FN_HUD_FRAME, hud, 1, ia) : 0;
    } else {
        return 0;
    }
    if (!a[1])
        return 0;
    wr_call_guest(ctx, FN_WSPRINTF, n, a);
    if (*type && !*frame)
        *type = 0;
    return 1;
}

#define P_FONT  1      /* the level style's HUD font (fonts 3 and 4 do not exist in play: never use them) */
#define P_HI    6      /* the "PAUSED" font for the title and the chosen line */
#define P_FONT_SCALE 0x4000u   /* the look the maintainer chose (2026-11-26) */
#define P_HI_SCALE   0x2000u   /* font 6 at half size = font 1's height */

/* ---- the network game's quit prompt (maintainer 2026-12-05) -------------------------------------------------------
 * sub_004C8710 draws quit1 / quit2 / quit3 ("Press the ENTER key to quit play." / "Press the ESC key to resume play.",
 * every language with the words ENTER and ESC) while [[0x5EB4FC]+0x38]+0x78A is set. Lines 2 and 3 are taken from the
 * game's drawer (sub_004C7280, gta2_manual.c) and drawn here: the language's own text with the key's symbol where ENTER
 * / ESC stands - the keyboard's Return / Escape, or the pad's A / B (gta2_input.c gives those to the prompt). */
static struct { uint32_t str; int32_t y; uint16_t font; int on; } g_qp[2];
static uint32_t g_qp_empty;

int gta2_quit_prompt_open(void)
{
    uint32_t a = wr_rd32(0x005EB4FCu);
    if (!a || !wr_mem_valid(a + 0x38, 4))
        return 0;
    uint32_t b = wr_rd32(a + 0x38);
    return b && wr_mem_valid(b + 0x78A, 1) && wr_rd8(b + 0x78A);
}

/* the game's drawer for line 2 (which 0) or 3 (1): an empty string back when it is drawn here */
uint32_t gta2_quit_prompt_line(int which, uint32_t str, int32_t y, uint16_t font)
{
    if (which < 0 || which > 1 || !str || !pr_ready())
        return str;
    if (!g_qp_empty) {
        g_qp_empty = wr_galloc(4);
        wr_wr16(g_qp_empty, 0);
    }
    g_qp[which].str = str;
    g_qp[which].y = y;
    g_qp[which].font = font;
    g_qp[which].on = 1;
    return g_qp_empty;
}

/* u16 text (n characters) at screen (x, y) / its width, through the guest buffer */
static int qp_put(X86Ctx *ctx, const uint16_t *s, int n, int x, int y, uint16_t font, uint32_t sc, int draw)
{
    if (!g_strbuf)
        g_strbuf = wr_galloc(256);
    if (n > 120)
        n = 120;
    for (int i = 0; i < n; i++)
        wr_wr16(g_strbuf + 2 * (uint32_t)i, s[i]);
    wr_wr16(g_strbuf + 2 * (uint32_t)n, 0);
    if (!n)
        return 0;
    if (draw) {
        uint32_t a[5] = { g_strbuf, (uint32_t)x << 14, (uint32_t)y << 14, font, sc };
        wr_call_guest(ctx, FN_DRAW_TEXT, 5, a);
        return 0;
    }
    uint32_t a[2] = { g_strbuf, font };
    return (int)((uint64_t)wr_call_guest(ctx, FN_TEXT_W, 2, a) * sc >> 14);
}

static int qp_match(const uint16_t *s, int i, const char *w)
{
    for (int k = 0; w[k]; k++)
        if (s[i + k] != (uint16_t)(unsigned char)w[k])
            return 0;
    return 1;
}

static void quit_prompt_draw(X86Ctx *ctx)
{
    uint32_t hud = wr_rd32(0x005E3CC4u);
    uint32_t sc = hud && wr_mem_valid(hud + 0xA8, 4) ? wr_rd32(hud + 0xA8) : 0;
    if (!sc)
        sc = (uint32_t)(((uint64_t)g_gfx.h << 14) / 480);
    int dev = hint_device();
    for (int w = 0; w < 2; w++) {
        if (!g_qp[w].on)
            continue;
        g_qp[w].on = 0;
        uint16_t s[200];
        int n = 0;
        for (; n < 199; n++) {
            s[n] = wr_rd16(g_qp[w].str + 2u * (uint32_t)n);
            if (!s[n])
                break;
        }
        s[n] = 0;
        const char *tok = w ? "ESC" : "ENTER";
        int tl = (int)strlen(tok), at = -1;
        for (int i = 0; i + tl <= n && at < 0; i++)
            if (qp_match(s, i, tok) && (i + tl == n || s[i + tl] < 'A' || s[i + tl] > 'Z'))
                at = i;
        int pre = at, post = at + tl;   /* English: "the ENTER key" -> the symbol alone */
        if (at >= 4 && qp_match(s, at - 4, "the "))
            pre = at - 4;
        if (at >= 0 && post + 4 <= n && qp_match(s, post, " key"))
            post += 4;
        uint16_t font = g_qp[w].font;
        int y = (int)(((int64_t)g_qp[w].y >> 14) * sc >> 14);
        if (at < 0) {   /* no ENTER / ESC in this language's text: the text as it is, centred */
            int tw = qp_put(ctx, s, n, 0, 0, font, sc, 0);
            qp_put(ctx, s, n, ((int)g_gfx.w - tw) / 2, y, font, sc, 1);
            continue;
        }
        float th = (float)text_w(ctx, "M", font, sc) * 1.1f, gap = th * 0.35f, symw = hint_sym_w(th);
        int wpre = qp_put(ctx, s, pre, 0, 0, font, sc, 0), wpost = qp_put(ctx, s + post, n - post, 0, 0, font, sc, 0);
        float total = (float)wpre + gap + symw + gap + (float)wpost, x0 = ((float)g_gfx.w - total) / 2;
        qp_put(ctx, s, pre, (int)x0, y, font, sc, 1);
        int cell = dev == HD_KEYS ? pr_key_cell(w ? "ESCAPE" : "RETURN") : pr_pad_cell(dev, w ? WR_PAD_EAST : WR_PAD_SOUTH);
        if (cell >= 0)
            pr_draw(cell, x0 + (float)wpre + gap + symw / 2, (float)y + th / 2.2f, th * SYM_D);
        qp_put(ctx, s + post, n - post, (int)(x0 + (float)wpre + gap + symw + gap), y, font, sc, 1);
    }
}

/* After the game drew its HUD (sub_004CA440, inside Begin/EndScene). */
static void pause_draw_page(X86Ctx *ctx);
/* OUT OF SYNC in a network game (gta2_mp.c): a box in the middle for a few seconds, then the game ends - as EXIT TO
 * MAIN MENU; after a network game the port starts normally again */
static void desync_step(X86Ctx *ctx)
{
    int st = gta2_mp_desync_state();
    if (!st)
        return;
    static int ended;
    if (st == 2 && !ended) {
        ended = 1;
        uint32_t g = gta2_game(), a2[2] = { 1, 2 };
        if (g)
            call_this(ctx, FN_END_GAME, g, 2, a2);
        return;
    }
    if (!g_strbuf)   /* the pause menu may never have been open */
        g_strbuf = wr_galloc(256);
    int sw = (int)g_gfx.w, sh = (int)g_gfx.h;
    float bw = (float)sw * 0.5f, bh = (float)sh * 0.2f, bx = ((float)sw - bw) / 2, by = ((float)sh - bh) / 2;
    gbh_port_rect(bx, by, bw, bh, 0xC0201410u);
    const char *t1 = "OUT OF SYNC", *t2 = "THE GAME ENDS";
    int w1 = text_w(ctx, t1, P_HI, P_HI_SCALE), w2 = text_w(ctx, t2, P_FONT, P_FONT_SCALE);
    put_text(ctx, t1, (sw - w1) / 2, (int)(by + bh * 0.2f), P_HI, P_HI_SCALE);
    put_text(ctx, t2, (sw - w2) / 2, (int)(by + bh * 0.6f), P_FONT, P_FONT_SCALE);
}

void gta2_pause_draw(X86Ctx *ctx)
{
    quit_prompt_draw(ctx);
    desync_step(ctx);
    if (!g_pause_open || g_gta2_test_grab > 0)   /* TAKE TEST PICTURE: the game's picture without the menu */
        return;
    pause_draw_page(ctx);
    if (g_vp == VP_MAP && opt_get(OPT_MAP_STYLE) == 1)
        return;   /* FULL SCREEN MAP: its own hints (maintainer 2026-12-18: CLOSE / BACK were there twice) */
    const char *label[4];   /* KEY HINTS (maintainer 2026-12-05) */
    page_hints(label);
    draw_hints(ctx, (float)g_gfx.w, (float)g_gfx.h, P_FONT, P_FONT_SCALE * 5 / 8, label, 0);
}

/* FULL SCREEN MAP: one hint line, right-aligned at (xr, cy): the pad's symbol(s) or the keyboard's key, then the text */
static float fullmap_hint(X86Ctx *ctx, int dev, int c0, int c1, const char *key, const char *label, float xr, float cy,
                          float th)
{
    uint32_t sc = P_FONT_SCALE * 9 / 16;
    float tw = (float)text_w(ctx, label, P_FONT, sc), x = xr - tw;
    put_text(ctx, label, (int)x, (int)(cy - th / 2), P_FONT, sc);
    float d = th * 1.5f, gap = th * 0.6f;
    if (dev == HD_KEYS || !pr_ready()) {
        float kw = (float)text_w(ctx, key, P_FONT, sc);
        x -= gap + kw;
        put_text(ctx, key, (int)x, (int)(cy - th / 2), P_FONT, sc);
        return x;
    }
    for (int i = c1 >= 0 ? 1 : 0; i >= 0; i--) {
        int cell = pr_pad_cell(dev, i ? c1 : c0);
        x -= gap + d;
        if (cell >= 0)
            pr_draw(cell, x + d / 2, cy, d);
        gap = th * 0.2f;
    }
    return x;
}

static void draw_fullmap(X86Ctx *ctx, int sw, int sh)
{
    float W = (float)sw, H = (float)sh;
    uint32_t now = wr_time_ms();
    float dt = g_fm_t ? (float)(now - g_fm_t) / 1000.0f : 0.0f;
    g_fm_t = now;
    if (dt > 0.1f)
        dt = 0.1f;
    /* the zoom glides to its step, the panel slides */
    float want = fm_level_r(g_fm_zl);
    g_fm_r += (want - g_fm_r) * fminf(1.0f, dt * 12.0f);
    g_fm_slide += ((float)g_fm_panel - g_fm_slide) * fminf(1.0f, dt * 14.0f);
    if (!gta2_radar_draw_screen(ctx, 0, 0, W, H, g_fm_r, g_fm_hide)) {
        gbh_port_rect(0, 0, W, H, 0xFF0C0E12u);
        put_text(ctx, "NO MAP", (int)(W * 0.45f), (int)(H * 0.45f), P_FONT, P_FONT_SCALE);
        return;
    }
    uint32_t sc = P_FONT_SCALE * 9 / 16;
    float th = (float)text_w(ctx, "M", P_FONT, sc) * 1.1f;
    if (th < 4)
        th = H * 0.025f;
    /* the zoom: rising bars top right (maintainer 2026-12-18: top right only); a bar fills as the zoom glides */
    for (int i = 0; i < FM_LEVELS; i++) {
        float bw = H * 0.012f, bh = H * (0.012f + 0.006f * (float)i);
        float bx = W - H * 0.04f - (float)(FM_LEVELS - i) * bw * 1.7f + bw * 0.7f, by = H * 0.04f + H * 0.036f - bh;
        float f = fminf(fmaxf(g_fm_zl + 1.0f - (float)i, 0.0f), 1.0f);   /* bar 0 always full */
        gbh_port_rect(bx, by, bw, bh, 0x80000000u);
        if (f > 0)
            gbh_port_rect(bx, by + bh * (1.0f - f), bw, bh * f, 0xF0FFFFFFu);
    }
    /* the hints bottom right, one per line */
    int dev = hint_device();
    float xr = W - H * 0.04f, rowh = th * 2.0f, cy = H - H * 0.05f - th / 2;
    const char *panel = g_fm_panel ? "CLOSE LEGEND" : "LEGEND";
    fullmap_hint(ctx, dev, WR_PAD_EAST, -1, "ESC", g_fm_panel ? "BACK" : "CLOSE", xr, cy, th), cy -= rowh;
    fullmap_hint(ctx, dev, WR_PAD_LB, -1, "L", panel, xr, cy, th), cy -= rowh;
    if (g_fm_panel) {
        fullmap_hint(ctx, dev, WR_PAD_SOUTH, -1, "ENTER", "SHOW / HIDE", xr, cy, th);
    } else {
        fullmap_hint(ctx, dev, WR_PAD_NORTH, -1, "HOME", "BACK TO YOU", xr, cy, th), cy -= rowh;
        fullmap_hint(ctx, dev, WR_PAD_SOUTH, -1, "ENTER", "WAYPOINT", xr, cy, th), cy -= rowh;
        fullmap_hint(ctx, dev, WR_PAD_LT, WR_PAD_RT, "PGDN / PGUP", "ZOOM STEP", xr, cy, th);
        if (dev != HD_KEYS)
            cy -= rowh, fullmap_hint(ctx, dev, CTL_RSTICK_ANY, -1, "", "ZOOM", xr, cy, th);
    }
    if (g_fm_slide < 0.01f)
        return;
    /* the panel: from the left, over the map */
    float e = 1.0f - (1.0f - g_fm_slide) * (1.0f - g_fm_slide);   /* eased */
    float pw = fmaxf(W * 0.27f, H * 0.46f), x0 = -pw * (1.0f - e);
    gbh_port_rect(x0, 0, pw, H, 0xE6181B22u);
    gbh_port_rect(x0 + pw - 2, 0, 2, H, 0xFF4A5262u);
    float px = x0 + H * 0.045f, y = H * 0.06f, rw = pw - H * 0.07f;
    put_text(ctx, "MAP", (int)px, (int)y, P_HI, P_HI_SCALE * 3 / 2);
    y += H * 0.085f;
    put_text(ctx, "SHOW ON MAP", (int)px, (int)y, P_FONT, sc * 3 / 4);
    y += H * 0.04f;
    float row = H * 0.046f, d = H * 0.026f;
    int n = gta2_radar_kind_count();
    for (int i = 0; i <= n; i++, y += row) {
        int off = i == 0 ? g_fm_hide != 0 : (int)(g_fm_hide >> (i - 1) & 1u);
        if (i == g_fm_sel)
            gbh_port_rect(px - H * 0.012f, y - row * 0.18f, rw + H * 0.012f, row * 0.92f, 0x40FFFFFFu);
        float cyy = y + row * 0.28f;
        const char *label = "ALL";
        if (i > 0)
            label = gta2_radar_kind(ctx, i - 1, px + d * 0.8f, cyy, d, off);
        put_text(ctx, label, (int)(px + d * 2.2f), (int)(cyy - th / 2), P_FONT, sc);
        const char *v = off ? "OFF" : "ON";
        int vw = text_w(ctx, v, P_FONT, sc);
        put_text(ctx, v, (int)(px + rw - (float)vw - H * 0.01f), (int)(cyy - th / 2), P_FONT, sc);
        gbh_port_rect(px, y + row * 0.78f, rw, 1, 0x30FFFFFFu);
    }
    /* the game's own progress lines (score, jobs, secrets ...), text only */
    y += H * 0.02f;
    if (y < H * 0.9f) {
        put_text(ctx, "PROGRESS", (int)px, (int)y, P_FONT, sc * 3 / 4);
        y += H * 0.04f;
        uint16_t gfont = wr_rd16(0x00672F24u);
        for (int k = 0; k < 7 && y < H * 0.95f; k++) {
            uint32_t type, frame;
            if (!pause_line(ctx, k, &type, &frame))
                continue;
            uint32_t tsc = 0x2000;
            int tw = wtext_w(ctx, g_wbuf, gfont, tsc);
            if (tw > (int)rw && tw > 0)
                tsc = (uint32_t)((uint64_t)tsc * (uint32_t)rw / (uint32_t)tw);
            put_wtext(ctx, g_wbuf, (int)px, (int)y, gfont, tsc);
            y += H * 0.038f;
        }
    }
}

/* MENU STYLE MODERN (maintainer 2026-12-18): the pause menu as a panel down the left side, the game dimmed beside it;
 * the chosen line a light bar with an amber mark at its left; the game's time of day under the title. Own colours. */
static void draw_pause_modern(X86Ctx *ctx, int sw, int sh, int vp)
{
    float W = (float)sw, H = (float)sh;
    /* at most a third of the width (maintainer 2026-12-18), a little more only where a third is too narrow */
    float pw = fminf(W / 3.0f, fmaxf(W * 0.28f, 340.0f));
    if (pw < 340.0f)
        pw = fminf(340.0f, W * 0.6f);
    /* (the game is blurred already: pause_draw_page, for every page) */
    gbh_port_rect(0, 0, pw, H, 0xF0201A16u);            /* the panel: dark slate */
    gbh_port_rect(pw - 2, 0, 2, H, 0xFF50463Cu);        /* its edge */
    float mx = fmaxf(28.0f, pw * 0.09f);
    float y = H * 0.09f;
    const mpage *pg = &g_pages[vp];
    if (vp == VP_PAUSE) {
        /* the game's own red PAUSED badge at the top (maintainer 2026-12-18: "das PAUSE logo") */
        float bw = fminf(pw - 2 * mx, 300.0f);   /* the panel's inner width, at most 300 px */
        pause_badge_fixed(ctx, (int)(pw / 2), (int)(y + bw * 0.15f), bw);
        y += bw * 0.30f + 24.0f;
    } else {   /* SAVE GAME, OVERWRITE? (maintainer 2026-12-18: the pause menu's panel there too): the page's title */
        uint32_t tsc = P_HI_SCALE * 3 / 2;
        int tw = text_w(ctx, pg->title, P_HI, tsc);
        if ((float)tw > pw - 2 * mx && tw > 0)
            tsc = (uint32_t)((float)tsc * (pw - 2 * mx) / (float)tw);
        put_text(ctx, pg->title, (int)mx, (int)(y + 10.0f), P_HI, tsc);
        y += 62.0f;
    }
    if (vp == VP_PAUSE && opt_get(OPT_DAY_NIGHT)) {   /* DAY / NIGHT: the game's time of day */
        double h = gta2_daynight_hour();
        char tm[16];
        snprintf(tm, sizeof tm, "%02d:%02d", (int)h % 24, (int)((h - floor(h)) * 60.0));
        put_text(ctx, tm, (int)mx, (int)y, P_FONT, 0x3000);
    }
    gbh_port_rect(mx, y + 30.0f, pw - 2 * mx, 1, 0x40FFFFFFu);
    float row = 32.0f, ly = H * 0.30f;
    if (ly < y + 50.0f)
        ly = y + 50.0f;
    int fit = (int)((H * 0.90f - ly) / row);   /* SAVE GAME's eleven lines scroll where they do not fit */
    if (fit < 3)
        fit = 3;
    int top = g_top;
    if (g_cur < top)
        top = g_cur;
    if (g_cur >= top + fit)
        top = g_cur - fit + 1;
    char v[128];
    for (int i = top; i < pg->n && i < top + fit; i++) {
        const mline *l = &pg->l[i];
        float yy = ly + (float)(i - top) * row;
        int sel = i == g_cur;
        if (sel) {
            gbh_port_rect(mx - 12.0f, yy - 8.0f, pw - 2 * mx + 24.0f, row - 4.0f, 0x30FFFFFFu);
            gbh_port_rect(mx - 12.0f, yy - 8.0f, 4.0f, row - 4.0f, 0xFF30B0FFu);   /* amber mark */
        }
        /* smaller than the ORIGINAL panel's (maintainer 2026-12-18: the text a little smaller still) */
        uint16_t fo = sel ? P_HI : P_FONT;
        uint32_t sc = sel ? P_HI_SCALE * 3 / 4 : P_FONT_SCALE * 3 / 4;
        put_text(ctx, line_label(l), (int)(mx + 6.0f), (int)yy, fo, sc);
        line_value(l, v, sizeof v);
        if (v[0])
            put_text(ctx, v, (int)(pw - mx - (float)text_w(ctx, v, fo, sc)), (int)yy, fo, sc);
    }
    if (vp == VP_PAUSE && gta2_saveany_refusal() == GTA2_SAVE_BLOCKED_AIR) {   /* why SAVE GAME is blocked */
        static const char *const why[2] = { "SAVING BLOCKED, BECAUSE", "IN NON PLAYABLE AREA" };
        for (int k = 0; k < 2; k++) {
            uint32_t hs = 0x3000;
            int tw = text_w(ctx, why[k], P_FONT, hs);
            if ((float)tw > pw - 2 * mx && tw > 0)
                hs = (uint32_t)((float)hs * (pw - 2 * mx) / (float)tw);
            put_text(ctx, why[k], (int)mx, (int)(ly + (float)(pg->n + k) * row + 8.0f), P_FONT, hs);
        }
    }
}

static void pause_draw_page(X86Ctx *ctx)
{
    if (!g_strbuf)
        g_strbuf = wr_galloc(256);
    int sw = (int)g_gfx.w, sh = (int)g_gfx.h;
    /* PAUSE BACKGROUND BLURRED (maintainer 2026-12-18): every page of the pause menu over the blurred game (EXIT GAME,
     * EXIT TO MAIN MENU, RESTART AREA, SAVE GAME ...), either MENU STYLE - not the FULL SCREEN MAP, which covers it all */
    if (opt_get(OPT_PAUSE_BACK) == 2 && !(g_vp == VP_MAP && opt_get(OPT_MAP_STYLE) == 1))
        gbh_blur_scene();
    if (g_vp == VP_PADVIEW) {
        draw_padview(ctx, sw, sh, P_FONT, P_HI, P_FONT_SCALE * 5 / 8, P_HI_SCALE);
        return;
    }
    int pback = opt_get(OPT_PAUSE_BACK);   /* 0 DARK, 1 CLEAR, 2 BLURRED (maintainer 2026-12-03 / 12-18) */
    /* (maintainer 2026-12-18: BLURRED fully apart from DARK) DARK: the whole screen dark, no box; BLURRED: the
     * blur alone (above), not darker; CLEAR: nothing */
    if (pback == 0)
        gbh_port_rect(0, 0, (float)sw, (float)sh, 0xC0000000u);
    pback = 1;   /* below: no panel box in any of them */
    if (is_confirm(g_vp)) {
        draw_confirm(ctx, sw, sh, P_FONT, P_HI, 0x4000, P_FONT_SCALE, P_HI_SCALE);
        return;
    }
    if (g_vp == VP_MAP && opt_get(OPT_MAP_STYLE) == 1) {   /* FULL SCREEN MAP (maintainer 2026-12-18) */
        draw_fullmap(ctx, sw, sh);
        return;
    }
    if (g_vp == VP_MAP) {   /* PAUSE MAP: the district as big as the screen's height allows, the title above */
        /* the map on the left, the legend in the room to its right (maintainer 2026-11-27); 4:3 too */
        float s = (float)sh * 0.80f, y = (float)sh * 0.15f;
        /* the game's lines (score ... tokens) under the legend: their place does not depend on the map's size, so
         * the map's bottom edge goes level with the last line's foot (TOKENS COLLECTED, maintainer 2026-12-05) */
        float ostep = (float)sh * 0.05f, od = (float)sh * 0.032f;
        float gy0 = y + 10 - (float)sh * 0.06f + (float)(gta2_radar_legend_count() + 1) * ostep;
        float lstep0 = ostep * 1.2f, room0 = (float)sh * 0.90f - gy0;
        if (lstep0 * 7.0f > room0)
            lstep0 = room0 / 7.0f;
        float gfoot = gy0 + 6.0f * lstep0 - od * 0.6f + (float)sh * 0.024f;   /* the line's put y + the glyphs */
        if (gfoot - y > (float)sh * 0.5f && gfoot - y < s)
            s = gfoot - y;
        float lw = (float)sw * 0.26f;                       /* the legend's column */
        float x = ((float)sw - s - lw) / 2;
        if (!gta2_radar_draw_full(ctx, x, y, s)) {
            put_text(ctx, "NO MAP", (int)x, (int)y, P_FONT, P_FONT_SCALE);
        } else {
            /* the legend's first symbol level with the map's top, the game's last line with its bottom, all a little
             * smaller (maintainer 2026-12-05: YOU stood above the map, TOKENS under it reached the key hints) */
            float d = (float)sh * 0.028f, step = (float)sh * 0.047f;   /* the big symbols (power-up ... police) clear of each other */
            float lx = x + s + (float)sw * 0.015f, ly = y + d / 2;   /* closer to the map (maintainer 2026-12-05) */
            const char *t;
            int n = 0;
            for (; (t = gta2_radar_legend(ctx, n, lx + d / 2, ly + (float)n * step, d)) != NULL; n++)
                put_text(ctx, t, (int)(lx + d * 1.6f), (int)(ly + (float)n * step - d * 0.6f), P_FONT,
                         P_FONT_SCALE * 9 / 16);
            /* the game's pause list (F6 / F7 step through it there), all of it at once: score, the gangs' jobs,
             * missions, secrets, bonuses with their symbols (maintainer 2026-12-03), a line's gap under the legend */
            float gtop = ly + ((float)n + 0.5f) * step;   /* the lowest they may start: half a line under the legend */
            /* text only, from the legend's left edge (maintainer 2026-12-03: the symbols out, room for the words) */
            int colw = (int)((float)sw - lx - (float)sw * 0.01f);
            uint16_t gfont = wr_rd16(0x00672F24u);
            /* the game's lines where and as they were before the legend got smaller (maintainer 2026-12-05: "den
             * textblock wieder so wie er war"): a line's gap under the old legend's place, at most down to 90 % */
            float gy = y + 10 - (float)sh * 0.06f + (float)(n + 1) * ostep;
            if (gy < gtop)
                gy = gtop;
            float lstep = ostep * 1.2f, room = (float)sh * 0.90f - gy;
            if (lstep * 7.0f > room)
                lstep = room / 7.0f;
            for (int k = 0; k < 7; k++) {
                uint32_t type, frame;
                if (!pause_line(ctx, k, &type, &frame))
                    continue;
                uint32_t tsc = 0x2400;
                int tw = wtext_w(ctx, g_wbuf, gfont, tsc);
                if (tw > colw && tw > 0)
                    tsc = (uint32_t)((uint64_t)tsc * (uint32_t)colw / (uint32_t)tw);
                put_wtext(ctx, g_wbuf, (int)lx, (int)(gy - od * 0.6f), gfont, tsc);
                gy += lstep;
            }
        }
        /* no "MAP" title above it any more (maintainer 2026-12-05) */
        return;
    }
    if (opts_modern_page(g_vp)) {   /* OPTIONS STYLE GTA VI (maintainer 2026-12-18) */
        draw_opts_modern(ctx, (float)sw, (float)sh, P_FONT, P_HI, P_FONT_SCALE * 3 / 4, P_HI_SCALE * 3 / 4,
                         (float)sh * 0.045f);
        if (g_vp == VP_MOD)
            mod_state_line();
        sprint_bar_preview();
        return;
    }
    if ((g_vp == VP_PAUSE || g_vp == VP_SAVESLOTS || g_vp == VP_OVERWRITE) && opt_get(OPT_MENU_STYLE) == 1) {
        draw_pause_modern(ctx, sw, sh, g_vp);   /* MENU STYLE MODERN (maintainer 2026-12-18), SAVE GAME too */
        return;
    }
    const mpage *pg = &g_pages[g_vp];
    int wide = g_vp == VP_SHADERS || g_vp == VP_SHBROWSE || g_vp == VP_SHPARAMS ||
               g_vp == VP_OVERVIEW;   /* long preset names, three columns */
    int pw = wide ? (g_vp == VP_OVERVIEW ? 600 : 580) : 420, x0 = (sw - pw) / 2, xr = x0 + pw;
    /* the PAUSED badge two lines above RESUME and the rest (maintainer 2026-12-03): the badge and the panel's top stay
     * where they were, the lines go down (y0), the panel grows down */
    int up = g_vp == VP_PAUSE ? 2 * 24 : 0;
    int y0 = sh / 2 - 110 + up;
    if (pback == 0)
        gbh_port_rect((float)(x0 - 20), (float)(y0 - 48 - up), (float)(pw + 40), 300.0f + (float)up, 0xC0201410u);
    {   /* the title at its size, smaller when it would run out of the panel ("EXIT TO MAIN MENU?", maintainer 11-28) */
        uint32_t tsc = 0x4000;
        int tw = text_w(ctx, pg->title, P_HI, tsc);
        if (tw > pw + 20 && tw > 0)
            tsc = (uint32_t)((uint64_t)tsc * (uint32_t)(pw + 20) / (uint32_t)tw);
        if (g_vp == VP_PAUSE)   /* the game's red PAUSED badge in place of the white title (maintainer 2026-12-03) */
            pause_badge(ctx, x0 + pw / 2, y0 - 24 - up, 0.55f);
        else
            put_text(ctx, pg->title, x0, y0 - 38, P_HI, tsc);
        if (g_vp == VP_PAUSE && opt_get(OPT_DAY_NIGHT)) {   /* DAY / NIGHT: the game's time of day (maintainer 2026-12-03) */
            double h = gta2_daynight_hour();
            int hh = (int)h % 24, mm = (int)((h - floor(h)) * 60.0);
            char tm[8];
            snprintf(tm, sizeof tm, "%02d:%02d", hh, mm);
            /* in RESUME's line at the panel's right edge, where the other pages put a line's value (maintainer
             * 2026-12-05; was level with the title's foot) */
            if (g_top == 0)
                put_text(ctx, tm, xr - text_w(ctx, tm, P_FONT, P_FONT_SCALE), y0, P_FONT, P_FONT_SCALE);
        }
    }
    char v[128];
    for (int i = g_top; i < pg->n && i < g_top + VISIBLE; i++) {
        const mline *l = &pg->l[i];
        int y = y0 + (i - g_top) * 24;
        uint16_t fo = i == g_cur ? P_HI : P_FONT;
        uint32_t sc = i == g_cur ? P_HI_SCALE : P_FONT_SCALE;
        line_value(l, v, sizeof v);
        if (l->kind == L_OVR) {
            draw_overview_row(ctx, l, v, x0, xr, y, fo, sc * 3 / 4);
            continue;
        }
        put_text(ctx, line_label(l), x0, y, fo, sc);
        if (v[0] && l->kind == L_BIND)   /* the pad's own symbols (maintainer 2026-12-05) */
            bind_value_draw(ctx, v, g_map_keyboard, (float)xr, y, fo, sc);
        else if (v[0])
            put_text(ctx, v, xr - text_w(ctx, v, fo, sc), y, fo, sc);
    }
    if (g_top > 0)
        put_text(ctx, "...", x0, y0 - 16, P_FONT, 0x4000);
    if (g_top + VISIBLE < pg->n)
        put_text(ctx, "...", x0, y0 + VISIBLE * 24 - 6, P_FONT, 0x4000);
    if (g_vp == VP_SHADERS && gta2_shader_hint())
        put_text(ctx, gta2_shader_hint(), x0, y0 + pg->n * 24, P_FONT, 0x4000);
    if (g_vp == VP_DAYNIGHT) {
        const char *h0, *h1, *h2;
        dn_hint(&h0, &h1, &h2);
        put_text(ctx, h0, x0, y0 + (h1 ? 6 : 7) * 24, P_FONT, 0x4000);
        if (h1)
            put_text(ctx, h1, x0, y0 + 7 * 24, P_FONT, 0x4000);
        if (h2)
            put_text(ctx, h2, x0, y0 + 8 * 24, P_FONT, 0x4000);
    }
    if (g_vp == VP_PAUSE && gta2_saveany_refusal() == GTA2_SAVE_BLOCKED_AIR) {
        /* SAVE GAME says BLOCKED; why, under the lines - too wide for the value (maintainer 12-01, issue #16) */
        static const char *const why[2] = { "SAVING BLOCKED, BECAUSE", "IN NON PLAYABLE AREA" };
        for (int k = 0; k < 2; k++) {
            uint32_t hs = 0x4000;
            int tw = text_w(ctx, why[k], P_FONT, hs);
            if (tw > pw && tw > 0)
                hs = (uint32_t)((uint64_t)hs * (uint32_t)pw / (uint32_t)tw);
            put_text(ctx, why[k], x0, y0 + (pg->n + k) * 24 + 8, P_FONT, hs);
        }
    }
    if (g_vp == VP_LANG || g_vp == VP_MODRESTART)
    {
        put_text(ctx, g_vp == VP_LANG ? "THE NEW LANGUAGE" : "THE MOD CHANGE", x0, y0 + 3 * 24, P_FONT, 0x4000);
        put_text(ctx, "NEEDS A RESTART", x0, y0 + 4 * 24, P_FONT, 0x4000);
    }
    if (g_vp == VP_MOD)
        mod_state_line();
    sprint_bar_preview();
}


/* The radio label (maintainer 2026-11-26): the game names no station. When a station
 * comes on - a game station or MIXTAPE - its name and what it plays show for 4 s,
 * centred near the top; MIXTAPE shows each new song too. Station numbers = the
 * GTAudio file numbers (docs/re/radio.md); 1 = Head Radio (the one file of double size,
 * two DJs). Unknown ones show their number until identified. */
/* names and music from the maintainer's list (2026-11-26) - English in every language, never translated; numbers: 1 and 5 play in every
 * district (Head Radio, Futuro FM), 2 / 3 / 4 are the district stations without a gang
 * (Rockstar Radio downtown, KREZ residential, Lo-Fi FM industrial). 6..11 are the two gang
 * stations of each district: Downtown 6 Funami FM (Japanese), 7 Lithium FM (oldies, electro, a
 * Jesus song only Lithium / Heavenly play; its host does voices), Residential 8 King 130.7 ("Taxi
 * Drivers"), 9 Osmosis FM ("I Wanna Phunk"), Industrial 10 Heavenly Radio, 11 KGBH (acid sounds) - all
 * heard by the maintainer with GTA2_RADIO_TEST, as the wiki says. */
static const char *const k_station_name[12] = {
    "", "HEAD RADIO", "ROCKSTAR RADIO", "KREZ", "LO-FI FM", "FUTURO FM", "FUNAMI FM", "LITHIUM FM", "KING 130.7", "OSMOSIS FM",
    "HEAVENLY RADIO", "KGBH",
};
static const char *const k_station_info[12][2] = {
    { "", "" },
    { "PHANNY JOE STYLES: FUNK, POP AND DANCE", "JOHNNY RICCARO: JAZZSTEP AND ROCK" },
    { "ROCK, FUNK AND HOUSE", "" },
    { "HIP HOP, RAP, JAZZSTEP AND INDUSTRIAL", "" },
    { "FUNK, JAZZ, OLDIES AND CLASSIC ROCK", "" },
    { "FUNK, DANCE AND CLASSIC ROCK", "" },
    { "ACID, ELECTRONIC AND DRUM N BASS", "" },   /* 6: heard (Japanese commercials) */
    { "TECHNO, OLDIES, ELECTRONIC AND CHRISTIAN ROCK", "" },   /* 7: heard: oldies, electro, a Jesus song */
    { "HARD ROCK AND SOFT ROCK", "" },   /* 8: heard (GTA2_RADIO_TEST): "Taxi Drivers" plays only on Head Radio + King */
    { "DANCE, POP AND ALTERNATIVE ROCK", "" },   /* 9: heard: "I Wanna Phunk" (only Rockstar Radio + Osmosis FM) */
    { "CHRISTIAN ROCK, SOFT ROCK AND TRADITIONAL GOSPEL", "" },   /* 10: KGBH's pair in Industrial */
    { "CLASSIC ROCK AND TECHNO", "" },   /* 11: heard: psychedelic / acid sounds */
};

const char *gta2_radio_station_name(uint32_t n) { return n >= 1 && n < 12 ? k_station_name[n] : ""; }

void gta2_radio_label_draw(X86Ctx *ctx)
{
    static int was_mix, was_off;
    static uint32_t was_st;
    static char song[128], title[48], l1[96], l2[96];
    static uint64_t until;
    int mix = gta2_mixtape_audible(), off = gta2_radio_off_now();   /* RADIO OFF (issue #27) */
    uint32_t st = gta2_radio_station();
    const char *cur = mix ? gta2_mixtape_song() : "";
    if (off && !was_off) {
        snprintf(title, sizeof title, "RADIO OFF");
        l1[0] = l2[0] = 0;
        until = wr_time_ns() + 4000000000ull;
    } else if (mix && (!was_mix || strcmp(cur, song))) {
        snprintf(song, sizeof song, "%s", cur);
        snprintf(title, sizeof title, "MIXTAPE");
        upper_text(song, l1, sizeof l1);
        l2[0] = 0;
        until = wr_time_ns() + 4000000000ull;
    } else if (!mix && st && st != was_st) {
        if (st < 12 && k_station_name[st]) {
            snprintf(title, sizeof title, "%s", k_station_name[st]);
            snprintf(l1, sizeof l1, "%s", k_station_info[st][0]);
            snprintf(l2, sizeof l2, "%s", k_station_info[st][1]);
        } else {
            snprintf(title, sizeof title, "STATION %u", st);
            l1[0] = l2[0] = 0;
        }
        wr_log("radio: station %u", st);
        until = wr_time_ns() + 4000000000ull;
    }
    was_mix = mix;
    was_off = off;
    was_st = st;
    if ((!mix && !st && !off) || wr_time_ns() > until || g_pause_open)
        return;
    if (!g_strbuf)
        g_strbuf = wr_galloc(256);
    int sw = (int)g_gfx.w;
    /* small and high: above the game's own messages (maintainer 2026-11-26) */
    uint32_t sc = P_FONT_SCALE * 3 / 4, tsc = P_HI_SCALE * 3 / 4;   /* the song line as it was (maintainer) */
    put_text(ctx, title, (sw - text_w(ctx, title, P_HI, tsc)) / 2, 22, P_HI, tsc);
    if (l1[0])
        put_text(ctx, l1, (sw - text_w(ctx, l1, P_FONT, sc)) / 2, 40, P_FONT, sc);
    if (l2[0])
        put_text(ctx, l2, (sw - text_w(ctx, l2, P_FONT, sc)) / 2, 62, P_FONT, sc);
}
