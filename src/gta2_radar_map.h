/*
 * GTA 2 Recompiled - MINIMAP map picture from the game's own files (gta2_radar_map.c).
 */
#ifndef GTA2_RADAR_MAP_H
#define GTA2_RADAR_MAP_H

#include <stdint.h>

/* The map picture of a level: its .gmp + .sty (host paths) at px pixels per block (1, 2, 4, 8 or 16).
 * Returns malloc'd RGBA (R in the low byte, opaque), 256*px pixels square, or NULL. */
uint32_t *gta2_radar_build_picture(const char *gmp_host, const char *sty_host, int px);

/* OFFICIAL SYMBOLS: the .sty's code object sprites frames[0..n-1] (-1 = empty cell; | 0x10000 = turned a quarter anticlockwise; | 0x20000 = a user (HUD) sprite, not a code object), each fitted into a cell x cell
 * square of an atlas 8 cells wide, (n + 7) / 8 rows; malloc'd RGBA (R low, 0 = see-through), or NULL. */
uint32_t *gta2_radar_build_sprites(const char *sty_host, const int *frames, int n, int cell);

/* WEATHER: a sprite of the .sty in its own size and colours (group 0 car .. 5 font, frame in the group); malloc'd RGBA */
uint32_t *gta2_radar_sprite_rgba(const char *sty_host, int group, int frame, int *w, int *h);

#endif
