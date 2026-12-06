/*
 * GTA 2 Recompiled - WEATHER control (ENHANCEMENTS > WEATHER; maintainer 2026-12-04 design, 2026-12-06 with the
 * pictures of the game's own sprites). Which weather is on and how dense; the kinds draw themselves (FOG:
 * gta2_fog.c); rain, snow and the thunderstorm plug in here later.
 *
 * The fog behaves like real fog (maintainer 2026-12-06: "nicht immer gleichbleibend ... wechseln zwischen den stufen,
 * plötzlich auftreten ... wie realistisches wetter"): its density is a number, 0 = none, 1 LIGHT .. 3 THICK, that
 * moves toward a target - now and then a new target, sometimes slowly (a minute or two), sometimes fast (a bank
 * rolling in, a sudden clearing: 15 - 25 s).
 *
 * WEATHER ON / OFF (off by default: the original picture), then MODE:
 *   ALWAYS          fog all the time, wandering around FOG STRENGTH
 *   RANDOM          by itself, like the real thing: fog forms only at NIGHT and at SUNRISE - slowly or as a sudden
 *                   bank - thickens and thins up to FOG STRENGTH for 2 - 6 game hours (at least 3 real minutes),
 *                   may come again the same night, lifts at SUNSET and burns off at DAY; about every second night
 *                   has some. With the cycle OFF: real minutes, clear 4 - 10, fog 5 - 12. A game starts clear or
 *                   foggy as the dice say.
 *   BY TIME OF DAY  CLEAR or FOG for each of DAY, SUNSET, NIGHT, SUNRISE (with the cycle OFF: DAY's choice); the fog
 *                   wanders around FOG STRENGTH and comes and goes slowly at a phase's change
 * Time runs on the game's ticks without the pause menu's: a paused game holds it.
 * Purely visual, own random numbers: multiplayer's lockstep is untouched (two players may see different weather).
 */
#include "gta2_daynight.h"
#include "gta2_options.h"
#include "wr.h"

#include <math.h>
#include <stdint.h>

uint32_t gta2_game_ticks(void);
uint32_t gta2_pause_ticks(void);
uint32_t gta2_game(void);

#define TPS 30.0f   /* game ticks a second */

static float g_d = -1;       /* the fog's density now (0 none, 1 LIGHT .. 3 THICK); < 0 = not started */
static float g_target;       /* where it moves */
static float g_rate;         /* density units a second */
static float g_next;         /* seconds to the next target */
static int g_fog;            /* RANDOM: 1 = a fog spell */
static float g_left;         /* RANDOM: seconds left in this spell */
static float g_spent;        /* RANDOM: seconds the fog spell has run */
static int g_mode = -1, g_bytime_fog = -1;
static uint32_t g_last, g_game;
static uint32_t g_rng = 1;

static float rnd01(void)
{
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    g_rng ^= g_rng << 5;
    return (float)(g_rng >> 8) / 16777216.0f;
}

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

/* 0 DAY, 1 SUNSET, 2 NIGHT, 3 SUNRISE (the DAY / NIGHT page's phases); -1 = the cycle is OFF */
static int phase(void)
{
    if (!opt_get(OPT_DAY_NIGHT))
        return -1;
    double h = gta2_daynight_hour();
    return h >= 8.0 && h < 17.0 ? 0 : h >= 17.0 && h < 21.0 ? 1 : h >= 21.0 || h < 4.5 ? 2 : 3;
}

/* move to `to` in about `secs` */
static void go(float to, float secs)
{
    g_target = to;
    g_rate = fabsf(to - (g_d < 0 ? 0 : g_d)) / (secs > 1 ? secs : 1);
    if (g_rate < 0.002f)
        g_rate = 0.002f;
}

/* a new density inside a fog: mostly slow drifts, now and then a fast one (a thick bank, a sudden thinning) */
static void wander(float lo, float hi)
{
    float r = rnd01();
    if (r < 0.15f)
        go(hi, 15.0f + 10.0f * rnd01());                     /* a thick bank rolls in */
    else if (r < 0.25f)
        go(lo, 15.0f + 10.0f * rnd01());                     /* it thins out at once */
    else
        go(lo + (hi - lo) * rnd01(), 60.0f + 90.0f * rnd01());
    g_next = 45.0f + 105.0f * rnd01();
}

static void spell_clear(void)
{
    g_fog = 0;
    g_left = 60.0f * (4.0f + 6.0f * rnd01());
    wr_log("weather: clear for %.1f min", (double)(g_left / 60.0f));
}

static void spell_fog(float hi, int at_once)
{
    g_fog = 1;
    g_spent = 0;
    g_left = 60.0f * (5.0f + 7.0f * rnd01());
    float to = 0.6f + (hi - 0.6f) * rnd01();
    if (at_once)
        g_d = to;
    if (rnd01() < 0.3f)
        go(to, 20.0f + 10.0f * rnd01());   /* a bank rolls in */
    else
        go(to, 120.0f + 60.0f * rnd01());  /* it forms slowly */
    g_next = 60.0f + 90.0f * rnd01();
    wr_log("weather: fog forms (%s)", g_rate > 0.02f ? "a bank" : "slowly");
}

/* RANDOM with the DAY / NIGHT cycle: the clock decides. At NIGHT and SUNRISE every 1.5 - 3 game hours a 15 % chance
 * that fog forms (about every second night has some); it lasts 2 - 6 game hours, at least 3 real minutes, and may
 * form again later the same night; at DAY it burns off, at SUNSET it lifts. */
static double g_h, g_hours, g_roll_at, g_end_at;   /* the clock's last hour, game hours run, next roll, fog's end */
static float g_real;                              /* real seconds the fog has run */

static void random_clock(float dt, float hi)
{
    double h = gta2_daynight_hour(), dh = h - g_h;
    if (dh < 0)
        dh += 24.0;
    if (dh > 6.0)   /* a jump (a loaded game): no catching up */
        dh = 0;
    g_h = h;
    g_hours += dh;
    int p = phase();
    if (!g_fog) {
        if ((p == 2 || p == 3) && g_hours >= g_roll_at) {
            g_roll_at = g_hours + 1.5 + 1.5 * rnd01();
            if (rnd01() < 0.15f) {
                spell_fog(hi, 0);
                g_end_at = g_hours + 2.0 + 4.0 * rnd01();
                g_real = 0;
            }
        }
        return;
    }
    g_real += dt;
    if (g_target > 0 && ((g_hours >= g_end_at && g_real > 180.0f) || p == 1 || (p == 0 && g_real > 60.0f))) {
        go(0, 90.0f + 60.0f * rnd01());   /* it lifts; at DAY the sun burns it off */
        g_next = 1e9f;
        wr_log("weather: the fog lifts");
    }
    if (g_target <= 0 && g_d <= 0) {
        g_fog = 0;
        g_roll_at = g_hours + 1.0 + 1.0 * rnd01();
        return;
    }
    if (g_target > 0 && (g_next -= dt) <= 0)
        wander(0.4f, hi);
}

/* RANDOM without the cycle: real minutes - clear 4 - 10, fog (40 % of the changes) 5 - 12 */
static void random_tick(float dt, float hi)
{
    if (phase() >= 0) {
        random_clock(dt, hi);
        return;
    }
    if (!g_fog) {
        g_left -= dt;
        if (g_left <= 0) {
            if (rnd01() < 0.4f)
                spell_fog(hi, 0);
            else
                spell_clear();
        }
        return;
    }
    g_left -= dt;
    if (g_target > 0 && g_left <= 0) {
        go(0, 90.0f + 90.0f * rnd01());
        g_next = 1e9f;
    }
    if (g_target <= 0 && g_d <= 0) {
        spell_clear();
        return;
    }
    if (g_target > 0 && (g_next -= dt) <= 0)
        wander(0.4f, hi);
}

/* the fog's density this frame: 0 none, 1 LIGHT .. 3 THICK (between: in between); called once a drawn frame */
float gta2_weather_fog(void)
{
    int mode = opt_get(OPT_WEATHER) ? opt_get(OPT_WEATHER_MODE) + 1 : 0;   /* 1 ALWAYS, 2 RANDOM, 3 BY TIME OF DAY */
    float hi = (float)(opt_get(OPT_WEATHER_FOG) + 1);   /* FOG STRENGTH: 1 .. 3 */
    uint32_t run = gta2_game_ticks() - gta2_pause_ticks(), g = gta2_game();
    int fresh = g_d < 0 || (g && g != g_game) || mode != g_mode;
    if (fresh) {   /* a new game, a loaded one, or another MODE: the weather starts at once, no fade in */
        if (g_d < 0 || (g && g != g_game))
            g_rng = (uint32_t)wr_time_ms() * 2654435761u | 1u;
        g_game = g;
        g_mode = mode;
        g_last = run;
        g_d = 0;
        g_target = 0;
        g_bytime_fog = -1;
        if (mode == 1) {
            g_d = clampf(hi - 0.3f, 0.4f, 3.0f);
            go(g_d, 1.0f);
            g_next = 60.0f + 90.0f * rnd01();
        } else if (mode == 2) {
            int p = phase();
            g_fog = 0;
            g_h = p >= 0 ? gta2_daynight_hour() : 0;
            g_hours = 0;
            g_roll_at = 0;
            if ((p < 0 || p == 2 || p == 3) && rnd01() < 0.4f) {   /* the game may start in fog */
                spell_fog(hi, 1);
                g_end_at = 2.0 + 4.0 * rnd01();
                g_real = 0;
                g_roll_at = 1.5;
            } else if (p < 0)
                spell_clear();
        }
    }
    float dt = (float)(uint32_t)(run - g_last) / TPS;
    g_last = run;
    if (dt > 1.0f)
        dt = 1.0f;

    switch (mode) {
    case 1:   /* ALWAYS: around FOG STRENGTH */
        if ((g_next -= dt) <= 0)
            wander(clampf(hi - 0.8f, 0.4f, 3.0f), clampf(hi + 0.5f, 0.4f, 3.0f));
        break;
    case 2:   /* RANDOM */
        random_tick(dt, hi);
        break;
    case 3: {   /* BY TIME OF DAY */
        int p = phase();
        int want = opt_get(OPT_WEATHER_DAY + (p < 0 ? 0 : p)) == 1;
        if (want != g_bytime_fog) {
            if (want) {
                float to = clampf(hi - 0.3f, 0.4f, 3.0f);
                if (g_bytime_fog < 0)
                    g_d = to;   /* the game starts in it */
                go(to, 120.0f);
                g_next = 60.0f + 90.0f * rnd01();
            } else
                go(0, g_bytime_fog < 0 ? 1.0f : 150.0f);
            g_bytime_fog = want;
        }
        if (want && (g_next -= dt) <= 0)
            wander(clampf(hi - 0.8f, 0.4f, 3.0f), clampf(hi + 0.5f, 0.4f, 3.0f));
        break;
    }
    default:
        g_d = 0;
        g_target = 0;
        return 0;
    }
    if (g_d < g_target)
        g_d = g_d + g_rate * dt > g_target ? g_target : g_d + g_rate * dt;
    else if (g_d > g_target)
        g_d = g_d - g_rate * dt < g_target ? g_target : g_d - g_rate * dt;
    return g_d;
}
