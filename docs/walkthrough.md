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
