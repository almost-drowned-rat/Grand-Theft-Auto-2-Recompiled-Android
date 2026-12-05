/* GTA 2 Recompiled - controller schemes and the CUSTOM / keyboard bindings (gta2_input.c). */
#ifndef GTA2_INPUT_H
#define GTA2_INPUT_H

#include <stddef.h>
#include <stdint.h>

/* 12 game actions + SPRINT + RADIO NEXT / PREVIOUS + MENU + CAMERA / ZOOM IN / ZOOM OUT
 * (the keyboard: the first 13 and the camera's three) */
#define GTA2_BIND_N 19

/* the controller lines follow CONTROLLER: MODERN = MODERN's own button layout (issue #3), else CUSTOM's */
int  gta2_bind_count(int keyboard);
/* CUSTOM MAPPING's lines in groups: row r is a heading ("" = empty line; returned, *bind = -1) or a binding
 * (NULL returned, *bind = its index for gta2_bind_label / _value / _set_*) */
int  gta2_bind_rows(int keyboard);
const char *gta2_bind_row(int keyboard, int r, int *bind);
const char *gta2_bind_label(int keyboard, int i);
void gta2_bind_value(int keyboard, int i, int col, char *out, size_t cap);   /* col: the first / second binding */
void gta2_bind_column(int col);     /* CUSTOM MAPPING: the binding (0 / 1) a press, Y sets */
int  gta2_bind_column_get(void);
void gta2_bind_begin(int keyboard, int i);   /* before waiting: the binding the press sets (2nd if there is one) */
void gta2_bind_end(int keyboard, int i);     /* after the press (or cancel): tidies the two bindings */
int  gta2_bind_set_pad(int i, int control);   /* 0: refused (MODERN: not one of its buttons); control may be a combination */
int  gta2_bind_can_modify(int c);             /* c may be held first for a combination (a button or the d-pad) */
int  gta2_bind_combo(int mod, int c);         /* the binding value "hold mod, press c" */
int  gta2_bind_profile(void);                 /* PROFILE 1..3: a whole mapping each */
void gta2_bind_profile_set(int p);            /* then call sub_0044BF30 (the keyboard keys changed) */
void gta2_bind_set_key(int i, uint8_t dik);   /* then call sub_0044BF30 */
void gta2_bind_defaults(int keyboard);        /* the keyboard: then call sub_0044BF30 */
void gta2_bind_clear(int keyboard, int i);         /* line i on no button / key (Square / Delete on CUSTOM MAPPING) */
void gta2_bind_default_one(int keyboard, int i);   /* line i only (Y on CUSTOM MAPPING); the keyboard: then sub_0044BF30 */

int  gta2_sprint_pressed(void);
int  gta2_pan_held(void);       /* CAMERA PAN: the SPECIAL 2 button is held, the right stick pans the camera */
int  gta2_punch_pressed(void);   /* PUNCH: its button is held (on foot) */
/* v0.9.1: where gas / brake are analogue now (ANALOGUE TRIGGERS on R2 / L2, ANALOGUE STEERING on the left stick) */
enum { GTA2_PEDAL_NONE, GTA2_PEDAL_TRIGGER, GTA2_PEDAL_LSTICK, GTA2_PEDAL_RSTICK };
int  gta2_gas_analogue(void);
int  gta2_brake_analogue(void);
/* the stick that steers the car in this scheme: 0 none, 1 left, 2 right (CUSTOM: LEFT / RIGHT on the d-pad = the left
 * stick, on R-STICK LEFT / RIGHT = the right one) */
int  gta2_steer_stick(void);
int  gta2_walk_vector(float *x, float *y);   /* CUSTOM: WALK UP / DOWN / LEFT / RIGHT as a direction; 0 = not CUSTOM */
void gta2_aim_stick(float *x, float *y);     /* the stick that aims on foot */
float gta2_steer_axis(void);                 /* analogue steering -1..1 (CUSTOM: STEER LEFT / RIGHT) */
int  gta2_gas_on_rt(void);      /* gas is mapped to R2: the pedal is analogue (gta2_feel.c) */
int  gta2_brake_on_lt(void);     /* brake / reverse is mapped to L2: analogue too */
void gta2_camera_keys(void);   /* CAMERA KEYS: once per frame in play */
int  gta2_map_key_pressed(void);   /* OPEN MAP: 1 on its press (every pause-menu step) */
void gta2_keys_apply(void);
int  gta2_wheel_button(int *shared);   /* WEAPON WHEEL's controller button held; *shared: PREVIOUS WEAPON on it too */
int  gta2_radio_button(int *shared);   /* RADIO WHEEL's button / key held; *shared: RADIO NEXT on it too */
int  gta2_izoom_on(void);   /* INSTANT ZOOM switched on */
int  gta2_wheel_key_held(void);        /* WEAPON WHEEL's key held */
void gta2_wheel_step_keys(int *next, int *prev);   /* NEXT / PREVIOUS WEAPON held (the wheel's paging) */
int  gta2_rstick(float *x, float *y);   /* the right stick for the game's uses: still while the wheel is open */
/* CONTROL OVERVIEW rows: function, "controller   |   keyboard" for the schemes in use */
int  gta2_overview_count(void);
const char *gta2_overview_label(int i);
int  gta2_overview_is_head(int i);
void gta2_overview_value(int i, char *out, size_t cap);
/* CONTROLLER LAYOUT: "LT  SPECIAL 2" for picture item id (gta2_padview.h) */
void gta2_pad_function(int id, int driving, char *out, size_t cap);
int  gta2_kbm_sticks(float *lx, float *ly, float *rx, float *ry);
int  gta2_game_centre(float *x, float *y);   /* the game picture's centre in window points (render/vid.c) */

#endif
