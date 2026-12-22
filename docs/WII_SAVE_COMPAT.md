# Save compatibility between GameCube and Wii (low priority)

Build: USA `G4SE01`. Read from the decomp (`src/game/save_screen_803D2C34.cpp`, `file_select_803BC6F0.cpp`, `include/game/save_data_803B8C74.h`). Nothing here is tested.

## What the save holds that depends on the console clock

Each save file starts with an `s64` (`field_0x0`, offset 0x00): the `OSGetTime()` tick count when the file was last chosen, loaded or saved. Zero means an empty file. It is covered by the file's checksum (bytes 0x00-0xBF, `isSaveChecksumValid_803BADAC`, written by `writeSaveChecksum_803BACF8`).

The file-select screen turns it into the date and time with `OSTicksToCalendarTime` (`MM.DD.YYYY hh:mm:ss`). That conversion divides by `OS_TIMER_CLOCK`: 40.5 MHz on a GameCube, 60.75 MHz on a Wii. So the same stamp shows a different date on each.

Confirmed by the user: the wrong value seen between a real GameCube and Nintendont is this timestamp. I found no other tick count stored in the save. (The hours and minutes in some messages come from a message-manager counter with no clock call.)

## Telling where a stamp came from

The save has no platform marker. The value alone is not enough:
- A Wii stamp read as GameCube ticks lands in the **future** (about 1.5 times the years since 2000), so a stamp whose GameCube reading is later than the Wii's own clock is certainly a Wii stamp.
- A GameCube stamp read as Wii ticks lands at two thirds of the way from 2000 to the real date. That is a plausible date, so it can't be detected from the value.

## Plan (steps 1 and 3 are in the port plan; step 2 needs no work)

1. **Store GameCube ticks in the save on both consoles.** The shim keeps the file in the memory-card layout, so convert only at the boundary: when loading, multiply the stamp by 3/2 into Wii ticks; when writing, multiply by 2/3 back. Then a save written on a Wii is a valid GameCube save and an old GameCube save shows the right date, with no marker needed. Recompute the checksum after changing the stamp.
2. **Nintendont (settled by the user): it adjusts the timer**, so its saves already hold GameCube ticks and need no conversion. The detection test below stays only as a check on import (a stamp whose GameCube reading is in the future is not valid; warn instead of guessing).
3. **Import from a real card and write back.** Reading a GameCube memory card in the Wii's own slots goes through libogc's `CARD_*` calls, which have a Wii branch (`HW_RVL`); no card slots exist on the Wii mini or Wii U. Import copies the file to SD or USB with the stamp converted by step 1's rule; "write back to card" does the reverse, using the card's file name, banner and icon as the game writes them (`fn_803BBF08`). **Unverified on hardware; needs a real card.**

## Open

- The 16-byte-aligned card-file layout must stay byte-identical to what the game writes now.

## The CARD-to-file shim (2026-12-21)

`src/wii/card_shim.c`, `include/wii/card_shim.h`. The game uses one card (channel 0) and one file,
`gc4sword` (0x6000 bytes: banner and icon header, then two save copies at 0x2000 and 0x4000), through
16 synchronous calls: `CARDInit`, `Probe`, `ProbeEx`, `Mount`, `Unmount`, `Check`, `Format`, `FreeBlocks`,
`Open`, `Create`, `Close`, `Read`, `Write`, `GetStatus`, `SetStatus`, `GetSerialNo`. All are defined; the
shim keeps the Dolphin names and results the game's state machine switches on.

- **File format:** a standard `.gci`, `<dir>/01-G4SE-gc4sword.gci`: the 0x40-byte directory entry as the
  card stores it (big endian), then the data blocks. The name is Dolphin's GCI-folder scheme, so the file
  moves to or from an emulator, a real card (with a GCI tool) or the import/write-back of step 3.
  `CARDGetStatus`/`SetStatus` read and write that entry; the banner/icon offsets are the SDK's own
  algorithm (`CARDStat.c`).
- **Directory:** `OSCardSetDirectory(dir)` (default `sd:/fsa/saves`; the port picks SD or USB).
  `CARDInit`/`Mount` create it and decide "card present"; `CARDProbe` returns that, not a per-call
  poll (a removed SD card shows up as `CARD_RESULT_IOERROR` on the next write, which the game's state
  machine maps to its IO error state).
- **Writes are durable and bracketed by the save window:** open, seek, write, flush, `fsync`, close, per
  call, so a power-off can't land between the game's two copies unless the window cap runs out.
- **Virtual card:** 16 Mbit (251 usable blocks, 127 files); `CARDFormat` deletes this game's `.gci`
  files; the serial is a constant.
- Created files carry game `G4SE`, company `01` and `now - 2000-01-01` seconds from `OSGetTime()`.

**Tested:** `tests/wii_card/run.sh` (host, 32-bit): the game's whole sequence (probe, mount, create,
write three images, set the banner/icon status the way `fn_803BBF08` does, read back, re-init, format),
the `.gci` bytes (name, header fields, size `0x40 + 0x6000`) and that every save window opened is closed.
Compiles for the Wii with devkitPPC. **Not tested:** on libfat (`mkdir`, `opendir` and `fsync` on `sd:`/`usb:`
paths), in Dolphin or on a console, importing the file with Dolphin or a real card.

**The save stamp (decided 2026-12-21: GameCube timebase).** The game writes its own stamp (`field_0x0`,
`OSGetTime()` ticks) into its buffer, so the shim doesn't touch it; instead `os_shim` gives the game the
GameCube's clock (40.5 MHz ticks, see `docs/WII_OS_SHIM.md`). Step 1 of the plan is met this way: a save
written on the Wii holds GameCube ticks, a save from a real card or Nintendont shows the right date, and
no marker or conversion at the file boundary is needed. The card's own `time` field (seconds since 2000)
is correct for the same reason. Checked only as far as the clock goes (`tests/wii_time`); not with a real
save file. Saves already written by an earlier build that used Wii ticks (none exist yet) would show a
later date.
