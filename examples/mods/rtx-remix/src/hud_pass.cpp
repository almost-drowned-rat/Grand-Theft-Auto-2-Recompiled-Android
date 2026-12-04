// The HUD pass.
//
// Every screen-space draw arrives through the same gbh_* entry points, so the
// entry point says nothing about whether a quad is the score in the corner or
// a "$100" floating over a pedestrian. The difference matters on a wide screen:
// the first belongs against the edge of the display, the second has to stay
// over the pedestrian. What does say it is the call stack - GTA2 draws its whole
// HUD from one function (game_access.h, kHudDraw) - so the one call to that
// function is routed through a thunk that raises a flag for its duration.
//
// The parts. The HUD draw is nothing but nineteen calls in a row, one per part
// of the HUD (FUN_004CA440):
//
// Coordinates below are the 640x480 canvas, and the first value each routine
// computes is y, the second x.
//
//    0  FUN_004C6DA0  nothing drawn
//    1  FUN_004C9C20  score, lives, multiplier (from 639), weapon and ammo (638 less
//                     half the icon), power-ups leftward from it: right. The
//                     multiplayer score list (x 16) and timer: left
//    2  FUN_004C74A0  the marker over a target               - world
//    3  FUN_004C78A0  multiplayer names over the players     - world
//    4  FUN_004C7A30  a row of icons centred on 320           - centred
//    5  FUN_004C74F0  gang respect bars, x 16-93: left
//    6  FUN_004C7B70  health hearts from 551: right
//    7  FUN_004C9890  the zone name, framed, centred on 320   - centred
//    8  FUN_004C94F0  a box centred on 320                    - centred
//    9  FUN_004C9690  a line centred on 320                   - centred
//   10  FUN_004C9430  the talking head: portrait at x 32 near the bottom and
//                     the subtitle from x 64, stacked up from 480 - centred
//   11  FUN_004C92A0  counters in boxes near x 0: left
//   12  FUN_004C8C80  text items at positions of their own
//   13  FUN_004C84C0  arrows pointing at targets              - world
//   14  FUN_004C96F0  a line centred on 320                   - centred
//   15  FUN_004C8A40  the big messages                        - centred
//   16  FUN_004C9FA0  the pause and stats screen              - centred
//   17  FUN_004C8910  multiplayer chat from x 0: left
//   18  FUN_004C8710  the quit prompt, reached by a tail jump - centred
//
// Each call is pointed at a stub of its own that notes the part and jumps on to
// the function it replaced, so the overlay can keep parts apart: one part's
// element never decides where another's goes. That was the whole class of bug
// where the zone name, appearing between the corners, pulled the corners to the
// middle with it.

#include "hud_pass.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdint>
#include <cstring>

#include "game_access.h"
#include "log.h"

// GTA 2 Recompiled: the HUD draw (sub_004CA440) is a replacement function of
// the port, which reports entering and leaving it (HudPassNote). The nineteen
// part calls inside it are plain calls in the lifted code with nothing to
// patch, so the parts are not told apart (HudPassPart is -1). The port lays
// the HUD out for a wide screen itself (its ASPECT RATIO), so the overlay only
// has to fit the game's screen into the frame.
static volatile uint8_t s_inHud = 0;
static volatile uint8_t s_part = 0xFF;
namespace {
const int kPartCount = 19;
bool g_partsKnown = false;
}  // namespace

namespace gta2dx9 {

void HudPassInstall() { Log("hud pass: through the port (parts not told apart)"); }

void HudPassNote(bool begin) {
    s_inHud = begin ? 1 : 0;
    s_part = 0xFF;
}

bool HudPassActive() { return s_inHud != 0; }

int HudPassPart() {
    if (!g_partsKnown || !s_inHud || s_part >= kPartCount) return -1;
    return s_part;
}

bool HudPartIsWorldAnchored(int part) { return part == 2 || part == 3 || part == 13; }

bool HudPartIsCentred(int part) {
    switch (part) {
        case 4: case 7: case 8: case 9: case 10: case 14: case 15: case 16: case 18:
            return true;
        default:
            return false;
    }
}

}  // namespace gta2dx9
