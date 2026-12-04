<p align="center">
  <img src="assets/icon_256.png" alt="Grand Theft Auto 2 Recompiled for Android" width="160">
</p>

# Grand Theft Auto 2 Recompiled - Android

The Android port of [Grand Theft Auto 2 Recompiled](https://github.com/almost-drowned-rat/Grand-Theft-Auto-2-Recompiled),
the static recompilation of *Grand Theft Auto 2* (PC). One app: you choose your own GTA 2, the game is translated and
compiled **on your device** once, and then it plays - with a gamepad, a handheld's own controls or touch buttons.

> This project contains **no game data and no game code**. You need GTA 2 yourself: the **2004 Rockstar freeware
> release** (`GTA2.exe`, the installer, about 360 MB) or a folder with a GTA 2 installed from it. The app never
> contains any of the game's code: it is built on your device from your copy.

> **AI disclosure:** AI assistance yes (Claude Code by Anthropic).

> **Early release, tested on two devices.** I have tested this port on an AYN Odin 2 Portal and a Samsung Galaxy S23
> (both Snapdragon 8 Gen 2, Adreno 740). Other devices may work, but I could not test them; reports are welcome.

---

## Status

**v0.7.1** - based on
[Grand Theft Auto 2 Recompiled v1.1.0](https://github.com/almost-drowned-rat/Grand-Theft-Auto-2-Recompiled/releases/tag/v1.1.0)
(Windows / Linux). Download the APK from
[Releases](https://github.com/almost-drowned-rat/Grand-Theft-Auto-2-Recompiled-Android/releases) and install it
(Android 10+, arm64). It is signed with the project's own key - every later update installs over it and keeps your
saves. The app counts its versions on its own; every release names the desktop version it is based on.

To get updates automatically, add this repository to [Obtainium](https://github.com/ImranR98/Obtainium)
(`https://github.com/almost-drowned-rat/Grand-Theft-Auto-2-Recompiled-Android`).

| Device | Chip / GPU | Driver | Result |
|---|---|---|---|
| AYN Odin 2 Portal (Android 13) | Snapdragon 8 Gen 2 / Adreno 740 | system driver | runs; first start about 4 minutes |
| Samsung Galaxy S23 (Android 17) | Snapdragon 8 Gen 2 / Adreno 740 | system driver | runs (touch controls, on-screen keyboard, 19.5:9 with AUTO) |

## Features

- **RECOMP OPTIONS** in the game's own options menu (no separate settings program):
  - **Rendering:** render resolution, texture filtering, frame rate, aspect ratio 4:3 / 16:9 / 16:10 / 21:9 /
    AUTO (AUTO, the default on Android: the display's own shape, e.g. 20:9 or 19.5:9; real widescreen: you see more
    of the city, nothing is stretched; menus stay 4:3). The game always fills the whole screen (no window modes)
  - **Frame rate:** 30 (original), 60 or 120 interpolated - the game logic keeps its original 30 ticks per second,
    the frames in between are drawn from it, so the game never runs faster
  - **Performance:** V-Sync, FPS counter, frame time, game speed
  - **Shaders:** RetroArch slang shader presets (librashader). Each sub-folder or `.zip` in `shader/` is one pack,
    with its presets (`.slangp`) inside it - loose presets in `shader/` itself are not read. The easiest pack is the
    whole libretro collection: on https://github.com/libretro/slang-shaders choose Code -> Download ZIP and put
    `slang-shaders-master.zip` into `shader/` as it is (it is unpacked once to `data/shaders/`). Then pick a preset
    in RECOMP OPTIONS -> SHADERS -> SHADER SELECTION.
  - **Enhancements:** language, the minimap, a day / night cycle, a manual camera, and the settings of the old
    GTA 2 Manager (pedestrians, traffic, sprint), and GORE
  - **Cheats:** the game's own cheats as switches
- **Minimap and map:** a radar drawn from the game's own map files - size, zoom and position of your choice, round
  (default) or square. Gang phones, tokens, weapons, power-ups and kill frenzies show the game's own pictures of
  them, police cars the HUD's wanted head; missions, churches, garages and police each on their own switch (all on
  by default). The pause menu's MAP page shows the whole district with a legend and the game's own progress list
  (score, each gang's jobs, missions, kill frenzies, tokens collected) - also straight from play with the OPEN MAP
  button of your choice (CUSTOM MAPPING > GAME). The pause menu carries the game's red PAUSED badge; its background
  is clear (default) or dark. The game's own navigation arrows
  sit on the minimap's rim (default), at the player as in the original, near the target only, both, or off; the
  first district's arrows to the gang phones can be switched off on their own (TUTORIAL ARROWS)
- **Manual camera** (ENHANCEMENTS > CAMERA, off by default): a steady camera - one fixed height on foot and in a car
  (the far view of a fast car), no automatic zoom, the car kept in the middle of the screen - zoomed step by step
  with a button of your choice, from 0.6X (close, about the game's own view on foot) through 0.8X and 1.0X out to
  2.0X. The distance on foot and the distance in a car are kept apart and saved: getting in or out, the camera
  glides to the other one
- **Day / night cycle** (off by default): day, sunset, night and sunrise over the game's own lighting - the street
  lamps light the city at night, the cars' headlights come on at dusk and go off in the day (sirens and brake lights
  stay), a lamp broken in a crash stays dark; a full day takes 24, 48 or 96 minutes, or set each phase's length
  to the second yourself (a phase at 0:00 is skipped - e.g. only daylight). A new game starts at 18:00, a loaded
  save at a random hour; the pause menu shows the time
- **Save anywhere** (off by default): SAVE GAME in the pause menu (free; not on a job, while wanted, in a car, in
  water or off the street) and LOAD GAME in the main menu bring you back exactly where you saved; the church saves
  work as before
- **Controls:** any SDL3 gamepad with hot-plug and rumble (explosions), a classic and a modern pad layout plus your
  own mapping. MODERN: gas and brake on the triggers, aiming with the right stick. CUSTOM: every function on foot and
  in a car mapped apart, walking and steering too, and each function on up to two buttons (press a second button
  and it is added; press again on a function with two and it is replaced) - e.g. walk with the d-pad and the stick;
  three mapping profiles beside the stock one. Keyboard only or keyboard + mouse, and a keyboard mapping of your own
  in the same way; an illustrated controller layout and a control overview
- **Analogue controls** (by maverick-hunter), ENHANCEMENTS > ANALOGUE: steering with the stick (presets, dead zone,
  curve, smoothing), gas and brake on a stick or the triggers - the press sets the speed the car drives at (from each
  model's own top speed), the brake brakes as hard as you press - with their dead zone and full point, and walking
  with the stick (three presets, dead zone); all on by default. Turret aim with the right stick (fire truck, tank, ...)
  always; in ENHANCEMENTS, off by default, PUNCH (with the weapon put away) and CAMERA PAN (Select + right stick)
- **Button combinations** in CUSTOM MAPPING: hold one button and press another (e.g. LB + A), so every function fits
  on the controller; a button used first in a combination still does its own function - on a short tap, or held
  alone for a moment
- **Sprint** (ENHANCEMENTS > SPRINT): a short sprint with a stamina bar, two presets, the bar's place of your choice
- **Enhanced lighting** (ENHANCEMENTS > LIGHTING, on by default): the game's lights per pixel, headlight pools, brake
  lights, sirens, glowing neon signs, bloom, fire and muzzle flash light, burning cars with smoke and embers, heat haze,
  shadows of pedestrians; ORIGINAL keeps the game's own look. **Gore** (ENHANCEMENTS > GORE, each on its own):
  blood on / off, bodies stay, bigger pools, longer-lasting blood, bloody tyre tracks from every car that runs
  someone over (fresh from the first car, less from each one after) and bloody drift marks out of the pool - NPC
  cars and your own car each with their own chance in 5 % steps, track length. Details:
  [docs/re/lighting.md](docs/re/lighting.md)
- **Mods:** every folder in `mods/` is one mod whose files stand in for the game's (graphics, maps, scripts,
  texts, sounds) - nothing in the game's own folder is changed; a folder name starting with `_` switches it off.
  RECOMP OPTIONS > MODS lists them, switches each on or off and shows each mod's own options. A mod can bring its own
  code (a `.dll` on Windows, a `.so` on Linux) through the mod API, so new features no longer need a pull request:
  [docs/mods.md](docs/mods.md). On Android only mods without code work: Android does not run code from the app's
  shared folder
- **MIXTAPE**, a radio station of your own: put your music (MP3, FLAC, Ogg Vorbis, WAV) into album folders under
  `media/`; it plays on like a radio station after the game's stations. All albums or one, in order or shuffled.
- **Languages:** English and Spanish come with the game. The translations pack adds **German, French, Italian, Polish,
  Russian, Japanese and Chinese** (all game texts; the port's own menus stay English, radio station names stay as
  they are). Pick the language in the game's options.
- Crash-safe saves, a detailed log in `data/gta2.log` (the previous run in `gta2.previous.log`)

## Known issues

- **Falling under the street:** loading a SAVE ANYWHERE save could put you under the street - fixed since v0.6.3. A drop
  under the street can still happen now and then, the trigger is not known; the game now gets you out by itself. If it
  happens to you, please open an issue and attach the log (BACK > Settings > Export log; it records the drop as
  `fall:`, `surface:` and `air rescue:` lines).

## Requirements

- Android 10 or newer, **arm64** (64-bit ARM)
- A GPU with a **Vulkan 1.1** driver (the system driver is enough; a Turnip driver package can be chosen too)
- Your own GTA 2: the freeware installer **`GTA2.exe`** or an **installed GTA 2 folder** (with `gta2.exe` and its
  `data` folder)
- Optional: the **translations pack** `GTA2-translations.pak` from
  [this app's releases](https://github.com/almost-drowned-rat/Grand-Theft-Auto-2-Recompiled-Android/releases) for
  German, French, Italian, Polish, Russian, Japanese and Chinese (English and Spanish come with the game)
- Free storage: about **2 GB** during the first start, about **500 MB** after it

## First start

1. Install the APK and open **GTA 2 Recomp**.
2. Pick your **GTA 2 installer** with **Browse...** - or an installed GTA 2 with **Folder...**. Optionally pick the
   translations pack and a graphics driver.
3. Tap **Install**. The app copies the game files into its own folder, translates the game's code to C and compiles
   it on your device (a few minutes, once). Keep the app open.
4. Tap **Play**.

Your installer or folder is only read: afterwards the game uses only its own copy, so you can delete or move the
original. After an app update the game is built again from that copy - no need to pick anything again.

## Playing

- **Controls:** any gamepad (also the Odin's built-in controls) or the **touch buttons**; rumble on the pad you used
  last, or the device's own vibration.
- **Player name:** on the PLAYER line press A (or Enter) - the on-screen keyboard opens, the name shows above it,
  Enter on the keyboard confirms it.
- **BACK** (the system back gesture / button) opens the side menu: **Back to the game**, **Controls** (touch
  buttons, layout, size, opacity), **Settings** (Saves: import / export, Export log, Soundtracks, Shaders, Graphics driver).
- **RECOMP OPTIONS** in the game's own options menu: render resolution, texture filtering, frame rate (30 / 60 /
  120 interpolated), aspect ratio (4:3 / 16:9 / 16:10 / 21:9 / AUTO, real widescreen), V-Sync, FPS counter, enhancements
  (a **minimap** with its own switches and a map of the whole district in the pause menu, a steady manual camera, a day / night cycle, save anywhere,
  analogue steering, sprint presets, the old GTA 2 Manager's gameplay settings), cheats, language, controls (classic / modern / own mapping in three profiles),
  MIXTAPE (your own music as a radio station: put album
  folders into `media/`), shaders (RetroArch slang shader packs: BACK > Settings > Shaders imports a .zip or a
  folder into `shader/`).
- The game's folder on the device: `Android/data/io.github.almostdrownedrat.gta2/files/` - `game/` (the game's
  files), `saves/`, `data/` (logs: `data/gta2.log`), `media/` (your music), `shader/` (your shader packs), `mods/` (every folder in it is one mod; on Android 11+ a
  file manager may not reach `Android/data` - copy mods there from a PC over USB).

## Building

See the desktop repository for the port; this branch adds `packaging/android/` (the app: setup, side menu, touch
controls, Vulkan driver loader) and its kit builder `packaging/android/make_setup_assets.py`.

## Licence

The app (`packaging/android/`) is GPL-3.0-or-later (`LICENSE-GPL-3.0.txt`); the port and the toolkit are MIT
(`LICENSE`, `LICENSES.md`). The APK carries SDL 3 (zlib), libadrenotools (BSD-2-Clause), CPython (PSF), capstone
(BSD-3-Clause), pefile (MIT), unshield (MIT) and the LLVM compiler (Apache-2.0 WITH LLVM-exception); their licence
texts are in the app (About and licences).

Grand Theft Auto and GTA are trademarks of Take-Two Interactive Software. This project is not affiliated with or
endorsed by Rockstar Games or Take-Two Interactive.
