/* GTA 2 Recompiled - SAVE ANYWHERE (issue #6, gta2_saveany.c). */
#ifndef GTA2_SAVEANY_H
#define GTA2_SAVEANY_H

#include <stdint.h>
#include "recomp_types.h"

void        gta2_surface_debug(int dir);             /* settings.ini debug_surface: +1 sink one block, -1 back (issue #16) */
void        gta2_surface_debug_step(X86Ctx *ctx);    /* every frame in play: does a pending sink / back */
void        gta2_saveany_frame(int paused);          /* every frame (HUD): the height-still counter */
extern const char GTA2_SAVE_BLOCKED_AIR[];   /* the refusal under the city (issue #16): the pause menu explains it below */
const char *gta2_saveany_refusal(void);              /* NULL = SAVE GAME allowed now, else why not */
#include <stddef.h>
#define GTA2_SAVE_SLOTS 10   /* manual slots 1..10; slot 0 = the AUTOSAVE (maintainer 2026-12-04) */
int         gta2_saveany_save(X86Ctx *ctx, int s);   /* 1 = saved into manual slot s (1..10) */
int         gta2_saveany_slot_used(int s);           /* slot s (0 = autosave) of this profile has a save */
int         gta2_saveany_newest(void);               /* RESUME SAVED STATUS: the slot newer than the church save, -1 */
int         gta2_saveany_any(void);                 /* any slot of this profile has a save (LOAD GAME shown) */
void        gta2_saveany_slot_info(int s, char *out, size_t cap);   /* EMPTY, or district + date */
int         gta2_saveany_load(X86Ctx *ctx, uint32_t fe, int s);   /* LOAD GAME > slot s: 1 = the game starts */
void        gta2_saveany_game_running(X86Ctx *ctx);  /* every frame in play: autosave, the save name after a load */
int         gta2_saveany_redirect(unsigned prof, char *out, size_t cap);   /* 1: the slot name to use (LOAD GAME) */

#endif
