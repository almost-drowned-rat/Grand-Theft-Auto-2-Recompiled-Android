/*
 * GTA 2 recomp - FRAME RATE 60 / 120 INTERPOLATED (M4b, docs/re/framerate.md section 7).
 *
 * The game's logic stays a fixed 30.3 Hz tick (33 ms). With 60 / 120 the port
 * owns the in-game draws: frames come on an even grid (the display's refresh
 * with V-SYNC, else 1 / FRAME RATE), and each one shows the world at its own
 * moment between the last two ticks. For the draw only, and put back right
 * after it, so the logic never sees them:
 *  - the render camera (player+0x14C): x / y / height / zoom (+0x98..+0xA4),
 *    with its projection and view rects made again for the blend (sub_0041E7A0);
 *  - every drawn sprite: x / y / z (+0x14..+0x1C) and heading (+0x00, 1440 a
 *    turn, the short way round), with its corner caches ([spr+4], [spr+0xC])
 *    rebuilt for the blend and restored afterwards.
 * A sprite is known by its pointer; a new sprite from the pool (sub_00421000)
 * starts without history, so a reused slot never slides from the old object.
 * Jumps (respawn, teleport, a camera cut) are drawn as they are.
 * The blend comes from the game's own tick schedule (0x662748, catch-up mode:
 * +33 ms a tick), not from when a tick happened to run.
 * Animation frames, the HUD, timers and lighting stay per tick. The picture
 * lags the logic by one tick (33 ms) - the price of interpolating instead of
 * guessing ahead.
 */
#include "wr.h"
#include "gta2_options.h"
#include "gta2_framerate.h"
#include "gta2_wheel.h"
#include "mods/gta2_mods.h"

#include <stdlib.h>
#include <string.h>

#define TICK_NS ((int64_t)g_gta2_tick_ms * 1000000ll)   /* 33 ms; longer in WEAPON WHEEL's slow motion */
extern uint32_t g_gta2_tick_ms;   /* gta2_manual.c */
#define ANG_TURN 1440            /* Ang16: 4 per degree */
#define CAM_BYTES 0xBC           /* the camera struct (the tick copies 0x2F dwords, 0x004A80CF) */
#define CACHE_BYTES 0x4C         /* a sprite's corner cache: corners +0xC..+0x28, rect +0x30..+0x44, valid +0x48 */

int gta2_present_vsync(void);          /* render/vid.c */
int gta2_display_refresh_mhz(void);

static uint32_t g_tick_id = 2;   /* ticks seen; slots with tick 0 have no history */
static float g_alpha = 1.0f;     /* this draw's blend: 0 = the tick before, 1 = the last tick */
static int g_lerp;               /* a draw with interpolation is running */

uint32_t gta2_game_ticks(void) { return g_tick_id - 2; }   /* logic ticks so far (MIXTAPE / DAY clock) */

int gta2_fps_target(void)
{
    static const int r[] = { 30, 60, 120 };
    int v = opt_get(OPT_FRAME_RATE);
    int fps = r[v >= 0 && v < 3 ? v : 0];
    /* a renderer mod may draw fewer (RTX Remix: the game's own 30 ticks; more frames are Remix's frame
     * generation, an interpolated frame would rebuild its world for nothing) */
    int cap = gta2_mods_max_fps();
    return cap > 0 && cap < fps ? cap : fps;
}

/* The port draws the game (60 / 120, single player, the limiter on). */
int gta2_fps_owned(void)
{
    /* at 30 too while WEAPON WHEEL's slow motion runs: the game would draw once a (four times longer) tick */
    return (gta2_fps_target() > 30 || gta2_wheel_slow()) && wr_rd32(0x005EB4FCu) && !wr_rd32(0x00673E2Cu) && wr_rd8(0x00595010u);
}

static int32_t lerp(int32_t a, int32_t b, float t) { return a + (int32_t)((float)(b - a) * t); }

/* ---- frame grid ---- */
static uint64_t g_tc;            /* the moment the last frame shows (ns, wr_time_ns) */

/* the spacing of frames, and whether FIFO paces them on its own (every refresh) */
static uint64_t frame_interval(int *fifo_paced)
{
    uint64_t iv = 1000000000ull / (uint64_t)gta2_fps_target();
    *fifo_paced = 0;
    if (gta2_present_vsync()) {
        int mhz = gta2_display_refresh_mhz();
        if (mhz > 0) {
            uint64_t vb = 1000000000000ull / (uint64_t)mhz;
            uint64_t k = (iv + vb / 2) / vb;   /* refreshes per frame, rounded */
            if (k < 1)
                k = 1;
            *fifo_paced = k == 1;
            iv = k * vb;
        }
    }
    return iv;
}

/* Is the next frame due? Else *wait_ns = how long until it is. */
int gta2_fps_frame_due(uint64_t *wait_ns)
{
    int fifo;
    uint64_t iv = frame_interval(&fifo), now = wr_time_ns();
    *wait_ns = 0;
    if (!g_tc || fifo)
        return 1;   /* with FIFO at every refresh the present waits for the display */
    /* with V-SYNC a frame starts a little early: the present waits for its refresh */
    uint64_t margin = gta2_present_vsync() ? 1500000ull : 200000ull, next = g_tc + iv;
    if (now + margin >= next)
        return 1;
    *wait_ns = next - margin - now;
    return 0;
}

/* the moment this frame shows: one step on from the last while the loop keeps the grid, else now
 * (fell behind, or ran ahead); never earlier than the last frame's */
static uint64_t frame_moment(uint64_t now)
{
    int fifo;
    uint64_t iv = frame_interval(&fifo), cand = g_tc + iv;
    if (!g_tc)
        return now;
    if (now > cand + iv / 2 || cand > now + iv / 2)
        return now > g_tc ? now : g_tc + 1;
    return cand;
}

/* the blend for moment t: the last tick's nominal time = the schedule [0x662748] - 33 ms */
static float alpha_at(uint64_t t)
{
    uint32_t next = wr_rd32(0x00662748u);
    int64_t tick_ns = ((int64_t)(int32_t)(next - 60000u) - (int64_t)g_gta2_tick_ms) * 1000000ll;   /* wr_time_ms = 60000 + ns / 1e6 */
    float a = (float)((int64_t)t - tick_ns) / (float)TICK_NS;
    return a < 0 ? 0 : a > 1 ? 1 : a;
}

/* ---- the camera ---- */
static uint32_t g_cam;
static int32_t g_cam_prev[4], g_cam_cur[4];   /* +0x98 x, +0x9C y, +0xA0 height, +0xA4 zoom */
static int g_cam_ok;

static uint32_t render_cam(void)
{
    uint32_t game = wr_rd32(0x005EB4FCu);
    if (!game || !wr_mem_valid(game + 0x1C, 4))
        return 0;
    uint32_t pl = wr_rd32(game + 0x1C);
    return pl && wr_mem_valid(pl + 0x14C, CAM_BYTES) ? pl + 0x14C : 0;
}

/* far apart = a cut (respawn, teleport, a new camera): no blend */
static int jump(const int32_t *a, const int32_t *b, int32_t lim)
{
    for (int i = 0; i < 2; i++) {
        int32_t d = b[i] - a[i];
        if (d > lim || d < -lim)
            return 1;
    }
    return 0;
}

/* After each logic tick (the loop step saw the schedule move). */
void gta2_fps_after_tick(void)
{
    g_tick_id++;
    uint32_t cam = render_cam();
    if (!cam) {
        g_cam_ok = 0;
        return;
    }
    int32_t now[4];
    for (int i = 0; i < 4; i++)
        now[i] = (int32_t)wr_rd32(cam + 0x98 + 4 * (uint32_t)i);
    g_cam_ok = cam == g_cam;
    memcpy(g_cam_prev, g_cam_ok ? g_cam_cur : now, sizeof now);
    memcpy(g_cam_cur, now, sizeof now);
    g_cam = cam;
}

/* ---- sprites: a small open-addressing table, pointer -> the last two ticks' poses ---- */
#define SLOTS 8192
typedef struct sslot { uint32_t ptr, tick; int32_t prev[4], cur[4]; } sslot;   /* x, y, z, heading */
static sslot g_sp[SLOTS];

static uint32_t hash(uint32_t p) { return (p * 2654435761u) >> 19; }   /* 13 bits */

static sslot *slot_find(uint32_t p)
{
    uint32_t h = hash(p);
    for (int i = 0; i < 16; i++) {
        sslot *s = &g_sp[(h + (uint32_t)i) & (SLOTS - 1)];
        if (s->ptr == p)
            return s;
    }
    return NULL;
}

static sslot *slot_of(uint32_t p)
{
    sslot *s = slot_find(p);
    if (s)
        return s;
    uint32_t h = hash(p);
    for (int i = 0; i < 16; i++) {
        s = &g_sp[(h + (uint32_t)i) & (SLOTS - 1)];
        if (!s->ptr || g_tick_id - s->tick > 2) {   /* free or stale: take it */
            s->ptr = p;
            s->tick = 0;
            return s;
        }
    }
    return NULL;
}

/* 0x00421000 gave out a sprite: whatever was drawn at this address before is another object */
void gta2_fps_sprite_born(uint32_t spr)
{
    sslot *s = slot_find(spr);
    if (s)
        s->tick = 0;
}

static int32_t turn(int32_t a, int32_t b)   /* the short way from a to b, in (-720, 720] */
{
    int32_t d = (b - a) % ANG_TURN;
    if (d > ANG_TURN / 2) d -= ANG_TURN;
    if (d <= -ANG_TURN / 2) d += ANG_TURN;
    return d;
}

/* Around one sprite's draw (sub_004BE060, ecx = sprite): its pose blended.
 * Returns 1 when it changed the sprite (gta2_fps_sprite_after restores). */
static int32_t g_saved[4];
static uint32_t g_cache[2];
static uint8_t g_cache_bytes[2][CACHE_BYTES];
int gta2_fps_sprite_before(uint32_t spr)
{
    if (!spr || !wr_mem_valid(spr, 0x20))
        return 0;
    int32_t now[4] = { (int32_t)wr_rd32(spr + 0x14), (int32_t)wr_rd32(spr + 0x18), (int32_t)wr_rd32(spr + 0x1C),
                       (int32_t)(int16_t)wr_rd16(spr) };
    sslot *s = slot_of(spr);
    if (!s)
        return 0;
    if (s->tick != g_tick_id) {   /* first sight in this tick */
        if (s->tick && s->tick == g_tick_id - 1)
            memcpy(s->prev, s->cur, sizeof now);
        else
            memcpy(s->prev, now, sizeof now);   /* new: no history */
        memcpy(s->cur, now, sizeof now);
        s->tick = g_tick_id;
    }
    if (!g_lerp || g_alpha >= 1.0f || jump(s->prev, s->cur, 2 << 14))
        return 0;
    int32_t d = turn(s->prev[3], s->cur[3]);
    int rot = s->prev[3] >= 0 && s->prev[3] < ANG_TURN && s->cur[3] >= 0 && s->cur[3] < ANG_TURN
              && d != 0 && d <= ANG_TURN / 4 && d >= -ANG_TURN / 4;   /* more than a quarter turn: a snap */
    if (!memcmp(s->prev, s->cur, 3 * sizeof(int32_t)) && !rot)
        return 0;   /* standing still */
    memcpy(g_saved, now, sizeof now);
    for (int i = 0; i < 3; i++)
        wr_wr32(spr + 0x14 + 4 * (uint32_t)i, (uint32_t)lerp(s->prev[i], s->cur[i], g_alpha));
    if (rot) {
        int32_t a = s->prev[3] + (int32_t)((float)d * g_alpha);
        a = ((a % ANG_TURN) + ANG_TURN) % ANG_TURN;
        wr_wr16(spr, (uint16_t)a);
    }
    /* the corner caches: kept for the logic, rebuilt from the blend by the draw */
    for (int c = 0; c < 2; c++) {
        uint32_t p = wr_rd32(spr + (c ? 0xCu : 0x4u));
        g_cache[c] = p && wr_mem_valid(p, CACHE_BYTES) ? p : 0;
        if (g_cache[c]) {
            memcpy(g_cache_bytes[c], wr_ptr(p), CACHE_BYTES);
            wr_wr8(p + 0x48, 0);
        }
    }
    return 1;
}

/* GTA2_INTERP_TRACE=1: proof that the draw used the blend - per 2 s: blended sprites, how many had their
 * corners rebuilt by the draw ([spr+4] differs from the logic's), and a turning sprite near the camera */
static int g_trace = -1;
static struct { uint64_t t0; int blend, rebuilt, rot, logged; } g_tr;
static void trace_after(uint32_t spr)
{
    if (g_trace < 0)
        g_trace = getenv("GTA2_INTERP_TRACE") != NULL;
    if (!g_trace)
        return;
    g_tr.blend++;
    uint32_t p = wr_rd32(spr + 4);
    if (g_cache[0] && p == g_cache[0] && memcmp(wr_ptr(p) + 0xC, g_cache_bytes[0] + 0xC, 0x20))
        g_tr.rebuilt++;
    int32_t a = (int32_t)wr_rd16(spr);
    if (a != g_saved[3]) {
        g_tr.rot++;
        int32_t cx = g_cam_cur[0] - (int32_t)wr_rd32(spr + 0x14), cy = g_cam_cur[1] - (int32_t)wr_rd32(spr + 0x18);
        if (g_tr.logged < 40 && cx < (1 << 14) && cx > -(1 << 14) && cy < (1 << 14) && cy > -(1 << 14)) {
            sslot *s = slot_find(spr);
            g_tr.logged++;
            wr_log("interp: tick %u alpha %.2f sprite %08X heading %d -> %d drawn %d", g_tick_id, (double)g_alpha, spr,
                   s ? s->prev[3] : -1, s ? s->cur[3] : -1, a);
        }
    }
    uint64_t now = wr_time_ns();
    if (!g_tr.t0) g_tr.t0 = now;
    if (now - g_tr.t0 >= 2000000000ull) {
        wr_log("interp: %d sprites blended, %d drawn from rebuilt corners, %d turned", g_tr.blend, g_tr.rebuilt, g_tr.rot);
        int lg = g_tr.logged;
        memset(&g_tr, 0, sizeof g_tr);
        g_tr.logged = lg;
    }
}

void gta2_fps_sprite_after(uint32_t spr)
{
    trace_after(spr);
    for (int i = 0; i < 3; i++)
        wr_wr32(spr + 0x14 + 4 * (uint32_t)i, (uint32_t)g_saved[i]);
    wr_wr16(spr, (uint16_t)g_saved[3]);
    for (int c = 0; c < 2; c++) {
        uint32_t p = wr_rd32(spr + (c ? 0xCu : 0x4u));
        if (g_cache[c] && p == g_cache[c])
            memcpy(wr_ptr(p), g_cache_bytes[c], CACHE_BYTES);
        else if (p && wr_mem_valid(p + 0x48, 1))
            wr_wr8(p + 0x48, 0);   /* made by this draw from the blend: the logic builds its own */
    }
}

/* ---- one draw (sub_00461960) ---- */
static uint8_t g_cam_bytes[CAM_BYTES];
static uint32_t g_cam_used;

/* sub_0041E7A0 (thiscall, the port's wrapper: projection + view rects from +0x98..+0xA4) */
static void camera_rects(X86Ctx *ctx, uint32_t cam)
{
    uint32_t r[6] = { ctx->r_eax, ctx->r_ecx, ctx->r_edx, ctx->r_ebx, ctx->r_esi, ctx->r_edi };
    ctx->r_ecx = cam;
    wr_call_guest(ctx, 0x0041E7A0u, 0, NULL);
    ctx->r_eax = r[0]; ctx->r_ecx = r[1]; ctx->r_edx = r[2];
    ctx->r_ebx = r[3]; ctx->r_esi = r[4]; ctx->r_edi = r[5];
}

static struct { uint64_t n, sum, min, max, t0; } g_st;

void gta2_fps_draw_begin(X86Ctx *ctx)
{
    g_lerp = 0;
    g_alpha = 1.0f;
    g_cam_used = 0;
    if (!gta2_fps_owned())
        return;
    uint64_t now = wr_time_ns();
    uint64_t tc = frame_moment(now);
    if (g_tc && getenv("GTA2_FPS_LOG")) {   /* frame spacing: of the shown moments */
        uint64_t d = tc - g_tc;
        if (!g_st.n || d < g_st.min) g_st.min = d;
        if (d > g_st.max) g_st.max = d;
        g_st.sum += d;
        g_st.n++;
        if (!g_st.t0) g_st.t0 = now;
        if (now - g_st.t0 >= 2000000000ull) {
            int fifo;
            uint64_t iv = frame_interval(&fifo);
            wr_log("frame pacing: %llu frames, spacing avg %.2f min %.2f max %.2f ms (grid %.2f ms, v-sync %d, "
                   "%d mHz%s), start vs moment %+.2f ms", (unsigned long long)g_st.n,
                   (double)g_st.sum / (double)g_st.n / 1e6, (double)g_st.min / 1e6, (double)g_st.max / 1e6,
                   (double)iv / 1e6, gta2_present_vsync(), gta2_display_refresh_mhz(), fifo ? ", FIFO paced" : "",
                   (double)((int64_t)now - (int64_t)tc) / 1e6);
            memset(&g_st, 0, sizeof g_st);
        }
    }
    g_tc = tc;
    g_alpha = alpha_at(tc);
    g_lerp = 1;
    uint32_t cam = render_cam();
    if (g_alpha < 1.0f && g_cam_ok && cam == g_cam && !jump(g_cam_prev, g_cam_cur, 4 << 14)
        && memcmp(g_cam_prev, g_cam_cur, sizeof g_cam_cur)) {
        memcpy(g_cam_bytes, wr_ptr(cam), CAM_BYTES);
        for (int i = 0; i < 4; i++)
            wr_wr32(cam + 0x98 + 4 * (uint32_t)i, (uint32_t)lerp(g_cam_prev[i], g_cam_cur[i], g_alpha));
        camera_rects(ctx, cam);
        g_cam_used = cam;
    }
}

void gta2_fps_draw_end(void)
{
    if (g_cam_used)
        memcpy(wr_ptr(g_cam_used), g_cam_bytes, CAM_BYTES);
    g_cam_used = 0;
    g_lerp = 0;
}
