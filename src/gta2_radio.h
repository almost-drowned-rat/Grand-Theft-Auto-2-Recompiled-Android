/* GTA 2 recomp - the RADIO (gta2_radio.c): hold RADIO NEXT for a car radio with a TUNE knob */
#ifndef GTA2_RADIO_H
#define GTA2_RADIO_H
#include <stdint.h>
#include "recomp_types.h"

int  gta2_radio_open(void);                      /* the radio is up (its button held) */
int  gta2_radio_slow(void);                      /* its slow motion runs (open, single player) */
void gta2_radio_tick(X86Ctx *ctx);               /* after the game's radio tick: switching, REMEMBER */
void gta2_radio_keys(uint8_t st[256], uint8_t katt);   /* input step */
void gta2_radio_draw(X86Ctx *ctx);               /* after the HUD, every frame in play */

#endif
