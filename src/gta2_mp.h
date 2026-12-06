/* GTA 2 Recompiled - MULTIPLAYER (M9.3, 2026-12-05): the lobby in the main menu, the start of a network game. */
#ifndef GTA2_MP_H
#define GTA2_MP_H

#include <stddef.h>
#include <stdint.h>
#include "wr.h"

/* NETWORK VERSION (maintainer 2026-12-05: instead of the build id, so a day-old release still plays together).
 * Only equal numbers play together (lockstep: every machine runs the same world). RAISE IT whenever the world can
 * differ between two builds: a relift / anything in gen (config/game.toml, config/variants, the toolkit's recomp),
 * a change in what the game simulates (gameplay options that reach the world, gta2_manual.c / gta2_gameplay.c /
 * gta2_state.c hooks that change game state, the MP rules), or the net code (wr_net / dplay wire format, gta2_mp
 * lockstep). Menus, drawing, sound, input mapping do not need it. tools/check_netver.sh stops a release where such
 * files changed since the last release tag but the number did not. */
#define GTA2_MP_PROTO 2
uint32_t gta2_mp_netver(void);
/* OUT OF SYNC (maintainer 2026-12-05): 0 in sync, 1 just found (show the message), 2 the message has shown - end the
 * game now (gta2_menu.c) */
int  gta2_mp_desync_state(void);

/* menu lines (ids); headings have MPL_HEAD set */
enum {
    MPL_HEAD = 0x1000,
    MPL_NAME = 1, MPL_HOST, MPL_CODE, MPL_LAN_HEAD, MPL_SEARCHING,
    MPL_INVITE, MPL_HOSTNAME, MPL_MAP, MPL_TYPE, MPL_LIMIT, MPL_TIME, MPL_SPEED, MPL_COPS,
    MPL_PLAYERS_HEAD, MPL_START, MPL_LEAVE, MPL_MSG,
    MPL_LAN0 = 0x100,      /* + entry */
    MPL_PLAYER0 = 0x200,   /* + peer id */
};
enum { MPP_MAIN, MPP_LOBBY };

void gta2_mp_init(void);                      /* main.c, before the game runs */
int  gta2_mp_boot(void);                      /* 1 = this start is a network game (a fresh session file) */
int  gta2_mp_was_network(void);
void gta2_mp_netui(X86Ctx *ctx, uint32_t ui); /* sub_004089C0's replacement: eax = 1 OK, 0 cancel */

/* the menu (gta2_menu.c) */
void gta2_mp_open(void);                      /* the MULTIPLAYER page is entered */
int  gta2_mp_auto_pending(void);              /* tests: GTA2_MP_AUTO - open the page by itself (once) */
void gta2_mp_auto_run(void);
void gta2_mp_tick(void);                      /* every frame while a MULTIPLAYER page shows */
int  gta2_mp_page(void);                      /* MPP_MAIN / MPP_LOBBY: where the menu should be */
int  gta2_mp_lines(int page, int *ids, int max);
const char *gta2_mp_line_label(int id);
void gta2_mp_line_value(int id, char *v, size_t cap);
int  gta2_mp_line_change(int id, int d);      /* 1 = changed */
int  gta2_mp_line_enter(int id);             /* 1 = done something (sound select), 0 = refused */
void gta2_mp_back(void);                      /* B / Esc: leave the lobby */
int  gta2_mp_editing(void);                   /* a name / code is being typed */
int  gta2_mp_edit_kind(void);                 /* 1 the name, 2 the letter code, 0 none */
void gta2_mp_edit_inject(char c);             /* a key of the on-screen keyboard ('' deletes) */
void gta2_mp_edit_step(const uint8_t *dik, int left, int right, int up, int down, int enter, int esc);

/* for the MULTIPLAYER screens (gta2_mpui.c) */
#include "platform/wr_net.h"
enum { MP_IDLE, MP_JOINING, MP_LOBBY };
int  gta2_mp_state(void);
int  gta2_mp_is_host(void);
const char *gta2_mp_name(void);
const char *gta2_mp_code_text(void);
void gta2_mp_code_clear(void);
const char *gta2_mp_message(void);            /* the last message for a few seconds, else NULL */
int  gta2_mp_map_count(void);
int  gta2_mp_map_cur(void);
int  gta2_mp_map_info(int i, char *desc, size_t dcap, int *players, char *gmp, size_t gcap, char *sty, size_t scap);
int  gta2_mp_players(int *ids, char (*names)[WR_NET_NAME], int *rtt, int max);
int  gta2_mp_self(void);
int  gta2_mp_count(void);
int  gta2_mp_lan(wr_net_lan_entry *out, int max);
void gta2_mp_join_addr(const char *addr);
int  gta2_mp_invite(char *addr, size_t cap, int *open, int *lan_only);
void gta2_mp_edit_begin(int which);           /* 1 the name, 2 the letter code */

/* gta2_mpui.c: the full-screen MULTIPLAYER screens (maintainer 2026-12-05) */
void gta2_mpui_open(void);
int  gta2_mpui_input(X86Ctx *ctx, const uint8_t *dik, int left, int right, int up, int down, int enter, int esc,
                     int del);                /* 1 = leave MULTIPLAYER (back to the main menu) */
void gta2_mpui_draw(X86Ctx *ctx);
void gta2_mpui_hints(const char *label[4]);

#endif
