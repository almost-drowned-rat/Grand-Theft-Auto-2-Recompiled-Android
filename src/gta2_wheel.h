#ifndef GTA2_WHEEL_H
#define GTA2_WHEEL_H
#include <stdint.h>

/* WEAPON WHEEL (gta2_wheel.c) */
#include "recomp_types.h"
int      gta2_wheel_open(void);
int      gta2_wheel_slow(void);
int      gta2_wheel_hud_frame(uint32_t frame);   /* the HUD weapon picture's frame while switching, -1 none */   /* the slow motion runs (open, single player) */
uint32_t gta2_wheel_tick_ms(uint32_t ms);   /* the game's tick length: longer while the wheel is up (single player) */
void     gta2_wheel_keys(uint8_t st[256], uint8_t knext, uint8_t kprev, uint8_t katt);   /* input step */
void     gta2_wheel_draw(X86Ctx *ctx);   /* after the HUD, every frame in play */

#endif
