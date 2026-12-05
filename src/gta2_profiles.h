/* GTA 2 Recompiled - the player profiles for the main menu (gta2_profiles.c). */
#ifndef GTA2_PROFILES_H
#define GTA2_PROFILES_H

#include <stddef.h>
#include <stdint.h>
#include "recomp_types.h"

#define GTA2_PROFILES 8
int  gta2_prof_name(int slot, char *out, size_t cap);   /* upper case; 0 = no name (a free slot) */
int  gta2_prof_used(int slot);
int  gta2_prof_current(void);
int  gta2_prof_free(void);                               /* a slot without a name, -1 none */
int  gta2_prof_unlocked(int slot, int area, int bonus);  /* bonus 0 = the area itself */
int  gta2_prof_area_count(uint32_t fe);
int  gta2_prof_bonus_count(uint32_t fe, int area);
int  gta2_prof_church(int slot);                         /* player\plyslotN.svg exists */
void gta2_prof_church_info(int slot, char *out, size_t cap);   /* EMPTY, or district + date */
void gta2_prof_select(X86Ctx *ctx, uint32_t fe, int slot);
void gta2_prof_rename(X86Ctx *ctx, uint32_t fe, int slot, const char *name);
void gta2_prof_delete(X86Ctx *ctx, uint32_t fe, int slot);
int  gta2_prof_load_church(X86Ctx *ctx, uint32_t fe);   /* the current slot's church save: 1 = the game starts */
void gta2_prof_start(X86Ctx *ctx, uint32_t fe, int area, int bonus);

#endif
