# Mission scripts (.scr) and patch 1.03

2026-12-06. [V] read in the disassembly or measured, [I] inferred. Port: `src/gta2_scrfix.c` (the fixes), the two
wrappers `sub_0047F280` / `sub_00475E90` in `src/gta2_manual.c`.

## Why

The freeware GTA 2 (v9.6, 2003) ships the scripts of the 1999 release without the fixes of Rockstar's patch 1.03
(December 1999). The port rebuilds those fixes as its own code: they are applied to the unmodified freeware scripts
in memory right after the game has read them. No file of the patch is shipped or needed.

## Format [V]

- Script manager `[0x6644BC]`: u16 `ptr[6000]` at +0x46C (record index -> data offset, 0 = no record), the data
  (0x10000 bytes) at +0x334C, the strings at `[+0x1334C]`.
- Main script (`sub_0047F280`, thiscall, (name), ret 4): file = `ptr[6000]` | data 0x10000 | u16 | strings 0x13FE
  (82656 bytes). Then `sub_00475D30` (string index), `sub_00475E00` (name), `sub_00476070` (mission preload cache
  when `+0x2F4 == 1`: tables at +0xAA934 + 0xC00 * n, data at +0x13354).
- Mission (`sub_00475E90`, thiscall, (name, u16 *out), ret 8; from the file or the cache): u16 base (= the main
  script's index count), u16, u32 size | `ptr[1536]` copied to `ptr[base..]` | data (size) at `ptr[base]`'s offset,
  right after the main script's data.
- Record: u16 this, u16 opcode, u16 next, u16 return value, then the parameters. `cmd(i)` = `sub_00476200`.
  Declarations keep a run-time slot in their first parameter bytes. IF: a condition record (next = the IF_JUMP),
  IF_JUMP (next = THEN's first command, parameter word 1 = the ELSE / ENDIF target).
- The declarations' pass `sub_00481400` (from `sub_00481890`, after the load) walks all 6000 indices and handles the
  declaration opcodes only (tables 0x4816B0 / 0x481658 and 0x4817E8 / 0x481794).
- The compiler leaves uninitialised bytes in padding and unused fields: two compiles of the same source differ there.
  A diff of the patch's files therefore filters fields the game does not read.

## What patch 1.03 changes (semantic diff of all 89 files) [V]

Downtown (wil) and its missions: nothing. Everything else that differs is compiler garbage or renumbering
(ste.scr's missions start 64 indices later in the patch). The real changes:

| File | Change |
|---|---|
| ste.scr | The 8 bonus cars (CAR_DECSET_2D 166 + n, thread 1228 + 46 n, save counter 348 + n): instead of a plain SET_CAR_GRAPHIC in the generator chain (1007 + n), after DEATH_ARR_STATE (770, before STOP_EXEC 771) per car: IF counter == 1: DISABLE_THREAD, DELETE_ITEM the car, CHANGE_BLOCK_SIDE (200 + n, 125, 2) side 4 tile 0x317 + n and side 3 flags 0x1000, CREATE_LIGHT (LIGHT 356 + n) at (200.5 + n, 125.5, 2.0) white, radius 2.0, intensity 255; ELSE SET_CAR_GRAPHIC. A done bonus no longer comes back after loading a save. |
| ste.scr | Second kill frenzy (START_BASIC_KF 1128 / START_BONUS1 1129): weapon 28 -> 18, "killed by" 1 -> 11 (as the first frenzy, 1122 / 1123) - the frenzy's weapon did not count. |
| ste_rm1, bil_rm1 | After the job: IF counter (283 / 126) == 1: SET_PHONE_DEAD (213 / 0x38) and DISABLE_THREAD the phone's thread (691 / 821). |
| bil_*: 21 missions | The gang's job counter (0x95 / 0x96 / 0x97): S_GREATER_I (counter, 6) -> S_EQUAL_I (counter, 7) - "all jobs of this gang done" once, not after every job from the 7th. |
| Industrial-2P / 4P / 5P / 6P | Two PARKED_CAR_DECSET_3D: z 3.0 -> 2.0 (0xC000 -> 0x8000, Q14). Industrial-3P is not in the patch (unchanged there too). |

## The port [V]

- Applied only when the loaded memory hashes (FNV-1a 64 over the pointer table and the data, as read) to the exact
  freeware file, and every record the fix touches has the expected opcode and values. Modded scripts, or scripts
  already patched to 1.03, are left as they are.
- New records go to indices the compiler left free (ste.scr: 373.., none referenced anywhere; missions: right after
  the mission's last index) and to the top of the data (main 0xF000, missions 0xFF00); no freeware script reaches
  there (the largest mission ends at 42720).
- Check: an offline harness loads each file the way the game does, runs the fixes and compares the result with the
  patch's file as the flow the game executes (each function, next / IF else, through the index map): ste, bil, wil
  and all 48 changed or renumbered files equal. In the game: Residential starts with the fix (log `scrfix:`); with the
  8 counters forced to 1 the bonus cars are gone and the lights exist, without them the cars stand.
- Dev: `GTA2_SCRFIX_DUMP=<folder>` writes the script memory after each load.
- Multiplayer: the Industrial change reaches the world, so the network version went up (GTA2_MP_PROTO 2).
