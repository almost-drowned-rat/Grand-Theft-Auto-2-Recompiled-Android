# Multiplayer (M9.1 analysis, 2026-12-05)

How GTA 2 (the 2004 freeware GTA2.exe) plays over the network, what the port replaces, and what 12 players, Android
and coop would need. [V] = read in the code, [I] = inferred. Addresses are GTA2.exe.

## Summary

- GTA 2 runs **deterministic lockstep**: every machine simulates the whole world; per game tick each machine sends
  only its own input (4 or 8 bytes) to all others and waits until it has everyone's input for that tick [V].
- It drives **DirectPlay 3 (Unicode) itself** with its own session browser and lobby (Win32 dialogs) - no lobby
  launch [V]. Settings travel as the data of one DirectPlay group [V].
- The port replaces DPLAYX with its own **DirectPlay 3 over UDP** (winrecomp `win32/dplay.c` on
  `platform/wr_net.c`): the game's network code stays unchanged; the host orders all session changes so every
  machine numbers the players the same way.
- **6 players** are hard-coded in ~20 places (arrays of 6, loops to 6, an 8-bit drop mask, the game object's
  player array) - 12 is possible but a real patch set (section 6).
- The port's own extras that change the simulation (camera rect, ped extras) must be equal on all machines or off
  in a network game (section 7).

## 1. Objects and imports [V]

- DPLAYX: only ordinal 5 (DirectPlayLobbyCreateW, call 0x00408CB5) and ordinal 1 (DirectPlayCreate, 0x0040B18C -
  only with the modem service provider, to list modems).
- CoCreateInstance 0x00408C9E: CLSID_DirectPlay {D1EB6D20-8923-11D0-9D97-00A0C90A43CB}, IID_IDirectPlay3
  {133EFE40-32DC-11D0-9CFB-00A0C90A43CB} -> network object +0x5E0. The lobby (QI IDirectPlayLobby2
  {0194C220-A303-11D0-9C4F-00A0C905425E}, +0x5DC) is used only for CreateCompoundAddress / EnumAddress.
- Network manager = global 0x674268 (ctor sub_0040A2C0, vtable 0x56E740); code 0x00408A90-0x0040C5D0
  ("NetworkX.cpp"); the dialogs ("netui") 0x00405A40-0x00408A90. Application GUID
  {561E8920-5C70-11D2-AD00-00A0C9B61398}.

## 2. Session flow [V]

| step | call (site) | notes |
|---|---|---|
| connections | EnumConnections 0x0040BDCE, InitializeConnection 0x0040B2EF | TCP/IP address built with CreateCompoundAddress (INetW host) |
| browse | EnumSessions 0x0040B34F / 0x0040C52C, flags ASYNC+AVAILABLE, every 1000 ms | |
| host | sub_0040A5B0: Open CREATE (dwMaxPlayers 6 at 0x0040A621, flags OPTIMIZELATENCY), CreatePlayer, CreateGroup (data = settings), AddPlayerToGroup | host flag +0x5C8 |
| join | sub_0040B8F0: Open JOIN\|RETURNSTATUS, CreatePlayer, EnumGroups, EnumGroupPlayers, GetPlayerData each, AddPlayerToGroup(self), GetGroupData | |
| settings change | SetGroupData guaranteed 0x00409E86 -> DPSYS_SETPLAYERORGROUPDATA on the clients | |
| lobby chat | SendChatMessage 0x00409D58 -> DPSYS_CHAT | |
| start | sub_0040AB90: START (wire 8, the only guaranteed Send), SetSessionDesc JOINDISABLED | |
| quit | client: QUIT (wire 5), DestroyPlayer, Close; host: DeletePlayerFromGroup all, DestroyGroup, DestroyPlayer, Close | |

Player slots (+0x754: group, count, u8 seq[6], 6 slots x 0x2C) are handed out in the order DPSYS_ADDPLAYERTOGROUP
arrives (sub_00409360); own slot +0x5D0. System messages handled (sub_0040B520): 0x3, 0x5, 0x7, 0x21, 0x31,
0x102, 0x109. No host migration.

## 3. Game messages [V]

Byte 0 = type (encoder sub_0040A7F0, decoder sub_00409680); all Sends are unreliable except START.

| type | size | content | when |
|---|---|---|---|
| 1 | 2+4/8 | input {1, seq, dword0 [, dword1]} | every tick, to all |
| 9 | 2/6 | input, dword0 same as last time | every tick |
| 2 | 13 | ping {2, origin, responder, time} | every 1000 ms in the lobby |
| 3 | 32 | check block (section 5) | game start |
| 4 | 1 | ready | game start |
| 5 | 2 | I quit | leaving |
| 6 | 6 | player X dropped | after the input timeout |
| 7 | 2 | end game | never sent (dead code 0x0040AED0), still handled 0x00462309 |
| 8 | 1 | start | host |

Inputs carry an 8-bit sequence; a 48-entry reorder buffer (+0x8F4) keeps early ones; Receive is polled up to 500 ms
per call (sub_0040C120).

## 4. Lockstep [V]

Per tick (sub_004626D0, run by sub_00462A30 at the game-speed interval): time limit clock (sub_00462530, 30 ticks
= 1 s), tag timer (sub_004821C0); remove players in the drop mask [0x662736]; read own input (sub_0045FD10) into
0x6626F8[slot], send it (sub_00462440); **wait for every other input of this tick** (sub_00462140); apply all
(sub_004624E0). No input delay: tick N uses tick N's inputs - so the tick rate in a network game is bounded by the
round trip (host relay: guest -> host -> guest).

- Input dword0: bits 0-11 actions, 12-20 a key's scan code, bit 21 key down - unmapped keys (the F10 chat, quit
  prompt) travel inside the input, every machine runs every player's chat (sub_004CA5D0) - no chat message needed.
- Input dword1 (only with do_sync_check [0x5EADA8]): random(100) from the game RNG 0x663764; a mismatch = error
  0x7EC "Sync error (random)" (0x004622DB) - the only desync check ("(mission)" 0x7ED is never raised).
  **The port (2026-12-05):** do_sync_check is set on every machine of a network game (gta2_mp_netui); a hook after
  0x00462481 folds a check value into this machine's dword1 (FNV of the RNG's first two dwords and every player
  ped's x / y / z, ped = player+0x2C4, +0x1AC..+0x1B4), so a drifted world is caught even when the RNG agrees; the
  mismatch at 0x004622CF goes to gta2_mp_desync instead of the fatal error: "OUT OF SYNC" for 4 s, then the match
  ends (FN_END_GAME, the normal results screen). Test: GTA2_MP_DESYNC_TEST=<tick> on one machine.

**Teaser (release 2026-12-05):** MULTIPLAYER shows only its first page under an UNDER CONSTRUCTION tape; BACK is the
only key, no network search (`teaser()` in src/gta2_mpui.c). Every MP test needs **GTA2_MP_FULL=1**; the build
define GTA2_MP_TEASER 0 ends the teaser once multiplayer is released.
- A missing input: every 1000 ms the last two inputs are sent again to the missing player; after 6 rounds (25 on
  the first tick, [0x662784]) the player is dropped (wire 6, sub_00461DD0) and the game goes on. The host or
  ourselves dropped = the game ends.

## 5. Join check (game start) [V]

Each machine sends a 31-byte block (sub_00461C60): debug-flag bits, .gmp size, .sty size, .scr byte sum, version
major/minor [0x673F54]/[0x673F58], data\nyc.gci byte sum, language flag, slot. sub_00462850 compares; any
difference: message box and exit(1) on the machine that sees it (sub_00462820). The port adds its own version check
on join (wr_net HELLO build number), so mismatched builds never get that far. Since 2026-12-05 that number is the
**network version** `GTA2_MP_PROTO` (src/gta2_mp.h; raised only when the world can differ, checked before a
release by tools/check_netver.sh), not a hash of the build: a day-old release still plays. HELLO and the LAN TELL
carry the version text too; the host's refusal says who has to update, the LAN list marks newer / older games.

## 6. 6 players -> 12

Storage sized 6 [V]: game object [0x5EB4FC] (0x40 bytes, 0x00461E7C; player pointers +4..+0x1B, fields behind it),
multiplayer object 0x665704 (+4 u32[6], +0x20 u8[6]), input arrays 0x6626F8 / 0x662B4C / 0x662B1C / 0x662750
(6 x 8 bytes, copied as 12 dwords at 0x00462156, 0x00462172, 0x00462799), 0x5D3378 u32[6], 0x5D3370 u8[6], the
network object's slot table and 6 receive buffers (0x0040A37D). Loops bound 6: 0x0042410D, 0x0045BDAB, 0x0046251C,
sub_00462140 (unrolled 0x0046219D-0x004621F4, 0x004623B4, 0x00462420), 0x00409368/0x00409375, 0x00409A9D,
0x0040AABD, 0x0040C014, sub_00409F90, 0x0040A473. Masks: [0x662736] 8-bit. Session dwMaxPlayers 0x0040A621.
HUD/score walk the players by count (sub_0045A8D0 / sub_0045A910) [V]; whether 12 rows fit on screen and how many
PLAYER_PED start points each map script declares: open.

**Plan:** move the arrays to port-owned memory of 16 and patch each site (wrapper overrides of the small functions,
patched immediates for the bounds), widen the drop mask to 16 bits; extra start points for maps that declare only 6
(spread around the declared ones). Bandwidth is no issue (12 x 8 bytes per tick). Done in M9.4 after 2-6 players
work.

## 7. Determinism (Windows x86-64, Linux, Android ARM64)

The lifted code is integer x86 semantics on every host; float math goes through the same C on every host, but
compilers may contract a*b+c into FMA on ARM64 (-ffp-contract) - the build must use -ffp-contract=off for the lifted
code on every target [I]. The port's own changes that touch the simulation must be the same on all machines or off
in a network game: the camera rect (traffic / ped spawning follows what the camera sees, docs/re/enhancements.md),
the ped extras, the game-speed / frame-rate settings (the tick interval). The game's own sync check (dword1) is
switched on in network games of the port, so any divergence shows up at once instead of as two different worlds.

## 8. Coop in the story

The game has no coop: the story scripts know one player and the mission state is not part of the lockstep checks.
A lockstep coop is possible in principle (both machines run the same script) but needs a second player ped in
single-player levels, the script's player references doubled, and saves/cutscenes handled - a project of its own;
not part of M9.1-M9.3.

## 9. The port's replacement

- winrecomp `platform/wr_net.{c,h}`: UDP, host relays (only the host must be reachable), reliable + ordered or
  unreliable messages, peer timeout 8 s (never a frozen game: the game's own 6-s drop runs first), LAN search, join
  codes, version check; `wr_net_nat.c`: UPnP / NAT-PMP port mapping and STUN for the public address.
- winrecomp `win32/dplay.c`: IDirectPlay3W + IDirectPlayLobby2W on wr_net; the host decides the order of every
  session change and tells everyone in one stream.
- The game's dialogs are replaced by the MULTIPLAYER pages of the port's menu (M9.3).

### 9.1 Start of a network game (M9.3, `src/gta2_mp.c`)
The game plays on the network only when it was started with `-n` (the Win32 dialog sub_004089C0 runs before the
window exists). The port therefore starts in two steps:
1. **Lobby** (normal start): MULTIPLAYER in the main menu. The host opens a wr_net session (its settings travel in
   the session data, 72 bytes), guests find it in the LAN list or by join code / address. START (2 players or more,
   not more than the map's PlayerCount) sends GO; every machine writes `saves/mp_session.ini` (role, host address,
   name, player count, settings; valid 180 s) and starts again (`wr_restart`).
2. **Network game**: `gta2_mp_boot` finds the fresh session file and sets the game's network flag [0x673E2C]=1.
   sub_004089C0 is replaced (`gta2_manual.c`) by `gta2_mp_netui`: the host fills the settings blob and calls the
   manager's host function (sub_0040A5B0), waits until every player is in, then starts (sub_0040AB90); a guest
   asks for the session at the host's address only, joins (sub_0040B8F0) and takes the host's blob. eax = 1 and the
   game goes on as after the original dialog's OK. Any failure: session file removed, normal start again.
3. After the network game the port starts again normally (no `-n` in argv; the flag lives only in memory).

Tests (environment): `GTA2_MP_AUTO=host|join:<addr>` opens the lobby by itself, `GTA2_MP_AUTOSTART=<n>` lets the
host start at n players, `GTA2_MP_NAME`, `GTA2_MP_SESSION` (a session file of its own, two games on one machine),
`GTA2_MP_INPUT` (the input script for the network game), `GTA2_MP_TEST_DIE=<s>` (the network game ends hard after s
seconds). Two games on one machine: own `WR_ROOT` each, `WR_IGNORE_FOCUS=1`, the intro skipped by key.

### 9.2 Tested (2026-12-05, Windows, two games on one machine over 127.0.0.1)
- Lobby -> START -> both start again -> the game's own host / join -> Frag on Industrial-2P: 90 s of lockstep at
  25 ticks/s (25 input messages a second each way), both players walking, no sync error.
- Industrial-6P with 2 players (4 free places): starts and runs.
- A guest that dies hard (no goodbye) at 40 s: the host stands still ~6.8 s (the game's own wait, 6 rounds of 1 s),
  drops the player (its score leaves the HUD) and plays on.
- Found on the way: the game pauses without the window focus, and in lockstep that stops everyone (now: a network
  game and an open lobby keep running); the guest's busy wait for input (~750000 Receive calls a second, now ~2000);
  `wr_net` sent big bursts faster than the receiver's window (Linux test; now a send window of 256).
- `wr_net` test (15 % loss, 40 ms lag, 4 nodes): passes on Windows and Linux (WSL Ubuntu, gcc 13).

### 9.3 Open points (2026-12-05)
- Two machines over a real network (the Windows firewall asks once per exe; nothing tested beyond 127.0.0.1).
- Internet without UPnP / NAT-PMP: the join code carries the STUN address, but nothing punches the host's NAT for
  a guest yet (no server: works only with an open / full-cone NAT, or a port opened by hand). A fallback without a
  server of our own is still to be decided.
- The network game runs at the game's 25 ticks/s, drawn at 25 (the port's 60 fps mode is off in a network game:
  `gta2_framerate.c`); smooth drawing between ticks would be render-only and could come later.
- A dropped player stops the others ~6-7 s (the original's wait); shorter needs care (lag spikes on the internet).
- Bots for free places: not in the game's network code (free places stay empty).
- The end of a match (time / score limit): what the game does next, and the restart into the menu.
- Linux and Android builds of the whole port with the network code (only `wr_net` tested on Linux).
- Sync check (do_sync_check) with the port's extras on: equal on every machine or off in a network game.
- Android: text input for name / code, app in the background while hosting.
- 12 players (M9.4, the 6-player sites in section 6).
