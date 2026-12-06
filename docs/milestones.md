# GTA 2 Recompiled — milestones

Targets: Windows, Linux, Android. Renderer: Vulkan 1.1 baseline. Toolkit: winrecomp
(own toolkit for Win32 PE games; x86 lifter taken from xboxrecomp option-c; no Ghidra).

## M0 — Groundwork (DONE 2026-11-25)
- [x] Unpack the installer (InstallShield overlay -> data1.hdr/data2.cab -> unshield)
- [x] Analyse gta2.exe: imports, renderer DLLs d3ddll.dll (gbh_*) + Dmavideo.dll (Vid_*)
- [x] Create the winrecomp toolkit: lifter from option-c, Win32 PE front end
- [x] Full lift: 25,390 functions, 0 failed, 32 unresolved

## M1 — Clean lift
- [x] Clear out data decoded as code (arpl/iretd/outsb hits), write gta2 game.toml
- [x] Resolve the 32 unresolved indirect targets, set up icall feedback
- [x] Mark jump tables / switch tables, check SEH/CRT parts (startup code, _initterm table at .data 0x57c00c)
- [x] Gen into gta2_recomp/gen, stable partitions

## M2 — Runtime core (winrecomp/runtime)
- Note: the CMake build is Linux-tested; Windows (M7) and NDK (M8) builds come with those milestones
- [x] Guest memory: map the PE image at 0x400000 (.text/.rdata/.data/.bss), heap, stack
- [x] Import binding: IAT slots -> native handlers (216 imports, DLL!Func table)
- [x] Dispatcher for indirect calls / callbacks (WndProc, threads, timers)
- [ ] CMake build of the generated C (GCC/Clang on Linux, MSVC/clang-cl on Windows, NDK)
- [x] First start up to WinMain, log + crash report with guest address

## M3 — Win32 API layer (on SDL3)
- [x] KERNEL32: files (paths, case-insensitive), memory, threads/sync, time, ini/registry
- [x] USER32/GDI32: window, message loop, WndProc, cursor, MessageBox
- [x] ADVAPI32 (registry -> ini), SHELL32, ole32, VERSION, WINMM (timeGetTime, timers)
- [x] Settings that gta2 manager.exe writes -> our own settings menu (RECOMP OPTIONS, 2026-11-26)

## M4 — Renderer Vulkan 1.1
- Status 2026-11-26: main menu + in-game render correctly (HUD, lighting, sprites); original runs at 30 FPS
- [x] Native replacement for Dmavideo.dll (Vid_*: mode, flip, surfaces, gamma)
- [x] Native replacement for d3ddll.dll (gbh_*: textures, palettes, polygons, lights, DrawLine)
- [x] Vulkan 1.1 backend (swapchain, pipelines, texture cache), no 1.2+ dependency
- [x] Offscreen game image at RENDER RESOLUTION, final pass to the swapchain (ASPECT RATIO 4:3/16:9/16:10/21:9 as option-c/p: real wider view of the city, never stretched; frontend pillarboxed)
- [x] Slang shaders (RetroArch) via librashader (built from source, Vulkan only); shader packs + menu with M6
- [x] Real widescreen 16:9/16:10/21:9 (Hor+, all cameras, HUD anchored; 4:3 byte-identical to the original); verify pager/mission texts + fast-car zoom-out in M6
- [x] No busy-wait: menu + game loop sleep to their deadline (100 % -> ~3 % of a core), timing exact (30.3 Hz)
- [x] V-Sync (WR_VSYNC; menu line with M6)
- [x] FRAME RATE 60/120: moved behind M6 (own item below) - logic is frame-locked at 30 Hz, needs interpolated extra frames
- [ ] Android: landscape, preTransform identity

## M4b — FRAME RATE 60/120 (DONE 2026-11-26: maintainer "funktioniert tadellos"; FRAME RATE line in RENDERING before ASPECT RATIO)
- [x] Menu labels make the interpolation visible (maintainer 2026-11-26): FRAME RATE = 30 / 60 INTERPOLATED / 120 INTERPOLATED (first line of PERFORMANCE, shown once 60/120 work)
- [x] Keep the 30 Hz logic tick; render interpolated frames in between (camera + object positions/angles lerped, restored after the draw)
- [x] Make the render path re-runnable within a tick (sprite lists are cleared after each draw, 0x004C4D6E)
- [x] Per-tick animations / HUD stay per tick; FRAME RATE line in the PERFORMANCE sub-menu

## M4c — Rumble + custom soundtracks (DONE 2026-11-26)
- [x] Controller rumble: explosions make the controller rumble (their sounds: 61182 / 127022 bytes, grenade + molotov 69790, every blast's debris tail 105522 (2026-11-28); strength 0.35 + 0.65 x volume; CONTROLS: RUMBLE; maintainer: "funktioniert alles", 2026-11-26)
- [x] Custom soundtracks: radio station MIXTAPE after the last station (own albums from media/, plays on like a radio
      station, silent in the pause), SOUND > CUSTOM SOUNDTRACK: SOURCE (ALL ALBUMS / album) + PLAYBACK MODE (PLAY IN
      ORDER / SHUFFLE); station info label for every station (6 Funami FM / 7 Lithium FM heard; 8..11 order still
      to be heard in Residential / Industrial) - maintainer OK 2026-11-26

## M5 — Audio, video, input
- [x] Miles (mss32): samples, streams, 3D sound, MSSDS3DH -> SDL3 audio (native libs/miles.c, 2026-11-26)
- [x] Bink (binkw32): intros/movies (lifted binkw32, 32-bit surface, cooperative thread, 2026-11-26)
- [x] DirectInput 8: keyboard, gamepad (SDL3), controller layout (CLASSIC/MODERN/CUSTOM pad, CLASSIC/MODERN/KEYBOARD + MOUSE keys, CONTROLLER LAYOUT + CONTROL OVERVIEW pages, 2026-11-26)
- [ ] Android: touch controls

## M6 — Playable on Linux (DONE 2026-11-26: maintainer test "sieht alles gut aus")
- [x] Frontend/menu, missions load, saves (POSIX-safe writes): replaced files go through <name>.tmp + fsync + rename (+ folder fsync) in winrecomp kernel32 CloseHandle; checked 2026-11-26 (plyslot0.dat rewritten, no .tmp left)
- [x] RECOMP OPTIONS and CHEATS lines in the game's own options menu (CHEATS: the game's cheats as ON/OFF switches, one-shot cheats as actions; maintainer 2026-11-26)
- ~~Play through all three districts~~ dropped (maintainer 2026-11-26: too long; crashes are fixed as they show up)
- [x] Performance: constant 60 FPS, game logic speed correct (M4b: 61 / 122 frames per s at 60 / 120, ticks 33.0 ms; maintainer: "funktioniert tadellos", 2026-11-26)

## M7 — Windows build (DONE 2026-11-26, v0.7.0 Windows)
- [x] llvm-mingw clang build (runtime: Vulkan SDK headers, Threads, `wr_sleep_ns` high-resolution waits, Windows
      crash report), Win95 launcher (launcher/game_setup_ui_win95.c), the in-game RECOMP OPTIONS as on Linux
- [x] Release: tools/windows/release_windows.ps1 (docs/windows_release.md), GTA2-windows-x86_64.zip
- [x] Test on Windows 11 (RTX 3050 Ti): first start from GTA2.exe in ~3 min, menu + in-game at 30 and 60 fps
- [ ] Hang watchdog on Windows (POSIX only so far)

## M8 — Android build (only after M6 is finished and everything is tested; maintainer 2026-11-26)
- [ ] APK (ARM64), Vista launcher (Android standard), game data import
- [ ] Back menu in the fixed order, graphics driver (Turnip) row
- [ ] Test on the Odin 2

## After M8 (maintainer 2026-11-26; rumble + soundtracks moved to M4c)
- [x] Translations DONE 2026-11-26 (all game texts; our own menus stay English, maintainer): DE, FR, IT on the game
      font; PL, RU, JA, ZH on our own glyphs (src/gta2_text.c, Noto Sans / Noto Sans CJK Bold cut per language,
      OFL); GTA2-translations.pak (data/<letter>.gxt + data/fonts/<letter>.otf), letters g f i p r n c; tools gxt.py,
      tr_check.py (0 problems for every language), make_font.py, make_translations.sh. German checked in game by the
      maintainer; the others load clean and were looked at in screenshots (RU, JA, ZH). Radio station names
      1..11 all named (8..11 heard with GTA2_RADIO_TEST).
- [x] (was:) Own milestone (source texts: the game's e.gxt / bob_e.gxt, English, with s.gxt as a cross-check - the freeware edition ships only EN + ES; maintainer 2026-11-26: "das reicht"): complete translation of ALL story content and UI (radio station names and their music lines stay English everywhere; maintainer 2026-11-26) (game texts + our menus/launcher) into EN, FR, DE, IT, ES, JA, ZH, RU, PL; own text renderer + font (Latin-Ext, Cyrillic, CJK); shipped as a translations pak next to the launcher (like ZOE-subtitles.pak); LANGUAGE in the RECOMP menu

## v0.8.0 — Minimap, controls, camera, mods (maintainer 2026-11-27, from issues #1-#3)
- [x] MINIMAP: own radar from the level's .gmp/.sty, blips per category, POLICE, PAUSE MAP with legend, NAVIGATION
      ARROWS, free position (docs/re/minimap.md)
- [x] ENHANCEMENTS (was GAMEPLAY): LANGUAGE, MINIMAP, MANUAL CAMERA, PEDESTRIANS, TRAFFIC, SPRINT, MORE BLOOD
- [x] MANUAL CAMERA (off by default): CAMERA / ZOOM IN / ZOOM OUT buttons (docs/re/camera_distance.md)
- [x] CUSTOM MAPPING: MODERN by function (on foot / in a car), groups with headings, PROFILE STOCK / 1 / 2 / 3
- [x] mods/: one folder per mod read before the game's files (winrecomp wr_path_add_mod_dirs)
- [ ] Texture packs in mods/textures (postponed by the maintainer)
- [ ] Ray tracing: own Vulkan path, all RT GPUs (decided 2026-11-27, start after the maintainer's go)

## v0.9.0 — Day / night, save anywhere, steady camera (maintainer 2026-11-28, from issues #4 and #6)
- [x] Shader packs: Windows crash with any pack in shader/ fixed (one heap; issue #4), messages in gta2.log, hint
      for packs without presets; librashader.dll ships with every release (Windows too)
- [x] DAY / NIGHT (ENHANCEMENTS, off by default): day fully lit, sunset / night / sunrise over the game's own
      lighting, HUD never darkened; car lights by the time of day (headlights off in the day, sirens and brake
      lights stay, painted lamps covered, the U-Jerk Truck's four lamps), damage kept (docs/re/car_lights.md)
- [x] ENHANCEMENTS > DAY / NIGHT page (maintainer 2026-11-28): CYCLE on / off, PRESET 1 / 2 / 3 / 4 (12 / 24 / 48 / 96 min; 12 = issue #21, 2026-12-04) /
      CUSTOM, DAY / SUNSET / NIGHT / SUNRISE lengths to the second (0:00 skips a phase); pause menu: RESTART AREA
      before RECOMP OPTIONS
- [x] MANUAL CAMERA = a steady camera: fixed height, no speed zoom, no look-ahead (issue #6;
      docs/re/camera_distance.md 7)
- [x] SAVE ANYWHERE (ENHANCEMENTS, off by default): pause SAVE GAME, main-menu LOAD GAME (issue #6;
      docs/re/save_anywhere.md)
- [x] KEYBOARD CUSTOM: the keyboard's mapping by situation; minimap defaults = the maintainer's settings
- [x] PR #7 by maverick-hunter (reviewed, single player only), split into parts (maintainer 2026-11-28): analogue
      walking always (the stick), analogue pedals when gas / brake are on R2 / L2, ENHANCEMENTS > ANALOGUE STEERING
      (page: on / off, preset, dead zone, curve, smoothing), PUNCH (X on foot, CUSTOM MAPPING), TURRET AIM, CAMERA PAN
      (all off by default); ENDLESS SPRINTING cheat
- [x] ENHANCEMENTS > SPRINT (page): on / off, PRESET 1 (maintainer: 2.5 s, refill after 2.5 s, full in 8 s) / PRESET 2
      (PR #7: 3.5 s, 0.5 s, 3 s), SPRINT BAR on / off + position (default 52.5 % / 10 %, a sample bar while moving it);
      the stamina sprint in every scheme; ENHANCEMENTS order: the pages first, then the switches
- [x] Frame interpolation stays as it is (maintainer 2026-11-28: no further work; 30 fps recommended)
- [x] Frame interpolation reworked (maintainer 2026-12-02, "mach A, B und C"): heading + zoom blended, the sprite corner caches rebuilt for the blend (the old version only moved sprites in the first frame after a tick), pool-reused sprites start fresh, even frame grid (V-SYNC aware), blend from the tick schedule (docs/re/framerate.md 7)

## v0.9.1
- [x] Issue #9: ANALOGUE STEERING ON by default, the left stick analogue in a car in all four directions (gas / brake
      where they are on the stick; MODERN may put GAS / BRAKE on STICK UP / DOWN); new switch ANALOGUE TRIGGERS (ON)
- [x] Analogue gas as a target speed: pull x the model's own top speed (car data, docs/re/gameplay_input_pause.md
      3.4), linear; held there from below, rolls when eased off; brake and reverse gated to the pull. The flags were
      mixed up before: 0x93 drives forward, 0x91 brakes (the PR gated the brake) - read again in sub_0049FB00
- [x] ENHANCEMENTS > ANALOGUE (was ANALOGUE STEERING): STEERING, PEDALS (ANALOGUE TRIGGERS, DEAD ZONE, FULL AT),
      WALKING (PRESET SMOOTH / SNAPPY / HEAVY, DEAD ZONE)
- [x] Y on a RECOMP OPTIONS page resets only the marked line (CUSTOM MAPPING: that function's default)
- [x] MINIMAP hidden while a subtitle (pager / speaker message) is up, when it reaches into the bottom part
- [x] TURRET AIM always on, its switch removed (maintainer 2026-11-28)
- [x] CUSTOM MAPPING: button combinations on the controller (hold one, press another; the first one's own function
      on a tap, or held alone for 0.2 s); a NEW FEATURE! pop-up the first time CUSTOM MAPPING is opened (settings.ini news_combos)

## v0.9.2 (maintainer 2026-11-28)
- [x] Rumble for grenades and molotovs (their blast 69790 bytes, the debris tail 105522), a floor so far blasts are felt
- [x] DAY / NIGHT CUSTOM: lengths in minutes and seconds (OK: minutes, then seconds), 0 = that phase for good (only
      one; the others OFF), OFF = skipped, the third OFF makes the last one 0, Y = OFF; the page shows a day's length
- [x] Issue #12: CLASSIC / MODERN fixed layouts, CUSTOM = own mapping by function + MOVEMENT (CLASSIC / MODERN)
- [x] Issue #12: analogue brake, reverse and wheel angle through the car physics (maverick-hunter's analog-physics-v2)
- [x] Fall watch: `fall:` lines in the log when the player drops a block on foot (falling under the street: known issue)

## v0.9.3 (maintainer 2026-12-01)
- [x] Issue #16: LOAD GAME (save anywhere) puts the player back on the saved spot - the game's spawn moved him to a
      block centre, sometimes the next block, at the old height: air at ramps, the player fell under the city
- [x] Issue #16: air rescue (on foot, still on air or below level 0 -> last safe spot); SAVE GAME refused on air
      ("SAVING BLOCKED, BECAUSE IN NON PLAYABLE AREA")
- [x] Issue #15: a mission script asking for a ped with neither car nor body no longer crashes (sub_00434B80)
- [x] Issue #13: MANUAL CAMERA zooms closer - CAMERA DISTANCE 0.6X / 0.8X before 1.0X (0.6X = about the game's own
      view on foot); old settings stay valid (stored by value)

## Planned — Mod support with code (maintainer 2026-11-28)
- [ ] Mods that bring their own code: a plugin interface (C) for mods/<name>/ (mod.ini + plugin.dll / .so), the game
      loads them and lists them with their options under RECOMP OPTIONS > MODS - so features such as the analogue
      controls of PR #7 can come as mods, without a pull request. Android: L (code loading is restricted there).
      First candidate: ANALOGUE STEERING (built in for v0.9.0).

## Own waypoint on the map (maintainer 2026-12-04; v1.2.1)
- [x] MAP page (pause menu): a cross moved with the stick, the d-pad or the arrow keys (faster the longer held);
      A / Enter sets a marker there, again on it removes it
- [ ] The mouse on the MAP page
- [x] The marker on the minimap (on its rim pointing the way when outside) and the big map
- [ ] The distance to it
- [x] Gone by itself when you get there (and when the district changes)
- [ ] Multiplayer (M9): the team / coop players see each other's markers

## M9 — Multiplayer (issue #8; maintainer 2026-12-03 / 12-04)
Goals: up to **12 players**; **Windows, Linux and Android together in one game**; no server of our own and no
manual port opening; steadier and smoother than the original DirectPlay netcode (froze with more than two players).
Ideas from reG2 issue #85 (another project: ideas only, none of its code).

### M9.1 — Analysis (first, nothing built before it)
- [x] The game's network code: what is sent, when, how the simulation stays in step (every machine runs the world)
      -> docs/re/multiplayer.md
- [x] The DirectPlay (DPLAYX) layer in the port today
- [ ] Determinism across x86-64 and ARM64 (the game is mostly fixed point - prove it with test games)
- [ ] Which of the port's extras change the world (pedestrians, traffic, day / night, camera view rect -> spawning):
      the host's values for everyone, or off in a network game
- [x] 3-4 instances with simulated lag and packet loss (network layer: host + 3 guests, loss / lag, tests/test_net)
- [x] 12 players instead of the original 6 (the sites listed; the work is M9.4): player arrays, start points, HUD / score, bandwidth
- [ ] Coop in story mode (M9.5): does the single-player city and its scripts carry several real players?

### M9.2 — Network layer
- [x] DirectPlay -> own network layer (UDP), the same on Windows, Linux and Android (winrecomp wr_net + dplay.c;
      built and tested on Windows so far)
- [x] Version check when joining (same game build on every machine)
- [x] LAN: games found by themselves, shown in a list
- [x] Join by code: 8 symbols or a 12-letter code (XXXX-XXXX-XXXX), or an address; no port opening by hand - the
      router's port via UPnP / NAT-PMP / PCP, the public address via STUN (wr_net_nat)
- [ ] A fallback for networks where that fails (e.g. mobile data)
- [ ] Tested over the real internet (two networks)
- [x] A dropped player never freezes the game; others are told (time-out and goodbye, "player left")
- [x] Network version instead of the build id: a protocol number raised only when the world can differ (relift,
      world-changing options, net code), so a day-old release still plays; a state checksum that ends a desynced
      game with a message; clear "please update" messages and marks in the LAN list (maintainer 2026-12-05).
      Done 2026-12-05: `GTA2_MP_PROTO` (src/gta2_mp.h), `tools/check_netver.sh` (release_linux.sh runs it), the
      game's own sync check on with our check value (RNG + player positions), OUT OF SYNC box then the match ends;
      loopback-tested (90 s clean, a forced desync caught on both machines at the same tick)

### M9.3 — Main menu: MULTIPLAYER
- [x] A new main-menu line **MULTIPLAYER** - host and join from the game itself, no separate program like the
      original GTA 2 Manager, no dedicated server
- [x] Every option there (game type, district, game speed, time / score limit, police), set first and confirmed with
      CREATE GAME, then a waiting screen; own full-screen look (maintainer 2026-12-05), pad and keyboard; an
      on-screen keyboard for typing with a pad
- [ ] Android touch on those screens (taps, the system keyboard for names and codes)
- [ ] Player count set by the host; empty places filled with bots or left free (host's choice)
- [ ] Android can host too: decide and test what happens when the host's app goes to the background (a phone call,
      another app) - keep running (foreground service + notification) or pause for everyone with a message; never
      drop the others without a word

### M9.4 — The original game types
- [ ] Frag, Points and Tag in the three districts, as the game has them, with up to 12 players

### M9.5 — Coop in story mode (after M9.4; needs the M9.1 answer)
- [ ] The host loads his own single-player save; only that one story progress is in the game and only the host's
      save is written
- [ ] Guests join his city without progress of their own and roam with him or on their own
- [ ] Only the host takes jobs at the phones; a job fails only when the host dies or is arrested; guests come back
      after dying; respect, money and progress count for the host
- [ ] Loading, cutscenes and job starts while guests are on the move
- [ ] Map markers (own waypoint, see above) shared with everyone in the game

### M9.6 — Capture the flag (own mode, after M9.4)
- [ ] Two teams (clothes coloured like the gangs), friendly fire on / off
- [ ] A flag at each team's base, bases set per district; dropped where its carrier dies, sent home when a team
      member touches it, scores at your own base while your flag is there
- [ ] Option: the flag carrier may drive
- [ ] Score on screen, both flags on the minimap

### Open
- [ ] Split screen (asked, not decided)

## M10 — Release
- [ ] Repos (main + -Android), README, AI note, .recomp.json, recomplauncher.json
- [ ] Linux AppImage (Win2000 launcher), Windows zip, Android APK
- [ ] Release notes per version, link to the Android version

## v1.3.4
- [x] Patch 1.03 built in: the fixes of Rockstar's 1999 patch to the mission scripts, which the freeware lacks, are
      applied in memory to the unmodified scripts (no patch files needed or shipped; modded scripts untouched):
      Residential's done bonus cars no longer come back after loading a save, its second kill frenzy can be
      finished, the rm1 phones go dead after the job, Industrial's "all jobs of this gang done" comes once,
      Industrial multiplayer's two floating parked cars stand on the ground (docs/re/scripts.md)
- [x] Network version 2 (the Industrial multiplayer change reaches the world)
- [x] ENHANCEMENTS > WEATHER (off by default): FOG of the game's own steam, smoke and dust sprites plus a veil, in the
      world's light (src/gta2_fog.c, from the weather work on agent-l/rain). Dynamic like real fog
      (src/gta2_weather.c): the density wanders, banks roll in and clear; MODE ALWAYS / RANDOM (forms at night and
      sunrise, lifts in the morning; default) / BY TIME OF DAY; FOG STRENGTH LIGHT / MEDIUM / THICK. Rain, snow and
      the thunderstorm plug into the same control later

## v1.3.3 (maintainer 2026-12-06)
- [x] Issue #15: a car's shot with nobody at the wheel and no turret no longer crashes (sub_004BE980 at 0x00490366)
- [x] Issue #24: LEVEL EXIT ARROW on its own (AT PLAYER / ON MINIMAP / BOTH / OFF) and GANG ARROWS TRANSPARENCY (0 .. 100 % in 5 % steps) on the
      MINIMAP page; ARROW DISTANCE (0 % = the game's own, 100 % = the screen's edge); no dots on the
      minimap's rim - NEAR TARGET puts the far arrows there as arrows;
      GANG PHONES TRANSPARENCY the same for the gang phones and marks in the minimap
- [x] Android #9 / #10: MODERN with a half-pushed stick jumped only as far as it walked (the ANALOGUE speed scaled the
      jump) - the player fell short of platforms and crates. A jump now has the game's full speed as with CLASSIC
      (headless test GTA2_TEST_STICK: half stick 0.6 -> 1.3 blocks, the same as CLASSIC)
- [x] Android #10 (maintainer 2026-12-06): ENHANCEMENTS > JUMP ASSIST (off by default): in the air the speed +15 %, so a
      jump lands a little further - platform jumps are pixel-exact in the original game (headless: full stick 1.50 ->
      1.72 blocks, half 1.56 -> 1.80, the same air time)

## v1.2.1 (maintainer 2026-12-05)
- [x] Own waypoint on the MAP page (see above)
- [x] From the Android port: ASPECT RATIO AUTO (the display's own shape; default on Android), name entry - Return
      held when it opens no longer confirms the empty name
- [x] CUSTOM MAPPING: Square / X (Delete / Backspace) takes a function off its buttons
- [x] Key hints in every menu (bottom right: CONFIRM / BACK, CLEAR / DEFAULT) and CUSTOM MAPPING's bindings as
      symbols - Xbox, PlayStation (PS1 look), Switch or keyboard, by the device used last (Kenney's Input Prompts,
      CC0)
- [x] The waypoint as a blinking cross (the church's) on both maps

## v1.2.0 (maintainer 2026-12-04)
- [x] Portuguese (Brazil) and Portuguese (Portugal) in the translations pack (issue #20; letters b / t, own glyphs
      for ã / õ)
- [x] SAVE ANYWHERE on by default: 10 slots (SAVE 1 - SAVE 10, OVERWRITE?), AUTOSAVE (own switch, on) when a job
      starts, LOAD GAME page (AUTOSAVE on top), RESUME SAVED STATUS = the newest save
- [x] DAY / NIGHT presets by length 12 / 24 / 48 / 96 minutes, 12 the default (issue #21)
- [x] DISTANCE AT SPEED (issue #18): in a car the view pulls out with the speed; MANUAL CAMERA on by default,
      0.6X on foot and in a car, 2.0X at speed
- [x] Issue #22: START opens the menu again with CUSTOM mapping; a button may carry several functions

## v0.9.4 (maintainer 2026-12-02)
- [x] Fix FRAME RATE 60 / 120: cars and people now move, turn and zoom smoothly between the 30 Hz ticks (the extra
      frames repeated the first frame's sprite positions - the game draws from a cached outline; turning and zoom
      were not blended at all); frames come at an even pace with and without V-SYNC (docs/re/framerate.md 7)
