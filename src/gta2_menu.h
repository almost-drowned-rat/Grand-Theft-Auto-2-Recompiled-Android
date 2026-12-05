/* GTA 2 Recompiled - the OPTIONS menu in the game's own frontend (gta2_menu.c). */
#ifndef GTA2_MENU_H
#define GTA2_MENU_H

#include "recomp_types.h"

void gta2_menu_frontend_built(uint32_t fe);   /* after sub_00453E20 (fe = its this) */
void gta2_menu_background(void);       /* after sub_00455F90 */
int  gta2_menu_input(X86Ctx *ctx);     /* before sub_004597C0 */
void gta2_menu_after_input(void);      /* after sub_004597C0 */
void gta2_menu_draw(X86Ctx *ctx);      /* after sub_00457920 */
void gta2_menu_apply_cheats(void);     /* after sub_00451930 (Debug flags read) */

/* the pause menu over the game */
void gta2_pause_tick(X86Ctx *ctx);      /* before sub_00462A30 (between loop steps) */
void gta2_pause_draw(X86Ctx *ctx);      /* after sub_004CA440 (HUD) */
int  gta2_pause_hide_panel(void);       /* skip sub_004C9FA0 (the game's PAUSED panel) */
int  gta2_pause_open(void);
void gta2_menu_put_text(X86Ctx *ctx, const char *s, int x, int y, int hi, uint32_t scale);
int  gta2_menu_text_w(X86Ctx *ctx, const char *s, int hi, uint32_t scale);
int  gta2_pause_map_open(void);   /* the pause menu's MAP page is up: the HUD hides (money stays) */
/* the network game's quit prompt (quit2 / quit3): drawn by the port with the key's symbol */
int      gta2_quit_prompt_open(void);
uint32_t gta2_quit_prompt_line(int which, uint32_t str, int32_t y, uint16_t font);

const char *gta2_radio_station_name(uint32_t n);   /* 1..11: HEAD RADIO ... */
void gta2_radio_label_draw(X86Ctx *ctx);   /* after the HUD: the MIXTAPE label */

/* a sprite of the game's (type 4 objects, 6 the HUD's own) centred at (x, y) pixels of the game screen, Q14 scale */
void gta2_hud_sprite(X86Ctx *ctx, uint32_t type, uint32_t frame, float x, float y, uint32_t scale);
int gta2_menu_osk_visible(void);   /* a name / code typed with a controller: the on-screen keyboard shows */

#endif
