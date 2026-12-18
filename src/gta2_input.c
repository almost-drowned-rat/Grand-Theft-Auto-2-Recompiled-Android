/*
 * GTA 2 Recompiled - controller mapping.
 *
 * Pad controls map to GTA 2's twelve control actions; the key each action
 * produces is the one the game's own control settings assign to it
 * (in the menus: A confirm, B back, see map_menu)
 * (registry Control\0..11, DirectInput key codes), so a player who rebinds
 * the keyboard keeps a working pad. START is Escape (pause / menu back).
 * BUTTON MAPPING in the RECOMP menu (M6) will make this table editable.
 */
#include "wr.h"
#include "platform/wr_platform.h"
#include "gta2_options.h"
#include "gta2_state.h"
#include "gta2_menu.h"
#include "gta2_input.h"
#include "gta2_wheel.h"
#include "gta2_radio.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

int wr_reg_get_dword(const char *key, const char *name, uint32_t *out);

extern uint32_t g_gta2_frontend_ms;   /* gta2_manual.c: the frontend loop last ran */

enum { ACT_UP, ACT_DOWN, ACT_LEFT, ACT_RIGHT, ACT_ATTACK, ACT_ENTER, ACT_JUMP, ACT_PREV, ACT_NEXT,
       ACT_SPECIAL, ACT_SPECIAL2, ACT_STATUS, ACT_N, ACT_ESCAPE = 100, ACT_RADIO_NEXT, ACT_RADIO_PREV, ACT_SPRINT,
       /* the camera (maintainer 2026-11-27): CAMERA and ZOOM OUT step CAMERA DISTANCE out, ZOOM IN in, each
        * going round at the end - one button reaches every step */
       ACT_CAMERA, ACT_ZOOM_IN, ACT_ZOOM_OUT,
       /* ANALOGUE: attack with the weapon put away (gta2_punch_pressed) */
       ACT_PUNCH,
       /* OPEN MAP (maintainer 2026-12-03): the pause menu's MAP page at once; read by the port (gta2_map_key_pressed) */
       ACT_MAP,
       /* WEAPON WHEEL (maintainer 2026-12-05): held, the wheel (gta2_wheel.c); read by the port (gta2_wheel_button / gta2_wheel_key_held) */
       ACT_WHEEL,
       /* INSTANT ZOOM (maintainer 2026-12-05): a press glides to its factor and back; read by the port */
       ACT_IZOOM,
       /* RADIO WHEEL (maintainer 2026-12-05): held in a car, the car radio (gta2_radio.c); read by the port */
       ACT_RWHEEL };

static const uint8_t k_default_dik[ACT_N] = { 0xC8, 0xD0, 0xCB, 0xCD, 0x1D, 0x1C, 0x39, 0x2C, 0x2D, 0x0F, 0x38, 0x36 };

static int pad_action(int c)
{
    switch (c) {
    case WR_PAD_DPAD_UP: case WR_PAD_LEFT_STICK_UP: return ACT_UP;
    case WR_PAD_DPAD_DOWN: case WR_PAD_LEFT_STICK_DOWN: return ACT_DOWN;
    case WR_PAD_DPAD_LEFT: case WR_PAD_LEFT_STICK_LEFT: return ACT_LEFT;
    case WR_PAD_DPAD_RIGHT: case WR_PAD_LEFT_STICK_RIGHT: return ACT_RIGHT;
    case WR_PAD_WEST: case WR_PAD_RT: return ACT_ATTACK;
    case WR_PAD_SOUTH: return ACT_ENTER;
    case WR_PAD_EAST: return ACT_JUMP;
    case WR_PAD_LB: return ACT_PREV;
    case WR_PAD_RB: return ACT_NEXT;
    case WR_PAD_NORTH: return ACT_SPECIAL;
    case WR_PAD_LT: return ACT_SPECIAL2;
    case WR_PAD_RSTICK: return ACT_STATUS;   /* special 3 on R3 (maintainer 2026-11-26) */
    /* the radio (it changes only in a car): right stick left / right (maintainer 2026-11-26) */
    case WR_PAD_RIGHT_STICK_LEFT: return ACT_RADIO_PREV;
    case WR_PAD_RIGHT_STICK_RIGHT: return ACT_RADIO_NEXT;
    case WR_PAD_START: return ACT_ESCAPE;
    default: return -1;
    }
}


/* In the menus (the frontend, and the port's own pages): A confirms, B goes
 * back, d-pad / left stick move, START confirms. The menus read these keys
 * directly (arrows, Return, Escape), not the control settings. */
static uint8_t map_menu(int control)
{
    switch (control) {
    case WR_PAD_DPAD_UP: case WR_PAD_LEFT_STICK_UP: return 0xC8;
    case WR_PAD_DPAD_DOWN: case WR_PAD_LEFT_STICK_DOWN: return 0xD0;
    case WR_PAD_DPAD_LEFT: case WR_PAD_LEFT_STICK_LEFT: return 0xCB;
    case WR_PAD_DPAD_RIGHT: case WR_PAD_LEFT_STICK_RIGHT: return 0xCD;
    case WR_PAD_SOUTH: case WR_PAD_START: return 0x1C;   /* Return */
    case WR_PAD_EAST: return 0x01;                       /* Escape */
    case WR_PAD_NORTH: return 0xC7;                      /* Home: defaults on the port's pages */
    case WR_PAD_WEST: return 0xD3;                       /* Delete: a CUSTOM MAPPING line on no button */
    default: return 0;
    }
}

/* ---- MODERN (maintainer 2026-11-26) -----------------------------------------------------
 *            on foot                       in a car
 * stick and  walk where it points          steer (left / right)
 * d-pad      (8 directions on the d-pad)
 * R-stick    turn / aim                    left / right: radio previous / next
 * A          sprint (1.5 s, every 10 s)      handbrake
 * X          punch (PUNCH on)              camera
 * B          jump                          attack (also the right stick)
 * L3         look around (special 2)       look around (+ special 3, unused)
 * R3         special 1                     special 1
 * R2         attack                        gas (analogue)
 * L2         camera                        brake / reverse (analogue)
 * d-pad      walk                          left / right: radio
 * (2026-12-03, maintainer: MODERN = the trigger layout of issues #12 / #14 and PR #7; k_mslot is the source)
 * Y          enter                         exit
 * LB / RB    previous / next weapon
 * Select the map, START the menu (2026-12-05: was special 2; k_mslot is the source)
 * The stick's direction on foot is set in the on-foot control step
 * (gta2_modern_on_foot, wrapper of sub_004A5C50); this table only presses
 * "forward" while the stick is pushed. */
static int modern_action(int c, int driving)
{
    switch (c) {
    /* stick and d-pad alike (maintainer 2026-11-26) */
    case WR_PAD_LEFT_STICK_UP: case WR_PAD_LEFT_STICK_DOWN:
        return driving ? -1 : ACT_UP;
    case WR_PAD_DPAD_UP: case WR_PAD_DPAD_DOWN: return driving ? -1 : ACT_UP;
    /* right stick: aiming on foot (analogue, gta2_state.c), the radio in a car */
    case WR_PAD_RIGHT_STICK_LEFT: return driving ? ACT_RADIO_PREV : -1;
    case WR_PAD_RIGHT_STICK_RIGHT: return driving ? ACT_RADIO_NEXT : -1;
    case WR_PAD_RIGHT_STICK_UP: case WR_PAD_RIGHT_STICK_DOWN: return -1;
    case WR_PAD_LEFT_STICK_LEFT: case WR_PAD_DPAD_LEFT: return driving ? ACT_LEFT : ACT_UP;
    case WR_PAD_LEFT_STICK_RIGHT: case WR_PAD_DPAD_RIGHT: return driving ? ACT_RIGHT : ACT_UP;
    /* car buttons (maintainer 2026-11-26): A gas, X brake, B handbrake, R2 shoot */
    case WR_PAD_RT: return ACT_ATTACK;
    case WR_PAD_SOUTH: return driving ? ACT_UP : opt_get(OPT_SPRINT) ? -1 : ACT_JUMP;   /* on foot: SPRINT (or jump without it) */
    case WR_PAD_WEST: return driving ? ACT_DOWN : ACT_ATTACK;
    case WR_PAD_EAST: return ACT_JUMP;                   /* jump on foot, handbrake in a car */
    case WR_PAD_RSTICK: return ACT_SPECIAL;              /* special 1 on R3 */
    case WR_PAD_LSTICK: return ACT_STATUS;               /* special 3 on L3 */
    case WR_PAD_BACK: return ACT_SPECIAL2;               /* special 2 on Select */
    case WR_PAD_LT: return driving ? ACT_SPECIAL : ACT_SPECIAL2;
    case WR_PAD_NORTH: return ACT_ENTER;
    default: return pad_action(c);   /* LB/RB, Back, START as CLASSIC */
    }
}

/* ---- MODERN's own mapping (issue #3, maintainer 2026-11-27): CUSTOM MAPPING with CONTROLLER MODERN puts
 * each MODERN function on a button, ON FOOT and IN A CAR apart, plus the CAMERA ones (both). One function
 * once per situation: the double ones of the layout above went (X attack on foot - RT is attack; LT
 * special 2 / 1 - they are on Select / R3; LT is the CAMERA now). The sticks, the d-pad's walking /
 * steering and START stay; a function may go on the d-pad too. ZOOM IN / OUT are on no button at first.
 * settings.ini mbind_<slot> = control number, -1 none (the per-button modern_bind_<n> of before is unused). */
enum { MF_SPRINT, MF_ATTACK, MF_JUMP, MF_ENTER, MF_PREV, MF_NEXT, MF_SP1, MF_SP2, MF_SP3,
       MC_GAS, MC_BRAKE, MC_HB, MC_ATTACK, MC_EXIT, MC_PREV, MC_NEXT, MC_SP1, MC_SP2, MC_SP3,
       MK_CAMERA, MK_ZIN, MK_ZOUT,
       MF_PUNCH,   /* ENHANCEMENTS > PUNCH (PR #7; maintainer 2026-11-28): on foot, X by default; appended - the saved
                    * mbind_<n> of the slots before keep their numbers */
       MC_RADIO_NEXT, MC_RADIO_PREV,   /* PR #7's d-pad radio (maintainer 2026-11-28; on the d-pad since 2026-12-03) */
       /* 2026-12-03 (maintainer): the camera in a car apart (L2 brakes there), and walking / steering by direction, so
        * every function is free to map; appended - the saved numbers of the slots before stay */
       MC_CAMERA, MF_WALK_UP, MF_WALK_DOWN, MF_WALK_LEFT, MF_WALK_RIGHT, MC_STEER_LEFT, MC_STEER_RIGHT,
       MK_MAP,   /* OPEN MAP (maintainer 2026-12-03), on no button at first; appended */
       MF_WHEEL, MC_WHEEL,   /* WEAPON WHEEL on foot / in a car (maintainer 2026-12-05), on no button at first; appended */
       MF_IZOOM, MC_IZOOM,   /* INSTANT ZOOM on foot / in a car (maintainer 2026-12-05), no default button; appended */
       MC_RWHEEL,            /* RADIO WHEEL in a car (maintainer 2026-12-05): RADIO NEXT's button (tap next, hold the radio) */
       MS_N };
#define MS_N_OLD 25   /* MS_N before 2026-12-03: KEYBOARD's own slots (KM_*) were stored after it */
/* a binding of "the right stick, any direction" (MODERN's car ATTACK, issue #12 / PR #7): beside WR_PAD_N, below
 * COMBO_BASE */
#define CTL_RS_ANY 62
#define CTX_FOOT 1
#define CTX_CAR  2
static const struct { const char *label; int ctl, ctx, act; } k_mslot[MS_N] = {
    /* 2026-12-05 (maintainer: "die aktualisierte MODERN variante"): LOOK AROUND on L3 (was Select), OPEN MAP on
     * Select (was none), SPECIAL 3 on foot on none (it does nothing in the game); in a car SPECIAL 3 stays on L3
     * beside LOOK AROUND, as in his own mapping */
    [MF_SPRINT] = { "SPRINT", WR_PAD_SOUTH, CTX_FOOT, ACT_SPRINT },
    [MF_ATTACK] = { "ATTACK", WR_PAD_RT, CTX_FOOT, ACT_ATTACK },
    [MF_JUMP] = { "JUMP", WR_PAD_EAST, CTX_FOOT, ACT_JUMP },
    [MF_ENTER] = { "ENTER VEHICLE", WR_PAD_NORTH, CTX_FOOT, ACT_ENTER },
    [MF_PREV] = { "PREVIOUS WEAPON", -1, CTX_FOOT, ACT_PREV },   /* the wheel (R1) picks (maintainer 2026-12-05) */
    [MF_NEXT] = { "NEXT WEAPON", -1, CTX_FOOT, ACT_NEXT },
    [MF_SP1] = { "FART / BURP", WR_PAD_RSTICK, CTX_FOOT, ACT_SPECIAL },
    /* (maintainer 2026-12-18: from now on L1 the camera, R1 the weapon wheel - MODERN and MODERN 2) */
    [MF_SP2] = { "LOOK AROUND", WR_PAD_LB, CTX_FOOT, ACT_SPECIAL2 },   /* + CAMERA PAN: L1 (was R1, before that L3) */
    [MF_SP3] = { "SPECIAL 3 (UNUSED)", -1, CTX_FOOT, ACT_STATUS },
    /* MODERN in a car since 2026-12-03 (maintainer; issues #12, #14, PR #7): R2 gas, L2 brake (analogue), A handbrake,
     * the right stick fires, the d-pad's left / right the radio, X the camera */
    [MC_GAS] = { "GAS", WR_PAD_RT, CTX_CAR, ACT_UP },
    [MC_BRAKE] = { "BRAKE / REVERSE", WR_PAD_LT, CTX_CAR, ACT_DOWN },
    [MC_HB] = { "HANDBRAKE", WR_PAD_SOUTH, CTX_CAR, ACT_JUMP },
    [MC_ATTACK] = { "ATTACK", CTL_RS_ANY, CTX_CAR, ACT_ATTACK },
    [MC_EXIT] = { "EXIT VEHICLE", WR_PAD_NORTH, CTX_CAR, ACT_ENTER },
    [MC_PREV] = { "PREVIOUS WEAPON", -1, CTX_CAR, ACT_PREV },   /* in a car as on foot: R1 the wheel only (12-18) */
    [MC_NEXT] = { "NEXT WEAPON", -1, CTX_CAR, ACT_NEXT },   /* L1 is CAMERA PAN */
    [MC_SP1] = { "HORN / SIREN", WR_PAD_RSTICK, CTX_CAR, ACT_SPECIAL },
    [MC_SP2] = { "LOOK AROUND", WR_PAD_LB, CTX_CAR, ACT_SPECIAL2 },
    [MC_SP3] = { "SPECIAL 3 (UNUSED)", -1, CTX_CAR, ACT_STATUS },
    [MK_CAMERA] = { "CAMERA ON FOOT", -1, CTX_FOOT, ACT_CAMERA },   /* L2 is ZOOM TO FACTOR (maintainer 2026-12-05) */
    [MK_ZIN] = { "ZOOM IN", -1, CTX_FOOT | CTX_CAR, ACT_ZOOM_IN },
    [MK_ZOUT] = { "ZOOM OUT", -1, CTX_FOOT | CTX_CAR, ACT_ZOOM_OUT },
    [MF_PUNCH] = { "PUNCH", WR_PAD_WEST, CTX_FOOT, ACT_PUNCH },   /* only with ENHANCEMENTS > PUNCH */
    [MC_RADIO_NEXT] = { "RADIO NEXT", -1, CTX_CAR, ACT_RADIO_NEXT },   /* MODERN 2026-12-05: RADIO WHEEL on L3 instead */
    [MC_RADIO_PREV] = { "RADIO PREVIOUS", -1, CTX_CAR, ACT_RADIO_PREV },
    [MC_CAMERA] = { "CAMERA IN A CAR", -1, CTX_CAR, ACT_CAMERA },   /* X is ZOOM TO FACTOR (12-05) */
    [MF_WALK_UP] = { "WALK UP", WR_PAD_LEFT_STICK_UP, CTX_FOOT, ACT_UP },
    [MF_WALK_DOWN] = { "WALK DOWN", WR_PAD_LEFT_STICK_DOWN, CTX_FOOT, ACT_DOWN },
    [MF_WALK_LEFT] = { "WALK LEFT", WR_PAD_LEFT_STICK_LEFT, CTX_FOOT, ACT_LEFT },
    [MF_WALK_RIGHT] = { "WALK RIGHT", WR_PAD_LEFT_STICK_RIGHT, CTX_FOOT, ACT_RIGHT },
    [MC_STEER_LEFT] = { "STEER LEFT", WR_PAD_LEFT_STICK_LEFT, CTX_CAR, ACT_LEFT },
    [MC_STEER_RIGHT] = { "STEER RIGHT", WR_PAD_LEFT_STICK_RIGHT, CTX_CAR, ACT_RIGHT },
    [MK_MAP] = { "OPEN MAP", WR_PAD_BACK, CTX_FOOT | CTX_CAR, ACT_MAP },
    /* WEAPON WHEEL on RB (since 2026-12-18; was LB) with PREVIOUS WEAPON (MODERN 2 in a car): tap = previous, hold = the
     * wheel (gta2_wheel.c) - any button both are on works so */
    [MF_WHEEL] = { "WEAPON WHEEL", WR_PAD_RB, CTX_FOOT, ACT_WHEEL },   /* R1 since 2026-12-18 (was L1) */
    [MC_WHEEL] = { "WEAPON WHEEL", WR_PAD_RB, CTX_CAR, ACT_WHEEL },
    [MF_IZOOM] = { "ZOOM TO FACTOR ON FOOT", WR_PAD_LT, CTX_FOOT, ACT_IZOOM },
    [MC_IZOOM] = { "ZOOM TO FACTOR IN A CAR", WR_PAD_WEST, CTX_CAR, ACT_IZOOM },   /* MODERN: L2 brakes in a car */
    [MC_RWHEEL] = { "RADIO WHEEL", WR_PAD_LSTICK, CTX_CAR, ACT_RWHEEL },
};
/* the second binding of each function (maintainer 2026-12-03: "double bindings must be possible" - the stick and the
 * d-pad both walk, as before); -1 none */
static int ctl2_default(int i)
{
    switch (i) {
    case MF_WALK_UP: return WR_PAD_DPAD_UP;
    case MF_WALK_DOWN: return WR_PAD_DPAD_DOWN;
    case MF_WALK_LEFT: return WR_PAD_DPAD_LEFT;
    case MF_WALK_RIGHT: return WR_PAD_DPAD_RIGHT;
    case MC_ATTACK: return WR_PAD_EAST;   /* B fires too (the keyboard as a controller has no right stick: L) */
    case MC_STEER_LEFT: return WR_PAD_DPAD_LEFT;     /* MODERN (maintainer 2026-12-05): the d-pad steers too */
    case MC_STEER_RIGHT: return WR_PAD_DPAD_RIGHT;
    default: return -1;
    }
}
static int is_walk_slot(int i) { return i >= MF_WALK_UP && i <= MF_WALK_RIGHT; }

/* MODERN 2 (maintainer 2026-12-05, his own mapping, the Android default). On foot as MODERN, but L2 = ZOOM TO FACTOR (no
 * CAMERA ON FOOT). In a car: A gas, X brake / reverse, B handbrake, R2 fires, Y out, R1 tap = previous weapon / hold =
 * the wheel, L1 LOOK AROUND / CAMERA PAN (swapped 2026-12-18), L3 RADIO NEXT, R3 horn, L2 ZOOM TO FACTOR, stick + d-pad steer; no CAMERA IN A
 * CAR, ZOOM IN / OUT, RADIO PREVIOUS, SPECIAL 3. col 0 / 1 = first / second binding */
static int modern2_ctl(int col, int i)
{
    switch (i) {
    case MK_CAMERA: return -1;
    case MF_IZOOM: return col ? -1 : WR_PAD_LT;
    case MC_GAS: return col ? -1 : WR_PAD_SOUTH;
    case MC_BRAKE: return col ? -1 : WR_PAD_WEST;
    case MC_HB: return col ? -1 : WR_PAD_EAST;
    case MC_ATTACK: return col ? -1 : WR_PAD_RT;
    case MC_PREV: return col ? -1 : WR_PAD_RB;   /* with the wheel: tap / hold (R1 since 2026-12-18) */
    case MC_SP3: return -1;
    case MK_ZIN: return -1;
    case MK_ZOUT: return -1;
    case MC_RADIO_NEXT: return col ? -1 : WR_PAD_LSTICK;
    case MC_RWHEEL: return col ? -1 : WR_PAD_LSTICK;
    case MC_RADIO_PREV: return -1;
    case MC_CAMERA: return -1;
    case MC_IZOOM: return col ? -1 : WR_PAD_LT;
    case MC_STEER_LEFT: return col ? WR_PAD_DPAD_LEFT : WR_PAD_LEFT_STICK_LEFT;
    case MC_STEER_RIGHT: return col ? WR_PAD_DPAD_RIGHT : WR_PAD_LEFT_STICK_RIGHT;
    default: return col ? ctl2_default(i) : k_mslot[i].ctl;
    }
}
/* a layout's binding: MODERN's (k_mslot / ctl2_default) or MODERN 2's */
static int layout_ctl(int scheme, int col, int i)
{
    if (scheme == SCHEME_MODERN2)
        return modern2_ctl(col, i);
    return col ? ctl2_default(i) : k_mslot[i].ctl;
}
/* CUSTOM's defaults (Y, reset, a slot never set): the layout a new player starts on - MODERN, Android MODERN 2 */
static int custom_def(int col, int i) { return layout_ctl(opt_default(OPT_CONTROL_SCHEME), col, i); }


static int is_dpad(int c)
{
    return c == WR_PAD_DPAD_UP || c == WR_PAD_DPAD_DOWN || c == WR_PAD_DPAD_LEFT || c == WR_PAD_DPAD_RIGHT;
}

/* MODERN's buttons a function may go on (sticks moved and START stay as they are) */
static int modern_button(int c)
{
    return c == WR_PAD_SOUTH || c == WR_PAD_EAST || c == WR_PAD_WEST || c == WR_PAD_NORTH || c == WR_PAD_LB ||
           c == WR_PAD_RB || c == WR_PAD_LT || c == WR_PAD_RT || c == WR_PAD_LSTICK || c == WR_PAD_RSTICK ||
           c == WR_PAD_BACK;
}
static int g_mbind[2][MS_N];   /* the button each function is on (first, second binding), -1 none */
static int g_col;   /* CUSTOM MAPPING: the binding column being set (0 first, 1 second) */
static int g_mbind_loaded;

/* ---- PROFILE 1..3 (maintainer 2026-11-27): each keeps a whole mapping - MODERN's layout, CUSTOM's
 * controller bindings, the keyboard. settings.ini bind_profile; profile 1 keeps the names of before
 * (pad_bind_<n>, modern_bind_<n>, key_sprint), 2 and 3 add "p<N>_". The keyboard's live keys are the
 * game's own (registry Control\0..11): on a switch they are kept as p<N>_key_<n> and the new ones put in. */
/* + PROFILE STOCK (0, maintainer 2026-11-27): the port's own defaults, fixed - nothing is stored for it and
 * a binding is refused there. The menus' own buttons never change with any profile. */
#define N_PROFILES 3
static int g_profile = -1;   /* 0 STOCK, 1..3; -1 = not read yet */

static int profile(void)
{
    if (g_profile < 0) {
        g_profile = wr_settings_get_int("bind_profile", 1);
        if (g_profile < 0 || g_profile > N_PROFILES)
            g_profile = 1;
    }
    return g_profile;
}

static int stock(void) { return profile() == 0; }

static void pkey(char *buf, size_t cap, const char *base, int i)
{
    int p = profile();
    if (p == 1)
        snprintf(buf, cap, "%s_%d", base, i);
    else
        snprintf(buf, cap, "p%d_%s_%d", p, base, i);
}

static const char *sprint_key(void)
{
    static char b[24];
    if (profile() == 1)
        return "key_sprint";
    snprintf(b, sizeof b, "p%d_key_sprint", profile());
    return b;
}

static int is_rstick(int c)
{
    return c == WR_PAD_RIGHT_STICK_UP || c == WR_PAD_RIGHT_STICK_DOWN || c == WR_PAD_RIGHT_STICK_LEFT ||
           c == WR_PAD_RIGHT_STICK_RIGHT;
}
/* -1 = none; the right stick's four directions too (PR #7's vehicle fire as a choice, maintainer 2026-11-28) - but only
 * for IN A CAR functions (gta2_bind_set_pad): on foot the right stick aims */
/* v0.9.1 (maintainer 2026-11-28): the left stick's up / down too - in a car nobody walks, so GAS / BRAKE may go there
 * (IN A CAR functions only, as the right stick) */
static int is_lstick(int c)
{
    return c == WR_PAD_LEFT_STICK_UP || c == WR_PAD_LEFT_STICK_DOWN || c == WR_PAD_LEFT_STICK_LEFT ||
           c == WR_PAD_LEFT_STICK_RIGHT;
}

/* ---- button combinations (maintainer 2026-11-28, v0.9.1: "so everything can go on the controller") -------------
 * A binding is one control (0 .. 63) or a combination: hold MOD, press BTN, stored as (MOD + 1) * 64 + BTN - the
 * saved values of before stay valid. MOD is a face / shoulder / trigger / stick-click / Select button or the d-pad
 * (not START, not a stick direction). A button that is MOD of a combination in this situation does its own function
 * as a tap (on release, if no combination was pressed while it was held - maintainer's choice) or, held alone for
 * HOLD_MS, as itself for as long as it stays held (so ATTACK keeps firing). */
#define COMBO_BASE 64
static int combo_mod(int v) { return v >= COMBO_BASE ? v / COMBO_BASE - 1 : -1; }
static int combo_btn(int v) { return v >= COMBO_BASE ? v % COMBO_BASE : v; }
static int mod_ok(int c) { return modern_button(c) || is_dpad(c); }
static int combo_valid(int v, int (*btn_ok)(int))
{
    int m = combo_mod(v), b = combo_btn(v);
    return v >= COMBO_BASE && v < COMBO_BASE * (WR_PAD_N + 1) && mod_ok(m) && b != m && btn_ok(b);
}
int gta2_bind_can_modify(int c) { return mod_ok(c); }
int gta2_bind_combo(int mod, int c) { return (mod + 1) * COMBO_BASE + c; }

/* "LB + A", "A", "-" */
static void bind_name(int v, char *out, size_t cap)
{
    if (v >= COMBO_BASE)
        snprintf(out, cap, "%s + %s", wr_pad_control_name(combo_mod(v)), wr_pad_control_name(combo_btn(v)));
    else if (v == CTL_RS_ANY)
        snprintf(out, cap, "R-STICK");
    else
        snprintf(out, cap, "%s", v >= 0 ? wr_pad_control_name(v) : "-");
}

static int mslot_plain(int c) { return modern_button(c) || is_dpad(c) || is_rstick(c) || is_lstick(c) || c == CTL_RS_ANY; }
static int mslot_takes(int c) { return c == -1 || mslot_plain(c) || combo_valid(c, mslot_plain); }

static void mbind_load(void)
{
    if (g_mbind_loaded)
        return;
    g_mbind_loaded = 1;
    for (int i = 0; i < MS_N; i++) {
        char key[24];
        pkey(key, sizeof key, "mbind", i);
        int c = stock() ? custom_def(0, i) : wr_settings_get_int(key, custom_def(0, i));
        g_mbind[0][i] = mslot_takes(c) ? c : custom_def(0, i);
        pkey(key, sizeof key, "mbind2", i);
        c = stock() ? custom_def(1, i) : wr_settings_get_int(key, custom_def(1, i));
        g_mbind[1][i] = mslot_takes(c) ? c : custom_def(1, i);
    }
}

/* issue #12 (maintainer 2026-11-28): the button function i is on in play - CUSTOM's own (g_mbind: the CUSTOM MAPPING
 * page, PROFILE 1-3), MODERN's fixed layout (the defaults) otherwise */
static int mbc(int col, int i)
{
    mbind_load();
    if (i < 0 || i >= MS_N)
        return -1;
    if (SCHEME_IS(SCHEME_CUSTOM))
        return g_mbind[col][i];
    return layout_ctl(opt_get(OPT_CONTROL_SCHEME), col, i);
}
static int mb(int i) { return mbc(0, i); }
/* a binding changed on a fixed layout: it becomes CUSTOM, with the walking of the layout it came from. From MODERN, CUSTOM's
 * own bindings stay (they are MODERN's until changed); from MODERN 2 its layout is copied in first, so the one change
 * lands on MODERN 2 */
static void to_custom(void)
{
    int from = opt_get(OPT_CONTROL_SCHEME);
    opt_set(OPT_MOVEMENT, from == SCHEME_MODERN || from == SCHEME_MODERN2 ? 1 : 0);
    if (from == SCHEME_MODERN2 && !stock()) {
        mbind_load();
        for (int col = 0; col < 2; col++)
            for (int i = 0; i < MS_N; i++) {
                char key[24];
                pkey(key, sizeof key, col ? "mbind2" : "mbind", i);
                g_mbind[col][i] = modern2_ctl(col, i);
                wr_settings_set_int(key, g_mbind[col][i]);
            }
    }
    opt_set(OPT_CONTROL_SCHEME, SCHEME_CUSTOM);
}
static int mb2(int i) { return mbc(1, i); }
/* binding value v takes control c (CTL_RS_ANY: every direction of the right stick) */
static int bind_is(int v, int c) { return v == c || (v == CTL_RS_ANY && is_rstick(c)); }

/* the function on button c in this situation (on foot / in a car), -1 none */
static int modern_slot(int c, int driving)
{
    if (c < 0)
        return -1;
    int ctx = driving ? CTX_CAR : CTX_FOOT;
    for (int i = 0; i < MS_N; i++)
        if ((bind_is(mb(i), c) || bind_is(mb2(i), c)) && (k_mslot[i].ctx & ctx))
            return i;
    return -1;
}

/* The PR's ANALOGUE layout (maverick-hunter) split into its parts (maintainer 2026-11-28) - every scheme keeps its own
 * buttons; on top, for every scheme (single player only), -2 = not changed:
 *   - analogue pedals: when gas is mapped to R2 / brake to L2 the trigger's press is left to gta2_feel_car_pre
 *   - CAMERA PAN: with SPECIAL 2 held (Select) the right stick is the four directions of the game's look-around
 *   - TURRET AIM: in a turret vehicle the right stick's left / right fire (gta2_turret_pre aims) */
static int extra_act(int c, int driving)
{
    if (wr_rd32(0x00673E2Cu))
        return -2;   /* a network game: the original */
    switch (c) {
    /* an analogue pedal: its press is left to gta2_feel_car_pre (a trigger, or a stick's up / down) */
    case WR_PAD_RT: return driving && gta2_gas_analogue() == GTA2_PEDAL_TRIGGER ? -1 : -2;
    case WR_PAD_LT: return driving && gta2_brake_analogue() == GTA2_PEDAL_TRIGGER ? -1 : -2;
    case WR_PAD_LEFT_STICK_UP: return driving && gta2_gas_analogue() == GTA2_PEDAL_LSTICK ? -1 : -2;
    case WR_PAD_LEFT_STICK_DOWN: return driving && gta2_brake_analogue() == GTA2_PEDAL_LSTICK ? -1 : -2;
    case WR_PAD_RIGHT_STICK_UP:
        return gta2_pan_held() ? ACT_UP : driving && gta2_gas_analogue() == GTA2_PEDAL_RSTICK ? -1 : -2;
    case WR_PAD_RIGHT_STICK_DOWN:
        return gta2_pan_held() ? ACT_DOWN : driving && gta2_brake_analogue() == GTA2_PEDAL_RSTICK ? -1 : -2;
    case WR_PAD_RIGHT_STICK_LEFT:
        return gta2_pan_held() ? ACT_LEFT : driving && gta2_turret_active() ? ACT_ATTACK : -2;
    case WR_PAD_RIGHT_STICK_RIGHT:
        return gta2_pan_held() ? ACT_RIGHT : driving && gta2_turret_active() ? ACT_ATTACK : -2;
    default: return -2;
    }
}

/* MODERN: the game action for control c - its function if one is on it, else the sticks / d-pad / START
 * of the layout above; a MODERN button without a function does nothing. ACT_SPRINT without SPRINT on is
 * a jump (as before); PUNCH without ENHANCEMENTS > PUNCH does nothing. */
static int mslot_act(int s)   /* the game action of MODERN function s */
{
    int a = k_mslot[s].act;
    if (is_walk_slot(s) && SCHEME_MODERNISH())
        return ACT_UP;   /* the modern walking: "forward" while pushed, the direction from gta2_walk_vector */
    if (a == ACT_PUNCH && !opt_get(OPT_PUNCH))
        return -1;
    return a == ACT_SPRINT && !opt_get(OPT_SPRINT) ? ACT_JUMP : a;
}

static int modern_act(int c, int driving)
{
    if (c == WR_PAD_START)
        return ACT_ESCAPE;   /* START is the menu in every scheme (CUSTOM dropped it with the unmapped buttons, 12-03) */
    int s = modern_slot(c, driving);
    if (s >= 0)
        return mslot_act(s);
    if (modern_button(c))
        return -1;
    if (SCHEME_IS(SCHEME_CUSTOM))
        return -1;   /* 2026-12-03: CUSTOM walks and steers only where WALK / STEER are mapped (the sticks too) */
    if (!driving && !SCHEME_MODERNISH())   /* CUSTOM, MOVEMENT CLASSIC: on foot the stick / d-pad as in CLASSIC */
        switch (c) {
        case WR_PAD_DPAD_UP: case WR_PAD_LEFT_STICK_UP: case WR_PAD_DPAD_DOWN: case WR_PAD_LEFT_STICK_DOWN:
        case WR_PAD_DPAD_LEFT: case WR_PAD_LEFT_STICK_LEFT: case WR_PAD_DPAD_RIGHT: case WR_PAD_LEFT_STICK_RIGHT:
            return pad_action(c);
        default: break;
        }
    return modern_action(c, driving);
}

static int modern_fn_button(int slot) { return mb(slot); }   /* the button a function is on in play (-1 none) */
static int bind_down(int v);
static int slot_down(int slot) { return bind_down(mb(slot)) || bind_down(mb2(slot)); }   /* either binding held */

static uint8_t g_dik[ACT_N];
static uint32_t g_dik_time;

/* ---- the keyboard's lines under KEYBOARD CLASSIC: the game's own keys (registry Control\0..11) + SPRINT and the
 * camera. (Until issue #12 the controller's CUSTOM used this list too, pad_bind_<n>: gone, CUSTOM is by function.) */
static const struct { const char *label; int act; } k_fn[GTA2_BIND_N] = {
    { "FORWARD", ACT_UP }, { "BACKWARD", ACT_DOWN }, { "LEFT", ACT_LEFT }, { "RIGHT", ACT_RIGHT },
    { "ATTACK", ACT_ATTACK }, { "ENTER / EXIT", ACT_ENTER }, { "JUMP / HANDBRAKE", ACT_JUMP },
    { "PREVIOUS WEAPON", ACT_PREV }, { "NEXT WEAPON", ACT_NEXT }, { "HORN / FART", ACT_SPECIAL },
    { "LOOK AROUND", ACT_SPECIAL2 }, { "SPECIAL 3 (UNUSED)", ACT_STATUS }, { "SPRINT", ACT_SPRINT },
    { "RADIO NEXT", ACT_RADIO_NEXT }, { "RADIO PREVIOUS", ACT_RADIO_PREV }, { "MENU", ACT_ESCAPE },
    { "CAMERA", ACT_CAMERA }, { "ZOOM IN", ACT_ZOOM_IN }, { "ZOOM OUT", ACT_ZOOM_OUT },
};
#define BIND_CAM0 16   /* CAMERA, ZOOM IN, ZOOM OUT in k_fn */
#define BIND_SPRINT 12      /* the same index on both devices */
#define KEY_SPRINT_DEFAULT 0x2A   /* Left Shift: unused by the game */

/* CUSTOM MAPPING's controller lines: always the functions by situation (issue #12); a binding makes CONTROLLER CUSTOM */
static int pad_modern(int keyboard) { return !keyboard; }

/* ---- KEYBOARD MODERN's own mapping (maintainer 2026-11-27: "the full custom mapping layout for the keyboard
 * too", the MODERN layout by situation): every MODERN function (k_mslot: ON FOOT / IN A CAR / CAMERA) on a key of
 * the player's choice, plus MOVE (walk where it points on foot, steer in a car), RADIO in a car and MENU. One key
 * per function per situation; on foot and in a car are apart. Independent of the CONTROLLER scheme (before, the
 * keyboard was a fixed controller - I/J/K/L ... - and CONTROLLER decided). settings.ini kbind_<slot> = DirectInput
 * key code, 0 none (profiles as the pad: p<N>_kbind_<slot>; STOCK = these defaults). In play the keys reach the
 * game through kmod_hook; the menus keep their own keys (arrows, Return, Escape). */
enum { KM_UP = MS_N, KM_DOWN, KM_LEFT, KM_RIGHT, KM_RADIO_NEXT, KM_RADIO_PREV, KM_MENU, KS_N };
static const uint8_t k_kslot_default[KS_N] = {
    [MF_SPRINT] = 0x25 /* K */, [MF_ATTACK] = 0x19 /* P */, [MF_JUMP] = 0x26 /* L */, [MF_ENTER] = 0x17 /* I */,
    [MF_PREV] = 0x16 /* U */, [MF_NEXT] = 0x18 /* O */, [MF_SP1] = 0x21 /* F */, [MF_SP2] = 0x22 /* G */,
    [MF_SP3] = 0x2E /* C */,
    [MC_GAS] = 0x25 /* K */, [MC_BRAKE] = 0x24 /* J */, [MC_HB] = 0x26 /* L */, [MC_ATTACK] = 0x19 /* P */,
    [MC_EXIT] = 0x17 /* I */, [MC_PREV] = 0x16 /* U */, [MC_NEXT] = 0x18 /* O */, [MC_SP1] = 0x21 /* F */,
    [MC_SP2] = 0x22 /* G */, [MC_SP3] = 0x2E /* C */,
    [MK_CAMERA] = 0x2C /* Z */, [MK_ZIN] = 0, [MK_ZOUT] = 0, [MF_PUNCH] = 0x2D /* X */,
    [KM_UP] = 0x11 /* W */, [KM_DOWN] = 0x1F /* S */, [KM_LEFT] = 0x1E /* A */, [KM_RIGHT] = 0x20 /* D */,
    [KM_RADIO_NEXT] = 0xCD /* Right */, [KM_RADIO_PREV] = 0xCB /* Left */, [KM_MENU] = 0 /* none: Esc is the pause (Return was too, until 2026-12-05) */,
    [MF_WHEEL] = 0x14 /* T */, [MC_WHEEL] = 0x14 /* T */, [MC_RWHEEL] = 0xCD /* Right */,
    [MC_CAMERA] = 0x2C /* Z */, [MC_STEER_LEFT] = 0x1E /* A */, [MC_STEER_RIGHT] = 0x20 /* D */,
    /* MF_WALK_*: the keyboard walks with KM_UP .. KM_RIGHT */
};
/* second keys (2026-12-03): the arrows walk too */
static uint8_t kslot2_default(int i)
{
    return i == KM_UP ? 0xC8 : i == KM_DOWN ? 0xD0 : i == KM_LEFT ? 0xCB : i == KM_RIGHT ? 0xCD : 0;
}
/* a keyboard slot's number in settings.ini: the KM_* ones keep theirs from before the slots of 2026-12-03 */
static int kstore(int i)
{
    if (i < MS_N_OLD)
        return i;
    if (i < MS_N)
        return MS_N_OLD + (KS_N - MS_N) + (i - MS_N_OLD);   /* the new pad slots after the old KM_* */
    return MS_N_OLD + (i - MS_N);
}
static uint8_t g_kbind[2][KS_N];
static int g_kbind_loaded;

/* maintainer 2026-11-27: the presets CLASSIC / MODERN / KEYBOARD + MOUSE stay; the keyboard's CUSTOM MAPPING page
 * opens only this layout by situation, and it drives the game with KEYBOARD CUSTOM (a key set there switches to it) */
#define KEY_SCHEME_CUSTOM 3
static int kb_modern(int keyboard) { return keyboard != 0; }
static int kb_custom(void) { return opt_get(OPT_KEY_SCHEME) == KEY_SCHEME_CUSTOM; }

static const char *kslot_label(int i)
{
    static const char *const k[] = { "WALK UP", "WALK DOWN", "WALK LEFT", "WALK RIGHT", "RADIO NEXT", "RADIO PREVIOUS",
                                     "MENU" };
    return i >= 0 && i < MS_N ? k_mslot[i].label : i >= MS_N && i < KS_N ? k[i - MS_N] : "";
}

static int kslot_ctx(int i)
{
    if (i >= 0 && i < MS_N)
        return k_mslot[i].ctx;
    if (i >= KM_UP && i <= KM_RIGHT)
        return CTX_FOOT;   /* 2026-12-03: walking only; a car steers with STEER LEFT / RIGHT */
    return i == KM_RADIO_NEXT || i == KM_RADIO_PREV ? CTX_CAR : CTX_FOOT | CTX_CAR;
}

static void kbind_load(void)
{
    if (g_kbind_loaded)
        return;
    g_kbind_loaded = 1;
    for (int col = 0; col < 2; col++)
        for (int i = 0; i < KS_N; i++) {
            char key[24];
            pkey(key, sizeof key, col ? "kbind2" : "kbind", kstore(i));
            int d = col ? kslot2_default(i) : k_kslot_default[i];
            int v = stock() ? d : wr_settings_get_int(key, d);
            g_kbind[col][i] = v >= 0 && v < 256 && v != 0x01 ? (uint8_t)v : (uint8_t)d;   /* Esc: the pause */
            if (i == KM_MENU && g_kbind[col][i] == 0x1C)   /* Return no longer pauses (maintainer 2026-12-05): Esc */
                g_kbind[col][i] = 0;                       /* does, Return confirms (the MP quit prompt) */
        }
    /* before 2026-12-03 LEFT / RIGHT steered too: unset STEER keys take theirs */
    if (!stock())
        for (int k = 0; k < 2; k++) {
            char key[24];
            pkey(key, sizeof key, "kbind", kstore(MC_STEER_LEFT + k));
            if (wr_settings_get_int(key, -999) == -999)
                g_kbind[0][MC_STEER_LEFT + k] = g_kbind[0][KM_LEFT + k];
        }
}

static int kdown(const uint8_t *kb, int slot)   /* a KEYBOARD MODERN slot's key held */
{
    kbind_load();
    if (slot < 0 || slot >= KS_N)
        return 0;
    return (g_kbind[0][slot] && (kb[g_kbind[0][slot]] & 0x80)) || (g_kbind[1][slot] && (kb[g_kbind[1][slot]] & 0x80));
}

/* the keyboard's lines: the 12 game actions, SPRINT, then CAMERA / ZOOM IN / ZOOM OUT */
#define KB_N (ACT_N + 4)
static int kb_fn(int i) { return i <= BIND_SPRINT ? i : BIND_CAM0 + (i - BIND_SPRINT - 1); }   /* -> k_fn */
static int kb_act(int i) { return i < ACT_N ? i : i == BIND_SPRINT ? BIND_SPRINT : k_fn[kb_fn(i)].act; }

int gta2_bind_count(int keyboard)
{
    return kb_modern(keyboard) ? KS_N : keyboard ? KB_N : MS_N;
}
const char *gta2_bind_label(int keyboard, int i)
{
    if (kb_modern(keyboard))
        return kslot_label(i);
    if (pad_modern(keyboard))
        return i >= 0 && i < MS_N ? k_mslot[i].label : "";
    return i >= 0 && i < KB_N ? k_fn[kb_fn(i)].label : "";
}

/* the camera and OPEN MAP: read by the port, none by default (settings key_cam_<n>, n = act - ACT_CAMERA) */
static int is_cam_act(int a) { return a == ACT_CAMERA || a == ACT_ZOOM_IN || a == ACT_ZOOM_OUT || a == ACT_MAP; }

/* ---- CUSTOM MAPPING's lines in groups with a heading and an empty line between (maintainer 2026-11-27):
 * a row is a heading (head != NULL; "" = the empty line) or a binding index of gta2_bind_label / _value */
typedef struct { const char *head; int bind; } bind_row;
#define H(t) { t, -1 }
#define B(i) { NULL, i }
static const bind_row k_rows_modern[] = {
    H("ON FOOT"), B(MF_WALK_UP), B(MF_WALK_DOWN), B(MF_WALK_LEFT), B(MF_WALK_RIGHT),
    B(MF_SPRINT), B(MF_ATTACK), B(MF_JUMP), B(MF_ENTER), B(MF_PREV), B(MF_NEXT), B(MF_WHEEL),
    B(MF_SP1), B(MF_SP2), B(MF_SP3), B(MF_PUNCH), H(""),
    H("IN A CAR"), B(MC_GAS), B(MC_BRAKE), B(MC_STEER_LEFT), B(MC_STEER_RIGHT), B(MC_HB), B(MC_ATTACK), B(MC_EXIT),
    B(MC_PREV), B(MC_NEXT), B(MC_WHEEL), B(MC_SP1), B(MC_SP2), B(MC_SP3), B(MC_RADIO_NEXT), B(MC_RADIO_PREV), B(MC_RWHEEL), H(""),
    H("CAMERA"), B(MK_CAMERA), B(MC_CAMERA), B(MK_ZIN), B(MK_ZOUT), B(MF_IZOOM), B(MC_IZOOM), H(""),
    H("GAME"), B(MK_MAP),
};
static const bind_row k_rows_kmodern[] = {   /* KEYBOARD CUSTOM (kslot) */
    H("ON FOOT"), B(KM_UP), B(KM_DOWN), B(KM_LEFT), B(KM_RIGHT),
    B(MF_SPRINT), B(MF_ATTACK), B(MF_JUMP), B(MF_ENTER), B(MF_PREV), B(MF_NEXT), B(MF_WHEEL),
    B(MF_SP1), B(MF_SP2), B(MF_SP3), B(MF_PUNCH), H(""),
    H("IN A CAR"), B(MC_GAS), B(MC_BRAKE), B(MC_STEER_LEFT), B(MC_STEER_RIGHT), B(MC_HB), B(MC_ATTACK), B(MC_EXIT),
    B(MC_PREV), B(MC_NEXT), B(MC_WHEEL), B(MC_SP1), B(MC_SP2), B(MC_SP3), B(KM_RADIO_NEXT), B(KM_RADIO_PREV), B(MC_RWHEEL), H(""),
    H("CAMERA"), B(MK_CAMERA), B(MC_CAMERA), B(MK_ZIN), B(MK_ZOUT), B(MF_IZOOM), B(MC_IZOOM), H(""),
    H("GAME"), B(KM_MENU), B(MK_MAP),
};
static const bind_row k_rows_keys[] = {     /* keyboard lines (kb_fn) */
    H("MOVE"), B(0), B(1), B(2), B(3), H(""),
    H("ACTIONS"), B(4), B(5), B(6), B(12), H(""),
    H("WEAPONS"), B(7), B(8), H(""),
    H("SPECIAL"), B(9), B(10), B(11), H(""),
    H("CAMERA"), B(13), B(14), B(15),
};
#undef H
#undef B

static const bind_row *bind_rows(int keyboard, int *n)
{
    if (kb_modern(keyboard)) {
        *n = (int)(sizeof k_rows_kmodern / sizeof k_rows_kmodern[0]);
        return k_rows_kmodern;
    }
    if (keyboard) {
        *n = (int)(sizeof k_rows_keys / sizeof k_rows_keys[0]);
        return k_rows_keys;
    }
    *n = (int)(sizeof k_rows_modern / sizeof k_rows_modern[0]);
    return k_rows_modern;
}

int gta2_bind_rows(int keyboard)
{
    int n;
    bind_rows(keyboard, &n);
    return n;
}

const char *gta2_bind_row(int keyboard, int r, int *bind)
{
    int n;
    const bind_row *rows = bind_rows(keyboard, &n);
    *bind = -1;
    if (r < 0 || r >= n)
        return "";
    if (rows[r].head)
        return rows[r].head;
    *bind = rows[r].bind;
    return NULL;   /* a binding: label and value from gta2_bind_label / gta2_bind_value */
}

/* act: a game action 0..11, BIND_SPRINT or a camera action; 0 = no key */
static uint8_t key_of(int act)
{
    if (act == BIND_SPRINT) {   /* the port's own key: settings.ini (STOCK: the default) */
        int v = stock() ? KEY_SPRINT_DEFAULT : wr_settings_get_int(sprint_key(), KEY_SPRINT_DEFAULT);
        return v > 0 && v < 256 ? (uint8_t)v : KEY_SPRINT_DEFAULT;
    }
    if (is_cam_act(act)) {      /* the camera: settings.ini, none by default (STOCK: none) */
        char key[24];
        pkey(key, sizeof key, "key_cam", act - ACT_CAMERA);
        int v = stock() ? 0 : wr_settings_get_int(key, 0);
        return v > 0 && v < 256 ? (uint8_t)v : 0;
    }
    char name[8];
    uint32_t v;
    snprintf(name, sizeof name, "%d", act);
    return wr_reg_get_dword("HKEY_LOCAL_MACHINE\\SOFTWARE\\DMA Design Ltd\\GTA2\\Control", name, &v) && v < 256
               ? (uint8_t)v : k_default_dik[act];
}

void gta2_bind_column(int col) { g_col = col ? 1 : 0; }   /* CUSTOM MAPPING: which binding a press sets */
int gta2_bind_column_get(void) { return g_col; }

/* CUSTOM MAPPING without a choice (maintainer 2026-12-03): a press on a function with one binding becomes its second, on one
 * with two it replaces both. gta2_bind_begin picks the binding the press will set; gta2_bind_end afterwards clears the
 * second (when replacing) and moves a lone second binding to the first place. */
static int g_bind_replace;
static void bind_put(int keyboard, int col, int i, int v)
{
    char key[24];
    if (kb_modern(keyboard)) {
        g_kbind[col][i] = (uint8_t)(v < 0 ? 0 : v);
        pkey(key, sizeof key, col ? "kbind2" : "kbind", kstore(i));
        wr_settings_set_int(key, g_kbind[col][i]);
    } else {
        g_mbind[col][i] = v;
        pkey(key, sizeof key, col ? "mbind2" : "mbind", i);
        wr_settings_set_int(key, v);
    }
}
static int bind_get(int keyboard, int col, int i)
{
    if (kb_modern(keyboard)) {
        kbind_load();
        return g_kbind[col][i] ? g_kbind[col][i] : -1;
    }
    mbind_load();
    return g_mbind[col][i];
}
void gta2_bind_begin(int keyboard, int i)
{
    g_col = 0;
    g_bind_replace = 0;
    if (stock() || i < 0 || i >= (kb_modern(keyboard) ? KS_N : keyboard ? 0 : MS_N))
        return;
    int a = bind_get(keyboard, 0, i), b = bind_get(keyboard, 1, i);
    if (a >= 0 && b >= 0)
        g_bind_replace = 1;   /* full: the press replaces both */
    else if (a >= 0)
        g_col = 1;            /* one: the press is the second */
}
void gta2_bind_end(int keyboard, int i)
{
    if (stock() || i < 0 || i >= (kb_modern(keyboard) ? KS_N : keyboard ? 0 : MS_N))
        return;
    if (g_bind_replace)
        bind_put(keyboard, 1, i, -1);
    int a = bind_get(keyboard, 0, i), b = bind_get(keyboard, 1, i);
    if (a < 0 && b >= 0) {   /* the same button again, or the first one taken by another function */
        bind_put(keyboard, 0, i, b);
        bind_put(keyboard, 1, i, -1);
    } else if (a >= 0 && a == b)
        bind_put(keyboard, 1, i, -1);
    g_bind_replace = 0;
    g_col = 0;
}

void gta2_bind_value(int keyboard, int i, int col, char *out, size_t cap)
{
    col = col ? 1 : 0;
    if (kb_modern(keyboard)) {
        kbind_load();
        uint8_t k = i >= 0 && i < KS_N ? g_kbind[col][i] : 0;
        if (k)
            wr_key_name(k, out, cap);
        else
            snprintf(out, cap, "-");
        return;
    }
    if (keyboard) {
        uint8_t k = !col && i >= 0 && i < KB_N ? key_of(kb_act(i)) : 0;
        if (k)
            wr_key_name(k, out, cap);
        else
            snprintf(out, cap, "-");
        return;
    }
    mbind_load();   /* CUSTOM's own, whatever CONTROLLER is now */
    bind_name(i >= 0 && i < MS_N ? g_mbind[col][i] : -1, out, cap);
}

/* a pad control for CUSTOM's function i (the functions by situation; a stick, the d-pad or START is refused); other
 * functions on the same control keep it (double bindings allowed, maintainer 2026-12-04). CLASSIC / MODERN switch to CUSTOM, walking as they
 * did (MOVEMENT). Returns 0 if refused. */
int gta2_bind_set_pad(int i, int control)
{
    char key[24];
    if (stock())
        return 0;   /* STOCK stays as it is */
    if (i < 0 || i >= MS_N || control < 0 || !mslot_takes(control))
        return 0;
    int base = combo_btn(control);
    /* the sticks: IN A CAR functions and WALK (on foot the free stick aims); R-STICK (any direction) in a car only */
    if ((is_rstick(base) || is_lstick(base)) && k_mslot[i].ctx != CTX_CAR && !is_walk_slot(i))
        return 0;
    if (control == CTL_RS_ANY && k_mslot[i].ctx != CTX_CAR)
        return 0;
    if (!SCHEME_IS(SCHEME_CUSTOM))
        to_custom();
    mbind_load();
    int col = g_col;
    /* (maintainer 2026-12-04) one button may drive several functions (e.g. NEXT WEAPON and RADIO NEXT on R1): the
     * other functions keep theirs - before, they got i's old binding, nothing at all when it had none. Only the
     * same function's other binding is cleared when it is this button. */
    int c2 = !col;
    if (g_mbind[c2][i] == control) {
        g_mbind[c2][i] = -1;
        pkey(key, sizeof key, c2 ? "mbind2" : "mbind", i);
        wr_settings_set_int(key, -1);
    }
    g_mbind[col][i] = control;
    pkey(key, sizeof key, col ? "mbind2" : "mbind", i);
    wr_settings_set_int(key, control);
    return 1;
}

/* store a key for act (a game action: registry Control\<act>; SPRINT / camera: settings.ini) */
static void key_store(int act, uint8_t dik)
{
    char name[24];
    if (act == BIND_SPRINT) {
        wr_settings_set_int(sprint_key(), dik);
    } else if (is_cam_act(act)) {
        pkey(name, sizeof name, "key_cam", act - ACT_CAMERA);
        wr_settings_set_int(name, dik);
    } else {
        snprintf(name, sizeof name, "%d", act);
        wr_reg_set_dword("HKEY_LOCAL_MACHINE\\SOFTWARE\\DMA Design Ltd\\GTA2\\Control", name, dik);
    }
}

/* a key for keyboard line i (kb_act); the line that had it gets i's old one. The caller makes the game
 * read its controls again (sub_0044BF30). */
void gta2_bind_set_key(int i, uint8_t dik)
{
    if (stock())
        return;   /* STOCK stays as it is */
    if (kb_modern(1)) {   /* KEYBOARD CUSTOM: a key may drive several functions, as the controller's buttons */
        if (i < 0 || i >= KS_N || !dik || dik == 0x01)
            return;
        kbind_load();
        char key[24];
        int col = g_col, c2 = !col;
        if (g_kbind[c2][i] == dik) {   /* only the same function's other binding is cleared */
            g_kbind[c2][i] = 0;
            pkey(key, sizeof key, c2 ? "kbind2" : "kbind", kstore(i));
            wr_settings_set_int(key, 0);
        }
        g_kbind[col][i] = dik;
        pkey(key, sizeof key, col ? "kbind2" : "kbind", kstore(i));
        wr_settings_set_int(key, dik);
        if (!kb_custom())
            opt_set(OPT_KEY_SCHEME, KEY_SCHEME_CUSTOM);   /* the change takes effect at once */
        return;
    }
    if (i < 0 || i >= KB_N || g_col)
        return;
    int act = kb_act(i);
    uint8_t old = key_of(act);
    for (int j = 0; j < KB_N; j++)
        if (j != i && key_of(kb_act(j)) == dik)
            key_store(kb_act(j), old);
    key_store(act, dik);
    g_dik_time = 0;   /* the pad follows at once */
}

void gta2_bind_defaults(int keyboard)
{
    if (stock())
        return;   /* STOCK is the defaults already */
    if (kb_modern(keyboard)) {
        for (int col = 0; col < 2; col++)
            for (int i = 0; i < KS_N; i++) {
                char key[24];
                pkey(key, sizeof key, col ? "kbind2" : "kbind", kstore(i));
                g_kbind[col][i] = col ? kslot2_default(i) : k_kslot_default[i];
                wr_settings_set_int(key, g_kbind[col][i]);
            }
        g_kbind_loaded = 1;
        return;
    }
    if (keyboard) {
        const char *k = "HKEY_LOCAL_MACHINE\\SOFTWARE\\DMA Design Ltd\\GTA2\\Control";
        char name[8];
        for (int j = 0; j < ACT_N; j++) {
            snprintf(name, sizeof name, "%d", j);
            wr_reg_set_dword(k, name, k_default_dik[j]);
        }
        wr_settings_set_int(sprint_key(),KEY_SPRINT_DEFAULT);
        for (int a = ACT_CAMERA; a <= ACT_ZOOM_OUT; a++)
            key_store(a, 0);   /* the camera: on no key */
        g_dik_time = 0;
        return;
    }
    mbind_load();   /* CUSTOM's own: back to MODERN's layout */
    for (int col = 0; col < 2; col++)
        for (int i = 0; i < MS_N; i++) {
            char key[24];
            pkey(key, sizeof key, col ? "mbind2" : "mbind", i);
            g_mbind[col][i] = custom_def(col, i);
            wr_settings_set_int(key, g_mbind[col][i]);
        }
}

/* Y on one CUSTOM MAPPING line (v0.9.1): that function back to its default; a default of "none" just clears it,
 * otherwise as a binding (the function that had the default gets this one's old button / key) */
/* Square / X (pad) or Delete / Backspace (keyboard) on a CUSTOM MAPPING line (maintainer 2026-12-05): the function on
 * no button / key at all (both bindings). CLASSIC / MODERN switch to CUSTOM first, as a binding does. */
void gta2_bind_clear(int keyboard, int i)
{
    char key[24];
    if (stock())
        return;
    if (kb_modern(keyboard)) {
        if (i < 0 || i >= KS_N)
            return;
        kbind_load();
        for (int c = 0; c < 2; c++) {
            g_kbind[c][i] = 0;
            pkey(key, sizeof key, c ? "kbind2" : "kbind", kstore(i));
            wr_settings_set_int(key, 0);
        }
        if (!kb_custom())
            opt_set(OPT_KEY_SCHEME, KEY_SCHEME_CUSTOM);
        return;
    }
    if (keyboard) {   /* the game's own key lines (registry): only the one key */
        if (i < 0 || i >= KB_N)
            return;
        key_store(kb_act(i), 0);
        g_dik_time = 0;
        return;
    }
    if (i < 0 || i >= MS_N)
        return;
    if (!SCHEME_IS(SCHEME_CUSTOM))
        to_custom();
    mbind_load();
    for (int c = 0; c < 2; c++) {
        g_mbind[c][i] = -1;
        pkey(key, sizeof key, c ? "mbind2" : "mbind", i);
        wr_settings_set_int(key, -1);
    }
}

void gta2_bind_default_one(int keyboard, int i)
{
    char key[24];
    if (stock())
        return;
    int col = g_col;
    if (kb_modern(keyboard)) {
        if (i < 0 || i >= KS_N)
            return;
        uint8_t d = col ? kslot2_default(i) : k_kslot_default[i];
        if (d)
            gta2_bind_set_key(i, d);
        else {
            kbind_load();
            g_kbind[col][i] = 0;
            pkey(key, sizeof key, col ? "kbind2" : "kbind", kstore(i));
            wr_settings_set_int(key, 0);
        }
        return;
    }
    if (keyboard) {
        if (i < 0 || i >= KB_N || col)
            return;
        int act = kb_act(i);
        uint8_t d = act == BIND_SPRINT ? KEY_SPRINT_DEFAULT : is_cam_act(act) ? 0 : k_default_dik[act];
        if (d)
            gta2_bind_set_key(i, d);
        else
            key_store(act, 0);
        g_dik_time = 0;
        return;
    }
    if (i < 0 || i >= MS_N)
        return;
    int d = custom_def(col, i);
    if (d >= 0)
        gta2_bind_set_pad(i, d);
    else {
        mbind_load();
        g_mbind[col][i] = -1;
        pkey(key, sizeof key, col ? "mbind2" : "mbind", i);
        wr_settings_set_int(key, -1);
    }
}

int gta2_bind_profile(void) { return profile(); }

/* PROFILE p (0 STOCK first, then 1..3; maintainer 2026-11-27): the keyboard's live keys are kept for the
 * old profile (not for STOCK) and the new one's put in - STOCK and a new profile get the game's defaults.
 * The caller makes the game read its controls again (sub_0044BF30). */
void gta2_bind_profile_set(int p)
{
    if (p < 0 || p > N_PROFILES || p == profile())
        return;
    const char *k = "HKEY_LOCAL_MACHINE\\SOFTWARE\\DMA Design Ltd\\GTA2\\Control";
    char name[8], key[24];
    if (!stock())
        for (int i = 0; i < ACT_N; i++) {   /* keep the old profile's keys */
            snprintf(key, sizeof key, "p%d_key_%d", g_profile, i);
            wr_settings_set_int(key, key_of(i));
        }
    g_profile = p;
    wr_settings_set_int("bind_profile", p);
    for (int i = 0; i < ACT_N; i++) {
        snprintf(name, sizeof name, "%d", i);
        snprintf(key, sizeof key, "p%d_key_%d", p, i);
        int v = p == 0 ? k_default_dik[i] : wr_settings_get_int(key, k_default_dik[i]);
        wr_reg_set_dword(k, name, (uint32_t)(v > 0 && v < 256 ? v : k_default_dik[i]));
    }
    g_mbind_loaded = 0;
    g_kbind_loaded = 0;
    g_dik_time = 0;
    wr_log("controls: profile %s", p ? (p == 1 ? "1" : p == 2 ? "2" : "3") : "STOCK");
}

/* ---- the combinations in play (see COMBO_BASE). At most once per millisecond, from map, the DIK hook and the
 * buttons read directly (SPRINT, CAMERA, PAN, PUNCH). */
#define TAP_MS 100   /* a tap holds the modifier's own function this long (the game reads its keys every frame) */
/* maintainer 2026-11-28: a modifier held alone this long acts as itself (ATTACK fires, gas gives gas) while it stays
 * held - a combination with it counts again after its release */
#define HOLD_MS 200
static uint64_t g_cb_held, g_cb_mods, g_cb_base, g_cb_used, g_cb_prev, g_cb_hold;
static uint32_t g_cb_t0[64];   /* when each control was pressed */
static int g_tap_ctl = -1;
static uint32_t g_tap_until;

static int in_play(void)
{
    return !gta2_pause_open() && !(g_gta2_frontend_ms && wr_time_ms() - g_gta2_frontend_ms < 250);
}

/* binding k of the current scheme in this situation: its value (-1 none) and game action; 0 = no such k */
static int scheme_bind(int k, int driving, int *v, int *act)
{
    if (SCHEME_SLOTS()) {
        if (k >= 2 * MS_N)
            return 0;
        int i = k % MS_N;
        *v = (k_mslot[i].ctx & (driving ? CTX_CAR : CTX_FOOT)) ? mbc(k / MS_N, i) : -1;
        *act = mslot_act(i);
        return 1;
    }
    return 0;   /* CLASSIC: fixed, no combinations */
}

static void combo_tick(void)
{
    static uint32_t last;
    static int init;
    uint32_t now = wr_time_ms();
    if (init && now == last)
        return;
    init = 1;
    last = now;
    uint64_t held = wr_pad_controls();
    uint64_t pressed = held & ~g_cb_prev;
    for (int c = 0; pressed >> c; c++)
        if (pressed >> c & 1)
            g_cb_t0[c] = now;
    int driving = gta2_player_driving();
    g_cb_mods = g_cb_base = 0;
    int v, act;
    for (int k = 0; scheme_bind(k, driving, &v, &act); k++) {
        if (v < COMBO_BASE)
            continue;
        int m = combo_mod(v), b = combo_btn(v);
        g_cb_mods |= 1ull << m;
        if ((held >> m & 1) && (held >> b & 1) && !(g_cb_hold >> m & 1)) {
            g_cb_base |= 1ull << b;
            g_cb_used |= 1ull << m;
        }
    }
    /* held alone long enough: the modifier is itself until released */
    uint64_t wait = held & g_cb_mods & ~g_cb_used & ~g_cb_hold;
    for (int c = 0; wait >> c; c++)
        if ((wait >> c & 1) && now - g_cb_t0[c] >= HOLD_MS)
            g_cb_hold |= 1ull << c;
    uint64_t released = g_cb_prev & ~held & g_cb_mods & ~g_cb_used & ~g_cb_hold;
    if (released && in_play()) {   /* a modifier tapped alone: its own function, briefly */
        int c = 0;
        while (!(released >> c & 1))
            c++;
        g_tap_ctl = c;
        g_tap_until = now + TAP_MS;
    }
    g_cb_used &= held;
    g_cb_hold &= held;
    g_cb_prev = held;
    g_cb_held = held;
    if (g_tap_ctl >= 0 && (int32_t)(now - g_tap_until) >= 0)
        g_tap_ctl = -1;
}

/* control c's part in a combination: the combination's action when c is its BTN and MOD is held, -1 when c is a
 * modifier (its own function waits for a tap), -2 none */
static int combo_act(int c, int driving)
{
    combo_tick();
    int v, act;
    if (g_cb_base >> c & 1)
        for (int k = 0; scheme_bind(k, driving, &v, &act); k++)
            if (v >= COMBO_BASE && combo_btn(v) == c && (g_cb_held >> combo_mod(v) & 1))
                return act;
    return (g_cb_mods >> c & 1) && !(g_cb_hold >> c & 1) ? -1 : -2;   /* held long: itself */
}

/* a binding value held now: a combination - both held; one control - held and not taken by a combination, or a
 * modifier's tap */
static int bind_down(int v)
{
    if (v < 0)
        return 0;
    if (v == CTL_RS_ANY)
        return bind_down(WR_PAD_RIGHT_STICK_UP) || bind_down(WR_PAD_RIGHT_STICK_DOWN) ||
               bind_down(WR_PAD_RIGHT_STICK_LEFT) || bind_down(WR_PAD_RIGHT_STICK_RIGHT);
    combo_tick();
    if (v >= COMBO_BASE)
        return (g_cb_held >> combo_mod(v) & 1) && (g_cb_held >> combo_btn(v) & 1);
    if (v == g_tap_ctl)
        return 1;
    return (g_cb_held >> v & 1) && (!(g_cb_mods >> v & 1) || (g_cb_hold >> v & 1)) && !(g_cb_base >> v & 1);
}

static uint8_t act_dik(int a);

/* the modifier's tap as the game's key (the DIK hook, after the keyboard scheme's own) */
static void combo_tap_keys(uint8_t st[256])
{
    combo_tick();
    if (g_tap_ctl < 0 || !in_play())
        return;
    int driving = gta2_player_driving();
    int a = SCHEME_SLOTS() ? modern_act(g_tap_ctl, driving) : -1;
    uint8_t dik = a >= 0 ? act_dik(a) : 0;
    if (dik)
        st[dik] = 0x80;
}

static uint8_t map(int control)
{
    if (gta2_pause_open())   /* the pause menu: START closes it again (it opened it) */
        return control == WR_PAD_START ? 0x01 : map_menu(control);
    if (gta2_quit_prompt_open())   /* the network game's quit prompt: A quits (Return), B / START play on (Escape) */
        return control == WR_PAD_SOUTH ? 0x1C : control == WR_PAD_EAST || control == WR_PAD_START ? 0x01 : 0;
    if (g_gta2_frontend_ms && wr_time_ms() - g_gta2_frontend_ms < 250)
        return map_menu(control);
    int driving = gta2_player_driving();
    /* combinations first: BTN with MOD held is the combination's function, a modifier alone waits for its tap */
    int a = combo_act(control, driving);
    /* MODERN: the player's own functions (modern_act); the camera buttons: gta2_camera_keys */
    if (a == -2)
        a = extra_act(control, driving);   /* analogue pedals, CAMERA PAN, TURRET AIM: every scheme */
    if (a == -2)
        a = SCHEME_SLOTS() ? modern_act(control, driving) : pad_action(control);
    return a < 0 ? 0 : act_dik(a);
}

/* the game's key for action a (0 = none: the camera and SPRINT read their buttons themselves) */
static uint8_t act_dik(int a)
{
    if (a < 0 || is_cam_act(a) || a == ACT_WHEEL || a == ACT_IZOOM || a == ACT_RWHEEL)
        return 0;
    if (a == ACT_ESCAPE)
        return 0x01;
    if (a == ACT_SPRINT)
        return 0;   /* read by the sprint itself (gta2_sprint_pressed) */
    if (a == ACT_PUNCH)
        a = ACT_ATTACK;   /* the game only knows "attack"; gta2_punch_swap makes it a punch (gta2_state.c) */
    if (a == ACT_RADIO_NEXT || a == ACT_RADIO_PREV)
        return a == ACT_RADIO_NEXT ? 0x3C : 0x3B;   /* F2 / F1 */
    uint32_t now = wr_time_ms();
    if (!g_dik_time || now - g_dik_time > 1000) {   /* follow the game's settings */
        g_dik_time = now;
        for (int i = 0; i < ACT_N; i++) {
            char name[8];
            uint32_t v;
            snprintf(name, sizeof name, "%d", i);
            g_dik[i] = wr_reg_get_dword("HKEY_LOCAL_MACHINE\\SOFTWARE\\DMA Design Ltd\\GTA2\\Control", name, &v) && v < 256
                           ? (uint8_t)v : k_default_dik[i];
        }
    }
    return g_dik[a];
}

void gta2_input_register(void) { wr_pad_set_map(map); }

/* the pad button of a camera function under the current CONTROLLER scheme, -1 none */
static int cam_slot(int act, int driving)   /* the camera function of this situation (CAMERA: on foot / in a car) */
{
    int ctx = driving ? CTX_CAR : CTX_FOOT;
    for (int i = 0; i < MS_N; i++)
        if (k_mslot[i].act == act && (k_mslot[i].ctx & ctx))
            return i;
    return -1;
}
static int cam_pad_button(int act)
{
    if (SCHEME_SLOTS())
        return mb(cam_slot(act, gta2_player_driving()));
    return -1;
}

/* The camera buttons (maintainer 2026-11-27): CAMERA and ZOOM OUT one CAMERA DISTANCE step out, ZOOM IN one
 * in, each going round at the end, so one button alone reaches every step. Nothing is on them by default
 * except MODERN's LT (CAMERA). Once per frame from the HUD. */
/* INSTANT ZOOM (maintainer 2026-12-05): its button of this situation (CUSTOM MAPPING / KEYBOARD CUSTOM, no
 * default) switches the camera to INSTANT ZOOM's factor and back; the game's own glide takes it there */
static int g_izoom;
int gta2_izoom_on(void) { return g_izoom; }
static void izoom_key(void)
{
    static int was = 1;
    if (gta2_pause_open()) {
        was = 1;
        return;
    }
    uint8_t kb[256];
    wr_keys_keyboard_dik(kb);
    int s = gta2_player_driving() ? MC_IZOOM : MF_IZOOM;
    int down = (SCHEME_SLOTS() && slot_down(s)) || (kb_custom() && kdown(kb, s));
    if (down && !was) {
        g_izoom = !g_izoom;
        wr_log("zoom to factor: %s", g_izoom ? "on" : "off");
    }
    was = down;
}

void gta2_camera_keys(void)
{
    izoom_key();
    static int was[3];
    if (gta2_pause_open() || !opt_get(OPT_MANUAL_CAMERA)) {   /* MANUAL CAMERA off: the buttons do nothing */
        was[0] = was[1] = was[2] = 1;   /* a press held over the menu does not count when it closes */
        return;
    }
    uint8_t kb[256];
    wr_keys_keyboard_dik(kb);
    int id = gta2_player_driving() ? OPT_CAMERA_DISTANCE_CAR : OPT_CAMERA_DISTANCE;   /* issues #17, #18: apart */
    int c = opt_get(id), n = opt_count(id);
    for (int k = 0; k < 3; k++) {
        int act = ACT_CAMERA + k, cs = cam_slot(act, gta2_player_driving());
        uint8_t key = key_of(act);
        int down = (key && (kb[key] & 0x80)) || (SCHEME_SLOTS() && slot_down(cs)) ||
                   (kb_custom() && kdown(kb, cs));   /* KEYBOARD CUSTOM */
        if (down && !was[k]) {
            c = act == ACT_ZOOM_IN ? (c + n - 1) % n : (c + 1) % n;
            /* issue #29: with INSTANT ZOOM on the camera shows only its factor, so these buttons stepped an unseen
             * distance and seemed dead until a restart - a camera button ends INSTANT ZOOM first */
            if (g_izoom) {
                g_izoom = 0;
                wr_log("zoom to factor: off (camera button)");
            }
        }
        was[k] = down;
    }
    if (c != opt_get(id))
        opt_set(id, c);
}

/* OPEN MAP pressed (once per press; maintainer 2026-12-03): its button under CUSTOM, its key under KEYBOARD CUSTOM.
 * Called every tick of the pause menu's step, open or not, so a press held over the menu is not counted twice. */
int gta2_map_key_pressed(void)
{
    static int was = 1;
    uint8_t kb[256];
    wr_keys_keyboard_dik(kb);
    uint8_t key = key_of(ACT_MAP);
    int down = (key && (kb[key] & 0x80)) || (SCHEME_SLOTS() && slot_down(MK_MAP)) || (kb_custom() && kdown(kb, MK_MAP));
    int edge = down && !was;
    was = down;
    return edge;
}

/* SPRINT held (GAMEPLAY SPRINT on): MODERN A, CLASSIC L3, CUSTOM its binding;
 * on the keyboard its key (Left Shift by default). */
int gta2_sprint_pressed(void)
{
    if (!opt_get(OPT_SPRINT))
        return 0;
    uint8_t kb[256];
    wr_keys_keyboard_dik(kb);
    if (kb_custom() ? kdown(kb, MF_SPRINT) : (kb[key_of(BIND_SPRINT)] & 0x80) != 0)
        return 1;   /* KEYBOARD CUSTOM: its SPRINT key; else the keyboard's sprint key (Left Shift) */
    return SCHEME_SLOTS() ? slot_down(MF_SPRINT) : bind_down(WR_PAD_LSTICK);
}

/* CAMERA PAN (ENHANCEMENTS; PR #7, its own switch since 2026-11-28): while the SPECIAL 2 button of this situation is held
 * (MODERN: Select by default, CUSTOM: its binding, CLASSIC: L2) the right stick is the four directions of the game's
 * Special 2 look-around, and its aim (on foot) / fire (in a car) is off. Single player only. */
int gta2_pan_held(void)
{
    if (!opt_get(OPT_CAMERA_PAN) || wr_rd32(0x00673E2Cu) || gta2_pause_open())
        return 0;
    if (SCHEME_SLOTS())
        return slot_down(gta2_player_driving() ? MC_SP2 : MF_SP2);
    return bind_down(WR_PAD_LT);    /* CLASSIC: special 2 on L2 */
}

/* PUNCH held (ENHANCEMENTS > PUNCH, on foot, single player): MODERN's PUNCH button (X by default, CUSTOM MAPPING moves
 * it) or KEYBOARD CUSTOM's PUNCH key. The same press is the game's ATTACK (map / kmod_hook); gta2_state.c puts the
 * weapon away meanwhile. */
int gta2_punch_pressed(void)
{
    if (!opt_get(OPT_PUNCH) || wr_rd32(0x00673E2Cu) || gta2_pause_open() || gta2_player_driving())
        return 0;
    if (SCHEME_SLOTS()) {
        if (slot_down(MF_PUNCH))
            return 1;
    }
    if (kb_custom()) {
        uint8_t kb[256];
        wr_keys_keyboard_dik(kb);
        if (kdown(kb, MF_PUNCH))
            return 1;
    }
    return 0;
}

/* v0.9.1 (maintainer 2026-11-28: "for both sticks, just in case"): the sticks' directions in a car under the current
 * scheme. CLASSIC: the left stick is the d-pad (up gas, down brake, left / right steer); CUSTOM: the left stick acts as
 * the d-pad, so a function on the d-pad is on the left stick too, and R-STICK directions are the right stick's;
 * MODERN: the left stick's left / right always steer, GAS / BRAKE where they are put (STICK or R-STICK UP / DOWN).
 * Returns 0 none, 1 the left stick, 2 the right one. */
static int stick_of(int v, int dpad, int lstick, int rstick)
{
    return v == dpad || v == lstick ? 1 : v == rstick ? 2 : 0;
}
int gta2_steer_stick(void) { return 1; }

/* ---- WALK / STEER by direction (CUSTOM, 2026-12-03) -------------------------------------------------------------
 * How far binding v is pushed, 0..1: a stick direction by its axis, R-STICK by the stick's push, else held = 1. */
static float ctl_amount(int v)
{
    if (v < 0)
        return 0;
    float x, y;
    if (v < COMBO_BASE && (is_lstick(v) || is_rstick(v) || v == CTL_RS_ANY)) {
        if (is_lstick(v))
            wr_pad_stick(&x, &y);
        else
            gta2_rstick(&x, &y);
        if (v == CTL_RS_ANY)
            return sqrtf(x * x + y * y) > 1 ? 1 : sqrtf(x * x + y * y);
        float a = v == WR_PAD_LEFT_STICK_LEFT || v == WR_PAD_RIGHT_STICK_LEFT ? -x
                : v == WR_PAD_LEFT_STICK_RIGHT || v == WR_PAD_RIGHT_STICK_RIGHT ? x
                : v == WR_PAD_LEFT_STICK_UP || v == WR_PAD_RIGHT_STICK_UP ? -y : y;
        return a > 0 ? (a > 1 ? 1 : a) : 0;
    }
    return bind_down(v) ? 1.0f : 0.0f;
}
static float slot_amount(int i)
{
    float a = ctl_amount(mb(i)), b = ctl_amount(mb2(i));
    return a > b ? a : b;
}

/* CUSTOM's walking direction (-1..1 each, y down) from WALK UP / DOWN / LEFT / RIGHT; 0 = not CUSTOM (the scheme's
 * own: the left stick, the d-pad) */
int gta2_walk_vector(float *x, float *y)
{
    if (!SCHEME_IS(SCHEME_CUSTOM))
        return 0;
    *x = slot_amount(MF_WALK_RIGHT) - slot_amount(MF_WALK_LEFT);
    *y = slot_amount(MF_WALK_DOWN) - slot_amount(MF_WALK_UP);
    return 1;
}

/* the stick that aims on foot: the right one, or the left one when CUSTOM walks with the right stick */
void gta2_aim_stick(float *x, float *y)
{
    int right_walks = 0;
    if (SCHEME_IS(SCHEME_CUSTOM))
        for (int i = MF_WALK_UP; i <= MF_WALK_RIGHT; i++)
            if (is_rstick(combo_btn(mb(i))) || is_rstick(combo_btn(mb2(i))))
                right_walks = 1;
    if (right_walks)
        wr_pad_stick(x, y);
    else
        gta2_rstick(x, y);
}

/* the analogue steering, -1 (left) .. 1: CUSTOM from STEER LEFT / RIGHT, else the left stick */
float gta2_steer_axis(void)
{
    if (SCHEME_IS(SCHEME_CUSTOM))
        return slot_amount(MC_STEER_RIGHT) - slot_amount(MC_STEER_LEFT);
    float x, y;
    wr_pad_stick(&x, &y);
    return x;
}   /* every scheme steers on the left stick (CUSTOM's own list: issue #12) */
static int pedal_stick(int up)
{
    if (SCHEME_SLOTS()) {
        int v = mb(up ? MC_GAS : MC_BRAKE);
        return up ? stick_of(v, -2, WR_PAD_LEFT_STICK_UP, WR_PAD_RIGHT_STICK_UP)
                  : stick_of(v, -2, WR_PAD_LEFT_STICK_DOWN, WR_PAD_RIGHT_STICK_DOWN);
    }
    return 1;
}

/* where the gas / brake is analogue now: ANALOGUE TRIGGERS + on R2 / L2, or ANALOGUE STEERING + on a stick */
static int pedal_analogue(int gas)
{
    if (opt_get(OPT_ANALOGUE_TRIGGERS) && (gas ? gta2_gas_on_rt() : gta2_brake_on_lt()))
        return GTA2_PEDAL_TRIGGER;
    if (!opt_get(OPT_ANALOGUE_STEERING))
        return GTA2_PEDAL_NONE;
    int s = pedal_stick(gas);
    return s == 1 ? GTA2_PEDAL_LSTICK : s == 2 ? GTA2_PEDAL_RSTICK : GTA2_PEDAL_NONE;
}
int gta2_gas_analogue(void) { return pedal_analogue(1); }
int gta2_brake_analogue(void) { return pedal_analogue(0); }

/* analogue pedals (PR #7): gas mapped to R2 / brake to L2 in the current scheme */
int gta2_gas_on_rt(void)
{
    return SCHEME_SLOTS() && mb(MC_GAS) == WR_PAD_RT;
}

int gta2_brake_on_lt(void)
{
    return SCHEME_SLOTS() && mb(MC_BRAKE) == WR_PAD_LT;
}

/* ---- KEYBOARD schemes (maintainer 2026-11-26) -----------------------------------------------
 *   (maintainer 2026-11-26: MODERN = keyboard only, the old MODERN is KEYBOARD + MOUSE)
 *   CLASSIC  the game's own keys (Control\0..11, CUSTOM MAPPING keyboard)
 *   MODERN   the keyboard as a controller (option-c's layout, runtime wr_pad):
 *            WASD stick, arrows d-pad, Enter START, Backspace BACK, I/J/K/L = Y/X/A/B,
 *            U/O = LB/RB, Z/P = LT/RT - the CONTROLLER scheme then applies
 *   KEYBOARD + MOUSE:
 *            on foot  WASD walk that way, the ped faces the mouse pointer
 *            in a car W gas, S brake, A / D steer, arrows left / right radio
 *            left button attack, right button or Space jump / handbrake, E enter / exit,
 *            Q / R or the wheel previous / next weapon, F / G / C special 1 / 2 / 3,
 *            Shift sprint, Esc the menu */

static int kbm_active(void)
{
    return opt_get(OPT_KEY_SCHEME) == 2 && !gta2_pause_open() &&
           !(g_gta2_frontend_ms && wr_time_ms() - g_gta2_frontend_ms < 250);
}

static int key_down(const bool *k, int n, int sc) { return sc < n && k[sc]; }

static void kbm_hook(uint8_t st[256])
{
    if (!kbm_active())
        return;
    int n = 0;
    const bool *k = SDL_WasInit(SDL_INIT_VIDEO) ? SDL_GetKeyboardState(&n) : NULL;
    if (!k)
        return;
    float mx, my;
    SDL_MouseButtonFlags mb = SDL_GetMouseState(&mx, &my);
    int driving = gta2_player_driving();
    /* the raw letters of this layout are not the game's keys */
    static const uint8_t taken[] = { 0x11, 0x1E, 0x1F, 0x20, 0x12, 0x10, 0x13, 0x21, 0x22, 0x2E, 0x39 };
    uint8_t kb[256];
    wr_keys_keyboard_dik(kb);   /* issue #17: only what the keyboard holds is taken out - the controller's keys stay */
    for (size_t i = 0; i < sizeof taken; i++)
        if (kb[taken[i]] & 0x80)
            st[taken[i]] = 0;
    if (driving) {
        st[0xCB] = st[0xCD] = 0;   /* arrows left / right: the radio */
        if (key_down(k, n, SDL_SCANCODE_W)) st[key_of(ACT_UP)] = 0x80;
        if (key_down(k, n, SDL_SCANCODE_S)) st[key_of(ACT_DOWN)] = 0x80;
        if (key_down(k, n, SDL_SCANCODE_A)) st[key_of(ACT_LEFT)] = 0x80;
        if (key_down(k, n, SDL_SCANCODE_D)) st[key_of(ACT_RIGHT)] = 0x80;
        if (key_down(k, n, SDL_SCANCODE_LEFT)) st[0x3B] = 0x80;    /* F1 */
        if (key_down(k, n, SDL_SCANCODE_RIGHT)) st[0x3C] = 0x80;   /* F2 */
    }
    if (mb & SDL_BUTTON_LMASK) st[key_of(ACT_ATTACK)] = 0x80;
    if ((mb & SDL_BUTTON_RMASK) || key_down(k, n, SDL_SCANCODE_SPACE)) st[key_of(ACT_JUMP)] = 0x80;
    if (key_down(k, n, SDL_SCANCODE_E)) st[key_of(ACT_ENTER)] = 0x80;
    if (key_down(k, n, SDL_SCANCODE_Q)) st[key_of(ACT_PREV)] = 0x80;
    if (key_down(k, n, SDL_SCANCODE_R)) st[key_of(ACT_NEXT)] = 0x80;
    if (key_down(k, n, SDL_SCANCODE_F)) st[key_of(ACT_SPECIAL)] = 0x80;
    if (key_down(k, n, SDL_SCANCODE_G)) st[key_of(ACT_SPECIAL2)] = 0x80;
    if (key_down(k, n, SDL_SCANCODE_C)) st[key_of(ACT_STATUS)] = 0x80;
    /* the wheel: one weapon step per notch, held for a few polls so the game sees it */
    static int pulse_prev, pulse_next;
    if (g_wr_mouse_wheel > 0) { pulse_next = 4; g_wr_mouse_wheel = 0; }
    if (g_wr_mouse_wheel < 0) { pulse_prev = 4; g_wr_mouse_wheel = 0; }
    if (pulse_next > 0) { if (pulse_next-- > 1) st[key_of(ACT_NEXT)] = 0x80; }
    if (pulse_prev > 0) { if (pulse_prev-- > 1) st[key_of(ACT_PREV)] = 0x80; }
}

/* KEYBOARD CUSTOM in play (not in the frontend or the pause menu: their own keys) */
static int kmod_active(void)
{
    return kb_custom() && !gta2_pause_open() && !gta2_quit_prompt_open() &&   /* the quit prompt: Return / Escape */
           !(g_gta2_frontend_ms && wr_time_ms() - g_gta2_frontend_ms < 250);
}

/* KEYBOARD MODERN: the player's keys -> the game's own keys for this situation. The game's twelve action keys
 * and every bound key are taken out first (only this mapping drives); Escape stays the pause. On foot MOVE is the
 * walking direction (gta2_kbm_sticks -> the MODERN on-foot step), in a car LEFT / RIGHT steer. SPRINT and the
 * camera read their keys themselves (gta2_sprint_pressed, gta2_camera_keys). */
static void kmod_hook(uint8_t st[256])
{
    if (!kmod_active())
        return;
    /* issue #17: the state holds the controller's keys too (wr_pad_dik, before this hook): only the keys the keyboard
     * itself holds are taken out and read as KEYBOARD CUSTOM's - before, every game key was cleared, so the
     * controller lost its buttons as soon as a key had been mapped (which switches to KEYBOARD CUSTOM) */
    uint8_t raw[256];
    wr_keys_keyboard_dik(raw);
    kbind_load();
    for (int a = 0; a < ACT_N; a++)
        if (raw[key_of(a)] & 0x80)
            st[key_of(a)] = 0;
    for (int col = 0; col < 2; col++)
        for (int i = 0; i < KS_N; i++)
            if (g_kbind[col][i] && (raw[g_kbind[col][i]] & 0x80))
                st[g_kbind[col][i]] = 0;
    int driving = gta2_player_driving(), ctx = driving ? CTX_CAR : CTX_FOOT;
    for (int i = 0; i < KS_N; i++) {
        if (!(kslot_ctx(i) & ctx) || !kdown(raw, i))
            continue;
        int a;
        switch (i) {
        case KM_UP: case KM_DOWN: case KM_LEFT: case KM_RIGHT:
            a = -1;   /* on foot: the walking direction (gta2_kbm_sticks); a car steers with STEER LEFT / RIGHT */
            break;
        case KM_RADIO_NEXT: a = ACT_RADIO_NEXT; break;
        case KM_RADIO_PREV: a = ACT_RADIO_PREV; break;
        case KM_MENU: a = ACT_ESCAPE; break;
        default:
            if (is_walk_slot(i))
                continue;   /* the keyboard walks with KM_UP .. KM_RIGHT */
            a = k_mslot[i].act;
            if (a == ACT_SPRINT)
                a = opt_get(OPT_SPRINT) ? -1 : ACT_JUMP;   /* SPRINT off: a jump (as the pad) */
            if (a == ACT_PUNCH)   /* PUNCH: the game's attack; the weapon is put away meanwhile (gta2_punch_pressed) */
                a = opt_get(OPT_PUNCH) ? ACT_ATTACK : -1;
            break;
        }
        if (a < 0 || is_cam_act(a))
            continue;
        if (a == ACT_ESCAPE)
            st[0x01] = 0x80;
        else if (a == ACT_RADIO_NEXT || a == ACT_RADIO_PREV)
            st[a == ACT_RADIO_NEXT ? 0x3C : 0x3B] = 0x80;   /* F2 / F1 */
        else if (a < ACT_N)
            st[key_of(a)] = 0x80;
    }
}

static wr_dik_hook_fn g_key_hook;   /* the keyboard scheme's own (KEYBOARD + MOUSE, KEYBOARD CUSTOM) */
extern void gta2_typed_keys(uint8_t st[256]);   /* gta2_manual.c: on-screen keyboard keys (Android) */
/* KEYBOARD MODERN (the keyboard as a controller) in a car: W / S are the stick's up / down there, which a car does not
 * use - so W gas, S brake / reverse, Space handbrake, as every keyboard driving game (maintainer 2026-12-05: gas on P
 * and brake on Z were no keyboard layout). The controller buttons for them keep working. */
static void kbpad_car_hook(uint8_t st[256])
{
    if (!gta2_player_driving() || gta2_pause_open() || !SDL_WasInit(SDL_INIT_VIDEO))
        return;
    int n = 0;
    const bool *k = SDL_GetKeyboardState(&n);
    if (key_down(k, n, SDL_SCANCODE_W)) st[key_of(ACT_UP)] = 0x80;
    if (key_down(k, n, SDL_SCANCODE_S)) st[key_of(ACT_DOWN)] = 0x80;
    if (key_down(k, n, SDL_SCANCODE_SPACE)) st[key_of(ACT_JUMP)] = 0x80;
    /* A / D steer too, whatever the controller mapping put on the stick (a CUSTOM mapping may steer by the d-pad
     * only: maintainer 2026-12-05, W drove but A / D did not steer) */
    if (key_down(k, n, SDL_SCANCODE_A)) st[key_of(ACT_LEFT)] = 0x80;
    if (key_down(k, n, SDL_SCANCODE_D)) st[key_of(ACT_RIGHT)] = 0x80;
}

static void dik_hook(uint8_t st[256])
{
    if (g_key_hook)
        g_key_hook(st);
    else if (opt_get(OPT_KEY_SCHEME) == 1)
        kbpad_car_hook(st);
    combo_tap_keys(st);   /* + a controller modifier's tap */
    /* CAMERA PAN: while its SPECIAL 2 button is held the game must see SPECIAL 2 too - the game's look-around
     * (sub_004A4CF0, before the ped / car control sub_004A76D0) then takes the stick's four directions and clears
     * them. Without it (the button also on another function of the situation, e.g. CUSTOM NEXT WEAPON + SPECIAL 2
     * on L1 in a car, where the other function wins) the directions reached the car: up = gas (maintainer
     * 2026-12-05). */
    if (gta2_pan_held()) {
        uint8_t k = key_of(ACT_SPECIAL2);
        if (k)
            st[k] = 0x80;
    }
    gta2_wheel_keys(st, key_of(ACT_NEXT), key_of(ACT_PREV), key_of(ACT_ATTACK));
    gta2_radio_keys(st, key_of(ACT_ATTACK));   /* RADIO: F2 held back while its button is down */
    gta2_typed_keys(st);
}

/* WEAPON WHEEL (gta2_wheel.c): its controller button of this situation held (MODERN / MODERN 2 / CUSTOM), and
 * whether PREVIOUS WEAPON is on the same button (LB by default: a tap is the previous weapon, a hold the wheel) */
int gta2_wheel_button(int *shared)
{
    int drv = gta2_player_driving(), s = drv ? MC_WHEEL : MF_WHEEL, pv = drv ? MC_PREV : MF_PREV;
    *shared = 0;
    if (!SCHEME_SLOTS())
        return 0;
    int b1 = mb(s), b2 = mb2(s);
    *shared = (b1 >= 0 && (b1 == mb(pv) || b1 == mb2(pv))) || (b2 >= 0 && (b2 == mb(pv) || b2 == mb2(pv)));
    return slot_down(s);
}

/* its key held: KEYBOARD CUSTOM's, T in the other keyboard schemes (free there) */
int gta2_wheel_key_held(void)
{
    uint8_t kb[256];
    wr_keys_keyboard_dik(kb);
    if (kb_custom())
        return kdown(kb, gta2_player_driving() ? MC_WHEEL : MF_WHEEL);
    return (kb[0x14] & 0x80) != 0;
}

/* NEXT / PREVIOUS WEAPON held, read every frame while the wheel is up (they page through its category): the
 * controller's slots (MODERN / MODERN 2 / CUSTOM), the keyboard's keys (KEYBOARD CUSTOM's slots, else the game's) */
void gta2_wheel_step_keys(int *next, int *prev)
{
    int drv = gta2_player_driving();
    *next = *prev = 0;
    if (SCHEME_SLOTS()) {
        *next = slot_down(drv ? MC_NEXT : MF_NEXT);
        *prev = slot_down(drv ? MC_PREV : MF_PREV);
    }
    uint8_t kb[256];
    wr_keys_keyboard_dik(kb);
    if (kb_custom()) {
        *next |= kdown(kb, drv ? MC_NEXT : MF_NEXT);
        *prev |= kdown(kb, drv ? MC_PREV : MF_PREV);
    } else {
        uint8_t kn = key_of(ACT_NEXT), kp = key_of(ACT_PREV);
        *next |= kn && (kb[kn] & 0x80);
        *prev |= kp && (kb[kp] & 0x80);
    }
}

/* the right stick for the game's own uses (aim, fire, CAMERA PAN, turret): still while the wheel takes it */
/* RADIO (gta2_radio.c): RADIO NEXT's button of the car held (controller: MODERN / MODERN 2 / CUSTOM), or its key
 * (KEYBOARD CUSTOM's, F2 else) */
int gta2_radio_button(int *shared)
{
    *shared = 1;
    if (SCHEME_SLOTS() && slot_down(MC_RWHEEL)) {   /* RADIO WHEEL's own row (CUSTOM MAPPING, 2026-12-05) */
        int b1 = mb(MC_RWHEEL), b2 = mb2(MC_RWHEEL), n1 = mb(MC_RADIO_NEXT), n2 = mb2(MC_RADIO_NEXT);
        *shared = (b1 >= 0 && (b1 == n1 || b1 == n2)) || (b2 >= 0 && (b2 == n1 || b2 == n2));
        return 1;
    }
    uint8_t kb[256];
    wr_keys_keyboard_dik(kb);
    if (kb_custom()) {
        kbind_load();
        uint8_t w1 = g_kbind[0][MC_RWHEEL], w2 = g_kbind[1][MC_RWHEEL];
        uint8_t n1 = g_kbind[0][KM_RADIO_NEXT], n2 = g_kbind[1][KM_RADIO_NEXT];
        *shared = (w1 && (w1 == n1 || w1 == n2)) || (w2 && (w2 == n1 || w2 == n2));
        return kdown(kb, MC_RWHEEL);
    }
    return (kb[0x3C] & 0x80) != 0;
}

int gta2_rstick(float *x, float *y)
{
    int r = wr_pad_stick_right(x, y);
    if (gta2_wheel_open() || gta2_radio_open()) {
        *x = *y = 0;
        return 0;
    }
    return r;
}

void gta2_keys_apply(void)
{
    int sc = opt_get(OPT_KEY_SCHEME);
    wr_pad_keyboard_as_pad(sc == 1);   /* MODERN: the keyboard as a fixed controller (preset, unchanged) */
    wr_pad_keyboard_enter_free(1);     /* but Enter is no START (maintainer 2026-12-05): Esc pauses, Enter confirms */
    g_key_hook = sc == 2 ? kbm_hook : sc == KEY_SCHEME_CUSTOM ? kmod_hook : NULL;
    g_wr_dik_hook = dik_hook;
}

/* MODERN keyboard on foot: WASD as the left stick, the mouse pointer (from
 * the game picture's centre) as the right one; 0 = not this scheme */
int gta2_kbm_sticks(float *lx, float *ly, float *rx, float *ry)
{
    *lx = *ly = *rx = *ry = 0;
    if (kmod_active()) {   /* KEYBOARD CUSTOM: MOVE as the left stick (walk where it points), no aiming stick */
        uint8_t kb[256];
        wr_keys_keyboard_dik(kb);
        *lx = (float)(kdown(kb, KM_RIGHT) - kdown(kb, KM_LEFT));
        *ly = (float)(kdown(kb, KM_DOWN) - kdown(kb, KM_UP));
        return 1;
    }
    if (!kbm_active())
        return 0;
    int n = 0;
    const bool *k = SDL_WasInit(SDL_INIT_VIDEO) ? SDL_GetKeyboardState(&n) : NULL;
    if (k) {
        *lx = (float)(key_down(k, n, SDL_SCANCODE_D) - key_down(k, n, SDL_SCANCODE_A));
        *ly = (float)(key_down(k, n, SDL_SCANCODE_S) - key_down(k, n, SDL_SCANCODE_W));
    }
    float mx, my;
    SDL_GetMouseState(&mx, &my);
    float cx, cy;
    if (gta2_game_centre(&cx, &cy)) {
        float dx = mx - cx, dy = my - cy, d = sqrtf(dx * dx + dy * dy);
        if (d > 12.0f) {   /* a pointer on the ped: keep the heading */
            *rx = dx / d;
            *ry = dy / d;
        }
    }
    return 1;
}

/* ---- CONTROL OVERVIEW: every function with its controller button and its key for
 * the schemes in use, on foot and in a car (maintainer 2026-11-26). Controller
 * tokens are wr_pad_control_name's; the PAD keyboard shows the key behind them. */
typedef struct ov_row {
    const char *label;
    const char *classic, *modern;   /* controller, " / " between alternatives */
    int act;                        /* CLASSIC keyboard + CUSTOM controller: ACT_* / bind index, -1 none */
    const char *kbm;                /* MODERN keyboard */
    int ms;                         /* MODERN: its function + 1 (the controller shows that binding), 0 none */
} ov_row;

static const ov_row k_ov[] = {
    { "ON FOOT", NULL, NULL, -1, NULL },
    { "WALK", "STICK / D-PAD", "STICK / D-PAD", -2, "W A S D" },
    { "TURN / AIM", "STICK / D-PAD", "R-STICK", -3, "MOUSE" },
    { "SPRINT", "L3", "A", BIND_SPRINT, "LEFT SHIFT", MF_SPRINT + 1 },
    { "ATTACK", "X / RT", "RT", ACT_ATTACK, "L MOUSE", MF_ATTACK + 1 },
    { "JUMP", "B", "B", ACT_JUMP, "R MOUSE / SPACE", MF_JUMP + 1 },
    { "ENTER VEHICLE", "A", "Y", ACT_ENTER, "E", MF_ENTER + 1 },
    { "PREVIOUS WEAPON", "LB", "LB", ACT_PREV, "Q / WHEEL", MF_PREV + 1 },
    { "NEXT WEAPON", "RB", "-", ACT_NEXT, "R / WHEEL", MF_NEXT + 1 },
    { "WEAPON WHEEL", "-", "LB", ACT_WHEEL, "T", MF_WHEEL + 1 },
    { "FART / BURP", "Y", "R3", ACT_SPECIAL, "F", MF_SP1 + 1 },
    { "LOOK AROUND", "LT", "L3", ACT_SPECIAL2, "G", MF_SP2 + 1 },
    { "SPECIAL 3 (UNUSED)", "R3", "-", ACT_STATUS, "C", MF_SP3 + 1 },
    { "MENU", "START", "START", -4, "ESC" },
    { "IN A CAR", NULL, NULL, -1, NULL },
    { "GAS", "STICK / D-PAD UP", "A", ACT_UP, "W", MC_GAS + 1 },
    { "BRAKE / REVERSE", "STICK / D-PAD DOWN", "X", ACT_DOWN, "S", MC_BRAKE + 1 },
    { "STEER", "STICK / D-PAD L R", "STICK / D-PAD L R", -5, "A / D" },
    { "HANDBRAKE", "B", "B", ACT_JUMP, "R MOUSE / SPACE", MC_HB + 1 },
    { "ATTACK", "X / RT", "RT", ACT_ATTACK, "L MOUSE", MC_ATTACK + 1 },
    { "EXIT VEHICLE", "A", "Y", ACT_ENTER, "E", MC_EXIT + 1 },
    { "PREVIOUS WEAPON", "LB", "LB", ACT_PREV, "Q / WHEEL", MC_PREV + 1 },
    { "NEXT WEAPON", "RB", "-", ACT_NEXT, "R / WHEEL", MC_NEXT + 1 },
    { "WEAPON WHEEL", "-", "LB", ACT_WHEEL, "T", MC_WHEEL + 1 },
    { "HORN / SIREN", "Y", "R3", ACT_SPECIAL, "F", MC_SP1 + 1 },
    { "LOOK AROUND", "LT", "L3", ACT_SPECIAL2, "G", MC_SP2 + 1 },
    { "SPECIAL 3 (UNUSED)", "R3", "-", ACT_STATUS, "C", MC_SP3 + 1 },
    { "RADIO", "R-STICK L R", "-", -6, "ARROWS L R" },
    { "RADIO WHEEL", "-", "L3", ACT_RWHEEL, "RIGHT", MC_RWHEEL + 1 },
    /* the camera buttons; their values come from the bindings (gta2_overview_value) */
    { "CAMERA", NULL, NULL, -1, NULL },
    { "CAMERA ON FOOT", "-", "-", ACT_CAMERA, "-", MK_CAMERA + 1 },
    { "CAMERA IN A CAR", "-", "-", ACT_CAMERA, "-", MC_CAMERA + 1 },
    { "ZOOM IN", "-", "-", ACT_ZOOM_IN, "-", MK_ZIN + 1 },
    { "ZOOM OUT", "-", "-", ACT_ZOOM_OUT, "-", MK_ZOUT + 1 },
    { "ZOOM TO FACTOR ON FOOT", "-", "LT", ACT_IZOOM, "-", MF_IZOOM + 1 },
    { "ZOOM TO FACTOR IN A CAR", "-", "X", ACT_IZOOM, "-", MC_IZOOM + 1 },
    { "OPEN MAP", "-", "SELECT", ACT_MAP, "-", MK_MAP + 1 },
};

/* a camera row's controller button and key under the schemes in use ("-" for none) */
static void cam_row(int act, char *pad, size_t pc, char *key, size_t kc)
{
    int b = cam_pad_button(act);
    bind_name(b, pad, pc);
    uint8_t k = key_of(act);
    if (k)
        wr_key_name(k, key, kc);
    else
        snprintf(key, kc, "-");
}

int gta2_overview_count(void) { return (int)(sizeof k_ov / sizeof k_ov[0]); }
const char *gta2_overview_label(int i) { return i >= 0 && i < gta2_overview_count() ? k_ov[i].label : ""; }
int gta2_overview_is_head(int i) { return i >= 0 && i < gta2_overview_count() && !k_ov[i].classic; }

/* the keyboard pad's key for a controller token */
static const char *pad_key(const char *t)
{
    static const char *const m[][2] = {
        { "A", "K" }, { "B", "L" }, { "X", "J" }, { "Y", "I" }, { "LB", "U" }, { "RB", "O" }, { "LT", "Z" },
        { "RT", "P" }, { "START", "ENTER" }, { "SELECT", "BACKSPACE" }, { "D-PAD", "ARROWS" },
        { "STICK", "W A S D" }, { "D-PAD UP", "ARROW UP" }, { "D-PAD DOWN", "ARROW DOWN" }, { "D-PAD L R", "ARROWS L R" },
        { "STICK / D-PAD UP", "W" }, { "STICK / D-PAD DOWN", "S" }, { "R-STICK L R", NULL },
        { "STICK UP", "W" }, { "STICK DOWN", "S" }, { "STICK L R", "A D" },
    };
    for (size_t i = 0; i < sizeof m / sizeof m[0]; i++)
        if (!strcmp(t, m[i][0]))
            return m[i][1];
    return NULL;   /* sticks clicked, the right stick: no key */
}

/* "X / RT" -> "J / P"; tokens without a key are left out */
static void to_pad_keys(const char *s, char *out, size_t cap)
{
    char buf[96];
    snprintf(buf, sizeof buf, "%s", s);
    out[0] = 0;
    for (char *t = strtok(buf, "/"); t; t = strtok(NULL, "/")) {
        while (*t == ' ') t++;
        size_t n = strlen(t);
        while (n && t[n - 1] == ' ') t[--n] = 0;
        char *paren = strstr(t, " (");
        if (paren) *paren = 0;
        if (!strcmp(t, "D-PAD UP") || !strcmp(t, "D-PAD DOWN") || !strcmp(t, "D-PAD L R")) {
            /* "STICK / D-PAD UP": the stick part was the same direction */
            char *prev = strrchr(out, '/');
            char *start = prev ? prev + 2 : out;
            if (!strcmp(start, "W A S D"))
                snprintf(start, cap - (size_t)(start - out), "%s", t[6] == 'U' ? "W" : t[6] == 'D' ? "S" : "A D");
        }
        const char *k = pad_key(t);
        if (k)
            snprintf(out + strlen(out), cap - strlen(out), "%s%s", out[0] ? " / " : "", k);
    }
    if (!out[0])
        snprintf(out, cap, "-");
}

void gta2_overview_value(int i, char *out, size_t cap)
{
    out[0] = 0;
    if (gta2_overview_is_head(i) || i < 0 || i >= gta2_overview_count())
        return;
    const ov_row *r = &k_ov[i];
    int ks = opt_get(OPT_KEY_SCHEME);
    char pad[96], key[96];
    if (is_cam_act(r->act)) {   /* the camera: from the bindings */
        cam_row(r->act, pad, sizeof pad, key, sizeof key);
        snprintf(out, cap, "%s   |   %s", pad, key);
        return;
    }
    if (SCHEME_SLOTS() && r->ms)   /* MODERN / CUSTOM: the button its function is on */
        bind_name(modern_fn_button(r->ms - 1), pad, sizeof pad);
    else if (SCHEME_SLOTS() && r->act == -6 && (mb(MC_RADIO_PREV) >= 0 || mb(MC_RADIO_NEXT) >= 0)) {
        char p1[40], p2[40];   /* RADIO on buttons of the player's (else the right stick) */
        bind_name(mb(MC_RADIO_PREV), p1, sizeof p1);
        bind_name(mb(MC_RADIO_NEXT), p2, sizeof p2);
        snprintf(pad, sizeof pad, "%s %s", p1, p2);
    } else if (SCHEME_MODERNISH())   /* walking / aiming / steering: as the scheme (CUSTOM: its MOVEMENT) walks */
        snprintf(pad, sizeof pad, "%s", r->modern);
    else
        snprintf(pad, sizeof pad, "%s", r->classic);
    if (ks == 2)
        snprintf(key, sizeof key, "%s", r->kbm);
    else if (ks == KEY_SCHEME_CUSTOM && r->ms) {   /* KEYBOARD CUSTOM: the key its function is on */
        kbind_load();
        if (g_kbind[0][r->ms - 1])
            wr_key_name(g_kbind[0][r->ms - 1], key, sizeof key);
        else
            snprintf(key, sizeof key, "-");
    } else if (ks == 1)
        to_pad_keys(pad, key, sizeof key);
    else if (r->act >= 0)
        wr_key_name(key_of(r->act), key, sizeof key);
    else {
        static const char *const fixed[] = { "", "", "ARROWS", "ARROWS", "ESC", "ARROWS L R", "F1 / F2",
                                             "PAGE UP", "PAGE DOWN" };
        snprintf(key, sizeof key, "%s", fixed[-r->act]);
    }
    snprintf(out, cap, "%s   |   %s", pad, key);
}

/* ---- CONTROLLER LAYOUT labels (gta2_padview.c): "LT  SPECIAL 2" for the scheme in use ---- */
#include "gta2_padview.h"

static const char *act_name(int a, int driving)
{
    switch (a) {
    case ACT_UP: return driving ? "GAS" : "FORWARD";
    case ACT_DOWN: return driving ? "BRAKE" : "BACK";
    case ACT_LEFT: case ACT_RIGHT: return driving ? "STEER" : "TURN";
    case ACT_ATTACK: return "ATTACK";
    case ACT_PUNCH: return "PUNCH";
    case ACT_ENTER: return driving ? "EXIT CAR" : "ENTER CAR";
    case ACT_JUMP: return driving ? "HANDBRAKE" : "JUMP";
    case ACT_PREV: return "PREV WEAPON";
    case ACT_NEXT: return "NEXT WEAPON";
    case ACT_SPECIAL: return driving ? "HORN / SIREN" : "FART / BURP";   /* what the game does with it (maintainer 2026-12-05) */
    case ACT_SPECIAL2: return "LOOK AROUND";
    case ACT_STATUS: return "SPECIAL 3 (UNUSED)";   /* the game never reads it (only sub_004A4AE0 stores it) */
    case ACT_ESCAPE: return "MENU";
    case ACT_RADIO_NEXT: case ACT_RADIO_PREV: return driving ? "RADIO" : NULL;
    case ACT_SPRINT: return driving ? NULL : "SPRINT";
    case ACT_CAMERA: return "CAMERA";
    case ACT_ZOOM_IN: return "ZOOM IN";
    case ACT_ZOOM_OUT: return "ZOOM OUT";
    case ACT_MAP: return "OPEN MAP";
    case ACT_WHEEL: return "WEAPON WHEEL";
    case ACT_IZOOM: return "ZOOM TO FACTOR";
    case ACT_RWHEEL: return driving ? "RADIO WHEEL" : NULL;
    default: return NULL;
    }
}

/* a function's short name, for a button with two (CONTROLLER LAYOUT) */
static const char *act_short(int a, int driving)
{
    switch (a) {
    case ACT_PREV: return "PREV";
    case ACT_NEXT: return "NEXT";
    case ACT_WHEEL: case ACT_RWHEEL: return "WHEEL";
    case ACT_RADIO_NEXT: return "RADIO";
    case ACT_RADIO_PREV: return "RADIO";
    case ACT_SPECIAL2: return "LOOK";
    case ACT_IZOOM: return "ZOOM";
    case ACT_SPECIAL: return driving ? "HORN" : "FART";
    case ACT_ENTER: return driving ? "EXIT" : "ENTER";
    case ACT_MAP: return "MAP";
    default: return act_name(a, driving);
    }
}

static int control_act(int c, int driving)
{
    if (opt_get(OPT_SPRINT) && !driving) {   /* SPRINT's button (gta2_sprint_pressed) */
        int sp = SCHEME_SLOTS() ? modern_fn_button(MF_SPRINT) : WR_PAD_LSTICK;
        if (c == sp)
            return ACT_SPRINT;
    }
    return SCHEME_SLOTS() ? modern_act(c, driving) : pad_action(c);
}

void gta2_pad_function(int id, int driving, char *out, size_t cap)
{
    static const struct { int ctl; const char *tok; } k[PV_N] = {
        [PV_LT] = { WR_PAD_LT, "LT" }, [PV_LB] = { WR_PAD_LB, "LB" }, [PV_LSTICK] = { -1, "STICK" },
        [PV_L3] = { WR_PAD_LSTICK, "L3" }, [PV_DPAD] = { -2, "D-PAD" }, [PV_SELECT] = { WR_PAD_BACK, "SELECT" },
        [PV_RT] = { WR_PAD_RT, "RT" }, [PV_RB] = { WR_PAD_RB, "RB" }, [PV_Y] = { WR_PAD_NORTH, "Y" },
        [PV_B] = { WR_PAD_EAST, "B" }, [PV_A] = { WR_PAD_SOUTH, "A" }, [PV_X] = { WR_PAD_WEST, "X" },
        [PV_RSTICK] = { -3, "R-STICK" }, [PV_R3] = { WR_PAD_RSTICK, "R3" }, [PV_START] = { WR_PAD_START, "START" },
    };
    if (id < 0 || id >= PV_N) {
        out[0] = 0;
        return;
    }
    int c = k[id].ctl;
    const char *f = NULL;
    char both[48];
    if (c == -2 && SCHEME_SLOTS()) {   /* the d-pad: what its left / right do here (radio, steer / walk, nothing) */
        int r = control_act(WR_PAD_DPAD_RIGHT, driving), u = control_act(WR_PAD_DPAD_UP, driving);
        if (r == ACT_RADIO_NEXT || r == ACT_RADIO_PREV)
            f = "RADIO";
        else if (r == ACT_RIGHT || r == ACT_LEFT || (!driving && (r >= 0 || u >= 0)))
            f = driving ? "STEER" : "WALK";
        else
            f = act_name(r >= 0 ? r : u, driving);
    } else if (c == -3 && driving && SCHEME_SLOTS() && (mb(MC_ATTACK) == CTL_RS_ANY || mb2(MC_ATTACK) == CTL_RS_ANY))
        f = "ATTACK";  /* the right stick fires */
    else if (c == -1 || c == -2) {   /* the left stick, the d-pad */
        if (SCHEME_MODERNISH())
            f = driving ? "STEER" : "WALK";
        else
            f = driving ? "DRIVE" : "MOVE";
    } else if (c == -3) {   /* the right stick: aiming on foot, the look-around with CAMERA PAN, CLASSIC's radio */
        if (SCHEME_SLOTS())
            f = !driving ? "AIM" : opt_get(OPT_CAMERA_PAN) ? "CAMERA PAN" : NULL;
        else
            f = driving ? "RADIO" : NULL;
    } else if (SCHEME_SLOTS()) {   /* every function of this situation on the button; two: their short names */
        int a[2], n = 0;
        for (int i = 0; i < MS_N && n < 2; i++) {
            if (!((bind_is(mb(i), c) || bind_is(mb2(i), c)) && (k_mslot[i].ctx & (driving ? CTX_CAR : CTX_FOOT))))
                continue;
            int ai = i == MF_SPRINT ? ACT_SPRINT : mslot_act(i);
            if (!act_name(ai, driving) || (n == 1 && (a[0] == ai || !strcmp(act_name(a[0], driving), act_name(ai, driving)))))
                continue;
            a[n++] = ai;
        }
        if (c == WR_PAD_START)
            f = "MENU";
        else if (n == 1)
            f = act_name(a[0], driving);
        else if (n == 2) {
            snprintf(both, sizeof both, "%s / %s", act_short(a[0], driving), act_short(a[1], driving));
            f = both;
        }
    } else
        f = act_name(control_act(c, driving), driving);
    snprintf(out, cap, "%s  %s", k[id].tok, f ? f : "-");
}
