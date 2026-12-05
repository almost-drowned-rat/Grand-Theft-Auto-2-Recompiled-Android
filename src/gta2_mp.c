/*
 * GTA 2 Recompiled - MULTIPLAYER (M9.3, 2026-12-05). docs/re/multiplayer.md.
 *
 * GTA 2 plays network games only from its start ("-n": a Win32 dialog before the window exists, then straight into
 * the level). So the port does it in two steps:
 *   1. The lobby in the main menu (MULTIPLAYER), over the port's own UDP layer (wr_net): host or join (the games on
 *      the LAN, or a join code), the settings, who is in. START: everyone writes saves/mp_session.ini and starts
 *      the game again.
 *   2. That start is a network game (gta2_mp_boot sets the game's network flag): instead of the dialog
 *      (gta2_mp_netui = sub_004089C0) the port connects through the game's own network code (DirectPlay, which
 *      winrecomp's dplay.c carries over the same UDP layer), the host starts once everyone is in, and the game goes
 *      on exactly as after the original dialog's OK. After the game the port starts again normally.
 */
#include "gta2_mp.h"
#include "gta2_menu.h"
#include "gta2_git.h"
#include "platform/wr_net.h"
#include "platform/wr_platform.h"

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define MGR 0x00674268u
#define MAXP 6   /* the game's own limit (12: M9.4) */
#define SESSION_MAX_AGE 180   /* s: an older session file is not a network start any more */

/* ---- settings --------------------------------------------------------------------------------------------- */

typedef struct {
    char mmp[64];
    uint8_t type;    /* 1 frags, 2 points, 3 tag */
    uint8_t speed;   /* 0 slow, 1 normal, 2 fast */
    uint8_t police;  /* 0 off, 1 on */
    uint8_t time;    /* minutes, 0 = none */
    uint32_t limit;  /* frags / points; 0 = none */
} mp_cfg;

typedef struct { char file[64], desc[64]; int players; } mp_map;
static mp_map g_maps[100];
static int g_nmaps;

static mp_cfg g_cfg = { "", 1, 1, 0, 10, 10 };
static uint32_t g_build = 1;
static char g_name[16];
static int g_boot, g_was_net;

static void maps_load(void)
{
    if (g_nmaps)
        return;
    char dir[1200];
    snprintf(dir, sizeof dir, "%s/data", g_wr_paths.game);
    int n = 0;
    char **list = SDL_GlobDirectory(dir, "*.mmp", SDL_GLOB_CASEINSENSITIVE, &n);
    for (int i = 0; list && i < n && g_nmaps < 100; i++) {
        char p[1400], line[256];
        snprintf(p, sizeof p, "%s/%s", dir, list[i]);
        FILE *f = fopen(p, "r");
        if (!f)
            continue;
        mp_map *m = &g_maps[g_nmaps];
        memset(m, 0, sizeof *m);
        SDL_strlcpy(m->file, list[i], sizeof m->file);
        while (fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            char *eq = strchr(line, '=');
            if (!eq)
                continue;
            *eq = 0;
            char *k = line, *v = eq + 1;   /* "Description = Industrial 2Player": spaces around the = */
            for (char *e = eq - 1; e >= k && (*e == ' ' || *e == '\t'); e--)
                *e = 0;
            while (*v == ' ' || *v == '\t')
                v++;
            if (!SDL_strcasecmp(k, "Description"))
                SDL_strlcpy(m->desc, v, sizeof m->desc);
            else if (!SDL_strcasecmp(k, "PlayerCount"))
                m->players = atoi(v);
        }
        fclose(f);
        if (m->desc[0] && m->players >= 2)   /* the file's own spelling: the MULTIPLAYER screens have lower case */
            g_nmaps++;
    }
    SDL_free(list);
    for (int i = 0; i < g_nmaps; i++)   /* by name, as the game's list */
        for (int j = i + 1; j < g_nmaps; j++)
            if (SDL_strcasecmp(g_maps[j].desc, g_maps[i].desc) < 0) {
                mp_map t = g_maps[i];
                g_maps[i] = g_maps[j];
                g_maps[j] = t;
            }
    wr_log("mp: %d multiplayer maps", g_nmaps);
}

static int map_index(const char *file)
{
    for (int i = 0; i < g_nmaps; i++)
        if (!SDL_strcasecmp(g_maps[i].file, file))
            return i;
    return -1;
}

static void cfg_load(void)
{
    maps_load();
    SDL_strlcpy(g_name, wr_settings_get("mp_name", "PLAYER"), sizeof g_name);
    if (getenv("GTA2_MP_NAME"))   /* tests */
        SDL_strlcpy(g_name, getenv("GTA2_MP_NAME"), sizeof g_name);
    SDL_strlcpy(g_cfg.mmp, wr_settings_get("mp_map", ""), sizeof g_cfg.mmp);
    if (map_index(g_cfg.mmp) < 0 && g_nmaps)
        SDL_strlcpy(g_cfg.mmp, g_maps[0].file, sizeof g_cfg.mmp);
    g_cfg.type = (uint8_t)SDL_clamp(wr_settings_get_int("mp_type", 1), 1, 3);
    g_cfg.speed = (uint8_t)SDL_clamp(wr_settings_get_int("mp_speed", 1), 0, 2);
    g_cfg.police = (uint8_t)SDL_clamp(wr_settings_get_int("mp_police", 0), 0, 1);
    g_cfg.time = (uint8_t)SDL_clamp(wr_settings_get_int("mp_time", 10), 0, 60);
    g_cfg.limit = (uint32_t)SDL_max(wr_settings_get_int("mp_limit", 10), 0);
}

static void cfg_save(void)
{
    wr_settings_set("mp_map", g_cfg.mmp);
    wr_settings_set_int("mp_type", g_cfg.type);
    wr_settings_set_int("mp_speed", g_cfg.speed);
    wr_settings_set_int("mp_police", g_cfg.police);
    wr_settings_set_int("mp_time", g_cfg.time);
    wr_settings_set_int("mp_limit", (int)g_cfg.limit);
}

/* ---- the session file (step 1 -> step 2) -------------------------------------------------------------------- */

static char *session_path(char *p, size_t cap)
{
    /* GTA2_MP_SESSION: another file (tests: two games on one machine share saves/) */
    const char *e = getenv("GTA2_MP_SESSION");
    snprintf(p, cap, "%s", e && *e ? e : "");
    if (!p[0])
        snprintf(p, cap, "%s/mp_session.ini", g_wr_paths.saves);
    return p;
}

static void session_write(int host, const char *addr, int players)
{
    char p[1100];
    FILE *f = fopen(session_path(p, sizeof p), "w");
    if (!f)
        return;
    fprintf(f, "time=%lld\nrole=%s\nhost=%s\nname=%s\nplayers=%d\nmmp=%s\ntype=%d\nspeed=%d\npolice=%d\n"
               "minutes=%d\nlimit=%u\n",
            (long long)time(NULL), host ? "host" : "join", addr ? addr : "", g_name, players, g_cfg.mmp, g_cfg.type,
            g_cfg.speed, g_cfg.police, g_cfg.time, g_cfg.limit);
    fclose(f);
}

static struct { int ok, host, players; char addr[64]; } g_sess;

static int session_read(void)
{
    char p[1100], line[256];
    FILE *f = fopen(session_path(p, sizeof p), "r");
    if (!f)
        return 0;
    long long t = 0;
    memset(&g_sess, 0, sizeof g_sess);
    while (fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        char *eq = strchr(line, '=');
        if (!eq)
            continue;
        *eq = 0;
        const char *v = eq + 1;
        if (!strcmp(line, "time")) t = atoll(v);
        else if (!strcmp(line, "role")) g_sess.host = !strcmp(v, "host");
        else if (!strcmp(line, "host")) SDL_strlcpy(g_sess.addr, v, sizeof g_sess.addr);
        else if (!strcmp(line, "name")) SDL_strlcpy(g_name, v, sizeof g_name);
        else if (!strcmp(line, "players")) g_sess.players = atoi(v);
        else if (!strcmp(line, "mmp")) SDL_strlcpy(g_cfg.mmp, v, sizeof g_cfg.mmp);
        else if (!strcmp(line, "type")) g_cfg.type = (uint8_t)atoi(v);
        else if (!strcmp(line, "speed")) g_cfg.speed = (uint8_t)atoi(v);
        else if (!strcmp(line, "police")) g_cfg.police = (uint8_t)atoi(v);
        else if (!strcmp(line, "minutes")) g_cfg.time = (uint8_t)atoi(v);
        else if (!strcmp(line, "limit")) g_cfg.limit = (uint32_t)atoll(v);
    }
    fclose(f);
    long long age = (long long)time(NULL) - t;
    g_sess.ok = t && age >= 0 && age < SESSION_MAX_AGE;
    return g_sess.ok;
}

static void session_remove(void)
{
    char p[1100];
    remove(session_path(p, sizeof p));
}

void gta2_mp_init(void)
{
    g_build = GTA2_MP_PROTO;   /* the network version (gta2_mp.h), no longer a hash of the build */
    if (getenv("GTA2_MP_NETVER_TEST"))   /* tests: play another network version (the "please update" messages) */
        g_build = (uint32_t)atoi(getenv("GTA2_MP_NETVER_TEST"));
    wr_dplay_set_build(g_build);
    char ver[64];   /* named in "please update"; a dev build's "-dirty" left out (the text has 23 letters) */
    SDL_strlcpy(ver, GTA2_GIT, sizeof ver);
    char *dirty = strstr(ver, "-dirty");
    if (dirty)
        *dirty = 0;
    wr_net_set_version_text(ver);
    cfg_load();
}

/* the C runtime's environment (getenv, the runtime reads WR_* with it) and the one a restarted process inherits;
 * SDL_setenv_unsafe on Windows changes neither the CRT copy getenv reads. NULL = remove. */
static void env_set(const char *name, const char *val)
{
#if defined(_WIN32)
    _putenv_s(name, val ? val : "");
#else
    if (val)
        setenv(name, val, 1);
    else
        unsetenv(name);
#endif
}

/* tests: GTA2_MP_TEST_DIE=<s> ends this network game hard after s seconds (no goodbye: the others must time it out) */
static int die_thread(void *arg)
{
    SDL_Delay((Uint32)(uintptr_t)arg);
    wr_log("mp: test - this game dies now (GTA2_MP_TEST_DIE)");
    SDL_Delay(100);
    _Exit(3);
    return 0;
}

int gta2_mp_boot(void)
{
    /* the network game set WR_IGNORE_FOCUS for itself (below): the next normal start inherits it - undo */
    if (getenv("GTA2_MP_FOCUS_WAS")) {
        char was[8];
        SDL_strlcpy(was, getenv("GTA2_MP_FOCUS_WAS"), sizeof was);
        env_set("WR_IGNORE_FOCUS", was);
        env_set("GTA2_MP_FOCUS_WAS", NULL);
    }
    if (!session_read())
        return 0;
    g_boot = g_was_net = 1;
    wr_log("mp: network start as %s (%s), %d players, map %s", g_sess.host ? "host" : "guest",
           g_sess.host ? "" : g_sess.addr, g_sess.players, g_cfg.mmp);
    wr_wr32(0x00673E2Cu, 1);   /* the game's network flag (its "-n") */
    /* tests: the lobby's input script must not play again in the network game; GTA2_MP_INPUT = the game's own */
    char gi[512] = "";
    if (getenv("GTA2_MP_INPUT"))
        SDL_strlcpy(gi, getenv("GTA2_MP_INPUT"), sizeof gi);
    env_set("WR_INPUT", gi[0] ? gi : NULL);
    /* the game pauses when its window loses the focus; in lockstep that stops every player - a network game
     * keeps running in the background (another window, alt-tab) */
    char f[8] = "0";
    if (getenv("WR_IGNORE_FOCUS"))
        SDL_strlcpy(f, getenv("WR_IGNORE_FOCUS"), sizeof f);
    env_set("GTA2_MP_FOCUS_WAS", f);
    env_set("WR_IGNORE_FOCUS", "1");
    if (getenv("GTA2_MP_TEST_DIE") && atoi(getenv("GTA2_MP_TEST_DIE")) > 0) {
        SDL_Thread *t = SDL_CreateThread(die_thread, "mp_test_die",
                                         (void *)(uintptr_t)(atoi(getenv("GTA2_MP_TEST_DIE")) * 1000));
        if (t)
            SDL_DetachThread(t);
    }
    return 1;
}

int gta2_mp_was_network(void) { return g_was_net; }

/* ---- step 2: the game's network start (replaces the dialog) ------------------------------------------------- */

static uint32_t call_mgr(X86Ctx *ctx, uint32_t fn, int n, const uint32_t *args)
{
    ctx->r_ecx = MGR;
    return wr_call_guest(ctx, fn, n, args);
}

static uint32_t guest_wstr(const char *s)
{
    size_t n = strlen(s);
    uint32_t va = wr_heap_alloc((uint32_t)(n + 1) * 2, 1);
    for (size_t i = 0; i < n; i++)
        wr_wr16(va + 2 * (uint32_t)i, (uint8_t)s[i]);
    return va;
}

/* the UI's event callbacks (stdcall): nothing to show - the port waits on the manager's state */
static int g_kicked;
static void cb1(RECOMP_PARAMS) { (void)base; WR_RET(0, 1); }
static void cb1_kicked(RECOMP_PARAMS) { (void)base; g_kicked = 1; WR_RET(0, 1); }
static void cb2(RECOMP_PARAMS) { (void)base; WR_RET(0, 2); }
static void cb3(RECOMP_PARAMS) { (void)base; WR_RET(0, 3); }

/* the game's map list in the dialog object: entries ui+4 + i*0x518 (+0x410 the .mmp name), count ui+0x1FD64 */
static int ui_map_index(uint32_t ui, const char *mmp)
{
    int n = (int)wr_rd32(ui + 0x1FD64);
    for (int i = 0; i < n && i < 100; i++)
        if (!SDL_strcasecmp(wr_str(ui + 4 + (uint32_t)i * 0x518u + 0x410), mmp))
            return i;
    return -1;
}

static void ui_blob(uint32_t ui, int idx)
{
    uint32_t b = ui + 0x1FF84;
    for (uint32_t k = 0; k < 0x120; k += 4)
        wr_wr32(b + k, 0);
    wr_put_str(b, 0x104, g_cfg.mmp);
    wr_wr32(b + 0x104, (uint32_t)idx);
    wr_wr32(b + 0x108, g_cfg.speed);
    wr_wr32(b + 0x10C, g_cfg.limit);
    wr_wr32(b + 0x110, g_cfg.type);
    wr_wr32(b + 0x114, 0);
    wr_wr32(b + 0x118, g_cfg.police);
    wr_wr32(b + 0x11C, g_cfg.time);
}

static void fail_restart(const char *why)
{
    wr_log("mp: network start failed (%s) - starting normally", why);
    session_remove();
    wr_restart();
}

void gta2_mp_netui(X86Ctx *ctx, uint32_t ui)
{
    uint8_t *base = (uint8_t *)g_xbox_mem_offset;
    (void)base;
    if (!g_boot) {   /* "-n" without the port's lobby: there is no dialog to show */
        wr_log("mp: a network start without a session (use MULTIPLAYER in the main menu)");
        ctx->r_eax = 0;
        return;
    }
    session_remove();   /* used once */
    /* the game's own desync check on (do_sync_check, every machine alike - the 31-byte join block compares it):
     * each tick's input dword1 then carries a check value (gta2_mp_sync_value), a mismatch ends the game
     * (gta2_mp_desync) instead of the original's fatal error 0x7EC */
    wr_wr8(0x005EADA8u, 1);
    static const struct { uint32_t setter; void (*cb)(RECOMP_PARAMS); } k_cbs[] = {
        { 0x00409620u, cb2 },        /* ev5 sessions (ctx, p) */
        { 0x004099B0u, cb3 },        /* ev2 joined (ctx, name, data) */
        { 0x00409AC0u, cb2 },        /* ev3 left (ctx, name) */
        { 0x00409AE0u, cb1_kicked }, /* ev1 kicked (ctx) */
        { 0x00409B90u, cb2 },        /* ev6 ping */
        { 0x00409D70u, cb2 },        /* ev7 chat */
        { 0x00409DE0u, cb2 },        /* ev8 settings */
        { 0x00409E90u, cb1 },        /* ev9 start (ctx) */
    };
    for (size_t i = 0; i < sizeof k_cbs / sizeof k_cbs[0]; i++) {
        uint32_t a[2] = { wr_thunk_for(k_cbs[i].cb, "mp: ui event"), ui };
        call_mgr(ctx, k_cbs[i].setter, 2, a);
    }
    uint32_t name_w = guest_wstr(g_name);
    uint32_t none = wr_heap_alloc(8, 1);   /* {ptr 0, size 0} */
    if (g_sess.host) {
        int idx = ui_map_index(ui, g_cfg.mmp);
        if (idx < 0)
            fail_restart("the map is not in the game's list");
        wr_wr32(ui + 0x20088, (uint32_t)idx);
        ui_blob(ui, idx);
        char sn[48];
        snprintf(sn, sizeof sn, "%s'S GAME", g_name);
        uint32_t sess_w = guest_wstr(sn), blob = wr_heap_alloc(8, 1);
        wr_wr32(blob, ui + 0x1FF84);
        wr_wr32(blob + 4, 0x120);
        uint32_t a[4] = { sess_w, name_w, blob, none };
        if (!call_mgr(ctx, 0x0040A5B0u, 4, a))
            fail_restart("could not open the session");
        uint32_t t0 = wr_time_ms(), last = 0;
        for (;;) {
            call_mgr(ctx, 0x0040C380u, 0, NULL);
            int n = (int)call_mgr(ctx, 0x00409F90u, 0, NULL);
            uint32_t el = wr_time_ms() - t0;
            if (n != (int)last) {
                wr_log("mp: %d of %d players in", n, g_sess.players);
                last = (uint32_t)n;
            }
            if (n >= g_sess.players || (el > 45000 && n >= 2))
                break;
            if (el > 90000)
                fail_restart("the other players did not come");
            SDL_Delay(10);
        }
        call_mgr(ctx, 0x0040C380u, 0, NULL);
        SDL_Delay(100);
        call_mgr(ctx, 0x0040AB90u, 0, NULL);   /* START */
        wr_log("mp: started with %d players", (int)call_mgr(ctx, 0x00409F90u, 0, NULL));
        ctx->r_eax = 1;
        return;
    }
    /* guest: the host's session (only that address is listed), join, wait for START */
    wr_dplay_set_target(g_sess.addr);
    uint32_t t0 = wr_time_ms();
    for (;;) {
        call_mgr(ctx, 0x0040C380u, 0, NULL);   /* state 1: EnumSessions every second */
        int n = (int)wr_rd32(MGR + 0x5C0);
        if (n > 0)
            break;
        if (wr_time_ms() - t0 > 60000)
            fail_restart("the host's game did not appear");
        SDL_Delay(20);
    }
    uint32_t out = wr_heap_alloc(8, 1);
    uint32_t a[4] = { 0, name_w, none, out };
    if (!call_mgr(ctx, 0x0040B8F0u, 4, a))
        fail_restart("could not join");
    wr_log("mp: joined, waiting for the start");
    t0 = wr_time_ms();
    while (wr_rd32(MGR + 0x44) != 2) {   /* state 2 = START received */
        call_mgr(ctx, 0x0040C380u, 0, NULL);
        if (g_kicked)
            fail_restart("the host removed us");
        if (wr_rd32(MGR + 0x44) == 1)
            fail_restart("the session ended");
        if (wr_time_ms() - t0 > 120000)
            fail_restart("no start from the host");
        SDL_Delay(10);
    }
    /* the settings as the host has them (the group data), the map from our own list */
    uint32_t gd = wr_rd32(MGR + 0x86C);
    if (gd) {
        for (uint32_t k = 0; k < 0x120; k += 4)
            wr_wr32(ui + 0x1FF84 + k, wr_rd32(gd + k));
        SDL_strlcpy(g_cfg.mmp, wr_str(gd), sizeof g_cfg.mmp);
    }
    int idx = ui_map_index(ui, g_cfg.mmp);
    if (idx < 0)
        fail_restart("we do not have the host's map");
    wr_wr32(ui + 0x20088, (uint32_t)idx);
    wr_wr32(ui + 0x1FF84 + 0x104, (uint32_t)idx);
    wr_log("mp: the host started (map %s)", g_cfg.mmp);
    ctx->r_eax = 1;
}

/* ---- step 1: the lobby ------------------------------------------------------------------------------------- */

enum { ST_IDLE, ST_JOINING, ST_LOBBY };
static wr_net *g_net;
static int g_state, g_host;
static char g_host_addr[64];   /* the address we joined (a guest's way back in step 2) */
static char g_msg[128];
static uint32_t g_msg_ms;
static char g_code[24];        /* JOIN WITH CODE being typed (or an address "192.168.1.20:27820") */

static void say(const char *m)
{
    SDL_strlcpy(g_msg, m, sizeof g_msg);
    g_msg_ms = wr_time_ms();
    wr_log("mp: %s", m);
}

static void cfg_put(uint8_t *b)
{
    memcpy(b, g_cfg.mmp, 64);
    b[64] = g_cfg.type, b[65] = g_cfg.speed, b[66] = g_cfg.police, b[67] = g_cfg.time;
    memcpy(b + 68, &g_cfg.limit, 4);
}

static void cfg_get(const uint8_t *b, int len)
{
    if (len < 72)
        return;
    memcpy(g_cfg.mmp, b, 64);
    g_cfg.mmp[63] = 0;
    g_cfg.type = b[64], g_cfg.speed = b[65], g_cfg.police = b[66], g_cfg.time = b[67];
    memcpy(&g_cfg.limit, b + 68, 4);
}

/* while a lobby is open the game keeps running without the focus (a paused menu would let the others time out);
 * a value the user / a test set before the start stays */
static void focus_keep(int on)
{
    static int user = -1;
    if (user < 0)
        user = getenv("WR_IGNORE_FOCUS") && getenv("WR_IGNORE_FOCUS")[0] == '1';
    env_set("WR_IGNORE_FOCUS", on || user ? "1" : "0");
}

static void lobby_close(void)
{
    focus_keep(0);
    if (g_net) {
        if (g_host)
            wr_net_nat_stop();
        wr_net_close(g_net);
    }
    g_net = NULL;
    g_state = ST_IDLE;
    g_host = 0;
}

static void push_cfg(void)
{
    if (g_net && g_host) {
        uint8_t b[72];
        cfg_put(b);
        wr_net_set_sdata(g_net, b, sizeof b);
    }
    cfg_save();
}

static void go(void)
{
    int n = wr_net_count(g_net);
    wr_log("mp: GO with %d players", n);
    if (g_host) {
        uint8_t b[2] = { 'G', (uint8_t)n };
        wr_net_send(g_net, 0, b, 2, 1);
        uint32_t end = wr_time_ms() + 400;   /* the GO out to everyone before we go */
        while ((int32_t)(wr_time_ms() - end) < 0) {
            wr_net_event e;
            while (wr_net_poll(g_net, &e)) {
            }
            SDL_Delay(5);
        }
    }
    session_write(g_host, g_host ? "" : g_host_addr, n);
    lobby_close();
    wr_restart();
}

void gta2_mp_open(void)
{
    cfg_load();
    wr_net_lan_start();
}

static void join(const char *addr);

/* tests: GTA2_MP_AUTO=host | join:<address> opens the lobby by itself once the main menu shows (no key timing);
 * GTA2_MP_AUTOSTART=<n>: the host starts once n players are in */
int gta2_mp_auto_pending(void)
{
    static int done;
    const char *a = getenv("GTA2_MP_AUTO");
    if (done || g_boot || !a || !*a)
        return 0;
    done = 1;
    return 1;
}

void gta2_mp_auto_run(void)
{
    const char *a = getenv("GTA2_MP_AUTO");
    if (!a)
        return;
    wr_log("mp: test auto %s", a);
    if (!strcmp(a, "host"))
        gta2_mp_line_enter(MPL_HOST);
    else if (!strncmp(a, "join:", 5))
        join(a + 5);
}

void gta2_mp_tick(void)
{
    if (!g_net)
        return;
    {
        const char *as = getenv("GTA2_MP_AUTOSTART");
        if (g_host && as && wr_net_count(g_net) >= atoi(as) && atoi(as) >= 2) {
            static uint32_t since;
            if (!since)
                since = wr_time_ms();
            else if (wr_time_ms() - since > 3000) {   /* a moment in the lobby first (the picture) */
                go();
                return;
            }
        }
    }
    wr_net_event e;
    while (wr_net_poll(g_net, &e)) {
        switch (e.kind) {
        case WR_NET_EV_CONNECTED:
            g_state = ST_LOBBY;
            cfg_get(e.data, e.len);
            say("JOINED");
            break;
        case WR_NET_EV_FAILED: {
            char m[128];
            if (e.reason == WR_NET_FAIL_VERSION && e.data && e.len > 1)   /* the host's text: who has to update */
                snprintf(m, sizeof m, "%.*s", e.len, (const char *)e.data);
            else
            snprintf(m, sizeof m, "%s", e.reason == WR_NET_FAIL_VERSION ? "A DIFFERENT GAME VERSION" :
                                        e.reason == WR_NET_FAIL_FULL ? "THE GAME IS FULL" :
                                        e.reason == WR_NET_FAIL_STARTED ? "THE GAME HAS STARTED" : "NO ANSWER");
            lobby_close();
            say(m);
            return;
        }
        case WR_NET_EV_SDATA: cfg_get(e.data, e.len); break;
        case WR_NET_EV_JOINED:
            if (g_host)
                wr_log("mp: '%s' joined", wr_net_peer_name(g_net, e.peer));
            break;
        case WR_NET_EV_LEFT:
            if (!g_host && e.peer == 1) {
                lobby_close();
                say("THE HOST LEFT");
                return;
            }
            break;
        case WR_NET_EV_DATA:
            if (!g_host && e.peer == 1 && e.len >= 1 && e.data[0] == 'G') {
                go();
                return;
            }
            break;
        default: break;
        }
    }
}

int gta2_mp_page(void) { return g_state == ST_LOBBY ? MPP_LOBBY : MPP_MAIN; }

static wr_net_lan_entry g_lan[8];
static int g_nlan;

int gta2_mp_lines(int page, int *ids, int max)
{
    int n = 0;
#define ADD(x) do { if (n < max) ids[n++] = (x); } while (0)
    if (page == MPP_MAIN) {
        ADD(MPL_NAME);
        ADD(MPL_HOST);
        ADD(MPL_CODE);
        if (g_msg[0] && wr_time_ms() - g_msg_ms < 6000)
            ADD(MPL_MSG | MPL_HEAD);
        ADD(MPL_LAN_HEAD | MPL_HEAD);
        g_nlan = wr_net_lan_list(g_lan, 8);
        int shown = 0;
        for (int i = 0; i < g_nlan; i++)
            {   /* other network versions too: marked, joining one says who has to update */
                ADD(MPL_LAN0 + i);
                shown++;
            }
        if (!shown)
            ADD(MPL_SEARCHING | MPL_HEAD);
    } else {
        ADD(g_host ? MPL_INVITE : MPL_HOSTNAME);
        ADD(MPL_MAP);
        ADD(MPL_TYPE);
        ADD(MPL_LIMIT);
        ADD(MPL_TIME);
        ADD(MPL_SPEED);
        ADD(MPL_COPS);
        ADD(MPL_PLAYERS_HEAD | MPL_HEAD);
        for (int i = 1; i <= WR_NET_MAX_PEERS; i++)
            if (wr_net_peer_on(g_net, i) || i == wr_net_self(g_net))
                ADD(MPL_PLAYER0 + i);
        ADD(MPL_START);
        ADD(MPL_LEAVE);
    }
#undef ADD
    return n;
}

static const mp_map *cur_map(void)
{
    int i = map_index(g_cfg.mmp);
    return i >= 0 ? &g_maps[i] : NULL;
}

const char *gta2_mp_line_label(int id)
{
    static char buf[8][48];
    static int k;
    char *b = buf[k = (k + 1) & 7];
    id &= ~MPL_HEAD;
    switch (id) {
    case MPL_NAME: return "YOUR NAME";
    case MPL_HOST: return "HOST A GAME";
    case MPL_CODE: return "JOIN WITH A CODE";
    case MPL_LAN_HEAD: return "GAMES ON YOUR NETWORK";
    case MPL_SEARCHING: return "SEARCHING...";
    case MPL_INVITE: return "JOIN CODE";
    case MPL_HOSTNAME: return "HOST";
    case MPL_MAP: return "AREA";
    case MPL_TYPE: return "GAME TYPE";
    case MPL_LIMIT: return g_cfg.type == 2 ? "POINTS TO WIN" : g_cfg.type == 3 ? "TAG LIMIT" : "FRAGS TO WIN";
    case MPL_TIME: return "TIME LIMIT";
    case MPL_SPEED: return "GAME SPEED";
    case MPL_COPS: return "COPS";
    case MPL_PLAYERS_HEAD: {
        const mp_map *m = cur_map();
        snprintf(b, 48, "PLAYERS %d / %d", wr_net_count(g_net), m ? m->players : MAXP);
        return b;
    }
    case MPL_START: return g_host ? "START GAME" : "WAITING FOR THE HOST";
    case MPL_LEAVE: return "LEAVE";
    case MPL_MSG: return g_msg;
    default: break;
    }
    if (id >= MPL_PLAYER0 && id < MPL_PLAYER0 + 0x100) {
        int p = id - MPL_PLAYER0;
        snprintf(b, 48, "%s", p == wr_net_self(g_net) ? g_name : wr_net_peer_name(g_net, p));
        for (char *c = b; *c; c++)
            *c = (char)SDL_toupper((unsigned char)*c);
        return b;
    }
    if (id >= MPL_LAN0 && id < MPL_LAN0 + 8) {
        snprintf(b, 48, "%s", g_lan[id - MPL_LAN0].name);
        for (char *c = b; *c; c++)
            *c = (char)SDL_toupper((unsigned char)*c);
        return b;
    }
    return "";
}

static int g_edit;   /* 0 none, 1 name, 2 code */
static int g_edit_pos;

void gta2_mp_line_value(int id, char *v, size_t cap)
{
    v[0] = 0;
    const mp_map *m = cur_map();
    switch (id) {
    case MPL_NAME: snprintf(v, cap, "%s%s", g_name, g_edit == 1 && (wr_time_ms() / 400) & 1 ? "_" : ""); break;
    case MPL_CODE: snprintf(v, cap, "%s%s", g_code, g_edit == 2 && (wr_time_ms() / 400) & 1 ? "_" : ""); break;
    case MPL_INVITE: {
        char pub[48] = "", meth[16], code[16];
        int st = wr_net_nat_state(pub, sizeof pub, meth, sizeof meth);
        char lan[48];
        if (st == WR_NET_NAT_WORKING)
            snprintf(v, cap, "...");
        else if (pub[0] && wr_net_code_make(pub, code, sizeof code))
            snprintf(v, cap, "%s%s", code, st == WR_NET_NAT_OPEN ? "" : " (LAN ONLY?)");
        else if (wr_net_local_addr(lan, sizeof lan))
            snprintf(v, cap, "LAN ONLY");
        break;
    }
    case MPL_HOSTNAME: snprintf(v, cap, "%s", wr_net_peer_name(g_net, 1)); break;
    case MPL_MAP: snprintf(v, cap, "%s", m ? m->desc : "?"); break;
    case MPL_TYPE: snprintf(v, cap, "%s", g_cfg.type == 2 ? "POINTS" : g_cfg.type == 3 ? "TAG" : "FRAGS"); break;
    case MPL_LIMIT: if (g_cfg.limit) snprintf(v, cap, "%u", g_cfg.limit); else snprintf(v, cap, "NONE"); break;
    case MPL_TIME: if (g_cfg.time) snprintf(v, cap, "%d MIN", g_cfg.time); else snprintf(v, cap, "NONE"); break;
    case MPL_SPEED: snprintf(v, cap, "%s", (const char *[]){ "SLOW", "NORMAL", "FAST" }[g_cfg.speed % 3]); break;
    case MPL_COPS: snprintf(v, cap, "%s", g_cfg.police ? "ON" : "OFF"); break;
    case MPL_START:
        if (g_host) {
            int n = wr_net_count(g_net);
            if (n < 2)
                snprintf(v, cap, "WAITING FOR PLAYERS");
            else if (m && n > m->players)
                snprintf(v, cap, "AREA IS FOR %d", m->players);
        }
        break;
    default:
        if (id >= MPL_PLAYER0 && id < MPL_PLAYER0 + 0x100) {
            int p = id - MPL_PLAYER0;
            int rtt = wr_net_peer_rtt(g_net, p);
            if (p == 1)
                snprintf(v, cap, "HOST");
            else if (p == wr_net_self(g_net))
                snprintf(v, cap, "YOU");
            else if (rtt >= 0)
                snprintf(v, cap, "%d MS", rtt);
        } else if (id >= MPL_LAN0 && id < MPL_LAN0 + 8) {
            wr_net_lan_entry *e = &g_lan[id - MPL_LAN0];
            if (e->started)
                snprintf(v, cap, "PLAYING");
            else
                snprintf(v, cap, "%d / %d", e->players, e->max_players);
        }
        break;
    }
}

int gta2_mp_line_change(int id, int d)
{
    if (g_net)   /* the settings are chosen before HOST; a running lobby keeps them */
        return 0;
    switch (id) {
    case MPL_MAP: {
        int i = map_index(g_cfg.mmp);
        if (!g_nmaps)
            return 0;
        i = ((i < 0 ? 0 : i) + d + g_nmaps) % g_nmaps;
        SDL_strlcpy(g_cfg.mmp, g_maps[i].file, sizeof g_cfg.mmp);
        break;
    }
    case MPL_TYPE: g_cfg.type = (uint8_t)((g_cfg.type - 1 + d + 3) % 3 + 1); break;
    case MPL_LIMIT: {
        int step = g_cfg.type == 2 ? 1000 : 1;
        int v = (int)g_cfg.limit + d * step;
        g_cfg.limit = (uint32_t)SDL_clamp(v, 0, g_cfg.type == 2 ? 1000000 : 99);
        break;
    }
    case MPL_TIME: g_cfg.time = (uint8_t)SDL_clamp((int)g_cfg.time + d, 0, 60); break;
    case MPL_SPEED: g_cfg.speed = (uint8_t)((g_cfg.speed + d + 3) % 3); break;
    case MPL_COPS: g_cfg.police = !g_cfg.police; break;
    default: return 0;
    }
    push_cfg();
    return 1;
}

static void join(const char *addr)
{
    lobby_close();
    SDL_strlcpy(g_host_addr, addr, sizeof g_host_addr);
    g_net = wr_net_join(addr, g_name, g_build);
    if (!g_net) {
        say("NOT A VALID ADDRESS");
        return;
    }
    g_state = ST_JOINING;
    focus_keep(1);
    say("JOINING...");
}

int gta2_mp_line_enter(int id)
{
    switch (id) {
    case MPL_NAME: g_edit = 1; g_edit_pos = (int)strlen(g_name); return 1;
    case MPL_CODE: g_edit = 2; g_edit_pos = (int)strlen(g_code); return 1;
    case MPL_HOST: {
        lobby_close();
        char sn[48];
        snprintf(sn, sizeof sn, "%s'S GAME", g_name);
        uint8_t b[72];
        cfg_put(b);
        g_net = wr_net_host(0, sn, g_build, MAXP, b, sizeof b);
        if (!g_net) {
            say("COULD NOT HOST (NO UDP PORT)");
            return 0;
        }
        g_host = 1;
        g_state = ST_LOBBY;
        focus_keep(1);
        wr_net_nat_start(wr_net_port(g_net));
        return 1;
    }
    case MPL_START: {
        if (!g_host)
            return 0;
        const mp_map *m = cur_map();
        int n = wr_net_count(g_net);
        if (n < 2 || !m || n > m->players)
            return 0;
        go();
        return 1;
    }
    case MPL_LEAVE: gta2_mp_back(); return 1;
    default: break;
    }
    if (id >= MPL_LAN0 && id < MPL_LAN0 + 8) {
        wr_net_lan_entry *e = &g_lan[id - MPL_LAN0];
        if (e->started)
            return 0;
        join(e->addr);
        return 1;
    }
    return 0;
}

void gta2_mp_back(void)
{
    if (g_net)
        say(g_host ? "GAME CLOSED" : "LEFT THE GAME");
    lobby_close();
}

int gta2_mp_editing(void) { return g_edit != 0; }
int gta2_mp_edit_kind(void) { return g_edit; }
static char g_edit_inject;   /* a key of the on-screen keyboard (gta2_osk.c), typed at the next step */
void gta2_mp_edit_inject(char c) { g_edit_inject = c; }

/* ---- for the MULTIPLAYER screens (gta2_mpui.c) --------------------------------------------------------------- */

int gta2_mp_state(void) { return g_state; }
int gta2_mp_is_host(void) { return g_host; }
const char *gta2_mp_name(void) { return g_name; }
const char *gta2_mp_code_text(void) { return g_code; }
void gta2_mp_code_clear(void) { g_code[0] = 0; }

const char *gta2_mp_message(void)
{
    return g_msg[0] && wr_time_ms() - g_msg_ms < 6000 ? g_msg : NULL;
}

int gta2_mp_map_count(void) { return g_nmaps; }
int gta2_mp_map_cur(void) { return map_index(g_cfg.mmp); }

int gta2_mp_map_info(int i, char *desc, size_t dcap, int *players, char *gmp, size_t gcap, char *sty, size_t scap)
{
    if (i < 0 || i >= g_nmaps)
        return 0;
    const mp_map *m = &g_maps[i];
    if (desc)
        SDL_strlcpy(desc, m->desc, dcap);
    if (players)
        *players = m->players;
    if (gmp || sty) {   /* the .mmp's GMPFile / STYFile, as guest paths "data\..." */
        char p[1400], line[256];
        snprintf(p, sizeof p, "%s/data/%s", g_wr_paths.game, m->file);
        FILE *f = fopen(p, "r");
        if (gmp && gcap) gmp[0] = 0;
        if (sty && scap) sty[0] = 0;
        while (f && fgets(line, sizeof line, f)) {
            line[strcspn(line, "\r\n")] = 0;
            char *eq = strchr(line, '=');
            if (!eq)
                continue;
            *eq = 0;
            char *k = line, *v = eq + 1;
            for (char *e = eq - 1; e >= k && (*e == ' ' || *e == '\t'); e--)
                *e = 0;
            while (*v == ' ' || *v == '\t')
                v++;
            if (gmp && !SDL_strcasecmp(k, "GMPFile"))
                snprintf(gmp, gcap, "data\\%s", v);
            else if (sty && !SDL_strcasecmp(k, "STYFile"))
                snprintf(sty, scap, "data\\%s", v);
        }
        if (f)
            fclose(f);
    }
    return 1;
}

/* the players in the lobby: ids (1 = the host), names, round trip ms (-1 unknown / ourselves) */
int gta2_mp_players(int *ids, char (*names)[WR_NET_NAME], int *rtt, int max)
{
    int n = 0;
    for (int i = 1; i <= WR_NET_MAX_PEERS && n < max && g_net; i++) {
        int self = i == wr_net_self(g_net);
        if (!wr_net_peer_on(g_net, i) && !self)
            continue;
        ids[n] = i;
        SDL_strlcpy(names[n], self ? g_name : wr_net_peer_name(g_net, i), WR_NET_NAME);
        rtt[n] = self ? -1 : wr_net_peer_rtt(g_net, i);
        n++;
    }
    return n;
}
int gta2_mp_self(void) { return g_net ? wr_net_self(g_net) : 0; }
int gta2_mp_count(void) { return g_net ? wr_net_count(g_net) : 0; }

/* the LAN games, other network versions too (the list marks them; gta2_mp_netver) */
int gta2_mp_lan(wr_net_lan_entry *out, int max)
{
    wr_net_lan_entry all[16];
    int n = wr_net_lan_list(all, 16), k = 0;
    for (int i = 0; i < n && k < max; i++)
        out[k++] = all[i];
    return k;
}
uint32_t gta2_mp_netver(void) { return g_build; }

/* ---- OUT OF SYNC (maintainer 2026-12-05) -----------------------------------------------------------------------
 * Every tick each machine puts a check value into its input's dword1 (the original: random(100), the RNG only): ours
 * also folds in the game RNG's state and every player ped's position, so a world that drifted apart is caught even
 * where no random number differs. The game compares the dword1 of all players each tick (0x004622B7); on a
 * mismatch the hook below takes the place of the fatal error: a message for a few seconds, then the game ends on
 * every machine (all of them see the same mismatch at the same tick) and the port starts normally again. */
static uint32_t g_desync_ms;

static uint32_t fnv(uint32_t h, uint32_t v)
{
    for (int i = 0; i < 4; i++, v >>= 8)
        h = (h ^ (v & 0xFF)) * 16777619u;
    return h;
}

/* hook after 0x00462481 (mov [esi+0x6626FC], ecx: this machine's dword1 = random(100)) */
void gta2_mp_sync_value(RECOMP_PARAMS)
{
    uint32_t h = 2166136261u;
    h = fnv(h, wr_rd32(0x00663764u));   /* the game RNG (sub_00472E00's object) */
    h = fnv(h, wr_rd32(0x00663768u));
    uint32_t g = wr_rd32(0x005EB4FCu);
    for (int i = 0; g && i < 6; i++) {
        uint32_t p = wr_rd32(g + 4 + 4 * (uint32_t)i);
        uint32_t ped = p && wr_mem_valid(p, 0x2D0) ? wr_rd32(p + 0x2C4) : 0;
        if (ped && wr_mem_valid(ped, 0x1B8)) {
            h = fnv(h, wr_rd32(ped + 0x1AC));
            h = fnv(h, wr_rd32(ped + 0x1B0));
            h = fnv(h, wr_rd32(ped + 0x1B4));
        }
    }
    static uint32_t ticks;   /* tests: GTA2_MP_DESYNC_TEST=<tick> - this machine's value goes wrong from that tick on */
    const char *t = getenv("GTA2_MP_DESYNC_TEST");
    if (t && ++ticks >= (uint32_t)atoi(t))
        h ^= 1;
    wr_wr32(ctx->r_esi + 0x006626FCu, wr_rd32(ctx->r_esi + 0x006626FCu) ^ (h & 0x7FFFFFFFu));
}

/* hook at 0x004622CF (the dword1 mismatch, before the fatal error 0x7EC): on_true skips the error */
int gta2_mp_desync(RECOMP_PARAMS)
{
    if (!g_desync_ms) {
        g_desync_ms = wr_time_ms() | 1;
        wr_log("mp: OUT OF SYNC - check value 0x%08X, ours 0x%08X (slot %u); the game ends", ctx->r_eax, ctx->r_ecx,
               wr_rd32(0x00662780u));
    }
    return 1;
}

int gta2_mp_desync_state(void)
{
    if (!g_desync_ms)
        return 0;
    return wr_time_ms() - g_desync_ms < 4000 ? 1 : 2;
}

void gta2_mp_join_addr(const char *addr) { join(addr); }

/* the host's address for others: the public one once the router answered (open = 1 if a port mapping worked),
 * else this machine's LAN address; 0 while still asking */
int gta2_mp_invite(char *addr, size_t cap, int *open, int *lan_only)
{
    char pub[48] = "", meth[16];
    int st = wr_net_nat_state(pub, sizeof pub, meth, sizeof meth);
    *open = st == WR_NET_NAT_OPEN;
    *lan_only = 0;
    if (st == WR_NET_NAT_WORKING)
        return 0;
    if (pub[0] && st == WR_NET_NAT_OPEN) {
        SDL_strlcpy(addr, pub, cap);
        return 1;
    }
    char lan[48];
    if (!g_net || !wr_net_local_addr(lan, sizeof lan))
        return 0;
    snprintf(addr, cap, "%s:%u", lan, wr_net_port(g_net));
    *lan_only = 1;
    return 1;
}

void gta2_mp_edit_begin(int which)   /* 1 the name, 2 the letter code */
{
    g_edit = which;
    g_edit_pos = (int)strlen(which == 1 ? g_name : g_code);
}

/* 1 if typing c after s still gives a code or an address (JOIN WITH A CODE) */
static int code_accepts(const char *s, char c)
{
    int letters = 0, digits_only = 1, dots = 0, colon = 0, run = 0;
    for (const char *p = s; *p; p++) {
        if (*p == '-')
            continue;
        if (*p == '.') { dots++; run = 0; continue; }
        if (*p == ':') { colon = 1; run = 0; continue; }
        letters++;
        run++;
        if (*p < '0' || *p > '9')
            digits_only = 0;
    }
    int address = dots || colon;
    if (c == '.')
        return digits_only && !strchr(s, '-') && !colon && dots < 3 && run > 0;
    if (c == ':')
        return digits_only && !strchr(s, '-') && !colon && dots == 3 && run > 0;
    if (address)   /* an address: digits only, up to 3 per group, 5 for the port */
        return c >= '0' && c <= '9' && run < (colon ? 5 : 3);
    return letters < 12;
}

/* typing: letters / digits from the keyboard (DirectInput codes), pad: up / down change the letter at the end */
void gta2_mp_edit_step(const uint8_t *dik, int left, int right, int up, int down, int enter, int esc)
{
    static uint8_t prev[256];
    static const char k_row[] = "QWERTYUIOP";       /* 0x10.. */
    static const char k_row2[] = "ASDFGHJKL";       /* 0x1E.. */
    static const char k_row3[] = "ZXCVBNM";         /* 0x2C.. */
    static const char k_dig[] = "1234567890";       /* 0x02.. */
    static const char k_pick[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-";
    char *s = g_edit == 1 ? g_name : g_code;
    int cap = g_edit == 1 ? (int)sizeof g_name - 1 : (int)sizeof g_code - 1;
    int n = (int)strlen(s);
    char add = 0;
    /* the keyboard itself (maintainer 2026-12-05): the menu's state has W A S D as the arrows (the walking keys), so
     * they moved instead of typing. Delete / Backspace (and the pad's Square, Delete in the menu's state) remove the
     * last character; Left no longer does. A typing key held: the arrows this step are its echo. */
    uint8_t st[256];
    wr_keys_keyboard_dik(st);
    if (gta2_typed_held())
        st[gta2_typed_held()] |= 0x80;   /* Android's keyboard (gta2_manual.c) */
    st[0xD3] |= dik[0xD3];
    st[0x0E] |= dik[0x0E];
    {   /* Backspace / Delete straight from SDL: with KEYBOARD MODERN Backspace is the keyboard pad's BACK */
        int nk = 0;
        const bool *ks = SDL_GetKeyboardState(&nk);
        if (ks && SDL_SCANCODE_BACKSPACE < nk && ks[SDL_SCANCODE_BACKSPACE]) st[0x0E] = 0x80;
        if (ks && SDL_SCANCODE_DELETE < nk && ks[SDL_SCANCODE_DELETE]) st[0xD3] = 0x80;
    }
    dik = st;
    int typing_held = 0;
    for (int c = 0x02; c < 0x54; c++)
        if ((st[c] & 0x80) && c != 0x0E && c != 0x1C && c != 0x1D && c != 0x2A && c != 0x36 && c != 0x38 && c != 0x0F)
            typing_held = 1;
    if (typing_held)
        left = right = up = down = 0;
    (void)left;
    for (int c = 0; c < 256 && !add; c++) {
        if (!(dik[c] & 0x80) || (prev[c] & 0x80))
            continue;
        if (c >= 0x10 && c < 0x10 + 10) add = k_row[c - 0x10];
        else if (c >= 0x1E && c < 0x1E + 9) add = k_row2[c - 0x1E];
        else if (c >= 0x2C && c < 0x2C + 7) add = k_row3[c - 0x2C];
        else if (c >= 0x02 && c < 0x02 + 10) add = k_dig[c - 0x02];
        else if (c == 0x0C) add = '-';
        else if ((c == 0x34 || c == 0x53) && g_edit == 2) add = '.';   /* an IP address typed as the code */
        else if (c == 0x27 && g_edit == 2) add = ':';
        else if (c == 0x39 && g_edit == 1) add = ' ';
        else if (c == 0x0E || c == 0xD3) add = '\b';
    }
    int ctrl = (dik[0x1D] | dik[0x9D]) & 0x80;
    if (ctrl && (dik[0x2F] & 0x80) && !(prev[0x2F] & 0x80) && SDL_HasClipboardText()) {   /* Ctrl+V */
        char *t = SDL_GetClipboardText();
        for (const char *c = t; c && *c && n < cap; c++)
            if (SDL_isalnum((unsigned char)*c) || *c == '-')
                s[n++] = (char)SDL_toupper((unsigned char)*c);
        s[n] = 0;
        SDL_free(t);
        add = 0;
    } else if (ctrl) {
        add = 0;
    }
    memcpy(prev, dik, 256);
    if (g_edit_inject) {   /* the on-screen keyboard's key */
        if (!add)
            add = g_edit_inject;
        g_edit_inject = 0;
    }
    /* only what makes a code or an address (maintainer 2026-12-05): a code is 12 letters / digits (the dashes come by
     * themselves), an address digits and dots (four groups of up to 3) and one ':' with up to 5 digits after the
     * fourth group. '.' / ':' only start an address while nothing but digits was typed. */
    if (g_edit == 2 && add && add != '\b' && !code_accepts(s, add))
        add = 0;
    if (g_edit == 2 && right && !code_accepts(s, 'A'))
        right = 0;
    if (add == '\b') {
        if (n)
            s[--n] = 0;
    } else if (add && n < cap) {
        s[n++] = add;
        s[n] = 0;
    } else if ((up || down) && n) {   /* the pad: the last letter up / down */
        const char *p = strchr(k_pick, s[n - 1]);
        int i = p ? (int)(p - k_pick) : 0, m = (int)sizeof k_pick - 1;
        s[n - 1] = k_pick[(i + (up ? 1 : m - 1)) % m];
    } else if (right && n < cap) {   /* the pad: one letter more */
        s[n++] = 'A';
        s[n] = 0;
    } else {
        add = 0;
    }
    /* JOIN WITH A CODE: the dash follows by itself after four (maintainer 2026-12-05: XXXX-XXXX-XXXX); an address
     * ("192.168...") gets none. A deleted letter takes the dash before it along. */
    if (g_edit == 2 && !strchr(s, '.') && !strchr(s, ':')) {
        n = (int)strlen(s);
        if (add == '\b') {
            if (n && s[n - 1] == '-')
                s[--n] = 0;
        } else if (add || right) {   /* the letters again in fours, a dash after a full four */
            char t[sizeof g_code];
            int k = 0, letters = 0;
            for (int i = 0; i < n && k < cap; i++) {
                if (s[i] == '-')
                    continue;
                if (letters && letters % 4 == 0 && letters <= 8 && k < cap)
                    t[k++] = '-';
                t[k++] = s[i];
                letters++;
            }
            if ((letters == 4 || letters == 8) && k < cap)
                t[k++] = '-';
            t[k] = 0;
            SDL_strlcpy(s, t, (size_t)cap + 1);
        }
    }
    if (enter || esc) {
        int was = g_edit;
        g_edit = 0;
        if (was == 1) {
            if (!g_name[0])
                SDL_strlcpy(g_name, "PLAYER", sizeof g_name);
            wr_settings_set("mp_name", g_name);
        } else if (enter && g_code[0]) {
            char addr[64];
            if (wr_net_code_parse(g_code, addr, sizeof addr))
                join(addr);
            else if (strchr(g_code, '.'))
                join(g_code);
            else
                say("NOT A VALID CODE");
        }
    }
}
