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
    static uint64_t blast_until_ns;   /* an explosion's rumble still runs: a splat does not cut it */
    if (len == 12156) {   /* the splat: a pedestrian run over */
        gta2_bloodtracks_splat(vol);   /* MORE BLOOD: now and then bloody tyres */
        if (!opt_get(OPT_RUMBLE) || vol < 0.3f || !gta2_player_driving() || wr_time_ns() < blast_until_ns)
            return;   /* far away (someone else's car) or not the player at the wheel */
        wr_pad_rumble(0.22f, 0.35f, 70);   /* minimal: a short soft bump */
        return;
    }
    /* 2026-11-28 (maintainer: grenades and molotovs gave no rumble): the grenade's blast is its own sample (69790 bytes,
     * ~3 s after the throw), and every blast - car, rocket, molotov, grenade - also plays a debris tail (105522 bytes);
     * found with GTA2_SOUND_LOG firing every weapon. */
    if (len != 61182 && len != 127022 && len != 69790 && len != 105522)
        return;
    if (!opt_get(OPT_RUMBLE) || vol <= 0.02f)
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

void gta2_rumble_init(void)
{
    g_wr_miles_start_hook = on_start;
}
