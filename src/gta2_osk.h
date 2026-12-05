/* GTA 2 Recompiled - the on-screen keyboard for typing with a controller (maintainer 2026-12-05): names and the join
 * code. Letters, a row of digits, '.' and ':' (codes / addresses only); deleting and finishing are the pad's buttons
 * (Square / Y), shown in the key hints. */
#ifndef GTA2_OSK_H
#define GTA2_OSK_H

#include <stdint.h>

#define GTA2_OSK_COLS 10
#define GTA2_OSK_ROWS 4

enum { GTA2_OSK_NAME, GTA2_OSK_CODE };

void gta2_osk_reset(void);   /* the cursor back on the first key (a new entry) */
/* one step of the pad: the directions move, press types; returns the key pressed or 0 */
char gta2_osk_step(int mode, int up, int down, int left, int right, int press);

/* drawing: the caller's text in its own font, centred at (cx, cy); hi = the key under the cursor, off = not usable */
typedef void (*gta2_osk_text_fn)(void *user, const char *s, float cx, float cy, int hi, int off);
typedef void (*gta2_osk_rect_fn)(float x, float y, float w, float h, uint32_t argb);
void gta2_osk_draw(int mode, float x, float y, float w, float key_h, gta2_osk_text_fn text, gta2_osk_rect_fn rect,
                   void *user, uint32_t cell, uint32_t sel);

#endif
