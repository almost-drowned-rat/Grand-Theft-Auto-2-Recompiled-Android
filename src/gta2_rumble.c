/*
 * GTA 2 recomp - controller rumble on explosions (M4c, maintainer 2026-11-26).
 * The game has no force feedback of its own (the DirectInput effect GUIDs in
 * the exe are library data, no code uses them). An explosion is told by its
 * sound: every sample start reaches gta2_rumble_sound (winrecomp Miles hook);
 * the game sets a sound's volume by its distance, so a near blast rumbles hard
 * and a far one softly.
 * A pedestrian run over gives a minimal pulse (maintainer 2026-11-26): the splat
 * sample (12156 bytes, played with a random pitch) while the player drives - found
 * in the maintainer's test the same way (only there, 32 times, in 127 s of play).
 * GTA2_SOUND_LOG=1 logs every start (data, length, volume, rate) - the way the
 * explosion samples were found.
 */
#include "wr.h"
#include "platform/wr_platform.h"
#include "gta2_options.h"
#include "gta2_rumble.h"
#include "gta2_state.h"

#include <stdlib.h>

void gta2_bloodtracks_splat(float vol);   /* gta2_bloodtracks.c */

static uint64_t blast_until_ns;   /* an explosion's rumble still runs: a splat or a damage pulse does not cut it */

static void on_start(uint32_t addr, uint32_t len, float vol, uint32_t rate)
{
    static int log = -1;
    if (log < 0)
        log = getenv("GTA2_SOUND_LOG") != NULL;
    if (log)
        wr_log("sound start: data %08X len %u vol %.2f rate %u", addr, len, (double)vol, rate);
    /* the explosion sounds (found with GTA2_SOUND_LOG, maintainer's test 2026-11-26): the bang
     * (61182 bytes) and the long rumble after it (127022 bytes); every blast played the rumble,
     * most the bang too. Known by their length: the same in every district's sound bank. */
    if (len == 12156) {   /* the splat: a pedestrian run over */
        gta2_bloodtracks_splat(vol);   /* MORE BLOOD: now and then bloody tyres */
        if (!opt_get(OPT_RUMBLE) || !opt_get(OPT_RUMBLE_RUNOVER) || vol < 0.3f || !gta2_player_driving() || wr_time_ns() < blast_until_ns)
            return;   /* far away (someone else's car) or not the player at the wheel */
        wr_pad_rumble(0.22f, 0.35f, 70);   /* minimal: a short soft bump */
        return;
    }
    /* 2026-11-28 (maintainer: grenades and molotovs gave no rumble): the grenade's blast is its own sample (69790 bytes,
     * ~3 s after the throw), and every blast - car, rocket, molotov, grenade - also plays a debris tail (105522 bytes);
     * found with GTA2_SOUND_LOG firing every weapon. */
    if (len != 61182 && len != 127022 && len != 69790 && len != 105522)
        return;
    if (!opt_get(OPT_RUMBLE) || !opt_get(OPT_RUMBLE_BLAST) || vol <= 0.02f)
        return;
    static uint64_t last_ns;
    static float last_strength;
    uint64_t now = wr_time_ns();
    float v = vol > 1.0f ? 1.0f : vol;
    if (len == 61182)
        v = v / 0.62f > 1.0f ? 1.0f : v / 0.62f;   /* the bang plays at 0.62 when close */
    /* a floor: the volume falls with the distance, and a thrown molotov / grenade lands far enough away that the plain
     * volume (0.1-0.2) was too weak for a motor (or a phone's vibrator) to be felt */
    float strength = 0.35f + 0.65f * v;
    if (now - last_ns < 400000000ull && strength <= last_strength)
        return;   /* bang + rumble of one blast: one pulse */
    last_ns = now;
    last_strength = strength;
    /* a hard thump that dies away: the heavy motor full, the light one half */
    uint32_t ms = (uint32_t)(250 + 450 * strength);
    blast_until_ns = now + (uint64_t)ms * 1000000ull;
    if (log)
        wr_log("rumble: blast len %u vol %.2f -> strength %.2f for %u ms", len, (double)vol, (double)strength, ms);
    wr_pad_rumble(strength, strength * 0.5f, ms);
}

/* Damage (maintainer 2026-12-18): when the player's health (ped+0x216, docs/re/save_anywhere.md) drops, a pulse - the
 * fewer hearts are left, the stronger; a big hit a little longer. Health is read once per HUD frame, so every loss
 * is seen whatever caused it (shots, fire, fists, a crash, falling). GTA2_HEALTH_LOG=1 logs every change with the
 * car the player sits in (to tune the scale: the full health is the highest value seen since the ped appeared).
 * Rises (a heart picked up, a new life) and the invulnerability cheat (9999) give nothing. */
void gta2_rumble_frame(int paused)
{
    static int log = -1;
    static uint32_t last_ped;
    static int last_h = -1, full = 0;
    if (log < 0)
        log = getenv("GTA2_HEALTH_LOG") != NULL;
    uint32_t ped = gta2_player_ped();
    if (!ped || !wr_mem_valid(ped + 0x216, 2)) {
        last_ped = 0;
        return;
    }
    int h = (int16_t)wr_rd16(ped + 0x216);
    if (ped != last_ped) {   /* a new ped (level start, a new life): start over */
        last_ped = ped;
        last_h = h;
        full = h;
        if (log)
            wr_log("health: ped %08X starts at %d", ped, h);
        return;
    }
    if (h == last_h)
        return;
    if (h > full)
        full = h;
    int lost = last_h - h;
    if (log)
        wr_log("health: %d -> %d (%+d) of %d, car %08X%s", last_h, h, -lost, full, wr_rd32(ped + 0x16C),
               paused ? ", paused" : "");
    last_h = h;
    if (lost <= 0 || paused || full <= 0 || full > 1000 || !opt_get(OPT_RUMBLE) || !opt_get(OPT_RUMBLE_DAMAGE) || wr_time_ns() < blast_until_ns)
        return;
    float left = h > 0 ? (float)h / (float)full : 0.0f;   /* 1 = all hearts, 0 = none */
    float hit = (float)lost / (float)full;                 /* this hit's share of the full health */
    float strength = 0.30f + 0.55f * (1.0f - left) + 0.15f * (hit * 5.0f > 1.0f ? 1.0f : hit * 5.0f);
    if (strength > 1.0f)
        strength = 1.0f;
    uint32_t ms = (uint32_t)(90 + 160 * (hit * 4.0f > 1.0f ? 1.0f : hit * 4.0f));
    if (log)
        wr_log("rumble: damage %d, %.0f %% left -> strength %.2f for %u ms", lost, (double)(left * 100.0f),
               (double)strength, ms);
    wr_pad_rumble(strength, strength * 0.6f, ms);
}

void gta2_rumble_init(void)
{
    g_wr_miles_start_hook = on_start;
}
