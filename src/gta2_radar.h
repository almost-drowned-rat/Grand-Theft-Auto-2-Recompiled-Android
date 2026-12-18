/*
 * GTA 2 Recompiled - MINIMAP (GAMEPLAY > MINIMAP; maintainer 2026-11-27).
 *
 * Our own radar: the map picture is made at level load from the game's own
 * files (the level's .gmp block lids + .sty tiles), nothing of other mods is
 * used. Drawn after the HUD (sub_004CA440). Blips: docs/re/minimap.md.
 */
#ifndef GTA2_RADAR_H
#define GTA2_RADAR_H

#include "wr.h"

void gta2_radar_init(void);            /* at start: watches which .gmp / .sty the game opens */
void gta2_radar_draw(X86Ctx *ctx);     /* before the HUD (sub_004CA440), every frame in a game */
int  gta2_radar_draw_full(X86Ctx *ctx, float x, float y, float s);   /* PAUSE MAP: the district in a square; 0 = none */
/* own waypoint (maintainer 2026-12-04): the PAUSE MAP's cursor (blocks) and the marker set there */
void gta2_radar_cursor_reset(void);                 /* the MAP page opens: on the waypoint, else on the player */
void gta2_radar_cursor_move(float dx, float dy);
int  gta2_radar_waypoint_toggle(void);              /* A / Enter: set at the cursor, or remove (1 = set) */
/* PAUSE MAP legend: the n-th line shown (only switched-on kinds), its label; the icon drawn centred at
 * (x, y), d wide. Returns NULL past the last line. */
const char *gta2_radar_legend(X86Ctx *ctx, int n, float x, float y, float d);
int gta2_radar_legend_count(void);
/* FULL SCREEN MAP (MAP STYLE, maintainer 2026-12-18): the map over (x, y, w, h), the cursor in its middle, r blocks from
 * the middle to the top; hide = kinds switched off (bit per legend line, all kinds of the legend in its order) */
int  gta2_radar_draw_screen(X86Ctx *ctx, float x, float y, float w, float h, float r, uint32_t hide);
void gta2_radar_cursor_get(float *x, float *y);
void gta2_radar_cursor_to_player(void);
int  gta2_radar_kind_count(void);
/* a HUD sprite of the level's .sty (frame in the user group) as a texture in its own size, cached; NULL if none */
void *gta2_radar_user_sprite(int frame, int *w, int *h);
const char *gta2_radar_kind(X86Ctx *ctx, int i, float x, float y, float d, int dim);

/* NAVIGATION ARROWS: before the game draws its arrows (mgr = HUD+0x1F18). Returns 0xFFFFFFFF = draw none,
 * else a mask of arrows made invisible for this one draw; restore puts their visible byte back. */
uint32_t gta2_radar_arrows_hide(uint32_t mgr);
void     gta2_radar_arrows_push(X86Ctx *ctx, uint32_t mgr);   /* ARROW DISTANCE (issue #24) */
void     gta2_radar_arrows_hold(uint32_t mgr);   /* the arrows at the player, for the same outlined draw */   /* NAVIGATION ARROWS SCREEN EDGE (issue #24) */
/* AUTOSAVE (gta2_saveany.c): 1 when a gang phone object is within r blocks of (x, y) */
int      gta2_radar_phone_near(float x, float y, float r);
void     gta2_radar_arrows_restore(uint32_t mgr, uint32_t hidden);

#endif
