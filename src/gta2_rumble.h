/* GTA 2 recomp - rumble on explosions (gta2_rumble.c) */
#ifndef GTA2_RUMBLE_H
#define GTA2_RUMBLE_H
void gta2_rumble_init(void);
void gta2_rumble_frame(int paused);   /* every HUD frame: rumble when the player loses health */
#endif
