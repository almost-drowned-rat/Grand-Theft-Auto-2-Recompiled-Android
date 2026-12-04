# Mods

GTA 2 Recompiled loads mods from the `mods/` folder beside `data/` and `game/`. Every mod is listed in the game
under **RECOMP OPTIONS > MODS**, with its own page: an ON / OFF line, a status line and the mod's own options.

A mod is OFF until the player switches it on. A mod with code is loaded **from the next start** after that (the
menu offers RESTART NOW / LATER), and never while it is OFF.

## The folder

```
<game folder>/
    mods/
        <folder>/
            mod.ini
            <plugin>.dll      (Windows)
            lib<plugin>.so    (Linux)
            ...               the mod's own files
```

Folders starting with `_` or `.` are skipped (keep a disabled mod there). Mods are listed and started in the
order of their folder names.

### mod.ini

```ini
name = HELLO
version = 1.0.0
author = Someone
description = A LINE ABOUT THE MOD
description2 = UP TO FOUR LINES
plugin.windows = hello.dll
plugin.linux = libhello.so
```

Texts are shown in the game's own font: upper case `A-Z`, `0-9` and `. : - , ' / ! ? ( ) +` (lower case is raised,
anything else becomes a space). A folder named `textures` is not a mod. A mod without any `plugin.*` line is a data-only mod and is always on. A mod whose plugin is only for another
system is listed as NOT AVAILABLE ON THIS SYSTEM.

## The plugin

A plain shared library (64-bit, as the port) that exports one C function, declared in
[`src/mods/gta2_mod_api.h`](../src/mods/gta2_mod_api.h) - the only header a mod needs:

```c
#include "gta2_mod_api.h"

#ifdef _WIN32
#define EXPORT __declspec(dllexport)
#else
#define EXPORT __attribute__((visibility("default")))
#endif

EXPORT const gta2mod_plugin *gta2mod_entry(uint32_t version, const gta2mod_host *host);
```

The entry is called once at start, before the game's window exists. It returns the mod's table, or NULL to refuse
(say why through `host->log`). The status line then reads REFUSED TO START: SEE GTA2.LOG.

What the port gives (`gta2mod_host`):

- **folders**: the mod's own (`mod_dir`), the game folder, `data/` (logs) and the game's data files;
- **the game's memory**: guest address `va` is at `guest_base + va`; addresses stored in game memory are 32-bit
  guest addresses. `mem_valid` checks a range before reading it;
- **calls into the game's code**: `call_guest` (thiscall or stdcall/cdecl), only from inside a hook;
- **settings**: `setting_get_int` / `setting_set_int` in `saves/settings.ini`; keys start with a prefix of the mod's
  own;
- **options on the mod's page**: `option_add` during the entry, `option_get` later; the mod hears of a change
  through `option_changed`;
- `log`: one line into `data/gta2.log`, prefixed with `mod <folder>:`.

What the mod gives (`gta2mod_plugin`), every entry may be NULL:

- `status`: a short upper-case line for the mod's page, e.g. `RUNNING`;
- `shutdown`: the game ends;
- hooks in the game's own code: `object_draw` (a sprite object is drawn, 0 after), `hud_draw` (1 before the HUD,
  0 after), `ped_death` (before the game's own handler);
- `renderer`: a mod that draws the game itself (below).

All calls come on the game's thread. Nothing allocated crosses the boundary. The interface version
(`GTA2MOD_API_VERSION`) goes up on any change; a mod checks it in its entry.

## Renderer mods

A mod whose table has a `renderer` draws the game in place of the port's own renderer. The port then starts no
renderer of its own and passes every call of the game's renderer (`gbh_*`) and video (`Vid_*`) interfaces, with
the game's own arguments, plus the port's own 2D (menus, minimap, translated texts). `start` gets the native window
(HWND, or the X11 window); returning 0 there leaves drawing to the port as usual. `max_fps` caps the FRAME RATE
option (0: any).

The port's own world effects still come from the port, which learns them from the game's draws as always, and
reach the mod as calls of this frame in map coordinates (blocks: x east, y south, z up):

- `fx_ground_strip`: a bloody tyre track (ENHANCEMENTS > GORE), lying on the road;
- `fx_puff`: a puff of smoke over a car fire, alpha blended;
- `fx_streak`: an ember, added;
- `fx_light`: a light, `GTA2MOD_FX_FIRE` for a burning person's flames (flickering), `GTA2MOD_FX_EMBER` for an
  ember.

A mod that leaves one of them NULL simply goes without that effect. The game's own blood pools and their drying
(BIGGER POOLS, MORE BLOOD) are already in the quads `draw_quad` gets. F12 calls `screenshot` with the path of the
capture's picture; the port writes the folder and its `info.txt` itself.

Only one renderer mod draws: the first one ON by folder name. Another one is listed as ANOTHER MOD DRAWS THE GAME.

## Examples

- [`examples/mods/hello/`](../examples/mods/hello/): the smallest mod - one option, counts the hooks and logs them.
  Windows and Linux.
- [`examples/mods/rtx-remix/`](../examples/mods/rtx-remix/): RTX REMIX, a renderer mod - the graphics of
  [gta2-rtx-remix](https://github.com/gebdag/gta2-rtx-remix) by gebdag, in the 64-bit form 60plus made for this
  port. Windows and an NVIDIA RTX card; the Remix runtime comes from its own release (see its `package/README.txt`).
  On any other card it stays loaded but does not draw: NEEDS AN NVIDIA RTX GPU. Work in progress: not part of a
  release yet.

## Building

The port's toolchain (llvm-mingw on Windows, clang on Linux) builds both examples:

```
cmake -S examples/mods/hello -B build_hello -G Ninja && ninja -C build_hello
cmake -S examples/mods/rtx-remix -B build_rtx -G Ninja -DCMAKE_CXX_COMPILER=clang++ && ninja -C build_rtx
```

Each puts the finished mod folder under its build folder (`mod/<folder>/`), ready to copy into `mods/`.
