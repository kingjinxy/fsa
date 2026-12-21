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
- Left: Wi-Fi spike, especially whether retail DS units accept an unsigned multiboot image.

### Walkthrough: GitHub research on wireless multiboot

- Shallow-cloned libogc, dswifi (devkitPro and blocksds mirror), melonDS and a Download Play sniffer into the scratchpad. Findings added to `docs/WII_PORT_PLAN.md`.
- libogc has `wd.c` with IOS wd ioctls; hosting needs raw `IOS_Ioctlv`. The signature check question is unanswered by these sources.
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
