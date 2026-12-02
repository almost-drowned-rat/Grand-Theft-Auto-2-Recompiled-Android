/* GTA 2 recomp - FRAME RATE 60 / 120 INTERPOLATED (gta2_framerate.c) */
#ifndef GTA2_FRAMERATE_H
#define GTA2_FRAMERATE_H
#include <stdint.h>
#include "wr.h"
int  gta2_fps_target(void);              /* 30 / 60 / 120 */
int  gta2_fps_owned(void);               /* the port paces and draws the game (60 / 120, single player) */
int  gta2_fps_frame_due(uint64_t *wait_ns);
void gta2_fps_after_tick(void);
void gta2_fps_draw_begin(X86Ctx *ctx);
void gta2_fps_draw_end(void);
int  gta2_fps_sprite_before(uint32_t spr);
void gta2_fps_sprite_after(uint32_t spr);
void gta2_fps_sprite_born(uint32_t spr);
#endif
