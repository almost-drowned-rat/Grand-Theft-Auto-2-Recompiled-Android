/* GTA 2 recomp - MIXTAPE radio station (gta2_mixtape.c) */
#ifndef GTA2_MIXTAPE_H
#define GTA2_MIXTAPE_H
void gta2_mixtape_init(void);
int  gta2_mixtape_available(void);          /* 1 = music found in media/ */
int  gta2_mixtape_album_count(void);
const char *gta2_mixtape_album_name(int i);
const char *gta2_mixtape_album_key(int i);
void gta2_mixtape_listen(int on);
void gta2_mixtape_volume(float v);
void gta2_mixtape_rebuild(void);
const char *gta2_mixtape_song(void);
/* the radio cycle hooks (gta2_manual.c wrappers) */
#include "wr.h"
int  gta2_mixtape_on(void);
int  gta2_mixtape_audible(void);
void gta2_radio_after_key(void);
void gta2_radio_cycle(X86Ctx *ctx, void (*gen)(X86Ctx *, uint8_t *), uint8_t *base);
void gta2_radio_before_volume(void);
void gta2_radio_after_tick(void);
void gta2_radio_stopped(void);
uint32_t gta2_radio_station(void);
void gta2_radio_test_init(void);   /* GTA2_RADIO_TEST=1 */
/* the RADIO (gta2_radio.c): the transmitter slots and a key-like change request */
int  gta2_radio_live(void);            /* in a car with the radio on (not police / no-radio cars) */
int  gta2_radio_have_mixtape(void);
int  gta2_radio_now(void);             /* the slot playing 0..4, 5 = MIXTAPE, 6 = OFF, -1 none */
void gta2_radio_set_off(int on);       /* RADIO OFF (TURN RADIO OFF on): at once, no stepping through stations */
int  gta2_radio_off_now(void);         /* in a car with the radio OFF: the game station muted */
uint32_t gta2_radio_slot_station(int k);   /* the station number n of slot k, 0 unused */
int  gta2_radio_noise_on(void);       /* the RADIO's noise plays: the game's station muted */
void gta2_radio_request(int dir);      /* 1 next, 2 previous: as a key press (MIXTAPE in the cycle) */
#endif
