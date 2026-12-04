/*
 * GTA 2 Recompiled - the mod loader (gta2_mods.c): mods/<folder>/mod.ini, code plugins (.dll / .so), the
 * RECOMP OPTIONS > MODS page's data. Interface for the mods themselves: gta2_mod_api.h, docs/mods.md.
 */
#ifndef GTA2_MODS_H
#define GTA2_MODS_H

#include "gta2_mod_api.h"

/* the renderer mod drawing the game, or NULL (the port's Vulkan renderer); every gbh_ / Vid_ entry checks it */
extern const gta2mod_renderer *g_mod_r;

void gta2_mods_init(void);        /* at start (after settings, before the window): reads mods/, loads the ON ones */
void gta2_mods_shutdown(void);
int  gta2_mods_renderer_start(void);   /* the window exists: a renderer mod may take it (1 = it draws) */
int  gta2_mods_max_fps(void);     /* 0 = no limit from a mod */

/* hooks in the game's code (gta2_manual.c) */
void gta2_mods_object_draw(uint32_t sprite_object);
void gta2_mods_hud_draw(int begin);
void gta2_mods_ped_death(uint32_t ped);
int  gta2_mods_any_hooks(void);   /* a mod ON wants one of the three (cheap check first) */

/* RECOMP OPTIONS > MODS (gta2_menu.c) */
int  gta2_mods_count(void);                    /* mods found (with a mod.ini) */
const char *gta2_mods_name(int m);             /* its NAME= (upper case for the menu) */
const char *gta2_mods_info(int m, int line);   /* VERSION / BY / a line of the description (0..), NULL past the end */
int  gta2_mods_has_code(int m);                /* a plugin for this system: it has the ON / OFF switch */
int  gta2_mods_on(int m);                      /* the switch (settings mod_<folder>) */
void gta2_mods_set_on(int m, int on);          /* from the next start */
int  gta2_mods_on_at_start(int m);
const char *gta2_mods_status(int m);           /* RUNNING / NOT FOR THIS SYSTEM / ... */
int  gta2_mods_restart_pending(void);          /* a switch or a restart option differs from this start */
int  gta2_mods_opt_count(int m);
const char *gta2_mods_opt_label(int m, int o);
const char *gta2_mods_opt_choice(int m, int o);   /* the current choice's label */
void gta2_mods_opt_step(int m, int o, int d);     /* left / right */
void gta2_mods_opt_default(int m, int o);         /* Y / Home */

#endif
