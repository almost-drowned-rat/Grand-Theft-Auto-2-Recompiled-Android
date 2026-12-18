/*
 * GTA 2 Recompiled - RECOMP OPTIONS as data.
 *
 * Every option is a list of choices kept in saves/settings.ini (GTA2_<KEY>
 * overrides one run). The menu pages only page through this table:
 * opt_count / opt_choice_label / opt_get / opt_set. opt_set stores the
 * choice and applies it at once (where the game allows; ASPECT RATIO's
 * gameplay width applies when the next game starts).
 */
#ifndef GTA2_OPTIONS_H
#define GTA2_OPTIONS_H

enum {
    OPT_DISPLAY_MODE,      /* WINDOWED / BORDERLESS / FULLSCREEN (hidden on Android) */
    OPT_RENDER_RES,        /* NATIVE / 480P ... 2160P */
    OPT_ASPECT,            /* 4:3 / 16:9 / 16:10 / 21:9 / AUTO (the display's shape) */
    OPT_TEXTURE_FILTER,    /* ORIGINAL / NEAREST / BILINEAR */
    OPT_FRAME_RATE,        /* 30 / 60 INTERPOLATED / 120 INTERPOLATED (M4b) */
    OPT_VSYNC,             /* OFF / ON */
    OPT_PERF_FPS,          /* OFF / ON  \                               */
    OPT_PERF_FRAMETIME,    /* OFF / ON   } stored together: performance_overlay */
    OPT_PERF_SPEED,        /* OFF / ON  /                               */
    OPT_RADIO_HALF_RATE,   /* OFF / ON (stereo radio stream rate, see docs/re/audio.md) */
    OPT_CONTROL_SCHEME,    /* CLASSIC / MODERN / CUSTOM (controller); PR #7's ANALOGUE: the switches further down */
    OPT_RUMBLE,            /* OFF / ON: explosions rumble the controller (M4c) */
    OPT_KEY_SCHEME,        /* CLASSIC / MODERN (keyboard only, as a controller) / KEYBOARD + MOUSE */
    OPT_PEDESTRIANS,       /* 1X / 2X / 3X / 4X (from the next game) */
    OPT_TRAFFIC,           /* 1X / 2X / 3X / 4X */
    OPT_SPRINT,            /* OFF / ON: the stamina sprint, every scheme (ENHANCEMENTS > SPRINT page; maintainer 2026-11-28) */
    OPT_MORE_BLOOD,        /* OFF / ON (GORE > LONGER BLOOD): pools dry twice as slowly and end as pale stains */
    OPT_BLOOD_TRACKS,      /* OFF / ON: cars that run someone over leave bloody tyre tracks (GORE page) */
    OPT_CAMERA_DISTANCE,   /* 0.6X .. 2.0X: the view closer / further out (issues #2, #13; docs/re/camera_distance.md) */
    OPT_MANUAL_CAMERA,     /* OFF / ON: the CAMERA / ZOOM IN / ZOOM OUT buttons step CAMERA DISTANCE in play */
    /* GAMEPLAY > MINIMAP (maintainer 2026-11-27: one page, an ON/OFF switch per element) */
    OPT_MINIMAP,           /* OFF / ON */
    OPT_MINIMAP_SIZE,      /* SMALL / MEDIUM / LARGE */
    OPT_MINIMAP_ZOOM,      /* NEAR / MEDIUM / FAR */
    OPT_MINIMAP_SHAPE,     /* SQUARE / ROUND */
    OPT_MINIMAP_X,         /* 0% .. 100% in 2.5% steps: left .. right (maintainer: free position) */
    OPT_MINIMAP_Y,         /* 0% .. 100%: top .. bottom */
    OPT_PAUSE_MAP,         /* OFF / ON: MAP line in the pause menu, the whole district */
    OPT_NAV_ARROWS,        /* OFF / AT PLAYER / NEAR TARGET / ON MINIMAP / BOTH: the game's own arrows */
    OPT_ARROW_PLACE,       /* ON MINIMAP: RIM / BY DISTANCE (a near target's arrow further in) */
    OPT_TUTORIAL_ARROWS,   /* ON / OFF: the first district's arrows to its gangs' first phones (issue #14) */
    OPT_BLIP_MISSIONS,     /* OFF / ON: phones + mission targets */
    OPT_BLIP_PLACES,       /* OFF / ON: churches (save) + garages */
    OPT_BLIP_TOKENS,       /* OFF / ON */
    OPT_BLIP_WEAPONS,      /* OFF / ON */
    OPT_BLIP_BONUSES,      /* OFF / ON: power-ups */
    OPT_BLIP_FRENZY,       /* OFF / ON: kill frenzies, also on cars */
    OPT_BLIP_POLICE,       /* OFF / ON: police / law cars (maintainer 2026-11-27) */
    OPT_DAY_NIGHT,         /* OFF / ON: the DAY / NIGHT cycle (gta2_daynight.c) */
    /* ENHANCEMENTS > DAY / NIGHT page (maintainer 2026-11-28): PRESET 1 / 2 / 3 / 4 = 12 / 24 / 48 / 96 real minutes,
     * CUSTOM = the four phases' own lengths; the four are numeric: choice 0 = OFF (skipped), 1 = 0 s (that phase for
     * good, the others OFF), k = k-1 s (settings day_len / sunset_len / night_len / sunrise_len: off / 0 / <s>) */
    OPT_DAY_PRESET,
    OPT_DAY_SECS, OPT_SUNSET_SECS, OPT_NIGHT_SECS, OPT_SUNRISE_SECS,
    OPT_SAVE_ANYWHERE,     /* OFF / ON: SAVE GAME in the pause menu, LOAD GAME in the main menu (issue #6) */
    /* PR #7 (maverick-hunter) split into switches (maintainer 2026-11-28); analogue walking (the stick) and analogue
     * pedals (gas / brake mapped to R2 / L2) need none */
    OPT_ANALOGUE_STEERING, /* OFF / ON (v0.9.1: ON by default): in a car the left stick is analogue in all four directions -
                            * steering, and gas / brake where they are on the stick (ENHANCEMENTS > ANALOGUE STEERING) */
    OPT_ANALOGUE_TRIGGERS, /* OFF / ON (ON by default, v0.9.1): gas on R2 / brake on L2 follow the trigger's pull */
    /* ENHANCEMENTS > ANALOGUE (v0.9.1, maintainer 2026-11-28): the pedals' and the walking's fine settings */
    OPT_PEDAL_DEAD,        /* 0 .. 20 % (default 5 %): the pull (trigger or stick) below which the pedal does nothing */
    OPT_PEDAL_FULL,        /* 70 .. 100 % (default 95 %): the pull that gives full gas / brake */
    OPT_WALK_PRESET,       /* SMOOTH / SNAPPY / HEAVY (default HEAVY, as before): the on-foot feel of the PR */
    OPT_WALK_DEAD,         /* 0.10 .. 0.30 (default 0.22): the stick's push below which the player stands */
    OPT_PUNCH,             /* OFF / ON: punch with the weapon put away (MODERN / KEYBOARD CUSTOM: X by default) */
    OPT_CAMERA_PAN,        /* OFF / ON: SPECIAL 2 held + the right stick pans the view */
    OPT_STEER_PRESET,      /* SMOOTH / SNAPPY / HEAVY / CUSTOM: sets the three numbers below; changing one of them makes it match or CUSTOM */
    OPT_STEER_DEAD,        /* ANALOGUE car steering: stick dead zone 0.04 .. 0.20 (default 0.10) */
    OPT_STEER_CURVE,       /* curve 1.0 .. 3.0, higher = finer around the middle (default 1.6) */
    OPT_STEER_HOLD,        /* smoothing: ticks the steering push takes to follow the stick, 1 .. 4 (default 2) */
    OPT_ENDLESS_SPRINT,    /* OFF / ON cheat: the sprint never runs out (gta2_state.c) */
    /* ENHANCEMENTS > SPRINT page (maintainer 2026-11-28: as the minimap - SPRINT, PRESET, SPRINT BAR, its position) */
    OPT_SPRINT_PRESET,     /* PRESET 1 / PRESET 2: the stamina sprint's numbers (1 the maintainer's, 2 PR #7's) */
    OPT_SPRINT_BAR,        /* OFF / ON: draw the sprint stamina bar on foot (gta2_state.c) */
    OPT_SPRINT_BAR_X,      /* 0% .. 100% in 2.5% steps: the bar's middle, left .. right (default 52.5%) */
    OPT_SPRINT_BAR_Y,      /* 0% .. 100%: the bar's top, top .. bottom (default 10%) */
    OPT_MOVEMENT,          /* CLASSIC / MODERN: how CONTROLLER CUSTOM walks (maintainer 2026-11-28, issue #12) */
    OPT_LIGHTING,          /* ORIGINAL / ENHANCED: the game's lights per pixel + the port's own (render/gbh.c, docs/re/lighting.md) */
    /* ENHANCEMENTS > GORE (maintainer 2026-12-03: every part of MORE BLOOD on its own switch) */
    OPT_KEEP_BODIES,       /* OFF / ON: the dead stay while the player is near */
    OPT_BIG_POOLS,         /* OFF / 5% .. ALWAYS: the share of pools drawn bigger (25 %) */
    OPT_TRACKS_NPC,        /* OFF / 5% .. ALWAYS: an NPC car leaves tracks after running someone over */
    OPT_TRACKS_PLAYER,     /* the same for the player's car */
    OPT_DRIFT_BLOOD,       /* OFF / 5% .. ALWAYS: a car that ran someone over leaves its drift skid marks in blood */
    OPT_DRIFT_PLAYER,      /* the same for the player's car, on its own (maintainer 2026-12-03) */
    OPT_TRACKS_LEN,        /* RANDOM / SHORT / MEDIUM / LONG: how far the tyres stay bloody */
    OPT_CAMERA_DISTANCE_CAR, /* as OPT_CAMERA_DISTANCE, in a car (issues #17, #18: on foot and in a car apart; no menu line) */
    OPT_PAUSE_BACK,        /* DARK / CLEAR / BORDER: the pause menu's background (maintainer 2026-12-03) */
    OPT_CAMERA_SPEED,      /* OFF / 0.8X .. 2.0X: in a car the view glides out to this at top speed (issue #18) */
    OPT_AUTOSAVE,          /* OFF / ON: with SAVE ANYWHERE, an autosave when a job starts (LOAD GAME > AUTOSAVE) */
    OPT_RADIO_REMEMBER,    /* OFF / ON: getting in a car keeps the station heard last, MIXTAPE too (maintainer 2026-12-05) */
    OPT_RADIO_DOUBLE,      /* OFF / ON: RADIO WHEEL on its own button - a double press is the next station (2026-12-05) */
    OPT_RADIO_STYLE,       /* KNOB / LIST: how the RADIO picks (maintainer 2026-12-05) */
    OPT_RADIO_OFF,         /* OFF / ON: RADIO OFF is a station of its own, after MIXTAPE (issue #27, maintainer 2026-12-13) */
    OPT_ZOOM_SPEED,        /* 0.25X .. 5.0X: how fast the camera zooms in and out (maintainer 2026-12-05) */
    OPT_IZOOM, OPT_IZOOM_CAR, /* INSTANT ZOOM's factor on foot / in a car, 0.6X .. 2.0X (maintainer 2026-12-05) */
    OPT_ARROW_DIST,        /* 0 .. 100 %: the arrows at the player pushed out, 100 % = the screen's edge (issue #24) */
    OPT_EXIT_ARROW,        /* AT PLAYER / ON MINIMAP / BOTH / OFF: the arrow to the level's exit, on its own (issue #24) */
    OPT_GANG_ARROW_ALPHA,  /* 100% .. 25%: how solid the gang arrows are drawn (issue #24) */
    OPT_GANG_MAP_ALPHA,    /* 100% .. 25%: the same for the gang phones and gang arrow marks in the minimap (issue #24) */
    /* ENHANCEMENTS > WEATHER (gta2_weather.c, gta2_fog.c; 2026-12-06) */
    OPT_WEATHER,           /* OFF / ON */
    OPT_WEATHER_MODE,      /* ALWAYS / RANDOM / BY TIME OF DAY */
    OPT_WEATHER_FOG,       /* FOG STRENGTH: LIGHT / MEDIUM / THICK */
    OPT_WEATHER_DAY, OPT_WEATHER_SUNSET, OPT_WEATHER_NIGHT, OPT_WEATHER_SUNRISE,   /* BY TIME OF DAY: CLEAR / FOG */
    OPT_JUMP_ASSIST,       /* OFF / ON: a jump goes a little further (+15 %), so platform jumps need less precision (Android #10) */
    OPT_CAR_CAMERA,        /* ORIGINAL / CENTRED / LOOK-AHEAD: where the car sits in the view while driving (issues #25, #30) */
    OPT_LOOKAHEAD,         /* SHORT / MEDIUM / FAR: how far LOOK-AHEAD looks at top speed (issue #25) */
    OPT_RUMBLE_BLAST,      /* OFF / ON: explosions rumble (with RUMBLE on) */
    OPT_RUMBLE_DAMAGE,     /* OFF / ON: losing health rumbles, stronger the fewer hearts are left */
    OPT_RUMBLE_RUNOVER,    /* OFF / ON: a soft bump when the player runs someone over */
    OPT_BUTTON_STYLE,     /* AUTO / XBOX / PLAYSTATION / NINTENDO: the pad symbols in the menus (maintainer 2026-12-18) */
    /* ENHANCEMENTS > EXPLOSIONS (issue #30, gta2_blast.c; ENHANCED LIGHTING draws them) */
    OPT_DEBRIS,            /* OFF / FEW / MANY: pieces of a blown-up car, partly in its own colour */
    OPT_BLAST_SMOKE,       /* OFF / ON: a dark cloud after a blast */
    OPT_BLAST_CLOUD,       /* OFF / ORIGINAL / MUSHROOM / PLUME / RANDOM: the big cloud some blasts raise (gta2_blast.c) */
    OPT_SCORCH,            /* OFF / ON: a burnt patch on the ground where it blew up */
    OPT_FOOTPRINTS,        /* OFF / PLAYER / NPC / ALL: who walking through a blood pool leaves bloody footprints (GORE, 2026-12-18) */
    OPT_MAP_STYLE,         /* CLASSIC / FULL SCREEN: the map OPEN MAP shows (MINIMAP page, maintainer 2026-12-18) */
    OPT_MENU_STYLE,        /* CLASSIC / MODERN: the pause menu's look (RENDERING page, maintainer 2026-12-18) */
    OPT_OPTS_STYLE,        /* CLASSIC / MODERN: the RECOMP OPTIONS' look - tabs, list, details (maintainer 2026-12-18) */
    OPT_COUNT
};

void        opt_load_all(void);               /* at start, before the window opens */
const char *opt_label(int id);                /* the line's name, e.g. "ASPECT RATIO" */
int         opt_count(int id);                /* number of choices */
const char *opt_choice_label(int id, int c);  /* e.g. "16:9" */
int         opt_get(int id);
int         opt_is_numeric(int id);           /* choice = a number (DAY / NIGHT's seconds) */

/* OPT_CAMERA_DISTANCE: 0.6X 0.8X 1.0X 1.25X 1.5X 1.75X 2.0X - the index of 1.0X (the default, MANUAL CAMERA off) */
#define CAM_DIST_1X 2

/* OPT_CONTROL_SCHEME values (CLASSIC / MODERN / CUSTOM). PR #7's ANALOGUE scheme (maverick-hunter) is split into the
 * switches above (maintainer 2026-11-28): each scheme keeps its own buttons.
 * Issue #12 (maintainer 2026-11-28): CLASSIC and MODERN are fixed layouts; CUSTOM is the player's own mapping by function
 * (ON FOOT / IN A CAR / CAMERA, the MODERN functions, PROFILE 1-3) and walks as MOVEMENT says (CLASSIC / MODERN).
 *   SCHEME_SLOTS()      the buttons work by function (MODERN's fixed layout or CUSTOM's own)
 *   SCHEME_MODERNISH()  the modern walking: the stick walks where it points, the right stick aims */
#define DPRESET_CUSTOM 4   /* DAY / NIGHT > PRESET: 0..3 = PRESET 1..4 (12 / 24 / 48 / 96 min), 4 = CUSTOM */
/* MODERN 2 (maintainer 2026-12-05, his own layout; the Android default): MODERN on foot, in a car A gas, X brake, B
 * handbrake, R2 fires, the d-pad's up / down the radio (gta2_input.c modern2_ctl) */
enum { SCHEME_CLASSIC, SCHEME_MODERN, SCHEME_MODERN2, SCHEME_CUSTOM };
#define SCHEME_IS(v) (opt_get(OPT_CONTROL_SCHEME) == (v))
#define SCHEME_SLOTS() (SCHEME_IS(SCHEME_MODERN) || SCHEME_IS(SCHEME_MODERN2) || SCHEME_IS(SCHEME_CUSTOM))
#define SCHEME_MODERNISH() (SCHEME_IS(SCHEME_MODERN) || SCHEME_IS(SCHEME_MODERN2) || \
                            (SCHEME_IS(SCHEME_CUSTOM) && opt_get(OPT_MOVEMENT)))
int         opt_default(int id);
void        opt_set(int id, int c);           /* store + apply */
int         opt_visible(int id);              /* 0: hidden on this platform */

/* Values the renderer reads */
double opt_aspect_ratio(void);                /* the chosen width / height */
int    opt_render_height(void);               /* 0 = NATIVE (cover the window) */
int    opt_texture_filter(void);              /* -1 original, 0 nearest, 1 bilinear */
int    opt_display_mode(void);                /* 0 windowed, 1 borderless, 2 fullscreen */

#endif
