RTX REMIX - a mod for GTA 2 Recompiled
======================================

A path traced renderer (NVIDIA RTX Remix) in place of the game's own, for
Windows and an NVIDIA RTX graphics card. The city as real 3D geometry, the
game's street lamps, neon and headlights as real lights, lights for fire,
explosions and gunfire, and a day / night sky.

The graphics are those of gta2-rtx-remix by gebdag (MIT, LICENSE.gta2-rtx-remix),
in the 64-bit form 60plus made for GTA 2 Recompiled.

The game works without any of this: the mod is off until you switch it on, and
on any other graphics card, or without the runtime, the game simply draws as
always.


1. Put the mod in place
-----------------------

Unpack this zip into the game folder, so that this file is at

    <game folder>\mods\rtx-remix\README.txt


2. Add the RTX Remix runtime (once)
-----------------------------------

The runtime is not in this download. Get Remix Plus 1.5.1 for x64 games:

    https://github.com/RemixProjGroup/dxvk-remix/releases/tag/remix-plus-1.5.1
    file: Remix_Plus_v1.5.1_x64_games_release.zip

Unpack everything in that zip into this folder (mods\rtx-remix\), so that
d3d9.dll sits beside gta2_rtx_remix.dll. Take the "x64 games" package: the game
is 64-bit here. NVIDIA's own RTX Remix for x64 games also renders, but without
the Remix API lights and the day / night sky.


3. Switch it on
---------------

In the game: RECOMP OPTIONS > MODS > RTX REMIX > MOD: ON, then RESTART NOW.

The same page has the day / night cycle, the start time, the clock speed, the
city lights and the effect lights. Set RECOMP OPTIONS > RENDERING > ASPECT RATIO
to your screen's shape: the world is drawn at the window's shape. Alt+X in the
game opens Remix's own menu. The first start compiles Remix's shaders, which
takes a moment. FRAME RATE stays at 30 with this mod (Remix has its own frame
generation).

The page's second line says how it goes: RUNNING, NEEDS AN NVIDIA RTX GPU, or
REMIX RUNTIME MISSING.


Linux
-----

There is no RTX Remix runtime for Linux, so the mod is Windows only for now:
on Linux it is listed as NOT AVAILABLE ON THIS SYSTEM.


Files here
----------

    gta2_rtx_remix.dll      the renderer
    mod.ini                 the mod's line in RECOMP OPTIONS > MODS
    gta2dx9.ini             its settings
    gta2dx9_settings.ini    its fine tuning
    gta2dx9_effects.ini     lights for the game's particle effects
    rtx.conf                Remix settings for GTA 2 (keep this one: it also
                            keeps the keyboard with the game)

Logs: data\gta2.log (lines starting with "mod rtx-remix:"), data\gta2_rtx.log,
and mods\rtx-remix\rtx-remix\logs\ for Remix itself.
