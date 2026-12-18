<p align="center">
  <img src="assets/icon_256.png" alt="Grand Theft Auto 2 Recompiled for Android" width="160">
</p>

<h1 align="center">Grand Theft Auto 2 Recompiled - Android</h1>

<p align="center">
  <b>GTA 2 as a native Android game - rebuilt from its own code on your phone or handheld.</b>
</p>

<p align="center">
  <a href="https://github.com/almost-drowned-rat/Grand-Theft-Auto-2-Recompiled-Android/releases/latest"><img alt="Latest release" src="https://img.shields.io/github/v/release/almost-drowned-rat/Grand-Theft-Auto-2-Recompiled-Android?label=release"></a>
  <a href="https://github.com/almost-drowned-rat/Grand-Theft-Auto-2-Recompiled/releases/latest"><img alt="PC" src="https://img.shields.io/github/v/release/almost-drowned-rat/Grand-Theft-Auto-2-Recompiled?label=pc"></a>
  <img alt="Android 10+ arm64" src="https://img.shields.io/badge/platform-Android%2010%2B%20arm64-informational">
  <img alt="Vulkan 1.1" src="https://img.shields.io/badge/renderer-Vulkan%201.1-red">
  <a href="LICENSES.md"><img alt="MIT | GPL-3.0" src="https://img.shields.io/badge/licence-MIT%20%7C%20GPL--3.0-green"></a>
</p>

<p align="center">
  <a href="#highlights">Highlights</a> ·
  <a href="#play-in-three-steps">Play in three steps</a> ·
  <a href="#status">Download</a> ·
  <a href="#features-in-detail">Features</a> ·
  <a href="#playing">Playing</a> ·
  <a href="#building">Building</a> ·
  <a href="https://github.com/almost-drowned-rat/Grand-Theft-Auto-2-Recompiled">PC version</a>
</p>

The Android port of [Grand Theft Auto 2 Recompiled](https://github.com/almost-drowned-rat/Grand-Theft-Auto-2-Recompiled),
the static recompilation of *Grand Theft Auto 2* (PC). One app: you choose your own GTA 2, the game is translated and
compiled **on your device** once, and then it plays - with a gamepad, a handheld's own controls or touch buttons.

> This project contains **no game data and no game code**. You need GTA 2 yourself: the **2004 Rockstar freeware
> release** (`GTA2.exe`, the installer, about 360 MB) or a folder with a GTA 2 installed from it. The app never
> contains any of the game's code: it is built on your device from your copy.

> **AI disclosure:** AI assistance yes (Claude Code by Anthropic).

> **Early release, tested on two devices.** I have tested this port on an AYN Odin 2 Portal and a Samsung Galaxy S23
> (both Snapdragon 8 Gen 2, Adreno 740). Other devices may work, but I could not test them; reports are welcome.

## Highlights

| | | |
|---|---|---|
| 📱 | **Made for Android** | - always full screen; ROTATION in the BACK menu: tick the allowed angles 0° / 90° / 180° / 270° - one = fixed, several = turns with the device<br>- portrait: the picture at the top, the touch controls below it with a layout of their own<br>- ASPECT RATIO AUTO: the display's own shape, e.g. 20:9 or 19.5:9 (the default on Android)<br>- real widescreen: you see more of the city, nothing is stretched<br>- the menus stay 4:3<br>- render resolution and texture filtering of your choice |
| 👆 | **Touch controls** | - a ready layout at half size, every button movable and resizable<br>- LS for the radio and the radio wheel, RS for the horn<br>- button size and opacity<br>- a floating or a fixed left stick<br>- on Automatic they hide while a gamepad is used<br>- the device's own vibration |
| 🎮 | **Gamepads** | - any gamepad, also a handheld's built-in controls (e.g. the Odin's)<br>- rumble on the pad you used last (explosions, damage, running someone over - each on its own switch)<br>- MODERN 2 by default (gas on A, brake on X, fire on R2, weapon wheel on L1, radio on L3), MODERN (gas and brake on the triggers), CLASSIC or your own mapping<br>- a weapon wheel inspired by GTA V's, with slow motion<br>- a controller layout picture of your own pad (DualShock, Xbox or Joy-Con)<br>- button combinations such as LB + A<br>- three mapping profiles<br>- analogue steering, pedals and walking (by maverick-hunter) |
| ⬅️ | **BACK menu** | - the system back gesture or button opens a side menu<br>- Controls: controllers and touch on / off, edit touch controls (button size, snap to grid, opacity, single buttons, stick position), reset<br>- Rotation<br>- Graphics driver<br>- About and licences<br>- Import / Export: saves, soundtracks, shaders, translations, log |
| ⌨️ | **Player name** | - on the PLAYER line press A (or Enter)<br>- the on-screen keyboard opens<br>- the name shows above it<br>- Enter on the keyboard confirms it |
| 🔦 | **Enhanced lighting** | - every light of the game per pixel, on by default<br>- headlight pools and brake lights<br>- sirens<br>- glowing neon signs and bloom<br>- fire and muzzle flash light<br>- burning cars with smoke, embers and heat haze<br>- shadows of pedestrians<br>- ORIGINAL keeps the game's own look |
| 🩸 | **Gore** | - blood on or off<br>- bodies that stay<br>- bigger and longer-lasting pools<br>- bloody tyre tracks from every car that runs someone over<br>- bloody drift marks out of the pool<br>- bloody footprints of whoever walks through it<br>- its own chance for NPC cars and your car, in 5 % steps |
| 💥 | **Explosions** | - a big cloud over some blasts: column, mushroom or plume, or random<br>- dark smoke after the blast<br>- scorch marks on the ground<br>- debris in the car's own paint<br>- the fog pushed away and lit by fire |
| 🗺️ | **Map and minimap** | - a radar drawn from the game's own map files<br>- round, square or wide, size, zoom and place of your choice<br>- a full-screen map on Select: zoom in steps or smoothly, a panel (L1) to show or hide each kind of symbol<br>- the game's own symbols for phones, tokens, weapons, power-ups and kill frenzies<br>- police cars as the HUD's wanted head<br>- navigation arrows on the minimap's rim<br>- the whole district in the pause menu, with a legend and the progress list<br>- OPEN MAP straight from play<br>- your own waypoint, set on the map |
| 🎞️ | **Smooth frames** | - 30 (original), 60 or 120 FPS<br>- the frames in between interpolated<br>- the game logic keeps its original 30 ticks a second<br>- V-Sync, FPS counter, frame time |
| 🌙 | **Day / night, weather, camera, saving** | - day, sunset, night and sunrise<br>- fog in three strengths, made of the game's own pictures<br>- a full day in 24, 48 or 96 minutes, or every phase set yourself<br>- a steady manual camera without the automatic zoom<br>- one distance on foot and one in a car<br>- a LOOK-AHEAD car camera: more road in front of you at speed<br>- ZOOM TO FACTOR: one button to your own zoom and back<br>- SAVE GAME from the pause menu, free<br>- crash-safe saves |
| 🏠 | **Main menu and profiles** | - a main menu in the game's own look: PLAY, RECOMP OPTIONS<br>- the pause menu and RECOMP OPTIONS in a MODERN style (a panel on the left, tabs with L1 / R1) or CLASSIC<br>- the game blurred behind the pause menu (or dark, or clear)<br>- a page per profile: areas, bonus stages, save games<br>- rename and delete a profile right in the LOAD GAME list<br>- cheats per profile<br>- an on-screen keyboard for typing with a controller |
| 🧩 | **Mods** | - every folder in `mods/` is a mod<br>- graphics, maps, scripts, texts and sounds<br>- nothing in the game's own folder is changed<br>- switched on and off in RECOMP OPTIONS > MODS<br>- on Android only mods without code |
| 📻 | **Radio and MIXTAPE** | - hold L3 / LS in a car: a car radio, pick the station from a list or turn the TUNE knob, with real noise in between<br>- REMEMBER RADIO STATION: your last station in every car<br>- TURN RADIO OFF: the radio off as a station of its own<br>- your own music as a radio station<br>- MP3, FLAC, Ogg Vorbis and WAV<br>- one album folder each under `media/`<br>- all albums or one, in order or shuffled |
| 📺 | **Shaders** | - RetroArch slang shader presets through librashader<br>- the whole libretro collection as one `.zip`<br>- imported in BACK > Import / Export > Shaders |
| 🖥️ | **Graphics driver** | - Vulkan 1.1<br>- the system driver is enough<br>- or a Turnip driver package of your choice |
| 🌍 | **12 languages** | - English and Spanish with the game<br>- German, French, Italian, Polish, Portuguese (Brazil), Portuguese (Portugal), Russian, Japanese, Chinese and Korean with the translations pack<br>- all game texts |
| 🕹️ | **Gameplay extras** | - the fixes of the official patch 1.03 built in: no patch to install<br>- a short sprint with a stamina bar<br>- JUMP ASSIST: jumps a little further, if you want<br>- the old GTA 2 Manager's settings: pedestrians, traffic<br>- the game's cheats as switches |

## Play in three steps

1. **Download** the APK from the [latest release](https://github.com/almost-drowned-rat/Grand-Theft-Auto-2-Recompiled-Android/releases/latest) and install it.
2. **Open GTA 2 Recomp and pick your GTA 2** - the free 2004 installer `GTA2.exe` with **Browse...** or an installed GTA 2 with **Folder...** (and, if you like, the translations pack and a graphics driver).
3. **Tap Install and wait a few minutes once** while your game is built on the device - then tap **Play**.

---

## Status

**v0.9.4** - based on
[Grand Theft Auto 2 Recompiled v1.3.5](https://github.com/almost-drowned-rat/Grand-Theft-Auto-2-Recompiled/releases/tag/v1.3.5)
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

| | Android |
|---|---|
| System | Android 10+, arm64 |
| Graphics | Vulkan 1.1 (the system driver, or a Turnip driver package) |
| Game | GTA 2 freeware installer `GTA2.exe` or an installed GTA 2 folder |
| Storage | about 2 GB during the first start, about 500 MB after it |
| First start | a few minutes, once |

## Features in detail

Click a topic to open it.

<details>
<summary><b>Options, rendering and shaders</b></summary>

- **RECOMP OPTIONS** in the game's own options menu (no separate settings program):
  - **Rendering:** render resolution, texture filtering, frame rate, aspect ratio 4:3 / 16:9 / 16:10 / 21:9 /
    AUTO (AUTO, the default on Android: the display's own shape, e.g. 20:9 or 19.5:9; real widescreen: you see more
    of the city, nothing is stretched; menus stay 4:3). The game always fills the whole screen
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

</details>

<details>
<summary><b>Minimap, map and pause menu</b></summary>

- **Minimap and map:** a radar drawn from the game's own map files - size, zoom and position of your choice, round
  (default) or square. Gang phones, tokens, weapons, power-ups and kill frenzies show the game's own pictures of
  them, police cars the HUD's wanted head; missions, churches, garages and police each on their own switch (all on
  by default). The pause menu's MAP page shows the whole district with a legend and the game's own progress list
  (score, each gang's jobs, missions, kill frenzies, tokens collected) - also straight from play with the OPEN MAP
  button of your choice (CUSTOM MAPPING > GAME). The pause menu carries the game's red PAUSED badge; its background
  is clear (default) or dark. The game's own navigation arrows
  sit on the minimap's rim (default), at the player as in the original, near the target only, both, or off;
  ARROW DISTANCE pushes the arrows at the player out, up to the edge of the screen; all drawn alike; the
  first district's arrows to the gang phones can be switched off on their own (TUTORIAL ARROWS), the flashing
  arrow to the level's exit has its own place, whatever the other arrows do (LEVEL EXIT ARROW: at the player, on
  the minimap, both or off), and the gang arrows
  and the gang phones on the minimap can be drawn more see-through (GANG ARROWS / GANG PHONES TRANSPARENCY: 0 % .. 100 % in 5 % steps)

</details>

<details>
<summary><b>Camera, day / night and saving</b></summary>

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

</details>

<details>
<summary><b>Controls</b></summary>

- **Controls:** any SDL3 gamepad with hot-plug and rumble (explosions), a classic and a modern pad layout plus your
  own mapping. MODERN 2 (the default): MODERN on foot; in a car A gas, X brake / reverse, B handbrake, R2 fires, Y
  out, L1 tap the previous weapon / hold the weapon wheel, R1 look around, L3 tap the next station / hold the radio,
  L2 ZOOM TO FACTOR. MODERN: gas and brake on the triggers, aiming with the right stick, WEAPON WHEEL on L1, LOOK
  AROUND on R1, RADIO WHEEL on L3, OPEN MAP on Select. CUSTOM: every function on foot and
  in a car mapped apart, walking and steering too, and each function on up to two buttons (press a second button
  and it is added; press again on a function with two and it is replaced) - e.g. walk with the d-pad and the stick;
  three mapping profiles beside the stock one. Keyboard only or keyboard + mouse, and a keyboard mapping of your own
  in the same way; a picture of your own pad (DualShock, Xbox or Joy-Con) with every button's function, and a control
  overview
- **Weapon wheel** (inspired by GTA V's): hold L1 and a wheel of the weapons you carry comes up, the game in slow
  motion; pick one with the right stick. A tap is still the previous weapon; in a car WEAPONS / VEHICLE on top
- **Radio** (ENHANCEMENTS > RADIO): hold L3 (touch: LS) in a car - pick the station from a LIST or turn the TUNE
  KNOB with the right stick, with real radio noise between the stations; REMEMBER RADIO STATION keeps your last
  station in every car
- **Camera:** ZOOM TO FACTOR (L2) jumps to a zoom of your own and back; ZOOM SPEED 0.25X - 5.0X
- **Analogue controls** (by maverick-hunter), ENHANCEMENTS > ANALOGUE: steering with the stick (presets, dead zone,
  curve, smoothing), gas and brake on a stick or the triggers - the press sets the speed the car drives at (from each
  model's own top speed), the brake brakes as hard as you press - with their dead zone and full point, and walking
  with the stick (three presets, dead zone); all on by default. Turret aim with the right stick (fire truck, tank, ...)
  always; in ENHANCEMENTS, on by default, PUNCH (with the weapon put away, X / Square) and CAMERA PAN (R1 + right stick)
- **Button combinations** in CUSTOM MAPPING: hold one button and press another (e.g. LB + A), so every function fits
  on the controller; a button used first in a combination still does its own function - on a short tap, or held
  alone for a moment
- **Sprint** (ENHANCEMENTS > SPRINT): a short sprint with a stamina bar, two presets, the bar's place of your choice

</details>

<details>
<summary><b>Lighting and gore</b></summary>

- **Enhanced lighting** (ENHANCEMENTS > LIGHTING, on by default): the game's lights per pixel, headlight pools, brake
  lights, sirens, glowing neon signs, bloom, fire and muzzle flash light, burning cars with smoke and embers, heat haze,
  shadows of pedestrians; ORIGINAL keeps the game's own look. **Gore** (ENHANCEMENTS > GORE, each on its own):
  blood on / off, bodies stay, bigger pools, longer-lasting blood, bloody tyre tracks from every car that runs
  someone over (fresh from the first car, less from each one after) and bloody drift marks out of the pool - NPC
  cars and your own car each with their own chance in 5 % steps, track length. Details:
  [docs/re/lighting.md](docs/re/lighting.md)

</details>

<details>
<summary><b>Mods, music and languages</b></summary>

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

</details>

- Crash-safe saves, a detailed log in `data/gta2.log` (the previous run in `gta2.previous.log`)

## Known issues

- **Falling under the street:** loading a SAVE ANYWHERE save could put you under the street - fixed since v0.6.3. A drop
  under the street can still happen now and then, the trigger is not known; the game now gets you out by itself. If it
  happens to you, please open an issue and attach the log (BACK > Import / Export > Export log; it records the drop as
  `fall:`, `surface:` and `air rescue:` lines).

## Requirements

- Android 10 or newer, **arm64** (64-bit ARM)
- A GPU with a **Vulkan 1.1** driver (the system driver is enough; a Turnip driver package can be chosen too)
- Your own GTA 2: the freeware installer **`GTA2.exe`** or an **installed GTA 2 folder** (with `gta2.exe` and its
  `data` folder)
- Optional: the **translations pack** [`GTA2-translations.pak`](https://github.com/almost-drowned-rat/Grand-Theft-Auto-2-Recompiled-Android/releases/latest/download/GTA2-translations.pak) from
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
- **BACK** (the system back gesture / button) opens the side menu: **Back to the game**, **Controls** (Controllers with
  touch on / off, Edit touch controls: button size, snap to grid, opacity, single buttons, stick position; Reset touch layout), **Graphics driver**, **About and licences**,
  **Import / Export** (Saves, Soundtracks, Shaders, Translations, Export log), **Exit game**.
- **RECOMP OPTIONS** in the game's own options menu: render resolution, texture filtering, frame rate (30 / 60 /
  120 interpolated), aspect ratio (4:3 / 16:9 / 16:10 / 21:9 / AUTO, real widescreen), V-Sync, FPS counter, enhancements
  (a **minimap** with its own switches and a map of the whole district in the pause menu, a steady manual camera, a day / night cycle, save anywhere,
  analogue steering, sprint presets, the old GTA 2 Manager's gameplay settings), cheats, language, controls (classic / modern / own mapping in three profiles),
  MIXTAPE (your own music as a radio station: put album
  folders into `media/`), shaders (RetroArch slang shader packs: BACK > Import / Export > Shaders imports a .zip or a
  folder into `shader/`).
- The game's folder on the device: `Android/data/io.github.almostdrownedrat.gta2/files/` - `game/` (the game's
  files), `saves/`, `data/` (logs: `data/gta2.log`), `media/` (your music), `shader/` (your shader packs), `mods/` (every folder in it is one mod; on Android 11+ a
  file manager may not reach `Android/data` - copy mods there from a PC over USB).

## Building

See the desktop repository for the port; this branch adds `packaging/android/` (the app: setup, side menu, touch
controls, Vulkan driver loader) and its kit builder `packaging/android/make_setup_assets.py`.

## Credits

<a href="https://github.com/ThirThee"><img src="https://github.com/ThirThee.png" width="48" alt="ThirThee"></a>

- [ThirThee](https://github.com/ThirThee) - the icon and logo (issue #11), and the save that found the jump bug
  (issue #10)
- [maverick-hunter](https://github.com/maverick-hunter) - the analogue controls

## Licence

The app (`packaging/android/`) is GPL-3.0-or-later (`LICENSE-GPL-3.0.txt`); the port and the toolkit are MIT
(`LICENSE`, `LICENSES.md`). The APK carries SDL 3 (zlib), libadrenotools (BSD-2-Clause), CPython (PSF), capstone
(BSD-3-Clause), pefile (MIT), unshield (MIT) and the LLVM compiler (Apache-2.0 WITH LLVM-exception); their licence
texts are in the app (About and licences).

Grand Theft Auto and GTA are trademarks of Take-Two Interactive Software. This project is not affiliated with or
endorsed by Rockstar Games or Take-Two Interactive.
