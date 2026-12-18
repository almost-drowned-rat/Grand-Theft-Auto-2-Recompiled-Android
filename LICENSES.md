# Licences

- **The port** (everything in this repository unless named below): MIT, see `LICENSE`.
- **`launcher/`** (the Linux launcher, a separate program): GPL-3.0-or-later, see `launcher/LICENSE`. It comes from
  the launcher of Zone of the Enders Recompiled (ps2recomp-option-p, the same author's). Its fonts
  (`launcher/fonts/`, Liberation Sans): SIL Open Font License 1.1.
- **The toolkit** [winrecomp](https://github.com/almost-drowned-rat/winrecomp) (runtime, Win32 layer, lifter): MIT,
  with the third-party notices in its `NOTICE`.
- **Released builds** also carry SDL 3 (zlib), librashader (MPL-2.0, unchanged; Linux and Windows), capstone
  (BSD-3-Clause), pefile (MIT), unshield (MIT), CPython (PSF) and the LLVM compiler (Apache-2.0 WITH
  LLVM-exception); their licence texts are in the release.
- **The example mods** (`examples/mods/`): `hello/` is the port's own (MIT). `rtx-remix/` is the graphics part of
  [gta2-rtx-remix](https://github.com/gebdag/gta2-rtx-remix) by gebdag, in the 64-bit form 60plus made for this
  port (issue #1): MIT, see `examples/mods/rtx-remix/LICENSE.gta2-rtx-remix`. Its `deps/bridge_api/` headers are
  NVIDIA's RTX Remix API (MIT, notice in each file). The RTX Remix runtime itself (dxvk-remix, zlib) is not part of
  the repository or the mod download; the player gets it from its own release.
- **The button and key symbols** of the menus (`src/gta2_prompts.h`, made by `tools/make_prompts.py`): Kenney's
  [Input Prompts](https://kenney.nl/assets/input-prompts) 1.5A, CC0 1.0 (public domain); the PlayStation ones
  recoloured to the PS1 look.
- **The MULTIPLAYER screens' font** (`src/gta2_uifont_data.h`, made by `tools/make_ui_font.py`): Noto Sans Medium
  and Bold, cut to Latin-1, SIL Open Font License 1.1 (`docs/licenses/OFL-NotoSans.txt`).
- **The translations pack** (`GTA2-translations.pak`): the translated texts by this project; the fonts in it are
  Noto Sans and Noto Sans CJK (SIL Open Font License 1.1; `docs/licenses/OFL-NotoSans.txt`,
  `docs/licenses/OFL-NotoSansCJK.txt`, both also in the pack under `data/fonts/`).

No game data and no code of the game are part of this repository or its releases. Grand Theft Auto and GTA are
trademarks of Take-Two Interactive Software.
