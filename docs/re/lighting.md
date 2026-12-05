# GTA 2 ENHANCED LIGHTING

Option **ENHANCEMENTS > LIGHTING** (`lighting` in settings.ini): `ENHANCED` (default) or `ORIGINAL` (the game's own
per-vertex lighting, bit-exact). Everything below only runs with ENHANCED, except
the blood (section 6), which has its own GORE page.

The look was tuned in play tests with the maintainer (2026-12-02/03). The rule from those tests:
light stays small and close to its source. Muzzle flashes and rockets do not light whole streets,
and fire light stays near the flames. reG2 was used as a visual reference only. Its code
(AGPL) is not used here: all of this is own reverse engineering and own code.

Code: `src/render/gbh.c` (lights, sprites, shadows, haze), `src/render/bloom.c` (bloom, scene copy),
`src/render/shaders/gbh.frag`, `src/gta2_lights.c` (car lamps), `src/gta2_carfire.c` (car fire,
smoke, haze sources), `src/gta2_fx.c` (embers), `src/gta2_bloodtracks.c` (bloody tyre tracks).

---

## 1. Per-pixel lighting of the game's lights

The game hands its lights to the renderer every frame: `gbh_ResetLights`, then `gbh_AddLight`
(packed intensity / radius / type + position + colour), then the world draws (gbh_api.md).
ORIGINAL applies them per vertex, as d3ddll did.

ENHANCED:

- A world draw with flag `0x8000` (lit) carries its map position at `verts + 0x80` (one 0x20 record
  per vertex). The vertex gets that position, a base colour (the vertex colour before the lights,
  times the draw's shade), the ambient (the game's, or DAY / NIGHT's), and a list of light indices.
- `pick_lights` chooses up to **32 lights per polygon**: every light whose radius reaches the
  polygon's box, strongest first. 16 was too few: in a traffic jam under street lamps up to 22
  reach one polygon, and neighbouring polygons dropped different ones, so the ground showed squares.
- `gbh.frag` sums the lights per pixel. Each light type has its own fall-off:
  - The game's point lights (street lamps, neon) use a soft, inverse-square-like pool that reaches
    zero at the game's radius and carries the same total light as the game's linear fall-off.
  - Traffic signals (saturated red / amber / green game lights) are made smaller and stronger, so
    they light only near the signal.
  - Faces turned away from a light fade out over a small angle.
- The ambient is never multiplied by the light list. Unlit draws (HUD, fonts, glow sprites) keep
  the game's colours.

## 2. The port's own lights ("synth" lights, rebuilt at each `gbh_ResetLights`)

- **Car lamps** (`gta2_lights.c`, car_lights.md): oval headlight pools in front of the lamp deltas,
  about one car length long. Brake and tail lights are a glow, not a cone. Also sirens (red / blue),
  roof lamps, and the U-Jerk strip.
- **Sprites by class** (`sprite_class`, sprite numbers as in the .sty, found with `tex_sprite`):
  - Fire and flame-thrower: a small flickering orange light at the flames.
  - Muzzle flash (953-958, 1020-1024): a small light around the shooter that does not grow.
    Its own bright core is drawn once more additively so it blooms, except on a burning car.
  - Mission phone (lit frame): an orange glow.
  - Bullets: no light.
  - Rocket launcher trail and car-damage smoke (1004-1017): left **stock**.
  - Hit and crash sparks: left **stock**.
  - Explosions: untouched.
  - Electro gun, molotov and grenade glows: approved as they are.
- **Neon signs**: textures with many bright saturated texels, many dark ones and few mid tones are
  emissive (base alpha `0xC0`, their bright texels glow) and get a light in front of the sign.

## 3. Bloom (`bloom.c`)

World only, drawn before the HUD. Quarter-size bright pass, two blur passes, added on top.
Burning people's flames (821-828) get an extra additive pass, so they glow like the flame thrower.

## 4. Shadows (`obj_shade` in gbh.c)

Drawn under a person's lit sprite. Car sprites don't reach this point (2026-12-03).

- **Contact shade**: four soft black copies of the silhouette, day and night.
- **At night**: a shadow away from each of the two strongest lights on the person (longer the further
  the light): ten close copies fading out (three copies apart looked like three people,
  2026-12-05); a person's shadow shorter than a car's. The person's own lamps and fires cast none.

## 5. Car fire, smoke, embers, heat haze

- `gta2_carfire.c`:
  - Each burning car has a state: light or strong fire, picked at random. Smoke is decided at random
    (50 %) at each change of stage.
  - Dark grey smoke puffs drift with the wind and are lit like the ground.
  - Never smoke inside or right after an explosion: explosion sprites 877-896 block smoke for about
    2 blocks around and 3 s after the blast.
- `gta2_fx.c`: embers from car fires and burning people, drawn as soft additive streaks.
- Heat haze: `gbh_scene_copy` copies the world picture, then `gbh_haze` draws a wobbling 8x8 grid
  over each fire source.

## 6. Blood (ENHANCEMENTS > GORE)

Every part has its own line on the GORE page (maintainer 2026-12-03); they used to be one MORE BLOOD switch.

| line | settings.ini | default | effect |
|---|---|---|---|
| BLOOD | `cheat_blood` | ON | the game's own blood switch (do_blood 0x5EAD51, frontend.md): OFF = no blood pools at all, so no tracks either; was a line on CHEATS |
| KEEP BODIES | `keep_bodies` | ON | the dead stay while the player is near (enhancements.md) |
| BIGGER POOLS | `bigger_pools_pct` | 25 % | OFF / 5 % .. ALWAYS: that share of the pools is drawn 1.6x bigger (fixed per pool) |
| LONGER BLOOD | `more_blood` | ON | pools dry twice as slowly and end as pale stains |
| BLOOD TRACKS | `blood_tracks` | ON | bloody tyre tracks (below) |
| TRACKS NPC CARS | `blood_tracks_npc` | ALWAYS | OFF / 5 % .. ALWAYS per person an NPC car runs over |
| TRACKS YOUR CAR | `blood_tracks_player` | 25 % | the same for the player's car |
| DRIFT NPC CARS | `blood_drift_npc` | ALWAYS | OFF / 5 % .. ALWAYS, rolled on its own (not tied to TRACKS): the drift skid marks (the game's own) the car makes within 1.5 blocks of the hit are drawn in blood |
| DRIFT YOUR CAR | `blood_drift_player` | 25 % | the same for the player's car |
| TRACK LENGTH | `blood_tracks_length` | RANDOM | RANDOM (1.2 .. 6.5 blocks) / SHORT (~1.5) / MEDIUM (~3) / LONG (~6): how far the tyres stay bloody |

Blood tracks:
- Every moving car on a pool rolls the chance once, so a person run over by several cars can
  leave one set of tracks per car, each following its own wheels.
- Only the first car gets fresh blood: each car after takes 0.6x of the one before, and an older pool
  gives less (drying over ~40 s). Less blood = paler, more worn, shorter tracks.
- DRIFT: a drift mark (sprites 1075-1078) the game draws within 2 blocks of a blood pool is matched
  to the car whose wheel is on it; that car rolls DRIFT YOUR CAR / DRIFT NPC CARS once per pool.
  The tyres take blood only once a wheel went through the pool (0.55 blocks of its centre): the
  marks before stay black, the ones after come out of the pool in blood and fade into the mark's
  own black with the distance from it (none by 2 blocks). Remembered by place, drying like the
  tracks; an older pool paler.
- The tracks use the game's skid sprites 1067-1070 in the pool's reddest common colour.
- They are drawn right after their ground tile, so they grow while the car drives and later tiles
  do not cover them.
- They are lit like the ground, and they dry and fade as the pool does (longer with LONGER BLOOD).

## 7. Tried and dropped

- **Wall ambient occlusion** (a dark band at the foot of walls, drawn per tile) showed squares on the
  tiles: fences, railings, kerbs, overhangs and diagonal walls could not be told from real walls
  reliably. Removed (maintainer 2026-12-03). A screen-space AO would be a new attempt.
- **Rocket trail light and dimming**: the rocket launcher stays stock.
- **Port sparks** at hits and crashes: stock instead.

## 8. Dev switches (environment)

| variable | effect |
|---|---|
| `GTA2_LIGHTING=0/1` | overrides the option; `3` = split screen, left half the game's own colours, right ENHANCED. The port's overlays (bloom, shadows, smoke) still draw on both halves, so this is not a clean ORIGINAL comparison. |
| `GTA2_NOBLOOM`, `GTA2_NOSHADOW`, `GTA2_NOHAZE`, `GTA2_NONEON`, `GTA2_NOSYNTH` | that part off (`NOSYNTH`: the game's lights only) |

`gta2_work/play_lighting.sh [mode]` plays the dev build in a test copy and records pictures, keys,
F12 captures and the log. F12's `info.txt` lists every .sty sprite drawn in the frame.
