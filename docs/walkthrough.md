# Walkthrough log

## DATE: 2026-12-21 08:14:22 | SESSION: wii-port-setup

### Walkthrough: Wii/DS dev environment and project rules

- Installed devkitPro `wii-dev`, `nds-dev`, `gba-dev` (user, with admin); capstone (venv `~/venvs/re`), Ghidra 12.2 (`~/tools/ghidra`), JDK 21.
- Extracted the USA RVZ into `orig/` with `dolphin-tool`; `orig/sys/main.dol` SHA-1 matches `config/G4SE01/build.sha1`.
- Built Wii and DS hello-worlds (compile and link only, not run). The installed libnds needs calico (`ds9.specs`, `-lcalico_ds9`).
- Added the "Wii port and DS link" rules to CLAUDE.md and the ponytail skill under `.claude/skills/`.
- Left: run the hello-worlds, melonDS, repo build check, extract the GBA programs from `orig/files/GC4Sword_usa/Agb`, Wii to DS Wi-Fi spike.

### Walkthrough: GBA client extraction, web rule

- Changed the web rule in CLAUDE.md: fetch only GitHub, ask first for anything else.
- `orig/files/GC4Sword_usa/Agb/client_thread.arc` is a RARC archive with one file, `client_thread.bin` (33,436 bytes), unpacked to `orig/agb/` (git-ignored). It is a valid GBA multiboot image: `b 0xc0` entry, fixed byte 0x96, game code `g4sj`.
- Headless Dolphin (`-p headless -v Null`) on `hello_wii.dol` produced no output and never exited; stopped it. The Wii hello-world is still unrun; the DS one too (no melonDS).
- Left: run the hello-worlds with a visible display, Ghidra analysis of the GBA image.

### Walkthrough: planning doc, melonDS

- Added `docs/WII_PORT_PLAN.md`, including the decision that the GBA multiboot client becomes a DS executable the Wii sends over Wi-Fi and the DS loses on power-off.
- Downloaded melonDS 1.1 (AppImage, from its GitHub release) to `~/tools/melonds`. Not launched yet.
- Left: Wi-Fi spike, especially whether retail DS units accept a Download Play image from the Wii.

### Walkthrough: GitHub research on wireless multiboot

- Shallow-cloned libogc, dswifi (devkitPro and blocksds mirror), melonDS and a Download Play sniffer into the scratchpad. Findings added to `docs/WII_PORT_PLAN.md`.
- libogc has `wd.c` with IOS wd ioctls; hosting needs raw `IOS_Ioctlv`.
- Left: ask the user to fetch the protocol write-up (non-GitHub), or answer it on hardware.

### Walkthrough: SDK dependency survey

- Wrote `docs/WII_SDK_SURVEY.md`: per-area calls from the game and JSystem against libogc, with a recommendation (thin Dolphin-name shim over libogc), the compiler problem (32 `__MWERKS__` files, 24 with asm) and open questions.
- Notable: Wii can't read the GC disc, so DVD calls need an SD/USB filesystem shim; the Wii has no ARAM, so JKRAram needs MEM2 (unverified).

### Walkthrough: decisions on assets, saves, Wii U, mixed link

- Decided: assets from SD and USB; saves keep the GC memory-card layout on SD or USB; Wii U in Wii mode supported (DS only, no GBA); GBAs and DSes can mix per player slot; GBA limit 4; 8 players is a long-term game change.
- Updated `docs/WII_PORT_PLAN.md` and `docs/WII_SDK_SURVEY.md`. Corrected the survey: GBA stays on the original Wii over SI.

### Walkthrough: slot assignment rule

- Added to `docs/WII_PORT_PLAN.md`: GBAs take the slot of their controller port, DSes take open slots in connection order; a slot menu comes later. Listed the conflict cases as open questions.

### Walkthrough: GBA protocol spec (first pass)

- Wrote `docs/GBA_LINK_PROTOCOL.md` from the SDK GBA code and the game's client thread (`tu_803006E8.cpp`, `tu_803099FC.cpp`, `tu_80301CD0.cpp`).
- The GBA program is a two-stage image: a multiboot stub that LZ77-decompresses 44,440 bytes to `0x02025800`. Saved as `orig/agb/client_main.bin` (git-ignored).
- The GBA draws host-supplied sprite records, so the DS client needs the GBA program's graphics, not only a transport.
- Left: Ghidra pass over the JOY handlers and parsers, packet and record field names, graphics extraction.

### Walkthrough: headless Ghidra

- Ghidra 12.2 needs JDK 25; installed Temurin 25.0.5.1 (checksum verified, from the adoptium GitHub release) to `~/tools/jdk-25`. Reminder to replace the system JDK 21 later.
- Headless run (`analyzeHeadless`, `JAVA_HOME=~/tools/jdk-25`, `MAXMEM=1536M`, under `systemd-run` with `MemoryMax=2800M`) imports `orig/agb/client_main.bin` as ARM:LE:32:v4t at base `0x02025800`, seeds the ARM entry at +0xC0 and 62 Thumb functions (`push {..., lr}` between +0x1C0 and +0xA500), and exports 200 decompiled functions to `orig/agb/client_main.c`. Project: `orig/ghidra/` (git-ignored). Script: scratchpad `ghidra_scripts/SeedAndExport.java` (not durable; move it into `tools/` before relying on it).
- Left: read the decompiled JOY handlers and parsers, name packet and record fields.

### Walkthrough: GBA protocol from the decompile

- Read the JOY handlers, handshake and key-word builder in `orig/agb/client_main.c`. Updated `docs/GBA_LINK_PROTOCOL.md`: byte order (wire words are byte-swapped between host and GBA), GBA-side handshake table, record kinds 5-14 with size select, key word built as `crc8<<24 | flag<<23 | keys<<8 | counter`. The decompile agrees with the host code on every point checked.
- Left: data-state jump table, screen dispatcher, record fields, what the flag bit and the counter byte mean.

### Walkthrough: record kinds and asset upload

- Read `src/game/tu_80301CD0.cpp`: record kinds 5-14 and the upload queue. Corrected two earlier claims in `docs/GBA_LINK_PROTOCOL.md`: the top byte of the key word is the GBA's ack (2 = file received, 3 = message shown), not ignored; and the GBA graphics and sound are uploaded by the host after the handshake (`.szs` files to EWRAM, VRAM and palette RAM), not stored in the GBA program.
- Left: find the archive with the `.szs` files, size of the upload, the GBA's decompressor.

### Walkthrough: GBA asset files

- Found the 146 GBA asset files in `orig/files/GC4Sword_usa/data.arc` (Yaz0 RARC); `.szs` is plain Yaz0. Extracted to `orig/agb/assets/` (git-ignored). Startup batch for one GBA is 92,772 bytes compressed (178,856 raw) for stage A in English. Updated `docs/GBA_LINK_PROTOCOL.md`.
- Left: tile, palette and `_sob` formats against DS hardware; the GBA's Yaz0 routine; record kind 14.
- Throwaway scripts (Yaz0 and RARC readers) are in the scratchpad (`arcscan.py`, `rarc.py`); not durable.

### Walkthrough: asset formats

- Decoded the GBA asset formats: palettes 256 x BGR555 (512 bytes), tiles 4bpp, `_sob` files are OAM cel tables (u16 count, N+1 offsets, 6-byte attr0/1/2 entries). Verified over four sob files (all cel sizes multiples of 6, no 256-color or affine entries, tile index below 1,024). Added to `docs/GBA_LINK_PROTOCOL.md` with the DS mapping notes.
- Left: DISPCNT and BG/OBJ setup in the GBA program, `bg_a_spl`, `_ura_` palettes, BG animation files, the low bit in the palette addresses.

### Walkthrough: GBA display and sound setup

- Read the GBA program's register use: `DISPCNT` init `0x1200` (mode 0, BG1 and sprites, 2D sprite mapping), BG0-3 scrolls, windows, alpha, PSG-only sound (no direct-sound FIFO), DMA0/3, no timers. Updated `docs/GBA_LINK_PROTOCOL.md` with a mapping to the DS main engine.
- Left: `sound_data` format, where the program builds BG screen data, low bit in the palette addresses.

### Walkthrough: GBA sound hardware on DS

- User question: is the GBA's PSG reachable from DS homebrew? No: GBA mode is a separate mode (`swiSwitchToGBAMode` in libnds writes HALTCR 0x40 and the console restarts as a GBA). Corrected `docs/GBA_LINK_PROTOCOL.md`: the DS client emulates the PSG voices on the DS sound unit (PSG square on channels 8-13, noise on 14-15, wave channel as looped PCM8); an earlier line saying the DS lacks a wave channel was too strong.

### Walkthrough: sound_data layout

- Dumped and sorted `sound_data.szs` (1,924 raw bytes): 17 effect scripts via a u16 offset table, per-channel offset tables, instrument records, two 32-sample 4-bit wave patterns at 0x2F0, a note table, and 7 music tracks at 0x3D8. Added to `docs/GBA_LINK_PROTOCOL.md` as inferred. Left: find the sound driver in the decompile to decode the command bytes.

### Walkthrough: GBA sound driver located

- Found the driver by the functions that write registers 0x60-0x88: `FUN_0202d1dc` (init), `0202d250` (tick), `0202d72c` (voice update), `0202d280`/`0202d9c0` (instrument lookup, note on), `0202db8c`/`0202dc60`/`0202dccc` (register writes). It is a full software sequencer. Recorded two DS options in `docs/GBA_LINK_PROTOCOL.md` (port the driver to C with DS register writes, or a new engine); the idea of running the original code on the DS ARM7 is noted with the rule 6 caveat, undecided.
- Left: read the driver in full, list the script command set.

### Walkthrough: sound script command set

- Read the command interpreter `FUN_0202dfc8` and disassembled its 62-entry jump table at `0x0202E10C`: notes, rests, program/transpose/tempo settings, jump, call, return, track fork, portamento, ignored bytes. Added the table to `docs/GBA_LINK_PROTOCOL.md` (argument sizes read from code, meanings inferred where marked).
- Left: name the remaining parameters in the voice and envelope code, `bg_a_spl`, the palette address low bit.

### Walkthrough: sound voice model

- Read the voice update, pitch, envelope and volume code. Added a voice model to `docs/GBA_LINK_PROTOCOL.md` (four voices, 120-step note table, point-list envelopes, product-of-factors volume, pan, animated duty) and resolved `0xC2`, `0xC5`/`0xC6`, `0xC7`, `0xE0` and the variable-length number format. Mapping to the DS sound unit noted, with the hardware envelope as the one approximation.
- Left: `FUN_0202f0a0`, the bytes `0xC3`, `0xE1`-`0xE7`, the portamento commands, `bg_a_spl`, palette address low bit.

### Walkthrough: where the GBA program builds its screens

- Resolved the literal pools of the decompile (`orig/agb/client_main_resolved.c`, git-ignored) and traced VRAM, OAM and palette writes. The screens are composed in RAM buffers and DMA'd to VRAM in the VBlank handler `FUN_02027aa4`; small routines build the HUD counter, message window and glyph tiles. Added to `docs/GBA_LINK_PROTOCOL.md`, including the record header bit fields that `FUN_02025f78` decodes.
- Left: `FUN_0202bc9c` and the screen dispatcher, `bg_a_spl`, palette address low bit.

### Walkthrough: message text renderer

- Read `FUN_0202bc9c`: it is the message text renderer (control codes `0xFFFF`/`FFFD`/`FFFC`/`FFFE`/`FFF1-F8`/`FB00-04`/`FFB0-B1`/`FE00-5F`, glyph tile rows at `0x06006980` and `0x06006B80`). No large tilemap composer exists; the background looks static and the changing parts are sprites. Updated `docs/GBA_LINK_PROTOCOL.md`.
- Left: the state dispatcher (+0x29) and sprite list code, `bg_a_spl`, palette address low bit, record kind 14, sound parameters.

### Walkthrough: screen states and record kind 14

- Read the screen dispatcher: the record kind is the GBA's screen state, with handlers for 5-13 and a default path for 14. Resolved record kind 14: the same record as kind 5, sent when the player's bit is clear in `mPlayerMask`; the GBA handles it with the display-control routine only. Added the table to `docs/GBA_LINK_PROTOCOL.md`.
- Left: `FUN_02029220`, `FUN_02028F40`, `FUN_0202724C` to confirm there is no map composer; `bg_a_spl`; the palette address low bit; sound parameters.

### Walkthrough: sprite pipeline

- Read `FUN_02029220`, `FUN_02028F40`, `FUN_02028E7C`, `FUN_0202816C`, `FUN_02028210` and `FUN_02028254`: scroll copy, a sort and merge of two 19-entry sprite lists by a 2-bit priority and layer mask, kind groups choosing the uploaded sob file, cel lookup into an OAM shadow (128 slots) with flips and on-the-fly affine from a sine table. Added to `docs/GBA_LINK_PROTOCOL.md`. Confirms there is no map composer: the map and item screens are sprites and background tiles chosen by the host.
- Left: `FUN_02028630` (player marks), `FUN_02028B44` (player sprites), `FUN_0202724C`; `bg_a_spl`; palette address low bit; sound parameters; the Yaz0 routine.

## DATE: 2026-12-21 | SESSION: ds-client-design

### Walkthrough: DS client design pass

- Counted the game's GBA SDK calls: only `GBAInit/Reset/GetStatus/Read/Write/JoyBoot`. Designed the DS link as a per-slot backend table under those six calls, so the host code stays unchanged. Wrote `docs/DS_CLIENT_DESIGN.md`: wire format, boot options, DS client modules, differences from the GBA, milestones.
- Left: Wi-Fi spike on hardware (boot is unproven), the three unread routines, `bg_a_spl`, sound parameters. Not committed.

## DATE: 2026-12-21 | SESSION: wii-compat-sizing

### Walkthrough: Wii compat layer, sizing

- Added `tools/wii_compat_map.py`: finds the Dolphin SDK functions the game and JSystem reference (448) and maps them to libogc by name rule. 221 map by name (`include/wii/dolphin_compat_names.h`, names only, signatures unchecked); 227 need a hand shim (OS 84, DVD 42, CARD and AR/ARQ on purpose, GX 17, GBA 12, GD 12, ...). No name is shared with libogc. Recorded in `docs/WII_SDK_SURVEY.md`.
- Left: compile the renames against libogc to find signature mismatches; the OS shim design; the `__MWERKS__` file list. Not committed.

## DATE: 2026-12-21 | SESSION: wii-os-shim

### Walkthrough: OS shim

- Found that the installed libogc is the tuxedo kernel: `LWP_CreateThread` starts at once (the OS creates suspended) and `MQ_Send` cannot block. Wrote `include/wii/os_shim.h` and `src/wii/os_shim.c` on `KThread`, `KRMutex`, `KCondVar` directly: threads, mutexes, conds, message queues, interrupt control. Compiles with devkitPPC; not run. Notes and gaps in `docs/WII_OS_SHIM.md`.
- Left: `OSCancelThread` (needs a decision), timebase (Wii 60.75 MHz vs GC 40.5 MHz), scheduler lock, heaps, contexts; run it in Dolphin. Not committed.

## DATE: 2026-12-21 | SESSION: os-cancel-thread

### Walkthrough: OSCancelThread callers

- Read the 5 callers: three THP threads' `cancel()`, `JKRThread::~JKRThread`, and the GX thread in `shutdownForReset`. Added `OSCancelThread` (suspend for good, which the kernel never undoes), `OSDetachThread`, the `stackBase`/`stackEnd` fields JKRThread reads, and a `cancelled` flag for `OSIsThreadTerminated`. Compiles; not run. Known difference from the OS: held mutexes are not released. Recorded in `docs/WII_OS_SHIM.md`.
- Left: the timebase, scheduler lock, heaps; Dolphin run. Not committed.

## DATE: 2026-12-21 | SESSION: os-timebase

### Walkthrough: timebase

- Dolphin's `os.h` takes the bus clock from low memory; the game derives every tick conversion from `OS_TIMER_CLOCK` and I found no hard-coded 40.5 MHz or 162 MHz value. Added `OSGetTime`, `OSGetTick` and the `OS_*_CLOCK` and tick macros to `include/wii/os_shim.h` from libogc's `PPC_BUS_CLOCK`; compile-time asserts check 60.75 MHz on Wii. Builds for GameCube too. Not run. Recorded in `docs/WII_OS_SHIM.md`.
- Left: literal tick counts not derived from the macros (check per area), calendar/RTC, scheduler lock, heaps. Not committed.

## DATE: 2026-12-21 | SESSION: save-compat

### Walkthrough: GC and Wii save compatibility

- Read the save code. The only clock-dependent value is the `s64` stamp at offset 0 (`OSGetTime()` when last used), shown as a date by `OSTicksToCalendarTime`; it is under the checksum. The hours and minutes in messages come from a message-manager counter, not the clock. A save has no platform marker; a Wii stamp read as GameCube lands in the future, the reverse can't be detected. Plan (store GameCube ticks on both consoles, convert at the load and write boundary, detect Nintendont stamps) in `docs/WII_SAVE_COMPAT.md`. No code. Not committed.
- Left: confirm which "playtime" the user saw, Nintendont's timebase, a real-card test.

## DATE: 2026-12-21 | SESSION: save-compat-plan

### Walkthrough: save timestamp in the plan

- The user confirmed the wrong value is the save's timestamp and that Nintendont adjusts the timer (its saves already hold GameCube ticks). Added the timestamp conversion and the real-card import and write-back to `docs/WII_PORT_PLAN.md`; step 2 (Nintendont saves) in `docs/WII_SAVE_COMPAT.md` now needs no work. Not committed.

## DATE: 2026-12-21 | SESSION: wii-sig-check

### Walkthrough: signature check of the renamed calls

- Added `tools/wii_sig_check.py`: text comparison of Dolphin and libogc prototypes for the 221 renamed pairs. 93 identical, 89 differ only in integer widths or type names, 6 point to differently named structs, 14 real mismatches (4 alarm functions, 2 GX-thread calls, 2 FIFO getters, 3 SI calls, 3 matrix false alarms), 19 not found (inline or macro). Of 332 enum constants the game uses, 318 exist in libogc by name; 14 absent; 3 differ in value. Recorded in `docs/WII_SDK_SURVEY.md`. No compiler run: the prototypes were compared as text.
- Left: take the alarm pairs out of the name header and write wrappers; check the 6 struct layouts and 3 enum values. Not committed.

## DATE: 2026-12-21 | SESSION: wii-alarms-layouts

### Walkthrough: alarm wrappers and layout checks

- Took the four alarm functions out of the rename header and wrote them on `KTickTask` (`OSAlarm` stays a plain struct: JFWAlarm and GbaAlarm subclass it). Checked the six struct layouts: four are the same; `GXVtxDescList` differs but is unused; `GXPeekARGB` has a different byte order, so it is now a wrapper (`src/wii/gx_shim.c`, used by `tile_map_802F5040.cpp`). The three differing enum values are mis-numbered in the game's own header and unused. The game must build with GCC's default 4-byte enums. Everything compiles with devkitPPC; none of it has run. Recorded in `docs/WII_SDK_SURVEY.md` and `docs/WII_OS_SHIM.md`.
- Left: `OSCancelAlarms`, scheduler lock, heaps, compile real game code against the shim. Not committed.

## DATE: 2026-12-21 | SESSION: interlace-blur

### Walkthrough: interlace copy modes and the blur option

- The user's reading of `GX_COPY_INTLC_EVEN/ODD` is right: field selection for the XFB copy. `libs/sdk_gx` has them as 0/2/3 (as libogc); only `include/dolphin/gx/GXEnum.h` has 0/1/2, unused, left alone. The blur is `GXSetCopyFilter`'s vertical filter (`JFWDisplay.cpp:100` always enables it; the game's interlaced mode uses `{8,8,10,12,10,8,8}`). Added the blur toggle to `docs/WII_PORT_PLAN.md` under "Options (low priority)" as a user setting that passes `GX_DISABLE`. No code. Not committed.

## DATE: 2026-12-21 | SESSION: blur-vs-swiss

### Walkthrough: the blur against Swiss's vertical filter patch

- Shallow-cloned `emukidid/swiss-gc` (GitHub) and read its vertical filter code. The taps are weights for the lines above / centre / below (0-1, 2-4, 5-6). The game's interlaced `{8,8,10,12,10,8,8}` is Swiss's 25/50/25 deflicker; the game's progressive `{0,0,21,22,21,0,0}` is centre-only, Swiss's default for 480p, so the game is already unblurred in 480p. Swiss's patch matters when forcing a 480i game to 480p. Rewrote the blur option in `docs/WII_PORT_PLAN.md` (Original / Light / Off). No code. Not committed.

## DATE: 2026-12-21 | SESSION: compile-game-against-shim

### Walkthrough: compile the game with devkitPPC
Wrote `tools/wii_compile_check.sh` and `include/wii/mwcc_compat.h` (MWCC intrinsics).
Fixed four header issues for GCC (JSUList, JASHeapCtrl, Vec.h). 506 of 528 game units now
compile; 22 left (mostly `case` labels crossing initializers). Listed the 26 SDK symbols still
unresolved after shim + rename header. Not linked, not run. Left: the 26 gaps, the 22 units,
an MWCC rebuild to confirm the header edits are neutral (no `build/` here yet; needs the
tool download, ask first). Initially misread an empty result as success (g++ wasn't on PATH);
caught it by checking for objects.

## DATE: 2026-12-21 | SESSION: sdk-gaps

### Walkthrough: close the SDK gaps
Added `src/wii/sdk_shim.c` + `include/wii/sdk_shim.h` (OSPanic, calendar time, progressive mode,
reset code, cache, VI, vector helpers) and 9 hand renames in `tools/wii_compat_map.py`
(225 renames now). The symbol check shows 2 SDK symbols left: GXDrawSphere1, GXSetZScaleOffset.
Not linked or run. Behavior differences (progressive mode not persisted, reset code 0) are
in docs/WII_OS_SHIM.md.

## DATE: 2026-12-21 | SESSION: os-reset

### Walkthrough: OSResetSystem shim
Read the six call sites. Wrote `OSResetSystem`, `OSGetResetCode` (now `OSBootResetCode`), `OSSetBootDol(u32)` in
`src/wii/sdk_shim.c`; `OSResetSystem` taken out of the rename header (libogc's SYS_HOTRESET means something else).
Corrected the earlier "always 0, no soft reset" note. Compiles; not run. Left: the RESTART
relaunch (launcher stub), and the second DOL /DOL/framework.dol is not extracted.

## DATE: 2026-12-21 | SESSION: relaunch

### Walkthrough: faithful RESTART
`src/wii/relaunch.c` (+ header): DOL image kept in MEM2, asm stub copies sections/bss and jumps, reset code
and save region survive. `tests/wii_relaunch/run.sh` passes in headless Dolphin (A embeds B, controls hang).
Not tried on hardware; the SD read path wasn't exercised (no usable Dolphin SD image yet).
Lessons: Dolphin ignores SIGTERM while a program spins (use `timeout -s KILL`); `grep` hides NUL-containing logs
(`-a`); libfat needs fsync before a restart. Left: the real-hardware test, framework.dol, the reset button.

## DATE: 2026-12-21 | SESSION: framework-dol

### Walkthrough: is there a /DOL/framework.dol?
Listed the USA RVZ with `dolphin-tool extract -l` (187 entries): no `.dol` files and no `DOL/` directory. The
`GameMode` state that opens it can't succeed on a retail disc, so the port needs no second DOL. Left:
whether that state is reachable from the menu.

## DATE: 2026-12-21 | SESSION: reset-button

### Walkthrough: reset button on the Wii
`OSGetResetSwitchState` / `OSGetResetButtonState` in `src/wii/sdk_shim.c`: PI level bit via `SYS_ResetButtonDown()`
plus a one-poll pulse from libogc's reset callback. Compiles; relaunch test still passes; the press itself is untested.
Left: console check; the Wii power button (no callback = does nothing).

## DATE: 2026-12-21 | SESSION: power-button

### Walkthrough: power button
Power event in `sdk_shim.c` is shown to the game as a reset press; `OSResetSystem` powers off when it was requested, with a
5 s fallback. `tests/wii_power/run.sh` passes in headless Dolphin (event stands in via `SYS_DoPowerCB`). Test bug found: a
loop with `VIDEO_WaitVSync` and no `VIDEO_Init` never returns. Left: real press, save-writer window, the fallback losing unsynced writes.

## DATE: 2026-12-21 | SESSION: save-window

### Walkthrough: save window
`OSSaveWindowBegin/End` in `sdk_shim.c`; `OSResetSystem` waits (10 s cap) and the power fallback waits (15 s cap) while open.
`tests/wii_power/run.sh` extended (modes 3 and 4, compared against the no-window run because Dolphin's clock runs fast).
There is no save writer yet, so nothing opens a window; the future CARD-to-file shim must. Caps not tested.

## DATE: 2026-12-21 | SESSION: card-shim

### Walkthrough: CARD API over .gci files
`src/wii/card_shim.c` defines the 16 CARD calls the game uses on one virtual card in a directory; each file is a .gci.
Host test `tests/wii_card/run.sh` replays the game's sequence and checks the .gci bytes and save-window balance: PASS.
Compiles for the Wii; not run on libfat, Dolphin or hardware. Open: the game's own save stamp still holds Wii ticks
(plan step 1 unmet); proposal: a GameCube timebase in os_shim. Needs the user's decision.

## DATE: 2026-12-21 | SESSION: gc-timebase

### Walkthrough: GameCube timebase
`os_shim`: OS_*_CLOCK are the GameCube constants; OSGetTime/OSGetTick convert kernel ticks x 2/3; alarms x 3/2; `OSTimeInit()` writes the
clocks to 0x800000F8/FC for the game's own headers. `tests/wii_time/run.sh` passes (and fails on a deliberately wrong expectation);
card, relaunch and power tests still pass. Docs and plan updated (save stamp is met by the timebase, no boundary conversion).
Left: linker definitions for the AT_ADDRESS symbols (`__OSBusClock` etc.), a console check, low-memory side effects.

## DATE: 2026-12-21 | SESSION: hw-symbols

### Walkthrough: linker definitions
`tools/wii_hw_symbols.py` generates `src/wii/hw_symbols.ld` (45 AT_ADDRESS symbols) and checks that no object defines one.
Found and fixed: `libs/sdk/include/dolphin/os.h` defined AT_ADDRESS as an empty object-like macro for GCC, so all 506
game objects defined `__OSBusClock`/`__OSCoreClock`/`__OSTVMode` as variables initialised to their addresses.
`tests/wii_time` now links with the script and checks the game's own OS_TIMER_CLOCK: PASS. MWCC text unchanged (not rebuilt).
Left: the rest of the link (see the unresolved list), `-msdata` caution, 42 symbols unreferenced so far.

## DATE: 2026-12-22 | SESSION: unresolved-symbols

### Walkthrough: the unresolved-symbol list
`tools/wii_unresolved.py` computes it; `docs/WII_LINK_GAP.md` has the result: 614 unresolved (140 C, 474 C++). The C++ ones come from
units that don't compile (24 game, ~40 JSystem; mostly `case` labels). The C ones sort into data owned by other units, renames,
small shims, OS, GD, GX internals, DVD, AR/ARQ, GBA. Compiled `libs/jsystem` for the Wii for the first time (175/210).
Nothing linked. Left: the fixes and shims listed there.

## DATE: 2026-12-22 | SESSION: nintendont-comparison

### Walkthrough: Nintendont timer/CARD comparison
Read Nintendont's `PatchTimers.c`, skimmed `GCNCard.c` and the CARD/reset parts of `Patch.c`. It rewrites GC clock constants in the
game binary because it has no source; we keep GC constants and convert in `OSGetTime`, so we stay with our approach. Grepped the
game sources for hard-coded timer literals: none. Written up in `docs/WII_OS_SHIM.md` ("Timebase compared with Nintendont").
Left: `DI.c`/`EXI.c`/DVD patches unread; constants folded into the original binary only show up on hardware.

## DATE: 2026-12-22 | SESSION: case-labels

### Walkthrough: `jump to case label` errors
GCC rejects a `case` that crosses an initialised local; MWCC accepts it. Wrapped the earlier case's body in `{ }` in 18 game units
(script in the session scratchpad, one brace pair per error, no code moved). Compile sweep: 523 of 528 units now compile for the Wii (was 506).
Not rebuilt with MWCC (no `build/`); braces around a case body should not change codegen but that is unverified.
Left: `act_ganon` (template line 328), `thp_read_thread` (`#error`), `tu_80400DC4` (msg_data.inc), `actor_sound_obj`, `audio_mgr` (JASHeapCtrl.h `Lock` typename).

### Walkthrough: JASHeapCtrl `Lock` typename
Added `typename` to the `JASThreadingModel::SingleThreaded<...>::Lock(*this)` statements in `JASHeapCtrl.h` (GCC needs it for a
dependent type). `actor_sound_obj` and `audio_mgr` now compile; 525 of 528 game units compile for the Wii. MWCC not rebuilt.
Left: `act_ganon`, `thp_read_thread`, `tu_80400DC4`.

### Walkthrough: the last three failing units
`act_ganon`: GCC wants one `template <>` for the TVec3f ctor specialization; MWCC keeps two (`#ifdef __MWERKS__`).
`tu_80400DC4`: new `tools/wii_extract.py` writes config.yml's blobs from `orig/sys/main.dol` into `build/G4SE01/include`.
527 of 528 game units compile. Left: `thp_read_thread`, which includes SDK `THPDec.c`: its IDCT and Huffman decoders are MWCC
`asm` blocks (paired singles) with `#error "needs portable body"` for other compilers. Options not yet chosen: rewrite as GCC
inline asm, write C decoders, or link an MWCC-built object.

### Walkthrough: THP decoder, IDCT in GCC inline asm
Added GCC versions of the four IDCT `asm` blocks and the GQR5/6 setup in `libs/sdk/dolphin/thp/THPDec.c` (MWCC text untouched).
Converted by script, instruction order kept, registers fixed, constants duplicated into both paired-single halves. They assemble
(checked with the `#error` lines stripped in a scratch copy); not run or compared yet. tuxedo's lazy FPU switch saves both
paired-single halves, so preemption is safe. Left: the Huffman decoder blocks (the file still stops at their `#error`), then a
test that runs the original decoder from `main.dol` against ours on the game's movie frames and compares bytes.

### Walkthrough: THP Huffman decoder in C
`THPDec.c` now has plain C for non-MWCC compilers in place of the Huffman `asm` (bit reader, table decode, Y/U/V blocks); the
MWCC code is kept. All 528 game units now compile for the Wii. Compiles only: no decode has been run. Next: the comparison test
against the original decoder from `main.dol`, and check libogc's locked cache (`LCQueueWait`, `LCStoreData`).

### Walkthrough: THP comparison test
`tests/wii_thp/run.sh workdir movie.thp...` loads `orig/sys/main.dol` at its own addresses in headless Dolphin and decodes each frame
with the original `THPVideoDecode` (0x8042DA54, USA) and ours, comparing return values and the whole Y/U/V output.
All three movies (608x448, 7,511 frames): 0 frames differ. Control: cc4 changed to 1.4143 gives 252 of 258 title frames bad.
Limits: Dolphin only; ours built as C at -O2 (the game build includes it in a C++ unit); other decoder sizes (512x448, 640x480)
not exercised. The port still needs `DCZeroRange` and `PPCMfhid2` (libogc has neither; the test defines them).

### Walkthrough: JSystem compiles; link analysis redone
All 200 JSystem files in `configure.py` compile (`tools/wii_jsystem_units.py` lists them). Fixes: include case/backslashes,
braces around `case` bodies, `typename`, cast-as-lvalue guarded, `JASGlobalInstance::sInstance` template definition, `gd.h` size_t.
Found: inserted lines had moved `__LINE__` under asserts, which would have broken matching; `tools/wii_line_check.py` compares
with `matching` and added `#line` where needed (0 moved now). MWCC still not run.
Link analysis: 614 -> 138 unresolved (121 C, 17 C++), see `docs/WII_LINK_GAP.md`. wii_card and THP title-movie tests pass.

### Walkthrough: renames and small shims; math checked against the original
Added renames (`tools/wii_compat_map.py`), shims in `sdk_shim.c`/`gx_shim.c`, SDK code copied into `src/wii/sdk_code.c`, the SDK's
paired-single routines in `src/wii/mtx_ps.c`. Unresolved names 138 -> 105. New `tests/wii_math` compares 12 functions with
`main.dol` on 100,000 random inputs each: all match. It found: `PSVECMag`/`PSVECDistance`/`C_VECReflect` shims and libogc's
`guLightOrtho` differed (replaced with the SDK's); and `msl_include/math.h` defined `__fabs`, `__fabsf`, `__frsqrte` as `(x)` for
GCC, so every abs/sqrt through them was wrong (fixed). Also added `-fsigned-char` to the port flags (MWCC uses `-char signed`).
`VISetNextFrameBuffer` was renamed to a name libogc lacks (fixed). Left: DVD, OS, GD, ARAM, GBA, DSP tasks.

### Walkthrough: disc file access
`src/wii/dvd_shim.c` + `dvd_thread.c` serve the DVD calls from `fsa/sys` and `fsa/files`; plan in `docs/WII_PORT_PLAN.md`.
Host test `tests/wii_dvd/run.sh` against `orig/`: 167 files and 20 directories match the disc's table and bytes; priority
order, cancel and a missing file behave. Not run on a Wii or in Dolphin.

### Walkthrough: the remaining OS functions
Scheduler lock, arena, contexts, error handler and switch callback in `os_shim.c`; SDK `OSAlloc.c` added to the shim build.
Unresolved names 90 -> 76. New `tests/wii_os` found `OSResumeThread` never started a thread (fixed); it now checks threads,
messages, mutex, condition, join, arena and scheduler lock. wii_time, wii_power and wii_relaunch still pass.

### Walkthrough: timing decision
User decision: assume disc and memory-copy timing don't measurably affect the game; no artificial delays, fix only if issues
show up. Recorded in `docs/WII_PORT_PLAN.md`.

### Walkthrough: display-list builder
The SDK's `GDBase.c` and `GDGeometry.c` are built into the shims unchanged. Unresolved names 76 -> 68. `tests/wii_math` now
also compares the bytes written by `GDPadCurr32`, `GDSetArray`, `GDSetArrayRaw`, `GDSetVtxDescv` and `GDInitGDLObj` with the
originals in `main.dol`: no differences. Not checked: running such a list through libogc's GX (its cached vertex state does
not see registers a list sets).

### Walkthrough: audio memory (ARAM)
`src/wii/ar_shim.c`: ARAM as 16 MiB of MEM2 with physical addresses; synchronous copy queue. Unresolved names 68 -> 63.
`tests/wii_aram` passes in Dolphin (addresses, round trip with the game's cache invalidates, high-before-low queue order).
Not run on a Wii; DSP playback from it is unverified.

### Walkthrough: GameCube vs Wii DSP, from Dolphin
Same DSP core in Dolphin; the game's DSP program is known to it (0x2FCDF1EC). Differences: no ARAM, output rate 0.09% lower;
Wii builds of this program family use main-RAM DMA instead of ARAM. Details in `docs/WII_PORT_PLAN.md` "Audio memory".
Emulator source only, not hardware.

### Walkthrough: DSP, low-level code
Dolphin LLE source: no design change. Added to the plan: check the program's start-up ARAM writes (they would land at the
start of MEM2), the pitch constant, and that block length is set by the game's software (2.5 ms subframes).

### Walkthrough: everything that depends on the output sample rate
Table in `docs/WII_PORT_PLAN.md`. Two changes proposed (`sDacRate` = 32000; resample movie audio); the rest stays. Found that
the movies' audio is laid out at 32028.5 Hz. No code changed.

### Walkthrough: audio work
`sDacRate` 32000 on Wii and movie-audio resampler (host test). DSP task code from the SDK built in; JAudio `.c` as C++.
Unresolved names 63 -> 50. `tests/wii_dsp`: the game's DSP program boots in Dolphin LLE and plays PCM16 and ADPCM from MEM2.
Older tests (os, time, power, relaunch, aram) still pass. Found: renames are not applied at compile time, needed at link.

### Walkthrough: GBA link
The SDK's GBA library is built unchanged (one `static` guarded), with `src/wii/gba_si.c` adapting `SITransfer` to libogc's
serial driver. Unresolved names 48 -> 44. `tests/wii_gba` with a fake GBA on Dolphin's TCP link: status, reset, and a
program upload whose 4092 checked bytes decrypt exactly (DSP key step run in LLE). Ends in UNKNOWN_STATE because the fake
does not answer the final check. Found and fixed: `OSSleepThread` on the main thread suspended a dummy record.
Dolphin's built-in GBA: 2503 needs a BIOS file; mGBA's substitute BIOS has no MultiBoot code and does not appear on the
port; the `ps2tools` `gba_bios.bin` is not Nintendo's. A real BIOS dump is needed for that test. Not run on hardware, and
not yet with JAudio's task running alongside the key step.

### Walkthrough: original compiler check, and the matching gap
Downloaded the repo's tools (dtk, objdiff, binutils, wibo, sjiswrap from GitHub; compilers from files.decomp.dev; ~110 MB,
`build/` ~300 MB), with the user's OK. The pushed port edits broke the MWCC build: `typename` in `JASHeapCtrl.h` (539 units
failed), and `#line` directives added to headers changed function order in 30 units. Fixed: macro in new `JASPort.h`, no
`#line` in headers, `wii_line_check.py` rejects one. `ninja` ends in SHA-1 OK; 10,570 matched functions, as before the port.
Of 987 unmatched functions (game build, objdiff): 827 are >=95 % similar, 133 80-95 %, 17 below, 10 have no code
(one game function of 2.7 KB, the rest small JSystem ones).

### Walkthrough: review of the 17 least similar functions (under 80 %, USA)
Compared calls, loaded float constants (by value), struct offsets and arithmetic/branch opcodes of the original and our
MWCC object. No behaviour difference found. Constants match in all 17; 12 have identical operation sets. Differences:
`fn_801EA108` (tu_801E9AFC) adds separately where the original fuses multiply-add (rounding only); `fn_801EDD0C` has an
extra `frsp` on an already-single value; `drawSprite_801F06F0` calls `PSMTXCopy` where the original copies inline;
three functions load an unchanged field once more or once less; `__sinit_JAUAudience_cpp` lacks the pool construction
(other units construct the same pools). Not proven: operand wiring in reordered code was not traced.

### Walkthrough: review of the 133 functions at 80-95 %
Same comparison as for the 17 (calls, constants by value, field offsets, globals, operations), then disassembly of the
candidates. 91 identical in every check; 42 with some difference. No behaviour difference found. Candidates that looked
real turned out dead code the original computes and discards (`Explosion::update`, `TinglesTowerWarp fn_801B56A0`), a
block the original shares or duplicates (`LeafEffectNPC`, `FourSwitchMonitor`), stack offsets (`fn_80300E1C`, the save
writer `fn_803BBF08`), equivalent casts, masks and branch layouts, or separate vs fused multiply-add (rounding:
`IronBallHoming`, `Gohma`, `StoneArrghus`). The source's "behaviour drift" labels mostly describe code shape, not behaviour.
Smaller register-level differences were judged from the operation summary, not traced instruction by instruction.

### Walkthrough: differential test of the save functions
`tests/wii_diff/run.sh`: `fn_803BBF08` (writer) and `fn_803BAEF4` (loader) from `main.dol` against the GCC -O2 build of
`tu_803BACF8.cpp`, 3,000 random cases each on a fake card with failing calls; card, clock, resource and new-file calls are
stand-ins shared by both. No differences in calls, data hashes, card bytes, status or returned files. Planted bugs are
caught (a loader limit off by one, only after aiming inputs at the limits; a wrong byte in the writer). Not covered: the
real card layer, the real new-file function (`fn_803B933C`), sizes other than the game's, hardware.

### Walkthrough: differential test of rail movement
`tests/wii_diff/rail.cpp`: `fn_800FE090` and `stepAlongRail_800FDEA0` against the GCC -O2 build of `RailBase.cpp`; no
differences in 200,000 single calls of each, 2,000 walks of up to 600 frames, or the JMath sine/arctangent tables.
A planted `< 10` -> `<= 10` is caught (walks diverge). A planted `>` -> `>=` on the turn limit is not: at equality both
branches give the same angle, so it is not a real change. Actor fields are at the same offsets under GCC (4, 12, 144).
Note to check: class layouts in general may differ between MWCC and GCC (vtable pointer placement).

### Walkthrough: class layouts, MWCC vs GCC
Compiled `offsetof` of every header-annotated member and `sizeof` of its class with both compilers (954 classes, 10,655
fields; 83 not compilable, mostly headers no built unit uses). 10 classes differ: vtable pointer at offset 0 under GCC
(`J3DMtxBuffer`, `J3DTexture`, `J2DColorBlock`, `J2DTexGenBlock`, `DvdCommand_804B0FD0`) and GCC reusing a base class's tail
padding (`J3DShapeMtxMulti`, `J3DShapeMtxMultiConcatView`, the three `Dvd*Command_` subclasses). No code found that reaches
into them by offset. Consequence for linking: data taken from the original binary that holds vtables or instances of C++
classes will not fit GCC-built code. `include/JSystem` holds old headers that no built unit uses. Script kept in scratchpad.

### Walkthrough: data with no source
All 29 unresolved `lbl_` items are plain data (27 zero-filled, 2 with contents, no pointers or objects).
`tools/wii_data.py` generates them from `main.dol` into the build output; the check script compiles it with the shims.
Unresolved names 44 -> 15 (4 C, 11 C++).

### Walkthrough: the last 15 names
`src/wii/jsys_shim.cpp` (stripped engine members, message magic words), `gx_sphere.c` (`GXDrawSphere1`), depth range in
`gx_shim.c` (`GXSetViewport`/`GXSetZScaleOffset`), `__lower_map` from `main.dol`, two GCC-only header fixes (MSL stderr,
the JAU singleton macro), `JASWaveBank.cpp` added to the port's compile list. Unresolved names 15 -> 0; `ninja` still SHA-1
OK. Not tested: the sphere and depth-range code (need drawing). Still a by-name check only; no link yet.

## DATE: 2026-12-22 12:41:18 | SESSION: 367381c2-92e3-45b1-874d-08b36eba0f10

### Walkthrough: first link and boot (USA G4SE01)
`tools/wii_link.sh <objdir>` applies the SDK renames with `objcopy` (skipping names our objects define themselves,
aliasing two names that map to one target) and links `fsa.elf`/`fsa.dol`. `src/wii/main.c` is the port's entry point;
`OSInit` is now a no-op shim because libogc start-up already ran. First boot crashed: the shim's `OSThread` was 1296
bytes against the game's 792 and overran the heap. It now has the SDK's size and layout (`KThread` held by pointer,
static asserts).

Result, Dolphin 2503 with no SD card or game files: no crash, and the game's main loop shows its own disc-error
screen (checked in a dumped frame). `tests/wii_os` passes. Not run on hardware.

Left: the game arena is about 15.9 MiB against about 18.7 MiB on GameCube (the port builds with no -O flag; -O2 not
tried). The dumped frame has faint dotted lines around the text rows, cause not checked. `main.c` still carries
bring-up aids (panic register dump, watchdog thread). Booting with game files is next.

## DATE: 2026-12-22 13:05:00 | SESSION: 367381c2-92e3-45b1-874d-08b36eba0f10

### Walkthrough: boot with game files on a virtual SD card (USA G4SE01)
Dolphin 2503, folder sync of `build/wii/sd/sync/` (a copy of `orig/sys/{fst,boot}.bin` and `orig/files`, git-ignored;
`-C Dolphin.Core.WiiSDCard=True`, `...WiiSDCardEnableFolderSync=True`, `Dolphin.General.WiiSDCardSyncFolder`). Two bugs
found and fixed:
- `tolower` is only a weak declaration in MSL's ctype.h, so the link sent the call to address 0x80000000. Added MSL's
  function to `sdk_shim.c`; `wii_link.sh` now fails on undefined weak references.
- MWCC makes `'NIN_Logo'` a 64-bit constant, GCC silently keeps the last four characters, so every long pane tag lookup
  failed (27 files in `src/game`). `tools/wii_multichar.py` rewrites them in copies the port build compiles.

Result: the game loads audio and archives and runs 1361 frames without crashing. It draws the Nintendo logo, then only
four coloured lights and sword glints on black. The original disc, captured the same way, shows character art and the
title logo there; no port frame after 150 lights more than about 1% of the screen. Cause not investigated. Not run on
hardware. Also unchecked: other GCC/MWCC differences hidden by the compile's `-w`.

## DATE: 2026-12-22 13:40:00 | SESSION: 367381c2-92e3-45b1-874d-08b36eba0f10

### Walkthrough: missing intro movie and title logo (USA G4SE01)
Cause: memory. The intro movie's `alloc(0x1C0000)` failed (776 KB free, checked with temporary logging in the build's
source copy): the -O0 build's code took about 2.5 MB that the game needs. The port now builds game and engine with
`-O2` and the flags that keep MWCC-style code working (no strict aliasing, wrapping overflow, keep null checks and
pre-constructor stores, no devirtualisation); `act_sword_soldier.cpp` also keeps its inline functions, which other
files call. Arena about 18.4 MiB (GameCube about 18.7).

Result, Dolphin 2503 with the card folder: intro movie, title logo and the clouds title screen draw as in the original
disc captured the same way; no crash. `-v OGL` works headless and ran about three times as many frames as
`-v "Software Renderer"` in 75 s; use it from now on. Not run on hardware. Open: the port's frames are dumped 16:9
(812x448 against 608x452), probably the emulated Wii's aspect setting stretching the 4:3 picture; no controller input
tested; -O2 has only been exercised up to the title screen.

Dolphin captures now set the emulated Wii to 4:3 (`-C SYSCONF.IPL.AR=False`; frames 608x452, as the original). `.eh_frame` is kept for debugging (user decision). Widescreen support is wanted; only an initial survey so far.

## DATE: 2026-12-22 14:25:00 | SESSION: 367381c2-92e3-45b1-874d-08b36eba0f10

### Walkthrough: scripted play to a stage, widescreen test (USA G4SE01)
Test-only build in the session scratch directory (not committed): a `--wrap=PAD_Read` object supplying stick-left, A and
Start pulses; story scroll speed 0.4 -> 20; world camera `C_MTXOrtho` half-width x 4/3; emulated Wii 16:9. The port goes
title, mode select, file creation, single player with a controller, opening story, Hyrule Castle and the Four Sword
Sanctuary, no crash in that span. In Hyrule Castle the side areas beyond 4:3 show real stage scenery up to near the
edges, where the level's boundary walls are. The story's cloud background stays 4:3 wide (grey sides). One stage
looked at; culling and gameplay effects not examined.

Headless Dolphin needs `[GCPad1] Options/Always Connected = True` in `GCPadNew.ini`, or the port reports no controller.
Killing a `systemd-run ... dolphin` wrapper from a script can orphan the emulator: 11 were left running and have been
stopped; check `pgrep dolphin-emu-nog` afterwards. PNG compression level 1 and no orphans: about 24 frames/s.

## DATE: 2026-12-22 15:15:00 | SESSION: 367381c2-92e3-45b1-874d-08b36eba0f10

### Walkthrough: jumping straight to a stage (test build only, USA G4SE01)
Setting `lbl_80529DEC.mStage_0x118/mLevel_0x11c` (and `field_0x128/0x12c`) at the top of
`GameRoot_8049EF20::fn_80135A04` and `applyRequestedMode_80135494` loads that stage once single player starts
(overriding later hangs: the boss archive is chosen in `fn_80135A04`). Stage (1,0), "The Coast", runs with four Links
and HUD. At 16:9 with a widened camera: the right side shows more real scenery; the left, past the level's west edge,
shows only the water backdrop, with the entry path cut off at the 4:3 line; the HUD stretches. Frames are raw 608x448,
so widescreen ones need resizing to 812x448 to view.

Decision (user, 2026-12-22): for widescreen at level edges, modify the camera (keep the wider view inside the level) since there is no level data beyond them.

Tried the camera fix in the test build: a copy of the projection, made only at `GXSetProjection` in `loadGXState_8030DFE8`, a third wider and slid to stay within `mVisibleBox_0x154`. On The Coast the west edge now ends at the level (no water backdrop, no cut-off path); the game matrices, and so the on-screen checks, are unchanged. One spot in one stage; light/reflection matrices still assume 4:3 and were not examined. Not committed as port code.

## DATE: 2026-12-22 16:20:00 | SESSION: 367381c2-92e3-45b1-874d-08b36eba0f10

### Walkthrough: audio check and compiler warnings (USA G4SE01)
Audio (Dolphin dumps, boot through the title screen): the port matches the original disc's band energy within 0.3 dB and
has the same number of sharp sample jumps, no silent gaps; DSP LLE gives the same per-second loudness as HLE. Not
checked: stage music, sound effects, hardware. Comparing waveforms needs care: the sample rates differ (32028/32000).

Warnings (`-Wall` build in `build/wii/warn`): three groups can change behaviour and are NOT fixed yet.
- Non-void functions without a return: with `-O2` they run into the next function. Confirmed in the linked game:
  `J2DScreen::set(stream)`, `TRenderingProcessor::do_tag_`, `TSequenceProcessor::do_tag_`; 30 warnings in all, many
  are uncalled stubs.
- `HyruleCastleBarrier` helpers return the address of a temporary (decomp matching trick); GCC passes null or stale
  stack positions to the particle spawns.
- Five loops with out-of-bounds writes GCC calls undefined (`-fno-aggressive-loop-optimizations` covers the loop).
Not reviewed: 85 `maybe-uninitialized`, 28 `array-bounds`, one `stringop-overflow`.

### Walkthrough: warnings fixed (same session, USA G4SE01)
`tools/wii_patch.py` patches build copies only: returns for the functions that ran off their end (unused stubs trap),
storage for the barrier's returned temporaries. The port adds `-fstack-reuse=none -fno-aggressive-loop-optimizations`,
and missing returns / returned local addresses are now errors. Dolphin: title screen, menus, The Coast with dialogue,
no crash. The barrier effect and message tags were not specifically exercised. `maybe-uninitialized`, `array-bounds`
and `stringop-overflow` warnings are still unreviewed. The out-of-bounds writes themselves remain, as in the original.

Correction: the stage run noted above used a test build with the new engine objects but old game objects (and the widened camera). Rerun with all objects from the new build, 4:3: title, menus, The Coast and its dialogue work, no crash.

## DATE: 2026-12-22 16:56:00 | SESSION: 367381c2-92e3-45b1-874d-08b36eba0f10

### Walkthrough: stage music and sound effects (USA G4SE01)
Dolphin's pipe input device drives the port (unmodified build) and the original disc with the same frame-timed presses;
both reach Hyrule Castle and the Sanctuary. 234 s of DSP audio each, compared as 1 s band-energy patches with a free time
offset: median similarity 0.96, level within about 1 dB; the last seconds differ only because the port is about 10 s
ahead. Covered: menu sounds, the story, castle and sanctuary music and scripted effects. Not covered: player action
sounds (no free control was reached), and a quiet effect missing under music could go unnoticed. No code changes.

Correction: the port is about 6.5 s ahead at the end, not 10. The gap is 2.3 s after boot, steps to 4.0 s near 24 s and to 6.5 s near 186 s, flat in between: same playback speed, probably faster loads (not confirmed load by load).

## DATE: 2026-12-22 SESSION: 367381c2-92e3-45b1-874d-08b36eba0f10

### Walkthrough: preparing the first hardware test (USA G4SE01)
- R + Z + B + D-pad down returns to the Homebrew Channel (`--wrap=PAD_Read`, the power button's path: waits for a save).
- Bring-up crash handler and watchdog removed, so libogc's crash screen shows; `OSPanic` traps into it.
- `tools/wii_package.sh` lays out `build/wii/card` (256 MB, holds game files: not to be committed).
- Dolphin 2503: combo pressed through the pipe device, the port logs that it leaves and the emulator exits (no Homebrew
  stub there, so the actual return is untested). A deliberately crashing scratch build reports exception, registers and
  stack over an emulated USB Gecko; the on-screen version could not be captured.
- Network debugging added to the plan, low priority.

## DATE: 2026-12-22 SESSION: 367381c2-92e3-45b1-874d-08b36eba0f10

### Walkthrough: first run on a Wii, and its first crash (USA G4SE01)
- First hardware crash (DSI in `LCStoreData` under `THPVideoDecode`, after YES at the progressive prompt): libogc 3's
  `LCStoreBlocks` converts the locked-cache address to physical instead of the memory address. Replaced by the SDK's
  in `sdk_shim.c` (`--wrap=LCStoreBlocks`). Dolphin does not fault on it, so only hardware could show it.
- `src/wii/diag.c`: log to `sd:/fsa/log.txt`, log over Wi-Fi (port 4405, if `sd:/fsa/netlog` exists; buffers in MEM2),
  crash screen 608 wide. `tools/wii_send.sh` (wiiload) and `tools/wii_log.py`. Worked on the Wii: crash screen readable,
  Wi-Fi log, wiiload. The fix's effect on the Wii is not yet confirmed here.

Confirmed on the Wii (user): with the LCStoreBlocks fix the intro and game run; video and audio look accurate, not compared closely.

Combo sent a reset press, which the game answers by returning to its title screen; the quit came from the 5 s fallback. It now quits directly once no save is being written (Dolphin: 2 frames after the press). The power button uses the same reset-press path and likely shows the title screen for 5 s before powering off.

## DATE: 2026-12-22 SESSION: 367381c2-92e3-45b1-874d-08b36eba0f10

### Walkthrough: black screen on relaunch (open), log syncing and hang report
User: after quitting with the combo, the next launch sometimes stays black; a power cycle fixes it. Cause unknown; the
DSP program left running is one suspect. `diag.c` now syncs the log once a second and on quitting, and after 10 s
without a frame writes `HANG` with the main thread's pc and stack (tested with a stalling scratch build in Dolphin).

## DATE: 2026-12-22 SESSION: 367381c2-92e3-45b1-874d-08b36eba0f10

### Walkthrough: power button, progressive setting, relaunch black screen (USA G4SE01)
- User confirmed on the Wii: the power button showed the title screen first; a black screen follows quitting with the
  combo and starting again at once. The card log then held only the previous run (ending "leaving..."), so the failed
  start died before the port opens the card.
- Power button now powers off directly once no save is being written; `tests/wii_power` updated and passes.
- Progressive scan follows the Wii's setting, no prompt (user request; differs from the GameCube on purpose).
  `wii_patch.py` patches `boot_loader_803FF2C4.cpp` and `tu_801344C0.cpp` copies. Checked in Dolphin, both settings.
- Black screen: attempted fix, unverified (no Homebrew Channel in Dolphin): `diag_shutdown` closes the log, unmounts
  SD/USB, `net_deinit`, halts and resets the DSP before `_exit`.

End of day, on the Wii (user): no progressive prompt. Quit plus immediate restart now crashes; the fetched card log ends
with the previous run's "leaving to the Homebrew Channel". Power button not tried. To-dos are in WII_PORT_PLAN.md.

## DATE: 2026-12-23 09:00:00 | SESSION: 367381c2-92e3-45b1-874d-08b36eba0f10

### Walkthrough: GBA link against an emulated GBA with a real BIOS
USA `G4SE01`, Dolphin, not hardware. `tests/wii_gba` can now send the game's own `client_thread.bin`
(`PROGRAM=orig/agb/client_thread.bin SIDEV=13`); the upload returns 0 on Dolphin's built-in GBA. It first ended in
`GBA_JOYBOOT_UNKNOWN_STATE` because the test sent its own `GBAReset` before the upload; removed. The fake-GBA run still
receives 4092 of 4092 bytes. The whole port with the emulated GBA on port 1 (no GameCube controller): GBA buttons drive
the title and menus, a save file is created, a single-player game starts and reaches the prologue. No port code changed.
Left: the GBA's own screen (not visible in headless Dolphin), a stage with the GBA view, two to four GBAs, comparison
with the original disc, real hardware. **The GBA link still needs testing**: it has only run against emulators.

## DATE: 2026-12-23 12:00:00 | SESSION: 367381c2-92e3-45b1-874d-08b36eba0f10

### Walkthrough: DS client, link core
USA `G4SE01`. New `ds/`: `source/joy.c` behaves as the GBA program's JOY interrupt handler (read from
`client_main.bin`, including the data-state jump table), `source/main.c` shows the key word; `make -C ds` builds
`fsa_client.nds`. `tests/ds_joy/run.sh` runs the console's handshake, tick, frames (all 1,024 key states), packet sync
and link drops against it on the PC: PASS. Corrected `docs/GBA_LINK_PROTOCOL.md`: a wrong word and command 3 drop the
link. The `.nds` has not run on a DS or in melonDS. Left: transport, asset upload, screens, sprites, text, sound.

## DATE: 2026-12-23 15:00:00 | SESSION: 367381c2-92e3-45b1-874d-08b36eba0f10

### Walkthrough: GBA sprite rate and link logging
USA `G4SE01`. From code: world sprites reach the GBA view every other frame (see the plan). Port-only logging added
(`tools/wii_patch.py` hooks `fn_80304FB0` in a build copy; `src/wii/gba_si.c` times transfers and reports). Built,
linked, packaged; in Dolphin with an emulated GBA the transfer lines appear (about 3,240 transfers per 60 frames, 260 us
average). No `gba sprites` lines: the run never enters a house. Not run on hardware.

## DATE: 2026-12-23 19:00:00 | SESSION: 367381c2-92e3-45b1-874d-08b36eba0f10

### Walkthrough: input record/replay, house with the on-screen GBA view
USA `G4SE01` port in Dolphin. `src/wii/diag.c` records controller 1 (`fsa/record`) and plays `fsa/replay.txt`, counted
in pad reads; `tests/replays/lake_hylia_house.txt` reproduced the same spot in a second run. Entering the Lake Hylia
house with one controller shows the on-screen GBA view. Not tried on a Wii. The scroll patch is not started.

## DATE: 2026-12-23 21:00:00 | SESSION: 367381c2-92e3-45b1-874d-08b36eba0f10

### Walkthrough: on-screen GBA view at full rate (option)
USA `G4SE01` port in Dolphin. With `sd:/fsa/smooth`, a player without a GBA gets every sprite each frame and the older
table is hidden (`tools/wii_patch.py`, build copy only). Frame-by-frame comparison in the Lake Hylia house, same replay:
without it the old man lagged the room's scroll on 3 of 5 scroll frames (up to 4 screen pixels); with it, none. The green
Link already moved every frame. No sprite went missing in the captured frames. Not run on a Wii.

## DATE: 2026-12-23 13:57:24 | SESSION: 3acc25a8-f6d9-4e2a-845a-b6e2bb5071c0

### Walkthrough: warnings reviewed, logo delay (USA G4SE01)
- Reviewed the 86 uninitialised and 28 array-bounds warnings of a `-Wall` build (grouped by site;
  most are switches over a state field with no default, reachable only if the state is already invalid).
- One fix: `requested` in `Player::fn_802710C8` (hit kinds 0xd-0xf) is unset in the source. In `main.dol` the register
  holds the caller's `hit` flag from `hitPlayerGroup_80238548`; `tools/wii_patch.py` passes it through. Not exercised.
- Original bugs left as they are, where GCC may differ only in the garbage value: chief soldier restores `mPos` from
  unloaded registers when `index >= 4` (type 8 with `field_0x23c`); bee `die` with `field_0x274 == 0`; Helmaroc King with no
  target actor. Whether these occur in the game's levels was not checked.
- The Nintendo logo's fade-in waits 120 frames in progressive mode (the TV's resync time is a guess). Dolphin,
  progressive: black, then the fade from about frame 121. Not tried on the Wii. `build/wii/card` holds this build.
- **Unresolved:** `Bomb::draw` (spawn param 8 or 9, `field_0x230 == 5`) builds its sprite matrix with `scale` unset; in
  `main.dol` that is `f29` left by the caller. The value was not determined (needs a breakpoint in the original).

## DATE: 2026-12-23 15:09:24 | SESSION: 3acc25a8-f6d9-4e2a-845a-b6e2bb5071c0

### Walkthrough: lockstep comparison, port inputs drive the original (USA G4SE01)
- `tools/lockstep.py` (new), `log_state()` in `src/wii/diag.c`, stage-start reseed in `tools/wii_patch.py`,
  `LOCKSTEP=1` in `tools/wii_package.sh`. Usage in WII_PORT_PLAN.md.
- Dolphin 2503's GDB stub works headless with debug mode on; a continue sent during startup is lost (3 s wait).
- Test: port in Dolphin (not a Wii) replaying `lake_hylia_house.txt`, about 5,350 reads. Title, main menu and file
  select match apart from 2 to 6 extra frames of loading per scene. The port's replay needs "Always Connected" for
  controller 1 in a fresh Dolphin user directory.
- Only the seed, actors (id, position, life) and players are compared.
- Stage 8/3 (about 1,080 frames at the start of the game, 12 actors): no differences in seed, actors or players.
  5,437 reads compared in all. The loading scene before it took 65 frames in the original, 31 in the port.
  `build/wii/card` is packaged with `fsa/record` on. Nothing has been run on the Wii.

## DATE: 2026-12-23 15:29:12 | SESSION: 3acc25a8-f6d9-4e2a-845a-b6e2bb5071c0

### Walkthrough: lockstep live over the network (USA G4SE01)
`tools/lockstep.py --wii <ip>` follows the port's log stream (port 4405). Tested only against a stand-in server
sending a recorded log at 60 reads a second: 2,429 reads, no differences, the original finishing well behind. Keepalive
added afterwards, untested. Not run against a Wii.

## DATE: 2026-12-23 19:25:03 | SESSION: 3acc25a8-f6d9-4e2a-845a-b6e2bb5071c0

### Walkthrough: lockstep check by disc file (original = USA G4SE01)
- New: `tools/lockstep_hook.c` (runs inside the original), `tools/lockstep_disc.py` (patches an image, loads a log).
  `src/wii/diag.c` now also writes records into `games/G4SE01/game.iso`. Usage in WII_PORT_PLAN.md.
- Found: uncached 16-bit stores to MEM1 put the whole register into the word (Dolphin reproduces it); draw the
  framebuffer with 32-bit stores.
- Tested in Dolphin only. Port log, 5,410 reads: no differences. One altered coordinate: reported. Port writing a
  17 MB stand-in image: 206 records equal to its text log (5 more lines came after the last flush, at the kill),
  and the patched original ran those bytes clean.
- Left: real Wii with Nintendont and with Swiss; SD Gecko writing (Dolphin test used the front slot only).
  Test images in `build/lockstep/` (2.8 GB, ignored by git).

## DATE: 2026-12-27 SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: DS link options, design corrections (USA G4SE01)
Chosen: DS client from a flashcart, direct wireless with the Wii as host; Download Play later. Corrected the design
doc and plan: stock DS units need signed images, and one message per GBA SDK call is too many round trips. The installed
devkitPro dswifi 2.1.0 shows no local multiplayer calls; BlocksDS dswifi has them and is built for the BlocksDS
toolchain. No test programs written yet.

## DATE: 2026-12-27 14:40:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: DS wireless join test (devkitPro only)
New `tests/ds_wireless`: a Wii program hosts a DS session (`/dev/net/wd`, after FIX94/wii-ds-rom-sender) and a DS
program finds it, authenticates, associates and sends a frame each VBlank through calico's `mwl` driver. Both build
(`make -C tests/ds_wireless/wii`, `make -C tests/ds_wireless/ds`). Neither has been run, in an emulator or on hardware.
Left: run on a Wii and an original DS; then Wii-to-DS traffic (needs multiplayer frame handling on the DS).

## DATE: 2026-12-27 17:10:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: first run of the DS join test on hardware
Wii and original DS did not connect (Wii: joins 0, frames 0). Two faults found by reading the sources: the DS program
never set up calico's packet buffers (only calico's wireless manager does), and the Wii program did not reload into
IOS21 as wii-ds-rom-sender does. Both fixed and built ("join test 2"); not yet run.

## DATE: 2026-12-27 17:30:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: join test 2 crashes on the Wii
The Wii program of join test 2 crashed at startup on hardware; in headless Dolphin the same build runs and sends
beacons. Removed `IOS_ReloadIOS(21)`, the suspected cause (not confirmed, no crash screen yet): "join test 3". The DS
program is unchanged. Not yet run.

## DATE: 2026-12-27 17:45:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: join test on hardware, Wii screen froze
On a Wii and original DS, join test 3 showed the DS scanning and associating repeatedly, and the Wii screen stuck at its
first line. Cause not known. "join test 4": the Wii's receive threads run below the main thread (they could starve it),
and the Wii logs once a second to `sd:/fsa_wltest.log`. Boots and broadcasts in headless Dolphin; the SD log was not
checked there. DS program unchanged.

## DATE: 2026-12-27 18:00:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: DS join test logs to the flashcart
The DS program now writes `/fsa_wltest_ds.log`: each state change and failure with its code, and a summary each second
("join test 4", to match the Wii). Built; not run.

## DATE: 2026-12-27 18:30:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: DS join test 4 on hardware (Wii and original DS)
From both logs: the DS hears the Wii's beacon (channel 1, game ID 00400120), joins and authenticates; every association
is refused with status 12, about 20 times. The Wii logged no joins or frames and kept beaconing (380 beacons). "join
test 5" (DS only) cycles through four association variants (beacon's SSID or game ID + stream code; with or without the
5.5/11 Mbit rates) and logs the beacon's fields. Built; not run. The SSID format is an assumption.

## DATE: 2026-12-27 19:00:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: DS join test 5 on hardware
With the 32-byte SSID (beacon's game ID + stream code) the association is refused with status 19 (short preamble not
supported); with the empty SSID, 12. The 5.5/11 Mbit rates make no difference. So the SSID form is likely right. "join
test 6" sets short preamble again after the join (calico writes the register while the radio is stopped) and logs the
register. Built; not run.

## DATE: 2026-12-27 19:20:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: DS join test 6 on hardware
Still status 19. W_PREAMBLE reads 3 before and after writing 6, so calico 1.2.0's test (`(W_PREAMBLE & 6) == 6`) never
sets the short preamble capability on this original DS. "join test 7" wraps `_mwlMgmtMakeAssocReq` (linker `--wrap`) to
set it. Checked in the disassembly that the wrapper is the one called. Built; not run.

## DATE: 2026-12-27 19:35:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: DS join test 7 on hardware: linked
The original DS associated with the Wii on the first try (assoc caps 0021) and stayed linked for about a minute, walked
from 1 m to about 6 m (user): no failures, no leave. The DS queued 3712 data frames; the Wii's `RECV_FRAME` delivered
none (frames 0). Signal strength is not logged. Next: Wii to DS over multiplayer CMD frames (`0x1008`) with DS replies.

## DATE: 2026-12-27 20:15:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: multiplayer command and reply ("link test 8")
The Wii sends a numbered command each video frame; the DS replies with the number, lost count and signal; the Wii logs
round-trip time. Both build; the Wii program boots in headless Dolphin (which has no DS). Not run on hardware.

## DATE: 2026-12-27 20:45:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: link test 8 on hardware; "link test 9"
Multiplayer works: the Wii got 442 replies. Two faults: the DS missed more commands than it saw (527 seen, 696 missed),
and after about 20 s its software saw no more commands (replies went empty, though the radio still answered); cause
unknown. "link test 9" logs the DS receive path, and streams the DS log to the Wii (4 bytes a reply) into
`sd:/fsa_wltest_ds.log`. Built; Wii side boots in headless Dolphin; not run on hardware.

## DATE: 2026-12-27 22:30:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: DS link test 9 on an original DS

Logs: card log uploaded by the user; Wii log and transmitted DS log fetched over FTP (192.168.1.61, sd:/).
- The transmitted DS log equals the first 2560 of the card log's 4542 bytes (it lags).
- DS: linked at vblank 136; last summary 1322 commands seen, 2214 missed (37 % got through), signal 24-46.
  Its counts were still rising at the last entry: the earlier receive stall did not show in this log.
- Wii: after about 60 s (3600 commands) data replies stop at 1223; empty replies continue. Not known
  whether START was pressed or the DS froze then.
- Wii notification 5 appears 10 times, also while the link works, so it does not mark the stall.
Left: confirm how the DS run ended; find why most commands are missed.

## DATE: 2026-12-27 22:35:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: DS waits for the Wii before quitting (link test 10)

The user confirmed the DS was switched off at the end of the link test 9 run, so it did not freeze.
DS only: START now stops logging and waits until the Wii has the whole log, then quits; B quits at once.
Built `tests/ds_wireless/ds/fsa_wltest.nds`; Wii app unchanged. Not run on hardware.
Left: find why most commands are missed.

## DATE: 2026-12-27 22:40:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: update the DS program over wireless (link test 11)

X on the DS asks the Wii for `sd:/fsa_wltest.nds`, up to 448 bytes per command; replies keep their size
("FU" + byte offset instead of "FR" + log bytes). The DS checks the CRC, writes `<path>.new`, keeps the old
file as `.bak` and renames over it. Path from argv[0], else `/fsa_wltest.nds`.
Both sides build; the Wii build boots in headless Dolphin. The transfer itself has not been run.
Left: install link test 11 once on both (DS by card), then try an update on hardware.

## DATE: 2026-12-27 22:45:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: link test 11 hardware run, wireless update works

Original DS: X received 248320 bytes in about 50 s (about 5 KB/s), CRC passed, wrote fat:/fsa_wltest.nds
("UPDATED"). Both builds were uploaded to the Wii over FTP first. Miss rate unchanged (about 39 % of
commands seen in total). Left: confirm the updated program starts again; find why commands are missed.

## DATE: 2026-12-27 22:50:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: link test 12, counting where commands are lost

DS only: counts RX-start, RX-end and TX-start interrupts (the radio's own reply is a TX), command frames
calico reads, the radio's receive statistics and power state. Summaries now every 10 s. Built and uploaded
to the Wii as sd:/fsa_wltest.nds (read back identical). Not run on hardware.

## DATE: 2026-12-27 22:55:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: link test 12 results, fixes in link test 13

Test 12: TX starts match command frames calico read (about 254 per 10 s of 600 sent), so software loses
none; the radio only answers about 42 %. The early quit was correct (log already sent).
Test 13 (built, not uploaded): START adds a last summary before waiting; the Wii resets its DS log count
on join.

## DATE: 2026-12-27 23:10:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: commit, and link test 14 (Wii only)

Committed and pushed the DS link test (356040708), leaving the lockstep work uncommitted.
Test 14: the Wii changes how it sends every 10 s (60/30/15 per second, no VTSF, cfg byte 0xA) and logs how
many commands each way got answered. Builds and boots in headless Dolphin; not uploaded or run yet.

## DATE: 2026-12-27 23:25:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: link test 14 results, link timer (link test 15)

Test 14: 36 / 39 / 35 % answered at 60 / 30 / 15 per second, so send rate is not the cause. The DS stopped
sending data replies about 33 s after joining (screen still "LINKED"; it was switched off later), so the other
two ways of sending were not measured.
Test 15 (DS only): linked time in minutes and seconds on screen and in the log. Built, not uploaded.

## DATE: 2026-12-27 23:40:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: the receive freeze blocks updates; rejoin on silence (link test 16)

Wii log: an update stopped at 141120 bytes about 36 s after joining and never resumed (same freeze as before).
Test 16 (DS only): after 3 s without a command while linked, restart the radio and rejoin (event code 99,
counters logged at once). Built; not uploaded or run. Not known whether a restart recovers the freeze.

## DATE: 2026-12-27 23:55:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: cause of the DS receive freeze (link test 17)

Card log of a frozen update: from the freeze on, alloc waits rise about 1000/s, frames stay at 6855, and
the read cursor (0x0df0) is 40 bytes past the write cursor (0x0ddc). So calico 1.2.0's `_mwlRxEndTask` ran
past the write cursor, read leftover bytes as a header and waits for ever for a buffer of that size.
(What gave the first wrong length is inferred, not seen; the last good frame had type 15.) Restarting the
radio (test 16) would not free the loop.
Fix in our copy of mwl_rx.c: refuse a length longer than what has arrived (or over 1900), skip to the write
cursor, count it. Built as link test 17; not run on hardware.

## DATE: 2026-12-28 00:05:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: link test 17 run, 3 minutes without a freeze

Original DS linked 3:02 with no freeze; 0 bad receive lengths, so the new check never had to act and the fix
is not yet proven. Commands answered: 60/s 42 %, 30/s 44 %, 15/s 41 %, no VTSF 43 %, cfg A 39 %: the way
of sending does not explain the misses.

## DATE: 2026-12-28 00:30:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: calico against dswifi, link test 18

BlocksDS dswifi ignores the RX-start interrupt too. Differences from calico 1.2.0's local-guest mode: power
management bits (W_POWER_TX), receive filter bits 7-8, and W_RXBUF_GAP (dswifi disables it as unreliable).
Test 18 (DS only): rotates calico / no power saving / dswifi filter / both every 5 s and counts heard and
missed commands for each; turns the gap off and logs what W_RXBUF_GAPDISP held. Built; not uploaded or run.

## DATE: 2026-12-28 00:45:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: local DS firmware analysis and GBATEK

Read (facts only) `~/Documents/ds-firmware-decomp`: spec/09-wireless.md, mkds/spec/06-race-data.md, gbatek.htm.
- Nintendo's client uses W_POWER_TX 0Fh and W_RXFILTER 0181h, as calico does: test 18's settings are unlikely causes.
- GBATEK names the receive counters: the test 17 run had 19700 frames received well and 6492 with a bad
  checksum or zero length (their sum matches the 26197 receive starts). Commands probably arrive damaged.
- W_RXBUF_GAP is disabled by zeroing it and GAPDISP; calico sets the gap.
- Mario Kart DS shares 8 bytes per player per step, 44h bytes from the host.
Test 18 also logs the channel now. Not uploaded.

## DATE: 2026-12-28 01:00:00 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: link test 18, Wii side

The Wii now sends 1, 2 or 4 copies of each command per frame (20 s each, replacing the five ways of
sending), can run with Bluetooth off (B at start; quit with RESET), and appends to its log so runs can be
compared. Builds and boots in headless Dolphin; not uploaded or run on hardware.

## DATE: 2026-12-28 (upload) | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: link test 18 uploaded to the Wii
Uploaded over FTP to 192.168.1.61 and verified by download and cmp: `sd:/apps/fsa_wltest/boot.dol` and `sd:/fsa_wltest.nds`. Left: hardware runs (Bluetooth on, then off), then pull logs.

## DATE: 2026-12-28 (test 18, Bluetooth on) | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: link test 18 results with Bluetooth on
Original DS, channel 7, 3:03. Commands answered at the Wii: 1 copy 1173/3600 (33%), 2 copies 1126/3600 (31%), 4 copies 1355/3489 (39%; about 41% without the ~200 sent after the DS quit). DS log: extra command frames beyond new ones appear only in the 4-copy windows (up to 185 per 10 s, heard 55-65% against about 46%); 2 copies gave none. So back-to-back copies mostly never arrive as separate frames (cause unknown: not sent by the Wii, or the DS is busy replying), and this did not test whether copies are lost independently. Left: Bluetooth-off run with the same build; then try copies a few ms apart.

## DATE: 2026-12-28 (test 18, Bluetooth off) | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: link test 18 results with Bluetooth off
Original DS, channel 7, about 3.5 min. First three 60 s cycles, answered at the Wii: 1 copy 43% (Bluetooth on: 33%), 2 copies 41% (31%), 4 copies 57% (about 41%). The DS heard only a little more (about 51% against 47% in 1- and 2-copy windows), so most of the gain is replies reaching the Wii. One run each. Extra frames again only with 4 copies. The DS log counts 1 bad receive length (7f000100) and the link carried on. Left: copies spaced a few ms apart; decide whether the DS link mode may turn Bluetooth off.

## DATE: 2026-12-28 (link test 19) | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: copies spaced 3 ms apart (Wii only)
The user would rather not turn Bluetooth off for good, but wants this test. `tests/ds_wireless/wii/source/main.c`: title "link test 19", copies of a command are sent 3 ms apart (1/2/4 copies, 20 s each); the DS stays on test 18. Builds; starts in headless Dolphin. Not yet uploaded or run on hardware.

Uploaded test 19 boot.dol to the Wii over FTP and verified.

## DATE: 2026-12-28 (test 19 results) | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: copies 3 ms apart, Bluetooth off
Original DS, channel 7, about 3 min. Answered at the Wii: 1 copy 1321/3600 (37%), 2 copies 1888/3600 (52%), 4 copies 1703/2400 (71%, the complete windows). Back to back (test 18, Bluetooth off) was 43%, 41%, 57%. DS heard up to about 80% of commands with 4 copies. No send errors; 3 bad receive lengths and the link carried on. Left: the same build with Bluetooth on.

## DATE: 2026-12-28 (test 19, Bluetooth on) | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: copies 3 ms apart, Bluetooth on
Original DS, about 3 min, but on channel 1 (the earlier runs were on channel 7), so not a clean comparison. Answered at the Wii: 1 copy 1101/3600 (31%, Bluetooth off on ch 7: 37%), 2 copies 1630/3600 (45%; 52%), 4 copies 1600/2400 (67%, complete windows; 71%). With 1 copy the DS heard only about 32% (51% on ch 7) and nearly all it heard was answered. No send errors; 1 bad receive length. Left: repeat on a matching channel if the Bluetooth cost matters; measure how long the runs of missed commands are.

## DATE: 2026-12-28 (link test 20) | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: missed-frames test (Wii only)
`tests/ds_wireless/wii/source/main.c`: title "link test 20". Every command goes 4 times, 3 ms apart (once during an update); each is judged answered or not 64 commands later, and the lengths of runs of unanswered commands are counted (1, 2, 3, 4, 5-6, 7-10, 11-20, 21-60, 61+, longest), shown on screen and logged every 10 s. A run counts only once an answered command ends it. Replaces the copies-per-frame phases. Builds; starts in headless Dolphin. Not yet uploaded or run on hardware.

Uploaded test 20 boot.dol to the Wii over FTP and verified.

## DATE: 2026-12-28 (test 20 results) | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: runs of missed commands
Original DS, channel 7, Bluetooth on, about 3 min 8 s, 4 copies 3 ms apart. Unanswered 2885 of 11266 judged commands (26%). Runs: 1: 1237, 2: 383, 3: 165, 4: 44, 5-6: 29, 7-10: 8, over 10: none; longest 9 (150 ms). 87% of runs are 1-2 frames. The DS heard about 80% of commands. One DS only; a run while moving was not done. Left: design the DS link around gaps (send state with acknowledgements and resends; the Wii answers the game from the last state).

## DATE: 2026-12-28 (link test 21) | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: button-change exchange over the lossy link
New `tests/ds_wireless/ds/common/events.h`: the DS numbers button changes and repeats the oldest unacknowledged one in each reply (`FK`, same size as before, in place of 4 log bytes); commands carry the acknowledgement. The Wii records how late each change arrives, in command frames, next to the missed-run counts, and shows the buttons. The DS test's radio-setting rotation is removed. Host check `tests/ds_wireless/test_events.c` (simulated losses) passes: 7467 changes, all in order. Both apps build; the Wii app starts in headless Dolphin. Design notes in `docs/DS_CLIENT_DESIGN.md`. Not yet uploaded or run on hardware.

Uploaded test 21 boot.dol and fsa_wltest.nds to the Wii over FTP and verified (the first attempt could not connect).

## DATE: 2026-12-28 (test 21 first run) | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: test 21, DS buttons not pressed
Claude's instructions did not say to press the DS's buttons; the user pressed the Wii Remote's (first minute), then left it connected. So lateness was not measured (only 2 changes, 2 frames late). Link, channel 1: unanswered 3224 of 9276 (35%), longest run 21 (350 ms); about the same with the remote's buttons pressed and idle. Test 20 on channel 7: 26%, longest 9. Left: rerun pressing DS buttons.

## DATE: 2026-12-28 (test 21 second run) | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: button-change lateness measured
DS buttons pressed for the first minute. Channel 1, Bluetooth on: 570 changes, all received, queue never full. Frames late: 1: 289, 2: 40, 3: 29, 4: 16, 5-6: 39, 7-10: 48, 11-20: 81, 21-60: 28; latest 42 (700 ms). Unanswered 2727 of 9188 (30%), longest run 23. Lateness is far worse than the gaps because only one change goes per reply and the next waits for the acknowledgement. Left: put all unacknowledged changes in each reply (needs a longer reply, size unverified).

## DATE: 2026-12-28 (link test 22) | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: all unacknowledged changes in each reply
`events.h` packs up to 6 changes per reply; button replies grow from 10 to 26 bytes (log and update replies stay 10, so an update still works if long ones fail). The Wii raises the send config byte 0x207 from 0x0C to 0x1C (assumed to be the largest reply; unverified) and shows "most in a reply". Host test passes (7436 changes in order), both apps build, the Wii app starts in headless Dolphin. Not yet uploaded or run on hardware.

Uploaded test 22 boot.dol and fsa_wltest.nds to the Wii over FTP and verified.

## DATE: 2026-12-28 (no Bluetooth option) | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: Bluetooth-off option removed
The Wii test app no longer asks at start; Bluetooth stays on. Builds; not uploaded, goes out with the next build.

## DATE: 2026-12-28 (test 22 results) | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: all changes in each reply, measured
Channel 1. The 26-byte replies arrive (up to 6 changes in one). 1374 changes, none dropped. Frames late: 1: 818, 2: 136, 3: 77, 4: 51, 5-6: 77, 7-10: 111, 11-20: 102, 21-60: 2; worst 26. The slower second minute looks the same (71% within 2 frames), so press rate is not the cause. Unanswered 29%, longest run 14. Likely cause of the tail (from the code, not yet tested): the DS writes its reply only when a command arrives and it is sent with the following one, so a change needs two heard commands. Left: rewrite the reply as soon as a button changes.

## DATE: 2026-12-28 (link test 23) | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: made-up presses and early reply rewrite
The DS test makes up button changes (on average every 8th frame; Y switches to real buttons, START stops them) and every other 20 s rewrites its waiting reply as soon as a button changes. Ages are now counted to the last heard command (signed), so both ways are measured alike; the Wii shows two lateness columns. Host test passes, both apps build, the Wii app starts in headless Dolphin. Not yet uploaded or run on hardware.

Uploaded test 23 boot.dol and fsa_wltest.nds to the Wii over FTP and verified.

## DATE: 2026-12-28 (test 23 results) | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: early reply rewrite measured
Channel 1, made-up presses, about 3 min, the rewrite on every other 20 s. 1333 changes, none dropped. Frames late without the rewrite (750): 1: 434, 2: 82, 3: 61, 4: 37, 5-6: 42, 7-10: 45, 11-20: 49. With it (583): 1: 519, 2: 29, 3: 11, 4: 12, 5-6: 9, 7-10: 2, 11-20: 1. So 94% within 2 frames against 69%. Keep the rewrite. Left: commit; the Wii-to-DS direction; more than one DS.

## DATE: 2026-12-28 (link test 24) | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: Wii-to-DS records
New `tests/ds_wireless/ds/common/records.h`: the Wii makes a 104-byte record every frame; each command carries up to 4 unacknowledged ones (oldest first) and each DS reply says the last one taken. The DS counts how many frames old each is when it first arrives, checks its contents and logs it. The early reply rewrite is now always on; made-up presses stay. The Wii send config byte 0x207 is now 0x24 (replies up to 28 bytes). Host test passes (90000 records and 7436 changes in order), both apps build, the Wii app starts in headless Dolphin. Not yet uploaded or run on hardware.

Uploaded test 24 boot.dol and fsa_wltest.nds to the Wii over FTP and verified.

## DATE: 2026-12-28 (test 24 results) | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: Wii-to-DS records measured
Channel 1, about 6 min. Records: 17885 taken, 0 bad, queue never full. Commands old on arrival: 0: 11324, 1: 2474, 2: 1163, 3-4: 1274, 5-6: 682, 7-10: 695, 11-20: 271, 21+: 2. Button changes (2695): 89% 1 late, 93% within 2, 16 more than 10. Unanswered 28%, longest run 18. 4 bad receive lengths, link carried on. Found: 18405 commands in about 368 s of DS link time, about 50 a second rather than 60 (also true of earlier spaced-copy runs, so their times in ms were understated by about a fifth). Likely the test's loop missing frames while it sleeps between copies and sends (not measured). Left: send from a separate thread paced at 60 Hz and check the rate.

## DATE: 2026-12-28 (link test 25) | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: commands sent from their own thread
Wii test only: beacons and commands go from a thread above the main one, one command a video frame (VIDEO_WaitVSync). Screen and log now show the send rate, how long a command with its copies takes on average, and the slowest. The DS stays on test 24. Builds; starts in headless Dolphin (beacons sent from the new thread). Not yet uploaded or run on hardware.

Uploaded test 25 boot.dol to the Wii over FTP and verified.

## DATE: 2026-12-29 (screen garbage) | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: garbage at the top left of the Wii screen
The user reported it. The framebuffer was never cleared and the console only draws inside its margin, and the console was as large as the whole screen while starting 20 pixels in. Now cleared to black and sized 40 pixels smaller each way (likely cause, not seen on hardware). Builds; not uploaded, goes out with the next build.

## DATE: 2026-12-29 (test 25 results) | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: sending from its own thread, measured
About 2 min, channel 7. Send rate 60 a second (median; 58.4-60 in nearly every second). A command with its 4 copies takes 13 ms of the 16.7 (slowest once 53 ms). Records: 7575, none bad; within 2 frames 74% (test 24: 84%), 5 or more 19% (9%), more than 10 2.7% (1.5%). Button changes (935): within 2 frames 83% (93%), 5 or more 12% (3%), more than 10 3.6% (0.6%), worst 53. Unanswered about 28%, longest run 9. The record queue filled only after the DS quit. Why delays are worse is not known (channel, rate and one run each differ). Left: compare copy counts and spacing in alternating 20 s blocks of one run.

## DATE: 2026-12-29 (link test 26) | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: three ways of sending in one run
Wii test only: every 20 s the sending changes between 4 copies 3 ms apart, 3 copies 3 ms apart and 4 copies 2 ms apart. Per way: unanswered commands, send time, records (frames until the Wii hears the DS has them) and button changes. Includes the screen garbage fix. Builds; starts in headless Dolphin. Upload over FTP: done and verified. Not yet run on hardware.

## DATE: 2026-12-29 19:23:50 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: link test 26 results (send settings, USA G4SE01 port)

Wii + original DS, channel 1, about 3 min, settings rotating every 20 s (Wii figures at 10607 commands):

| setting | send time | unanswered | records >3 / >10 frames | buttons >2 / >10 |
|---|---|---|---|---|
| 4 copies 3 ms apart | 13.6 ms | 37% | 42% / 10% | 21% / 1% |
| 3 copies 3 ms apart | 9.7 ms | 43% | 57% / 23% | 21% / 0% |
| 4 copies 2 ms apart | 11.0 ms | 46% | 63% / 30% | 23% / 1% |

- Keep 4 copies 3 ms apart.
- DS side, all settings mixed, at 2:59: 10638 records, 0 bad, <=2 frames 51%, >10 16% (test 25: 74%, 2.7%).
  Unanswered was higher with the same setting too (37% against 28%), so the radio differs a lot between
  runs; only settings rotated within one run compare.
- Likely cause of record delays (not proven): each command carries only the 4 oldest unacknowledged
  records, so new ones wait while acknowledgements are lost.
- Left: try a larger record window against 4 in one rotating run.

## DATE: 2026-12-29 19:27:15 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: link test 27, record window (USA G4SE01 port)

- 6 records of 104 bytes don't fit a command (about 510 bytes), so the test rotates 4 records of 104
  bytes and 8 of 48 bytes every 20 s. Copies fixed at 4, 3 ms apart. The record header now carries the
  size, so the DS needs the new build.
- Host test passes, both build, Wii side starts in headless Dolphin (125 beacons, 0 invalid accesses).
- Wii app uploaded and verified. The DS file (sd:/fsa_wltest.nds) failed: FTP server stopped
  answering. Left: upload it, update the DS with X, run.

- Later: with the FTP app reopened, fsa_wltest.nds (test 27) uploaded and verified.

- Screen garbage (top left) still there in test 27: the first fix only cleared the margin. Likely cause,
  from libogc 3.2.1 source: the framebuffer is memalign heap memory used uncached without flushing, so old
  cached data is written back over it. Added DCFlushRange; builds, not uploaded, unverified on hardware.

- Test 27 result (channel 7, about 3 min, 4 turns each): 4x104 vs 8x48: unanswered 20% / 17%, records over 3
  frames 18% / 11%, over 10 frames 0.7% / 0.2%, buttons over 2 frames 13% / 9%. Buttons improved too, so
  this does not show the window is the cause (8x48 commands are also usually shorter). DS side, both
  mixed: 11008 records, 0 bad, 93% within 2 frames, 9 over 10 frames. Much better radio than test 26.

## DATE: 2026-12-29 19:42:27 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: preparing to measure the GBA link on the Wii (USA G4SE01 port)

The port on the Wii card (2026-12-22) predates the GBA transfer logging; build/wii/card (2026-12-23,
fa492b2b7) has it and has not been run on hardware. Plan: put it in a second app folder, sd:/apps/fsa_gbatime,
leaving the working one; run with a GBA; read sd:/fsa/log.txt. Nothing uploaded yet.

## DATE: 2026-12-29 19:59:42 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: level skip for test runs (USA G4SE01 port)

`tools/wii_patch.py`: with `sd:/fsa/skip`, every stage that starts is stage 0, level 0 (the game's first; the
2026-12-22 one-off used (1,0), The Coast). Built from the current tree into build/wii/gbatime (with the GBA
transfer log). Dolphin, replaying lake_hylia_house.txt: stage 8/3 replaced by 0/0, 40 actors, four Links,
no hang or crash; picture not looked at. Not uploaded, not run on a Wii.

- Uploaded to sd:/apps/fsa_gbatime/ (boot.dol verified, meta.xml) and created sd:/fsa/skip. Next: run with a
  GBA, then read sd:/fsa/log.txt. Delete sd:/fsa/skip afterwards.

## DATE: 2026-12-29 20:18:15 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: GBA did not link with the timing build on the Wii (USA G4SE01 port)

User: GBA plugged in at the player-count screen did not link; the Dec 22 build linked; restarting the Wii did
not help; the level skip worked. Wii log: about 200 SI transfers a second to port 1, nearly all 4-byte status
checks, so the program was never sent. Game code is unchanged since the Dec 22 build; differences are
src/wii (logging, lockstep) and wii_patch.py. Dolphin with an emulated GBA connected from boot links (3240
transfers a second) with and without fsa/skip. Hot-plug and hardware not covered. Cause unknown.

- Likely cause: SecParams (the GBA key exchange buffer the DSP writes to) needs 32-byte alignment; GCC gave it
  16 bytes off in the timing build (added statics moved .bss). Dolphin does not enforce it. Aligned it and the
  DSP ucode under __wii__ (GBA.c, GBAKey.c); rebuilt; both at mod 32 = 0; matching build SHA-1 OK. Not tried on
  hardware yet.

- Fixed build uploaded to sd:/apps/fsa_gbatime/boot.dol and verified.

- On the Wii: the fixed timing build first gave a black screen (launched right after the FTP app), then after a
  restart a crash: exception 4, PC 0a006154, LR 803d6154 (KThreadSwitchTo), DAR 0. PC is LR with its top half
  overwritten, which suggests memory corruption. Log not read yet (FTP not reachable).

- Second look: the card log of the crashed start is empty; the GBA was off and no title screen, so the link code
  did not run. Compared layouts with the build before the alignment fix: only SecParams and port-shim/libogc data
  after it moved; no game or audio buffer. Cause of the crash unknown; possibly the 2026-12-22 relaunch crash.
  Asked for a start from full power-off.

- Cold start on the Wii: title screen, GBA connected, stage 0-0 played. So the alignment fix holds on hardware.
  GBA link, one GBA, in the level: 3240 transfers per 60 frames (54 a frame), 270 us average, about 620 us
  longest (one 8.2 ms during setup): about 14.6 of 16.7 ms a frame.
- User-reported, not investigated (port on Wii, real GBA): (1) in the house in stage 0-0, cannot move further
  north; (2) changing formation with L, the icons on the GBA do not appear correctly. Not compared with the
  original yet.

- House bug, Dolphin (port, GC controller, lake_hylia_house.txt plus stick up at read 43800): Link 0 was inside
  (layer 9, y 116), then by the next sample 2 s later back outside (layer 0). Not the reported behaviour, and
  no original run to compare with yet; inconclusive. Formation icon code not found yet.

- User, regular (Dec 22) build, GC controller: after the sword cutscene in the opening area Link is moved south
  and cannot go north. So not the GBA, the level skip or changes since Dec 22. Running tools/lockstep.py on the
  Dolphin run's log to find where the port first differs from the original.

- Comparison result: the port (current build, Dolphin) matched the original up to read 21600 (stopped by its
  70 min limit), past the four Links appearing at 12732 in the prologue, and Link then walks north freely. So
  the reported block does not happen there; hardware-only or input-dependent is still open. Capturing video.

- CORRECTION: the capture shows Link still before the sword pedestal at frame 21800, so the comparison (to read
  21600) stopped BEFORE the sword is drawn. It does not cover the reported bug. The 12732 event was not the sword.

- Longer capture: in Dolphin the port walks Link north after the cutscene and draws the sword (about frame
  23900). The reported block does not happen there with these inputs. Next: record the run on the Wii over the
  network (fsa/record).

## DATE: 2026-12-30 10:03:08 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: Wii port shutdown, and the Homebrew Channel in Dolphin

Changed (build/wii/gbatime, USA G4SE01 port; uncommitted):
- One way out (sdk_shim.c quit): runs once even if two game threads ask; drops the game's retrace
  callback, stops audio and rumble, blanks the screen, stops the disc thread (dvd_stop, new),
  closes log/network/card, then _exit (or power off). The game's own "quit" now uses it instead
  of jumping to the Wii system menu with nothing closed; the power button does too.
- diag.c: a message from another thread no longer reopens (and so empties) the log after it is
  closed; the network is only shut down if it came up; the DSP reset is left to libogc; the
  previous run's log is kept as sd:/fsa/log_prev.txt.
- main.c: logs the IOS version and the path the loader passed.

Tests: wii_power, wii_relaunch, wii_dvd (with a dvd_stop check) pass; main.dol SHA-1 OK.

Homebrew Channel: FIX94/hbc 1.1.4-1 WAD in ~/tools/hbc (from GitHub), booted directly by Dolphin.
The port can be launched from it with the emulated GameCube controller fed by a pipe; this needs
Dolphin.Input.BackgroundInput=True and the emulated Wii Remote off (Source = 0).

Open:
- Dolphin does not get back to the channel after any program exits (a trivial one too), so the
  return to the HBC, and port -> quit -> port, can only be tested on the Wii.
- In Dolphin some builds jump to 0x80520000 during the port's exit, before the channel's stub
  is reached (a trivial program does not). A bare _exit(0) from the game also crashed. It comes
  and goes with build changes; cause not found.

## DATE: 2026-12-30 10:26:23 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: the port as a Wii disc image (USA G4SE01)

- tools/wii_disc.py builds build/wii/disc/XFSE01.wbfs (268 MB) from the linked port and orig/
  (stays out of git). tools/wii_apploader.c is our own apploader: main.dol and the file table.
- Started from that disc (ID XFSE01), the port reads game files from the partition through
  /dev/di (dvd_thread.c, dvd_shim.c); saves and logs stay on the SD card. Quitting clears any
  Homebrew Channel stub in memory, so it goes to the Wii Menu.
- wit (Wiimms ISO Tools, from GitHub) is built in ~/tools/wiimms-iso-tools; ncurses and tinfo
  are linked through symlinks in its locallib/, nothing was installed.
- Tested in headless Dolphin with an SD card holding no game files: title screen reached; quit
  runs to the end without a crash (Dolphin has no Wii Menu to show). Power and DVD tests pass.
- Open: try it with USB Loader GX on the Wii (load, play, save, quit).

## DATE: 2026-12-30 10:36:41 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: Wii Menu in Dolphin

- Installed the USA system software with Dolphin's online update, in ~/tools/dolphin-wiimenu
  (104 MB, outside the repo; the user's own Dolphin folder untouched). Driven with mouse clicks
  on a private Xvfb display. To use it, copy its Wii/ folder into a test user folder.
- The disc build (XFSE01) quits to the Wii Menu there.
- The HBC's return stub still doesn't relaunch the channel, even after a trivial program:
  emulation stops right after the stub closes ES. Return to the HBC needs the real Wii.

## DATE: 2026-12-30 10:48:22 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: booting the disc build from the Wii Menu in Dolphin

- Ran the Wii setup with an emulated Wii Remote fed by a pipe (IR/Total Pitch = 40, on a
  private Xvfb display). The setup doesn't persist: Dolphin restores SYSCONF on stop.
- Disc Channel -> Start booted XFSE01 to the title screen; R+Z+B+D-pad down returned to the
  Wii Menu.
- Open: a second launch from the Disc Channel in the same session hung on a black screen. It
  logged "starting the game" and one "video mode", never the audio data load; the hang watch
  thread never reported and the quit buttons did nothing. Seen once; cause unknown. Possibly the
  black screen seen on the Wii when reopening the port.
- Open: the disc has no Wii banner, so the Disc Channel shows a blank preview and a GameCube icon.

## DATE: 2026-12-30 11:20:18 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: black screen on the second launch (USA G4SE01 port)

- Dolphin keeps the Wii's settings after all: the earlier stop command signalled Dolphin twice
  (force quit). One SIGTERM, and no -C SYSCONF override, keeps the setup.
- Reproduced: the second Disc Channel launch in a session crashed early (invalid accesses, then
  the crash handler looping). Cause: the port never zeroed the arena, which the SDK's OSInit does
  before main(); the game found the previous run's data. main.c now clears it (the save region
  stays after a restart). A sound chip reset tried first did nothing and was taken out.
- Three launches and quits in a row work in headless Dolphin.
- The HBC and USB loaders also leave memory dirty, so this may explain problems seen only on the
  Wii (black screen on reopening; perhaps the house, sword-area and formation-icon bugs). Not
  verified on hardware.
- MEM2 is not cleared.

## DATE: 2026-12-30 11:23:43 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: disc test closed; booting stays with the HBC app

- The user marked the disc image test successful for now (verified in Dolphin only). The port
  keeps booting as a Homebrew Channel app on the SD card.
- Open: the build with the arena clearing has not been run on the Wii, nor launched from the HBC
  in Dolphin since that change. Nothing from this session is committed.

## DATE: 2026-12-30 18:39:01 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: fixed build uploaded over the regular app

- USA G4SE01 port: build/wii/gbatime/fsa.dol replaced sd:/apps/fsa/boot.dol (read back, identical).
  The previous (Dec 22) boot.dol is saved as build/wii/boot_dec22_backup.dol.
- sd:/fsa/skip is still on the card, so this build starts every stage at the first level.
- Left: run it on the Wii.

- sd:/fsa/skip deleted from the Wii at the user's request: stages now start where the game says (recreate the empty file to skip again).

## DATE: 2026-12-30 18:51:09 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: hardware run of the fixed build; HOME on a Wii Remote exits

- Hardware run (USA G4SE01 port, from the HBC, network log): no errors, ended in a normal quit.
  The user did not see the house or sword-area bugs. One launch in the log, so no relaunch covered.
- Added: HOME on a Wii Remote or Classic Controller leaves the game the same way as R+Z+B+down
  (waits for a save being written; unsaved progress is lost). Needs -lwiiuse -lbte; WPAD_Init
  runs after the game claims MEM1; WPAD_Shutdown on quit.
- Built (build/wii/gbatime/fsa.dol), tests/wii_power PASS. Not run on the Wii or in Dolphin.
- Left: upload, try HOME, and check that Bluetooth does not change the GBA link timing.
- HOME build uploaded to sd:/apps/fsa/boot.dol and read back identical; the replaced one is build/wii/boot_prev_backup.dol.

## DATE: 2026-12-30 19:02:23 | SESSION: 7af0b68b-f4db-4a31-a0a8-823f44b09cf0

### Walkthrough: HaxxStation patched ROM built

- Cloned enderghast13/dspatch.py (GitHub, GPLv2) into ~/Documents/fsa-tools-external/dspatch.py
  (outside the repo; not committed).
- Pulled the user's own DS Download Station - Volume 1 (USA) ROM from the Wii's SD card root
  over FTP (one file).
- Ran dspatch.py with no code changes, patching the Download Station ROM to add ds/fsa_client.nds
  as an extra download-play title. Output: build/wii/haxxstation_fsa_client.nds (gitignored).
- Not run compressed (python-lzo isn't installed; asked before installing it, not yet approved).
- Left: run the patched ROM on the flashcart DS as the demo station and try Download Play from a
  stock DS/DSi/3DS; confirm the client runs the same as from the flashcart build.

## DATE: 2026-12-30 19:20:00 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: the port hosts DS Download Play (USA G4SE01 port)

- src/wii/ds_host.c, ds_image.c: Download Play ported from FIX94/wii-ds-rom-sender (MIT), then the link
  test's session. On when sd:/fsa/ds/client.nds exists. One DS; button changes are logged, the game
  does not see them yet. Hooked into main.c and the quit path (sdk_shim.c). The network log stays
  available in DS mode (needs the wired adapter).
- Built build/wii/ds/fsa.dol. tests/wii_ds (image building, on the PC) passes. Not run on the Wii.
- SD files staged in build/wii/ds_sd/ (client.nds is the link test's program). Not uploaded.
- Left: put haxxstation.nds on the SD root, upload, try a DS. Then the GBA* backend.

## DATE: 2026-12-30 19:25:00 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: DS host build uploaded; logs of the HOME build

- Uploaded boot.dol (build/wii/ds), fsa/ds/client.nds, fsa/ds/demomenu.bin; each read back identical.
  Previous boot.dol: build/wii/boot_before_ds_backup.dol. Renamed the card's Download Station ROM to
  haxxstation.nds.
- Logs (build/wii/logs/): both runs end in "leaving the game", no errors. With Bluetooth (HOME build)
  the GBA link is unchanged: 3240 transfers/s, 270 us average, about 620 us longest. The game has
  564 KB less free heap than before it; the DS build takes about 90 KB more.

## DATE: 2026-12-30 19:35:00 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: first DS run; compressed files; burn-in dimming (USA G4SE01 port)

- Hardware: the DS took the Download Station client, which joined and received the menu, then left without
  asking for our program ("lost connection"). Likely cause: the files were sent uncompressed (unconfirmed).
- tools/ds_pack.py compresses both with the system's liblzo2; the port now reads fsa/ds/program.bin and
  menu.bin instead of client.nds and demomenu.bin.
- src/wii/dim.c: with the Wii's burn-in reduction on, half brightness after 5 minutes without input (GameCube
  pads, Wii Remote, GBA or DS buttons). Not seen on hardware or in Dolphin.
- Built build/wii/ds/fsa.dol, tests/wii_power and tests/wii_ds pass. Not uploaded.

## DATE: 2026-12-30 19:39:00 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: second DS run, same failure

- Compressed files: the DS still takes the whole menu and leaves without asking for the program, so
  compression was not the (only) cause.
- ds_host.c now logs, with times, what the DS sends from the menu on. Built, not uploaded.
- Not known: whether wii-ds-rom-sender itself works with this Wii, DS and ROM. Running it is the control.

## DATE: 2026-12-30 19:52:00 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: why the Download Station client left

- Control run: wii-ds-rom-sender v3.3 (put on the card) boots our test program on the same DS. So the
  fault was the port's.
- Its log: the 228-byte menu took 7.6 s. The receive thread was above the send thread (81, 80), so
  replies were counted and then cleared by the sender. Both are now 80. Likely cause, not yet confirmed.
- Built build/wii/ds/fsa.dol. Left: upload and run.

## DATE: 2026-12-30 19:52:00 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: equal priorities changed nothing; replies now counted whenever they arrive

- Hardware: menu still 7.4 s, same "lost connection". The priority theory was wrong.
- ds_host.c counts a reply that arrives while its command is still being sent (suspected on IOS58), and
  logs sends, send time, replies and errors at each state change. Built, not uploaded.

## DATE: 2026-12-30 20:10:00 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: third DS run; a standalone host to narrow it down

- Counting replies during sends changed nothing (none arrive then). The DS stayed at "looking for
  software"; the Wii froze some 30 s later (cause unknown).
- The log shows the menu's empty end packet with 0 sends. A PC simulation of the same code (new:
  tests/wii_ds/flow.c) sends it properly; the difference is not explained.
- tests/wii_ds/app: ds_host.c alone, on IOS58 and on IOS21 (build/wii_ds/apps/). Not uploaded.

## DATE: 2026-12-30 20:35:00 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: standalone host fails the same way; menu position now logged

- Hardware: fsa_ds_test (IOS58, no game) fails like the port, so the game is not the cause. It sat 28 s on
  the menu with 2616 replies counted; fsa_ds_test21 crashed at startup.
- The compiled counting code is as written. Added a log of every menu packet and a once-a-second line;
  fsa_ds_test re-uploaded.
- Open idea: wii-ds-rom-sender was built with 2017's libogc, ours with 3.2.1 (unproven).

## DATE: 2026-12-30 20:45:00 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: the menu goes through in 0.6 s, then the DS leaves at the end packet

- fsa_ds_test: all eight menu packets "done"; the DS left 66 ms into the empty end packet. Guess: a lost
  packet, since one reply of any kind moves to the next and about 15 % of sends report an error.
- Menu packets now go 32 times each, program packets 4. Built, not uploaded.

## DATE: 2026-12-30 20:55:00 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: the DS takes a third of our program

- fsa_ds_test with more sends: menu accepted, program requested, the DS reached about 33 % and left.
  About 11 % of sends reported an error.
- Program packets now go at least 8 times besides the two replies. Built and uploaded to fsa_ds_test.

## DATE: 2026-12-30 21:05:00 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: 73 % of the program

- At least 8 sends a packet: the DS left at about 73 % after 35 s, 10.6 % of sends reporting errors. Random
  loss would not explain that, so either losses come in bursts or it is something else.
- Added to the leave line: packet, offset, silence before, longest run of failed sends. Built, not uploaded.

## DATE: 2026-12-30 21:15:00 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: failures come in bursts

- About 6 % this run: the DS went quiet at packet 0xb0, left 3.5 s later; up to 13 failed sends in a row,
  15 % failed overall. The 8-send minimum counted failed sends.
- Now 8 sends that did not report a failure; the leave line also gives the time since any frame.
  Built, not uploaded.

## DATE: 2026-12-30 21:25:00 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: the whole program sent; DS still fails at about 98 %

- All 116698 bytes went; longest run of failed sends 6, the DS replied until 40 ms before leaving, which
  was 62 ms into the end packet. No rejoin after it.
- Our program image is byte-identical to what wii-ds-rom-sender's own code builds, and the card's
  program.bin matches. So the image is not the fault; delivery or the end of the transfer is.

## DATE: 2026-12-30 21:35:00 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: read the Download Station client; the program now goes in rounds

- Unpacked and disassembled ds_demo_client.srl (from the user's Download Station ROM; nothing committed).
  Its port 15 callback (0x23327b8) files the program's packets by number in a table and ignores ones it has;
  on the empty packet (0xFFFF) the app compares the bytes it has with the announced length and shows
  "Connection to the download station has been lost" if any are missing (0x2324108). The percentage is bytes
  received. The callback sends no acknowledgement; the port 1 answers we count look like the library's own.
- So 98 % at the end packet meant about 2 % of the bytes never arrived. All copies of a packet used to go
  together, in one pass; a burst of loss took them all, and neither the radio's failure notices nor an
  answer (which may belong to an earlier packet) proves delivery.
- The wireless library's repeat filter (ARM7 0x23955e0) drops only numbers 0-127 behind the last one, so
  another round is accepted.
- src/wii/ds_host.c: each program packet goes once per round, rounds repeat until 10 answers per packet, then
  the end packet. The menu is unchanged (32 answers a packet; its callback has no table).
- tests/wii_ds/flow.c: the DS now follows those rules, with burst loss and late answers. Old code: 0 of 50
  downloads at 20-80 % loss, giving up with 64-94 % of the bytes; new: 49-50 of 50. The lateness (12
  commands) is a guess; with prompt answers the old code passes too.
- fsa_ds_test (IOS58) rebuilt; not uploaded or run. The port's boot.dol still has the older ds_host.c.
- Uploaded to sd:/apps/fsa_ds_test/ afterwards, on the user's go-ahead.

## DATE: 2026-12-30 21:50:00 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: wii-ds-rom-sender rebuilt with the current SDK

- The user's idea, as a control: FIX94's v3.3 source with today's devkitPPC/libogc, once reloading IOS21 as it
  does and once staying on the loader's IOS (build/wii_ds/apps/ds_sender_new{21,58}/). Sources stay in the scratchpad.
- Changes: a stub for libwiidrc (Wii U GamePad, not installed), the title, and send/receive thread priority
  0x80 -> 0x7F: this libogc has a new thread kernel where 0x80 is a flag and leaves priority 0, the lowest;
  in 2017 it was the highest. ds_host.c uses 80 and is not affected.
- Not uploaded or run. The rounds build of fsa_ds_test has no reported result yet either.

## DATE: 2026-12-30 22:10:00 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: first run of the rounds build stuck sending the station client

- ds_test.log had three new sessions, two of them the older build. The rounds build stuck before reaching the
  changed code: 121 s in "sending the station client", on block 204 of 591, with frames still coming (4 ms before
  the end). The end looks like the app being quit. Cause unknown; every earlier run passed this in 17-23 s.
- One older-build session was dropped as "silent" 2.6 s after joining, though silence takes 5 s: a frame arriving
  between reading the clock and the check made the difference wrap. Fixed (src/wii/ds_host.c).
- Added a line every 2 s while sending the station client: block, requests, time since the last one.
- fsa_ds_test rebuilt, not uploaded; tests/wii_ds passes. The rounds are still untested on hardware.

- Uploaded on the user's go-ahead: the new fsa_ds_test, and ds_sender_new58 / ds_sender_new21 as new folders in
  sd:/apps/; read back and compared. Stopped the waiting network logger (the standalone apps have no network log).

## DATE: 2026-12-30 22:50:00 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: the rebuilt sender works on IOS58, so the fault is in ds_host.c

- User's runs: ds_sender_new58 (FIX94's source, current SDK, IOS58) was much faster and booted the link test.
  ds_sender_new21 raised an exception at startup. fsa_ds_test took 43 s for the station client, then failed at
  about 3 %: 36 answers to 902 sends.
- So neither the SDK nor IOS58 is the cause, and the rounds were treating a symptom; the late-answer model in
  flow.c that supported them is not borne out. Both removed.
- By reading, the driver calls and packets match the sender's. Found different: thread priorities (sender:
  send/receive highest, notifications 64; ours all 80, the same as libogc's Bluetooth thread) and the
  send-and-wait step. A comment wrongly said the priorities matched.
- Next two builds each remove differences: fsa_ds_test = ds_host.c with the sender's priorities and its
  sendTimes step for step; ds_sender_auto = FIX94's code with our log, starting by itself like ours.
  Not uploaded. If fsa_ds_test works, the port's own thread priorities need checking against 127.
- Uploaded both (read back and compared); deleted sd:/apps/ds_sender_new21 and fsa_ds_test21 at the user's request.

## DATE: 2026-12-30 23:05:00 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: ds_host.c completes Download Play and links

- fsa_ds_test (IOS58, sender's priorities and sendTimes) on the user's DS: station client in 20.5 s, the program
  in 14 s (2718 sends for 927 packets, 13 % errors), link test booted, rejoined and linked: 312 replies and 30
  button changes in the last report before it left, 6.6 s after joining.
- The first step was no faster than before (17-23 s) and errors no rarer, so the radio did not get better; the
  send-and-wait step is the likelier fix than the priorities. Not separated. One successful run so far.
- Next: ds_sender_auto for comparison, a repeat of fsa_ds_test, then ds_host.c into the port, checking priority
  127 against the game's threads.

## DATE: 2026-12-30 21:02:00 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

(The two entries above are stamped later than the clock; this one follows them.)

### Walkthrough: ds_sender_auto compared, the working ds_host.c built into the port

- ds_sender_auto (FIX94's code, current SDK, our log) also worked: station client 20.6 s, program 15.8 s, about 9 %
  send errors. fsa_ds_test (ours): 19.6 s and 14.0 s, 13 %. One run each, so equal within what we can tell.
- Port thread priorities, by reading: ds_host's send/receive (LWP 127) sit above every game thread and its notify
  thread (64) just above OS priority 16; all do short work and sleep. Not tested with the game running.
- Port (USA G4SE01) recompiled and linked: build/wii/ds/fsa.dol, sha1 a506ddf5, staged in build/wii/ds_sd. The new
  host code is confirmed in the binary. Not uploaded, not run.
- Left: upload, run in the game with the network logger on, repeat runs, then connect the game's GBA calls to the link.

## DATE: 2026-12-30 21:03:53 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: port build with the working ds_host.c uploaded

- Card's previous boot.dol saved as build/wii/boot_before_sendtimes.dol (sha1 8988164e); the new one (a506ddf5) uploaded
  to sd:/apps/fsa/boot.dol and read back identical. Network logger restarted, writing build/wii/logs/net_ds_game.log.
- Left: the user's run in the game.

## DATE: 2026-12-30 21:06:40 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: Download Play and the DS link work inside the game

- User's run of the port (USA G4SE01, a506ddf5): station client 22.4 s, program 12.5 s (274 errors in 2371 sends), link
  test booted and linked: 2397 replies and 198 button changes over about 25 s in the last report read. User saw no stutter.
- A GBA was polled on port 1 at the same time: 3240 transfers per 60 game frames throughout, 271 us average. One
  such report per second of the DS log lines, so about 60 frames a second (coarse, not a timing measurement).
- One run. docs/DS_CLIENT_DESIGN.md brought up to date.
- Left: connect the game's GBA* calls to the DS link; repeat runs.

## DATE: 2026-12-30 21:07:19 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: the game froze about 40 s into the DS link

- Last log line 21:06:41, up to then normal (3974 replies, 60 frames a second). Nothing after it, not even the watch
  thread's HANG report due 10 s later. The Wii still answered ping, but that is IOS, not the game.
- So either the whole PowerPC side stopped (crash screen, a top-priority thread that never yields, interrupts off) or
  only the network output did along with the game. The card's log.txt tells which: the watch thread writes there too.
- Log kept as build/wii/logs/net_ds_game_freeze.log. Cause not known.

## DATE: 2026-12-30 21:14:14 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: message queues made safe from interrupts (likely the freeze)

- At the freeze: title screen frozen, no sound, DS unlinked, Wii remote dead. The card's log.txt ends on the same line as
  the network log, without a HANG report: fits the main processor stopping (stuck IOS calls not ruled out).
- Found in os_shim.c: message queues took a KMutex, and JUTVideo's retrace callback sends to one from an interrupt every
  frame. If the interrupt comes while a thread preempted inside the queue holds the lock, KMutexUnlock runs for the
  wrong thread and libogc 3.2.1 spins forever with interrupts off. Old bug of the port; the DS threads (highest priority,
  waking hundreds of times a second) make the preemption far likelier.
- tests/wii_os has a new case (interrupt sends, main thread receives, a higher thread cuts in): the old queue froze
  Dolphin within 5000 messages, the new one (interrupts off, no lock, as the SDK) passes 100000.
- Port rebuilt (528/199/2, sha1 d600423b), staged; wii_os, wii_time, wii_power, wii_ds tests pass. Not run on the Wii.
- Not proven to be the freeze the user saw: the test is much denser than the game. Needs a long run on hardware.

## DATE: 2026-12-30 21:15:23 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: message queue fix uploaded

- sd:/apps/fsa/boot.dol replaced with d600423b, read back identical (the one before, a506ddf5, is the build that froze).
  Network logger restarted, writing build/wii/logs/net_ds_queuefix.log.
- Left: a run of 20-30 minutes or more with the DS linked.

## DATE: 2026-12-30 21:18:14 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: queue fix running on the Wii; next test starts in 0-0

- The fixed build (d600423b) is running with the DS linked and a stage loaded; linked for well under a minute when the
  log was read, so it says nothing about the freeze yet (the last one came about 40 s into the link).
- Next test: the empty file sd:/fsa/skip makes every stage that starts 0-0 (tools/wii_patch.py; in this build).
  Not created yet: the game is running, so no FTP.

## DATE: 2026-12-30 21:23:46 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: over 6 minutes linked in the game without a freeze

- Build d600423b: 368 game-seconds with the DS linked at 21:23:40 and still running (20479 replies, 2690 button changes,
  60 frames a second, no HANG, no DS drop). The frozen run lasted about 40 s. Encouraging, not proof; no long run today.
- The link test's "send log" (START on the DS) does nothing useful against the game: ds_host.c always asks for the log
  from 0 and drops the text, so the DS waits until B. Only the standalone link test stores it.
- Left: the long run, and sd:/fsa/skip for starting in 0-0 (needs FTP).

## DATE: 2026-12-30 21:24:55 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: sd:/fsa/skip created

- The queue-fix run ended in a normal quit after 398 s linked, no hang, no DS drop.
- Created the empty sd:/fsa/skip: every stage that starts is 0-0 until it is deleted. Network logger restarted, writing
  build/wii/logs/net_ds_stage00.log.

## DATE: 2026-12-30 21:31:52 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: buttons-only version, the DS as a GBA (USA G4SE01 port)

- src/wii/ds_gba.c (new): the GBA program's side of the cable (ds/source/joy.c, made byte-order independent) runs on the
  Wii; wii_link.sh wraps GBAReset/GetStatus/Read/Write/JoyBoot, SIProbe is ours. ds_host.c queues the button changes.
- DS program: tests/ds_wireless/ds with make PLAY=1 (real buttons, no test functions on them), packed as program.bin.
- Dolphin, fake radio pressing the recorded new-game buttons, no other controller: linked as player 1, buttons right one
  record later, stage 0-0 started, Link walked in all four directions. Unplugged for 4 s: game mode 22, and after the script's further A
  presses the title screen. Dolphin testing then dropped at the user's request.
- ds_joy and wii_ds tests pass. Staged in build/wii/ds_sd (boot.dol 8450b1c4, program.bin 86246bd9); the previous pair is
  in build/wii/ds_prev. Not uploaded, not run on hardware.
- Known: nothing of the game on the DS screen, so scenes that move to the GBA screen (houses, caves) can't be seen.

## DATE: 2026-12-30 21:36:16 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: buttons-only build uploaded; a lost DS is waited for (next build)

- Uploaded and read back identical: sd:/apps/fsa/boot.dol (8450b1c4), sd:/fsa/ds/program.bin (86246bd9). Copy in
  build/wii/ds_buttons1. Network logger restarted, writing build/wii/logs/net_ds_buttons.log. Not run yet.
- How the game does it: a missing player pauses the game (mode 0x16, GbaConnectErrorWindow_804B19F0); back in time it
  resumes, else after about 8 s the title screen.
- Next build (boot.dol da4eff84, staged in build/wii/ds_sd, not uploaded): tools/wii_patch.py holds that countdown while the missing player is the
  DS's port, so it waits without limit. A returning DS keeps its state (GBAJoyBoot answers "already running", then the
  short handshake), so the game doesn't upload its files again; if that gets nowhere, a full boot. A GBA in the port works too.
- Way out while it waits: the Wii's Reset (title) or HOME / R+Z+B+down (leaves the game).
- tests/wii_ds/gba.c (PC): boot, acks, a break inside a record, resume, fallback, another GBA in the port: pass.
  The pause window and the real rejoin are not tested.

## DATE: 2026-12-30 21:48:10 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: the DS controlled a Link on hardware; DS sleep, and lost GBAs waited for (USA G4SE01 port)

- Hardware run of boot.dol 8450b1c4 / program.bin 86246bd9 (build/wii/logs/net_ds_buttons.log): the user played player 2
  with the DS. 122.5 s linked, 199 button changes, no freeze, normal quit. Switching the DS off acted like a GBA
  disconnecting. It felt slightly laggier than a GBA; left for later.
- Lost GBAs: tools/wii_patch.py now holds the disconnect window's countdown for any player on a GBA or DS (ds_waiting()
  is gone). This departs from the original (title after about 8 s) at the user's request. GameCube controllers keep the
  original rule.
- DS sleep (tests/ds_wireless/ds/arm7/source/main.c, onPower): closing the lid deauthenticates from the Wii, stops and
  powers off the radio; opening it powers it on and joins the same Wii, then falls back to scanning. Order taken from
  calico's ntrwifiExit/ntrwifiInit. Before, the DS slept with the radio on and never said it was leaving.
- Built: game 528/528, JSystem 199/199 and 2/2. tests/wii_ds passes (flow at 0-80 % loss, ds_gba). Neither change is
  covered by a test: the sleep handler and the window need hardware.
- Staged in build/wii/ds_sd, not uploaded: boot.dol 82f45f40, program.bin a89e1b7d. The pair on the card is in
  build/wii/ds_buttons1.

## DATE: 2026-12-30 21:50:04 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: DS sleep / GBA wait build uploaded (USA G4SE01 port)

- Uploaded and read back identical: sd:/apps/fsa/boot.dol (82f45f40), sd:/fsa/ds/program.bin (a89e1b7d). Copy in
  build/wii/ds_sleep1. Network logger restarted, writing build/wii/logs/net_ds_sleep.log. Not run yet.

## DATE: 2026-12-30 21:58:09 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: a GBA switched off and on can rejoin (USA G4SE01 port)

- Hardware run of boot.dol 82f45f40 / program.bin a89e1b7d (build/wii/logs/net_ds_sleep.log): short DS sleep, long DS
  sleep and unplugging a GBA all resume. A GBA switched off and on got its program again, but the window stayed.
- Cause, in the original too: a freshly booted GBA is sent the base files, which clears lbl_8053ACE4; only fn_80303870,
  called when a stage starts, sets it again, and fn_8030A258 needs it. The original went to the title after about 8 s;
  waiting without limit made it a permanent wait.
- Fix (tools/wii_patch.py, gba_resend in tu_80301CD0): where the game queues the base files, also queue the stage's, the
  object set a boss swapped in (Helmaroc King, Vaati) and the two maps of the player's room. fn_8030A258 also waits for
  lbl_8053ACD4 == 0 (base files arrived), so play resumes with a working GBA screen.
- Known gap: switched off during a door transition, the map of the room being entered isn't sent again until next time.
- Built: game 528/528, JSystem 199/199 and 2/2. No test covers it; needs hardware. boot.dol 48b8999a staged in
  build/wii/ds_sd, not uploaded; program.bin unchanged. The build on the card is in build/wii/ds_sleep1.

## DATE: 2026-12-30 21:59:47 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: GBA power-cycle build uploaded (USA G4SE01 port)

- Uploaded and read back identical: sd:/apps/fsa/boot.dol (48b8999a). program.bin unchanged (a89e1b7d). Copy in
  build/wii/gba_power1. Network logger restarted, writing build/wii/logs/net_gba_power.log. Not run yet.

## DATE: 2026-12-30 22:13:50 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: up to four DSes at once (USA G4SE01 port)

- Hardware run of boot.dol 48b8999a (build/wii/logs/net_gba_power.log): a GBA switched off and on resumes after some
  seconds, and a house entered afterwards looks right. Switched off inside a house it also resumed, but its screen stayed
  black with the HUD for a few seconds: play resumed before the room's files had arrived.
- Fix (tools/wii_patch.py, gba_loading): the disconnect window now stays until every file queued for the GBA has gone.
- src/wii/ds_host.c: state per DS (by hardware address), replies told apart by the channel in the radio's frame, one link
  command for all linked DSes, downloads in between. Download packets were addressed to channel 1 only; now to the DS's own.
- src/wii/ds_gba.c: a pretend GBA per DS; lowest empty port, kept while away, given up only when no port is empty.
- DS program: takes its acknowledgement by its channel and ignores other DSes' downloads. It needs this boot.dol and the
  other way round.
- Tests (PC): tests/wii_ds/flow.c now runs the real sending loop against 1-4 simulated DSes, 0-80 % loss: 1+0, 1+3, 2+2 and 3+1
  downloading+playing all pass, button changes complete and in order. The station client's own download isn't simulated.
  ds_gba (one GBA, three DSes, a swap), events and ds_joy pass. The part of run.sh that needs a Download Station file wasn't run.
- Built: game 528/528, JSystem 199/199 and 2/2. Staged in build/wii/ds_sd, not uploaded: boot.dol 656153a2,
  program.bin fa5e3c40. The pair on the card is in build/wii/gba_power1.
- Low priority, noted in docs/DS_CLIENT_DESIGN.md: "PLEASE WAIT" and a progress bar on the GBA.

## DATE: 2026-12-30 22:15:43 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: several-DS build uploaded (USA G4SE01 port)

- Uploaded and read back identical: sd:/apps/fsa/boot.dol (656153a2), sd:/fsa/ds/program.bin (fa5e3c40). Copy in
  build/wii/ds_multi1. Network logger restarted, writing build/wii/logs/net_ds_multi.log. Not run yet.

## DATE: 2026-12-30 22:26:53 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: several-DS build fails on hardware; trace added (USA G4SE01 port)

- Hardware run of boot.dol 656153a2 / program.bin fa5e3c40 (build/wii/logs/net_ds_multi.log), first DS only: the station client
  arrived both times, then the DS stopped answering in "sending our program" at 23 % and 46 % and left about 3.4 s later.
  On the third try the Wii froze. The log ends without a "joined" for that try and without a HANG report. Causes not known.
- The single-DS build 8450b1c4 (net_ds_buttons.log) had one such stop too, 3.8 s before the DS left, so it need not come from
  the several-DS change. In the silence the wireless driver still hands over frames.
- Checked and not the cause as far as the logs go: the 32-bit clock's wrap every 70.7 s (the stops are about 67 s apart).
  The radio's time jumped at that wrap, a defect of its own: beacon_time() now uses the 64-bit clock.
- src/wii/ds_host.c: the last 0.4 s of frames both ways are kept while our program is sent, and logged once when the DS has
  not answered for 250 ms.
- PC tests pass: flow 1+0 (50 tries), 1+3, 2+2, 3+1 (10 each), ds_gba. Staged in build/wii/ds_sd, not uploaded.
- Left: the card's log of the frozen run, then a hardware run with the trace.

## DATE: 2026-12-30 22:29:25 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: trace build uploaded (USA G4SE01 port)

- The card's log of the frozen run (build/wii/logs/sd_multi_freeze_log.txt) ends like the network log: normal GBA lines, no third
  "joined", no HANG report. It says nothing about the freeze.
- The user's other DSes were asleep, one of them nearby during earlier good runs too: not the cause.
- Uploaded and read back identical: sd:/apps/fsa/boot.dol (44fde316). program.bin unchanged (fa5e3c40). Copy in
  build/wii/ds_trace1. Network logger restarted, writing build/wii/logs/net_ds_trace.log. Not run yet.

## DATE: 2026-12-30 22:37:35 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: second DS, the Wii froze again; a build that can show where (USA G4SE01 port)

- Hardware run of boot.dol 44fde316 / program.bin fa5e3c40 (net_ds_trace.log, sd_trace_freeze_log.txt): the first DS got our
  program and linked on the first try. The second, with the first linked, got the station client in 30 s; near the end of our
  program picture, sound and the second DS stopped together. The Wii still answered ping (that is IOS).
- Both logs end on the same line. Reports go to the network's buffer before the card, so a stuck card alone would have left more
  on the network. So every thread stopped: the processor, or one thread that never let go. Cause not known.
- Read and found sound: libogc's IPC queue, IOS heap, timers; the radio buffers share no cache line with other data; the GBA
  threads are made once and have stack to spare.
- src/wii/diag.c: reports only go to memory, a thread of its own writes the card (before, whichever thread reported could end up
  doing the write). HANG now lists every thread, and whether the card was busy. A timer interrupt shows the crash screen ("STUCK")
  when no thread ran for 8 s. A lock released by the wrong thread is reported ("LOCK") instead of stopping the processor.
- Built and linked; the copy to the card checked on the PC (wrap, overflow). Staged in build/wii/ds_sd, not uploaded, not run.

## DATE: 2026-12-30 22:38:38 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: freeze-finding build uploaded (USA G4SE01 port)

- Uploaded and read back identical: sd:/apps/fsa/boot.dol (7e2dd4de). program.bin unchanged (fa5e3c40). Copy, with fsa.elf for
  looking up addresses, in build/wii/ds_stuck1. Network logger restarted, writing build/wii/logs/net_ds_stuck.log. Not run yet.

## DATE: 2026-12-30 22:44:45 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: third freeze with the second DS; contact with IOS suspected (USA G4SE01 port)

- Hardware run of boot.dol 7e2dd4de / program.bin fa5e3c40 (net_ds_stuck.log): the first DS linked; at about 15 % of the second's
  program the Wii froze, picture and sound. No maroon screen, no HANG or LOCK line. Looked at while frozen: ping answered, port
  4405 accepted a connection (both are IOS) but nothing was sent.
- Correction to the entry before: everything stopping at once does not mean the processor stopped. Card, network, sound and Wii
  remote all go through IOS; if its answers stop, no log line can get out either. That fits all the freezes.
- Suspect, not proven: libogc's IPC handler looks for an answer, then for an acknowledgement, and clears the interrupt with
  the second. An answer arriving in between would lose its interrupt (if the hardware doesn't raise it again), and IOS then waits for ever.
  The DS link makes hundreds of these calls a second.
- src/wii/diag.c: ten times a second, from the timer, such a lost answer is looked for, counted ("IPC: ... lost") and handled. The
  crash screen now also comes when the card hasn't answered for 8 s, when an interrupt never ends and when a thread waits with a
  lock it doesn't hold, with the IPC registers and every thread's place.
- Built and linked; nothing of this can be tested on the PC. Staged in build/wii/ds_sd, copy in build/wii/ds_ios1. Not uploaded.

## DATE: 2026-12-30 22:45:39 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: IOS-check build uploaded (USA G4SE01 port)

- Uploaded and read back identical: sd:/apps/fsa/boot.dol (33160a18). program.bin unchanged (fa5e3c40). Network logger
  restarted, writing build/wii/logs/net_ds_ios.log. Not run yet.

## DATE: 2026-12-30 22:51:28 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: fourth freeze; numbers on the picture (USA G4SE01 port)

- Hardware run of boot.dol 33160a18 / program.bin fa5e3c40 (net_ds_ios.log): the first DS linked, the Wii froze at 56.56 % of
  the second's program. No maroon screen in the time the user waited, no "IPC: ... lost" line, no HANG or LOCK. While frozen: ping and port 4405 (IOS)
  answered, the game sent nothing. So the lost-answer idea has no evidence. Either the processor stopped so that not even its timer
  runs, or the crash screen fails in that state; the run can't tell which.
- src/wii/diag.c, with sd:/fsa/netlog: three lines of numbers at the top left of the shown picture. Last interrupt's place (pc, lr)
  and whether it is still being handled; the thread, interrupt count, cause; the last thread switched to and where it goes on.
  The picture outlives the processor. 30 s after the start the log lists all threads, to look the numbers up.
- Built and linked, digits checked on the PC. Staged in build/wii/ds_sd, copy in build/wii/ds_numbers1. Not uploaded.

## DATE: 2026-12-30 22:52:22 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: build with numbers on the picture uploaded (USA G4SE01 port)

- Uploaded and read back identical: sd:/apps/fsa/boot.dol (ec781fa4). program.bin unchanged (fa5e3c40). Network logger
  restarted, writing build/wii/logs/net_ds_numbers.log. Not run yet.

## DATE: 2026-12-30 23:00:08 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: the title screen freeze found: a cancelled thread started again (USA G4SE01 port)

- Hardware run of boot.dol ec781fa4 (net_ds_numbers.log): froze again; the numbers on the picture were 803EDD68 803EDD68 0 /
  901BD0C0 000D93C0 00004000 / 901BD0C0. The log's thread list says 901bd0c0 is the title movie's reading thread; the last interrupt
  was IOS's and had been handled.
- All six frozen runs (net_ds_game, _multi, _trace, _stuck, _ios, _numbers) end on the 131st GBA line after "particle.jpc load",
  a bit over two minutes. So it goes by the time on the title screen, not by the DS; runs that left the title went on. The queue change of
  21:09 and the IOS idea were not the cause.
- Cause: OSCancelThread (src/wii/os_shim.c) only suspended the thread and left it in libogc's lists; OSCreateThread then cleared
  and entered the same record again. That closes the list into a ring, which the kernel follows with interrupts off. The movie's
  threads are cancelled and made again on the title screen.
- Fix: forget() takes a cancelled thread, or one whose record is used again, off the wait, thread and sleep lists. On the PC with
  libogc's list code: before, the thread list is a ring and the idle thread lost; after, both right. Still unlike the OS: locks it
  holds are not released.
- src/wii/diag.c: the numbers and the IOS step are out again; the thread list on a hang and the new crash screens stay.
- After the freeze the user saw the first DS go round: scanning, linked, off after some seconds. IOS still runs the radio.
- Built: 528/528, 199/199, 2/2. Staged in build/wii/ds_sd, copy in build/wii/ds_fix1. Not uploaded, not run on hardware.
- Left: the DS that stopped at 23 % and 46 % while the Wii kept running is a separate, open fault.

## DATE: 2026-12-30 23:01:10 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: title freeze fix uploaded (USA G4SE01 port)

- Uploaded and read back identical: sd:/apps/fsa/boot.dol (d579dd3c). program.bin unchanged (fa5e3c40). Network logger
  restarted, writing build/wii/logs/net_ds_fix.log. Not run yet.

## DATE: 2026-12-30 23:03:26 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: looked for more bugs like the title freeze (read only, USA G4SE01 port)

- Read the game's and JSystem's callers of the thread, queue and alarm functions in src/wii/os_shim.c. No second place found where something
  is started again while still on one of libogc's lists: the alarms at the three call sites have fired or are cancelled first, the
  GBA threads are made once, JKRThread and the movie's threads go through the fixed OSCancelThread.
- Left as risks: a cancelled thread keeps the locks it holds; libogc 3.2.1 doesn't save the GQRs when a thread blocks by
  itself, but loads old ones when it goes on (would give wrong numbers or graphics; not seen, not checked further).

## DATE: 2026-12-30 23:05:32 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: title freeze fix works on hardware; garbage beside the title movie (USA G4SE01 port)

- Hardware run of boot.dol d579dd3c: the user waited on the title screen and the movie then played, past where the six earlier runs froze.
  net_ds_fix.log has no lines for it, as nothing was connected (the GBA and DS lines are the only regular ones).
- Minor, open: garbage on the left side of the screen while that movie plays. Not the garbage of 2026-12-29, which was the link
  test program's console. The movie is as wide as the picture (608), so it isn't an uncovered border by the code. Cause not
  known; asked the user how wide it is, whether it moves, and whether the intro movie has it.

## DATE: 2026-12-30 23:06:49 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: sawtooth at the left edge of the title movie (USA G4SE01 port)

- The user: a changing sawtooth pattern on the left edge. Cause found by reading, not yet seen gone on hardware: the THP decoder
  builds each strip in the locked cache and copies it out by DMA; LCQueueWait must hold it until the queue is short enough.
  libogc 3.2.1's takes HID2 >> 4, the SDK's (OSCache.c) HID2 >> 24, where the queue length is. So it never waited, and the next
  strip overwrote the start of one still being copied.
- Fix: __wrap_LCQueueWait in src/wii/sdk_shim.c, wrapped in tools/wii_link.sh. Built; all calls go to it.
- Staged in build/wii/ds_sd, copy in build/wii/ds_fix2. Not uploaded.

## DATE: 2026-12-30 23:16:03 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: DS buttons stuck after six changes; movie lag while a DS downloads (USA G4SE01 port)

- The user linked 3 DSes. Each delivered exactly 6 button changes and then none (build/wii/logs/net_ds_fix.log): the most a DS
  sends before the Wii's acknowledgement, so it never accepted one. Not the link test's made-up presses: they are off here.
- The DS (tests/ds_wireless/ds/arm7/source/main.c, fsaMpCmd) took the acknowledgement only if the command's first two bytes and
  whole length were as expected. Which of these failed on hardware is not known. It now needs only 'B' and its own byte.
  The Wii's length byte is now 12 halfwords (was 5, right for the older, shorter command). The unused #ifdef PLAY is gone.
- Tests: the DS's own fsaMpCmd, cut out of the source and compiled on the PC, takes 200 of 200 changes, also with a changed first
  byte or a shortened command, and ignores another DS's download of our program. With the old check failing: 6 of 200.
  flow 1+0, 1+3, 2+2, 3+1, ds_gba and wii_dvd pass. Not yet confirmed on hardware.
- Movie lag during a download: cause open. Added a log line "dvd: reads, KB, average, longest" (src/wii/dvd_thread.c, at most
  every 5 s) to tell whether the movie's reads slow down while the radio sends.
- Staged in build/wii/ds_sd, copy in build/wii/ds_ack1: boot.dol 009c31e3, program.bin c1688b13 (sha1; use both together).
  Includes the sawtooth fix. Not uploaded.

## DATE: 2026-12-30 23:19:10 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: DS button fix uploaded (USA G4SE01 port)

- boot.dol 009c31e3 and program.bin c1688b13 are on the Wii's card, read back and identical. Logger restarted: build/wii/logs/net_ds_ack.log.
- To test: sawtooth gone; 1 GBA + 3 DSes, many presses each; "dvd:" log lines while a DS downloads with the movie running.

## DATE: 2026-12-30 23:31:41 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: DS fixes confirmed on hardware; movie lag measured; how the DS could draw the GBA screen (USA G4SE01 port)

- User, on hardware with boot.dol 009c31e3 and program.bin c1688b13: sawtooth gone, no trouble with DS buttons, a GBA switched off
  and on inside a house waited until the graphics were loaded. The movie still lagged during wireless use.
- Movie lag (build/wii/logs/net_ds_ack.log, "dvd:"): a read takes about 4 ms on average without DS traffic, 14 ms with one DS
  linked, 48-107 ms (longest 783 ms) while a second downloads our program. Likely: 4 link copies a frame plus the download, about
  2.3 ms each, take nearly all of IOS's time. Not fixed: the user put it aside. Ideas: fewer link copies during a download;
  fewer SD requests a read (libogc's wiisd.c splits reads into buffers not 32-byte aligned into 4 KB pieces; not checked whether
  ours are).
- DS screen and sound: checked whether the GBA program itself (client_main, 44,440 bytes, unpacked from the client_thread.bin the
  game sends) could run on the DS's ARM9. By disassembly and literal scan, nothing run yet: 4 BIOS calls (RegisterRamReset, CpuSet,
  CpuFastSet, LZ77UnCompVram), no timers, no direct sound, about 40 I/O registers, one interrupt handler. Needs moving: its
  0x03000000 work RAM, sprite tiles (0x06010000 is 0x06400000 on the DS), I/O through a copy in RAM, JOY registers fed from the
  radio, the four sound channels played by the ARM7. The program would come from the game at run time, so none of it is in git or in
  the DS program. Open: this or the C rewrite in DS_CLIENT_DESIGN.md. Asked the user.

## DATE: 2026-12-30 23:49:26 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: the GBA program runs on the DS: first build (USA G4SE01 port)

- User chose to run the GBA program on the DS and to skip melonDS. Design and formats: docs/DS_CLIENT_DESIGN.md, "The GBA program on
  the DS". New: ds/arm7, ds/arm9, ds/common; src/wii/ds_host.c (stream), src/wii/ds_gba.c (passes on resets, words, reads and the
  boot; file and message acknowledgements now come from the DS). Removed the old stub ds/source/main.c.
- Checked on the PC: the real patcher on the real program (unpacks identical to client_main.bin, patched calls disassemble as
  meant); stream in order and complete with 0-80 % of commands lost and 0-3 DSes downloading (flow 1+0, 1+3, 2+2, 3+1); ds_gba
  against a stand-in DS that replays the stream: boot, resume, restart, link cut in the middle of the program. ds_gba's test found a
  one-byte overflow (26 words and a read), fixed. Compile check 528/528, 199/199, 2/2.
- Not checked: anything that runs on the DS itself (picture, sound, timing), and the radio with the bigger commands.
- Staged in build/wii/ds_sd, copy in build/wii/ds_screen1: boot.dol 7602008e, program.bin 3c0ac184 (sha1; use both together, neither
  works with the older other). Back: build/wii/ds_ack1. Not uploaded.

## DATE: 2026-12-30 23:50:50 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: first build with the GBA screen on the DS uploaded (USA G4SE01 port)

- boot.dol 7602008e and program.bin 3c0ac184 are on the Wii's card, read back and identical. Log: build/wii/logs/net_ds_screen1.log.
- To test with one DS: picture, sound, buttons, a house. Previous working pair: build/wii/ds_ack1.

## DATE: 2026-12-30 23:54:46 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: GBA screen on a real DS confirmed (USA G4SE01 port)

- User, on hardware with boot.dol 7602008e and program.bin 3c0ac184: "seems to be working just fine on the DS with one GBA". Next: 3 DSes.

## DATE: 2026-12-30 23:58:27 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: P2 on a DS can't talk to the old man in a house (USA G4SE01 port): open

- User report: 1 GBA (P1) + 1 DS (P2), all Links in the house; pressing A as P2 at the old man does nothing.
- Log (net_ds_screen1.log): the DS's button changes arrive; the message window's "====>" line only ever names window 0 (P1), also in
  the house. The lines don't say which button was pressed.
- Read, not proven: act_old_man.cpp opens for the first player whose target he is, set by a fresh A press facing him (fn_8024CD20,
  fn_8024CA20, fn_80245DB0). It then needs that player's window closed, their GBA file queue empty (fn_80303750), and all players
  free (fn_8037EC98). A file the DS never confirmed would block it for P2 only. Asked the user for checks that separate these.

## DATE: 2026-12-31 00:02:31 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: logging why P2 on a DS can't talk (USA G4SE01 port)

- User: P1 (GBA) can talk to the old man; P2's A works otherwise ("no item" icon); P2 can't read a sign outside either; leaving and
  entering the house didn't help. So something is stuck for P2 only. Not found by reading.
- src/wii/ds_gba.c, talk_log (temporary, reads only): at each press of A by a DS's player, the text window's state, the GBA file queue,
  the message flags and the player's talk fields. ds_gba test passes, links. Staged, copy in build/wii/ds_talklog. program.bin unchanged.

## DATE: 2026-12-31 00:05:53 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: P2 can't talk after the owl: traced to the game's own logic (USA G4SE01), not yet confirmed

- User: P2 picked up an item and its text box showed; thinks P2 got stuck at the start of the stage, talking to the owl.
- Log: P2's text box opened, turned pages and closed; text, acknowledgements and file queue work. So the DS side is not what blocks it.
- By reading: the owl (act_kaepora_gaebora.cpp, state 8) opens his speech with flags 0x4002. His texts (e.g. 316, 317, 320) begin with code
  0x1F, so syncOtherPlayers puts every other player in the conversation (fn_8024C4C4: field_0xd44 = the owl, field_0xd4c = field_0xd4d = 1).
  Flag 2 gives the window option 0x80, for which fn_80384C58 closes with a = false, and fn_803895EC then resets the windows but doesn't let
  the players go. With field_0xd4d set, fn_8024CA20 never clears the target, so fn_8024CD20 ignores everyone else.
- fn_80384C58, fn_8024C4C4, fn_8024C460, fn_8024CA20, fn_8024CD20 match the original 100 %; fn_803895EC (99.30 %) was compared with the
  original's assembly by eye: same logic, also in the port's compiled code. So the original should do the same with GBAs.
- talk_watch (each change of P2's talk state) is in src/wii/ds_gba.c, not in a linked build: the build was interrupted.

## DATE: 2026-12-31 00:07:08 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: P2 can't talk, the owl's code checked against the original

- The owl's update function (USA G4SE01, act_kaepora_gaebora.cpp, 98.91 %, noted "behaviour drift") was compared with the original's assembly for states 8 and 9, which open and close his speech: same calls, same flags (0x4002), and neither releases the other players.
- So P2 staying marked as talking to the owl appears to be original behaviour. From reading only; not confirmed on hardware.
- Left: confirm with the talk_watch log, and decide whether to release the other players when the speech ends (a deliberate difference from the original).

## DATE: 2026-12-31 00:08:37 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: to do next session

- User's request: read their GameCube save directly from the memory card. Not started.

## DATE: 2026-12-31 00:09:26 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: committed the DS work

- The matching build (USA G4SE01) still ends in SHA-1 OK with the two SDK files changed for the Wii (GBA.c, GBAKey.c).
- Committed with the temporary P2 talk logging (talk_log, talk_watch in src/wii/ds_gba.c) still in; remove it once the owl question is settled.

## DATE: 2026-12-31 16:41:12 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: stage skip turned off on the Wii

- Renamed sd:/fsa/skip to skip.off over FTP, for the new-game test of P2 and the owl. Rename it back to start in stage 0-0 again.

## DATE: 2026-12-31 16:53:38 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: disk space

- Deleted from build/ (user approved, all can be remade): lockstep/*.iso, wii/dump*, wii/disc/XFSE01.wbfs, wii/warn, wii/warn2.
- For another lockstep run, convert the user's USA G4SE01 .rvz to build/lockstep/fsa.iso with dolphin-tool, then `tools/lockstep_disc.py patch`.
- Next release, asked for and not started: start menu (widescreen; 480i/480p with X or Minus), save import from the memory card in slot A when the SD card has none.

## DATE: 2026-12-31 17:10:23 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: start menu, widescreen, memory card import, owl fix (USA G4SE01 port)

- `src/wii/menu.c` (new): before the game, 4:3 or 16:9 (D-pad) and 480i or 480p (X, or - on the Wii Remote; needs a component
  cable), A starts. Kept in sd:/fsa/video.txt; the first time it starts from the Wii's own settings.
- `src/wii/card_import.c` (new): with no sd:/fsa/saves/01-G4SE-gc4sword.gci, copies the save from a memory card in slot A.
  The card is only read (twice, compared). Written under another name first, then renamed.
- Widescreen (`tools/wii_patch.py`): the world camera draws a third wider, inside the level's limits (also while the screen scrolls
  between areas); HUD marks that follow the world and effects that use the picture behind them use the same view; movies are drawn 4:3.
  The game's own matrices are unchanged, so its on-screen checks stay 4:3. HUD, menus and texts are stretched.
- Owl fix (deliberate difference, user's decision): when Kaepora Gaebora's opening speech ends, all players still marked as talking
  to him are released. The user saw the bug in a new game on the Wii (P2 on a DS). act_navi.cpp opens its text with the same flags
  (0x4002) and others with flag 2; not changed.
- `talk_log` removed; `talk_watch` stays until the fix is confirmed.
- Tested in Dolphin: menu in both video modes, import byte-identical and the card image unchanged, a new game to Lake Hylia with the owl's
  speech in 16:9 and 4:3. PC tests pass (wii_card, wii_power, wii_ds without a real client ROM). Matching build: SHA-1 OK.
- Not tested: a real memory card, the owl fix with two players, any of it on the Wii.
- Staged: build/wii/release1 (boot.dol bbb13bad; program.bin 3c0ac184 as on the card). Not uploaded.

## DATE: 2026-12-31 17:13:01 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: release1 uploaded

- sd:/apps/fsa/boot.dol replaced with build/wii/release1/boot.dol (bbb13bad), read back over FTP. program.bin unchanged.
- The save on the SD card was left alone (user's request), so the memory card import won't run. Previous build: build/wii/ds_screen1.
- Network logger restarted, writing build/wii/logs/net_release1.log. Not run yet.

## DATE: 2026-12-31 17:26:15 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631
### Walkthrough: P2 stuck after the owl, the real cause (USA G4SE01)
- Correction: the earlier entry calling this a bug of the original game is wrong. The user doubted it, rightly.
- Ran the original (USA disc, unmodified code) in Dolphin with two emulated GBAs, stage number held at 0-0 in memory while
  the game started. Only P1 advances the owl's text; P2 is let go in the same instant as P1.
- Cause: `fn_803895EC` (message_manager_8037DF68.cpp) had its last two arguments swapped: the original lets the
  waiting players out of the conversation on the 4th and gives back their controls on the 3rd. It differed from the
  original only in registers, so the report showed 99.30 % (now 99.28 %; one register copy still differs).
- Fixed the source; removed the owl patch from tools/wii_patch.py and the talk logging from src/wii/ds_gba.c.
- Same test on the port (Dolphin, two GBAs, 0-0): P2 let go with P1, no bubble left. Matching build SHA-1 OK.
- build/wii/release2/boot.dol: not uploaded, not tried on the Wii or with DSes.

## DATE: 2026-12-31 17:27:38 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631
### Walkthrough: release2 uploaded (USA G4SE01 port)
- sd:/apps/fsa/boot.dol = build/wii/release2/boot.dol (sha1 fcb5cebf), read back identical. Not run on the Wii yet.

## DATE: 2026-12-31 17:28:51 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631
### Walkthrough: level skip back on (Wii)
- sd:/fsa/skip.off renamed to sd:/fsa/skip at the user's request. Next: the memory card import on the Wii; the SD save
  sd:/fsa/saves/01-G4SE-gc4sword.gci is still in place, so the import does not run until it is renamed.

## DATE: 2026-12-31 17:34:23 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631
### Walkthrough: owl fix confirmed on the Wii; ready for the memory card import (USA G4SE01 port, release2)
- User, on the Wii with DSes: P2 no longer stays in the owl's conversation.
- SD save backed up to build/wii/save_backup/ (ignored by git), then renamed on the Wii to
  sd:/fsa/saves/01-G4SE-gc4sword.gci.old so the import from slot A runs at the next launch. Result pending.

## DATE: 2026-12-31 17:39:09 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631
### Walkthrough: memory card import works; green Link on every DS (USA G4SE01 port)
- On the Wii: the save was imported from the real memory card in slot A (log: "card import: copied (0)"). sd:/fsa/skip
  renamed to skip.off again at the user's request.
- "Look at the TV" picture green on every DS: the GBA program tints it by its player number (palette row number + 6),
  read from byte 0xC5 of its header. GBAJoyBoot writes the port there while sending; __wrap_GBAJoyBoot
  (src/wii/ds_gba.c) didn't, so all were player 1. Now it does. Nothing else in the program uses that number.
- tests/wii_ds/gba.c checks the byte for each DS: PASS. build/wii/release3/boot.dol (sha1 e67f78b9): not uploaded, not run.

## DATE: 2026-12-31 17:57:26 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631
### Walkthrough: HUD in proportion in 16:9 (USA G4SE01 port)
- During play, 2D is drawn at 3/4 width around an anchor: corner panels their side, boxes the middle, what follows a
  player that player, the pop-up GBA screen its frame. src/wii/hud.inc, patched in by tools/wii_patch.py. Full-screen
  fades are left alone. The front-end menus (title, file select, map, results) are still stretched.
- Seen in Dolphin, 16:9, one GameCube pad, stage 0-0: message box, corner HUD on both sides, formation picker, Status page,
  "Gather the four" box, pop-up GBA screen, hearts and marker over a player, game over with its smoke. All in proportion.
- That was the build before the last small change (the pop-up's picture uses its frame's middle; no calls in 4:3).
- Testing stopped at the user's request. Not checked: that last change, Shadow Battle, minigames, place name, floating
  numbers, 4:3, the Wii.
- build/wii/release4/boot.dol (sha1 1fccc731), with the green Link fix: not uploaded, not run.

## DATE: 2026-12-31 17:58:17 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631
### Walkthrough: release4 uploaded (USA G4SE01 port)
- sd:/apps/fsa/boot.dol = build/wii/release4/boot.dol (sha1 1fccc731), read back identical. Not run on the Wii yet.
- Network logger restarted, writing build/wii/logs/net_release4.log.

## DATE: 2026-12-31 21:56:06 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631
### Walkthrough: dungeon staircases led nowhere (USA G4SE01 port)
- Reported from a 3-DS session: at the Desert Temple the Links went down the stairs, came back up and were stuck.
- Cause: in SpiralStaircase_804A7A68::update() (act_spiral_staircase_8028DD78.cpp), commit 22653a646 (braces for GCC) closed
  one after the code that asks for the room change, so that code was unreachable. Ours, not the original game's. It hit
  every staircase of this type, whatever the controllers. The brace is moved; honest match 96.38 -> 98.45 %.
- That commit's other 17 files: same edit read through, braces in the right place.
- Dolphin, one GameCube pad, stage 5 level 1: reproduced before the fix; after it the four Links enter the temple and
  come back out. Matching build: SHA-1 OK.
- build/wii/release5/boot.dol (sha1 b2e47ece): not uploaded, not run on the Wii.
- Left: player_80256C74, act_gambling_shop, tu_803944C8, act_somaria_block and act_buzz_blob each have a function below the
  match noted in its comment; not looked into.
- Network logger stopped at the user's request.

## DATE: 2026-12-31 22:18:12 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631
### Walkthrough: logging for the DS lag (USA G4SE01 port)
- No change to what is sent or when. Wii side only; program.bin is unchanged.
- src/wii/ds_host.c, every 5 s per DS, "dsN age": updates by how long from the game's write to the DS's reply that it has
  them (under 2, 5, 10, 20 frames, more; oldest in ms). It includes the reply's way back.
- src/wii/ds_gba.c, every 300 updates, "dsN records": bytes of live updates, and how many words and bytes differ from the
  one before (what sending only changes could save). "dsN file": per upload its address, bytes, time and tries.
- Read: age high with files = uploads; age high without = the radio; few changed words = worth sending only changes.
- PC tests: ds_gba PASS, flow 1+3 PASS; the lines were checked with an added upload, a retry and 300 updates.
- build/wii/release6/boot.dol (sha1 d7aed906): release5 plus this logging. Not uploaded, not run.

## DATE: 2027-01-01 10:31:38 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631
### Walkthrough: release6 uploaded; notes on the link protocol and eight players (USA G4SE01 port)
- sd:/apps/fsa/boot.dol = build/wii/release6/boot.dol (sha1 d7aed906), read back identical. Not run on the Wii yet.
- Network logger restarted, writing build/wii/logs/net_release6.log.
- New docs/DS_LINK_PROTOCOL_IDEAS.md and docs/EIGHT_PLAYERS.md: ideas to come back to, nothing built.

## DATE: 2027-01-01 10:36:03 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631
### Walkthrough: to do later: the rest of the widescreen conversion (USA G4SE01 port)
- The user wants the other 2D that is still stretched in 16:9 done too. Known: title, file select, map, results.
- Check first, never looked at in 16:9: Shadow Battle, minigames, place names, floating numbers.

## DATE: 2027-01-01 10:46:42 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631
### Walkthrough: to do later: connection time on the DS (USA G4SE01 port)
- The DS should show how long it has been connected to the Wii. Needs a new program.bin. Open: whether it restarts after a
  reconnect or sleep.

## DATE: 2027-01-01 10:51:17 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631
### Walkthrough: first lag figures from release6, two DSes in a house (USA G4SE01 port)
- release6 runs on the Wii. The user sees frequent stutter; the log shows late updates without any file being sent, and
  that little changes between updates. Figures and conclusion: docs/DS_LINK_PROTOCOL_IDEAS.md, "Measure first".
- Closing a DS's lid does disconnect it (onPower, ds/arm7/source/main.c); it rejoins on waking.
- Nothing built. Next, if the user agrees: send only what changed.

## DATE: 2027-01-01 10:53:07 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631
### Walkthrough: Desert Temple fixed on the Wii; timer decided (USA G4SE01 port)
- On the Wii (user, release6): the Desert Temple entrance works.
- The DS's connection time restarts whenever it reconnects, also on waking from sleep (user). Not built.

## DATE: 2027-01-01 10:58:42 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631
### Walkthrough: only changes go to the DSes; connection time on the DS (USA G4SE01 port)
- src/wii/ds_gba.c sends each update as what differs from the one before (docs/DS_CLIENT_DESIGN.md). The DS rebuilds it
  before the GBA program sees it. From release6's log of about 72,000 updates: about 100 bytes each now, about 15 as changes.
- The DS's bottom screen shows "connected h:mm:ss", from 0 at every join, also after sleep.
- PC tests: ds_gba with 4,000 updates of all four sizes through the DS's own takeWords, PASS; flow 1+3, 2+2, 3+1 PASS.
- Log: "dsN records" now says the bytes before and as sent. boot.dol and program.bin go together.
- Not run on a DS or the Wii.
- build/wii/release7: boot.dol fdb867d1, program.bin 1e992477. Not uploaded.

## DATE: 2027-01-01 11:01:48 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631
### Walkthrough: release7 uploaded (USA G4SE01 port)
- sd:/apps/fsa/boot.dol (fdb867d1) and sd:/fsa/ds/program.bin (1e992477) from build/wii/release7, read back identical. Not run yet.
- Network logger restarted, writing build/wii/logs/net_release7.log.

## DATE: 2027-01-01 11:06:47 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631
### Walkthrough: release7 on the Wii with two DSes (USA G4SE01 port)
- In the same house as with release6: a little better, not smooth yet (user). Figures in docs/DS_LINK_PROTOCOL_IDEAS.md.
- More work on the lag is put off at the user's wish. Next: the old man's house in 0-0.

## DATE: 2027-01-01 11:11:37 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631
### Walkthrough: old man in 0-0 works for both players with release7 (USA G4SE01 port)
- P1 and P2, on DSes, both talk to him and the text is right (user).
- Idea noted in docs/DS_LINK_PROTOCOL_IDEAS.md: send a level's GBA files to the DS when it starts. Not built.

## DATE: 2027-01-01 11:16:16 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631
### Walkthrough: sleep and the connection time work (USA G4SE01 port)
- On hardware, release7 (user): the time restarts after sleep. DSi note added to docs/DS_LINK_PROTOCOL_IDEAS.md.

## DATE: 2027-01-01 11:19:18 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631
### Walkthrough: two faults closed; commit and push (USA G4SE01 port)
- Closed by the user: the crash on quitting and starting again, and downloads to a DS that stop partway. The second still happens
  at times; the user puts it down to the DS's signal. In the game the DSes stay connected.
- Committed and pushed to the fork's wii-port: everything since 5efc81b6a.

## DATE: 2027-01-01 11:20:41 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631
### Walkthrough: how big a 256x192 picture on the DS would be (USA G4SE01 port)
- Looked at only; notes at the end of docs/DS_CLIENT_DESIGN.md. Medium to large, and small rooms would still have a border.

## DATE: 2027-01-01 11:23:22 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631
### Walkthrough: the functions thought to match less than before: no fault (USA G4SE01)
- Six functions in player_80256C74, act_gambling_shop, tu_803944C8 (do_tag of MessageSequenceProcessor), act_somaria_block and
  act_buzz_blob. Nothing had dropped: the scan had taken an older or another function's note. Today's figures equal the newest notes.
- Compared with the original instruction by instruction: registers, stack places and order differ, and two == tests are
  signed here and unsigned there. Same behaviour. Two jumps in do_tag land 4 bytes apart, before or after copying the same value.
- Nothing changed in the source. So the staircase was the only one of the 963 noted functions below its figure.
- Not looked at: 143 functions whose notes say "behaviour drift", a label from the earlier matching work.

## DATE: 2027-01-01 11:45:00 | SESSION: 2e14c565-3531-4fdd-a252-dcf28c61f631

### Walkthrough: the 143 functions noted "behaviour drift" (USA G4SE01)

- Wrote a checker (scratchpad, not in the repo) that follows the original object and ours along every path and compares calls
  with their arguments, stores and branches. It flags both known old bugs (staircases, owl) in the old objects. Ran it on
  all 939 inexact game functions: 847 are the same; the other 92 were read by hand and are the same too (registers, stack places).
- Also compared the constant data of every game unit with the original's split.
- Real differences found and fixed, 23 in all; only 4 in functions noted "drift", most in ones noted "clean" or "near":
  - Enemies and bosses: Hinox (throw state), Chief Soldier (moves and hurts while flashing), Gohma (map box, emitter stop),
    Ganon (first message waits 150 frames, and is retried), Keese swarm (moves and hurts in every state), Force Like
    (releases the player only on a hit), Wallmaster (animation end marks).
  - Stage things: clouds on rails, warps (actors with field_0xc4 set stay), Hammer Bulge, giant generator effect (sound),
    all-enemies-defeated, shooting gallery target, special conversation NPC, the curve UnknownFSOB draws.
  - Text: the centring flag at a newline, in do_character and fn_8039ACD0.
  - Data: the sword level check's next-level table was one word off from the fourth stage on; the ending's picture table was one
    entry off; one offset of the bomb cursor was -20 for -19; end marks of the cloud animation.
- Known and left: the tennis shop (case 11) deletes mEmitters[0]; the original uses a leftover register as the index, a bug of its own.
- All notes "behaviour drift" now say "behaviour clean".
- Result: every fixed function matches better, main.dol SHA-1 OK.
- Wii build with all of this: build/wii/release8 (boot.dol cfee169f; program.bin same as release7). Not uploaded, not run.
