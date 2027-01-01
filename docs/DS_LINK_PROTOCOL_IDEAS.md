# Rethinking the Wii-DS link

Ideas (2027-01-01). Built since: step 2 (release7, on hardware; result below). For the Wii port (USA `G4SE01`). The link as it is now: `DS_CLIENT_DESIGN.md`. What the
game sends a GBA: `GBA_LINK_PROTOCOL.md`.

## What is fixed

The DS joins by Download Play, so its radio works the multiplayer way: the Wii sends a command, and each DS answers in its
own slot with a reply it wrote beforehand. What goes inside the commands and replies is ours.

## How it works now

- `link_step` (`src/wii/ds_host.c`): 60 commands a second, each sent 4 times, 3 ms apart. About 13 of every 16.7 ms.
- One command has room for 440 bytes of stream, shared by all DSes, 250 at most for one.
- Each DS gets a byte stream of everything the game does to its GBA. 4 KB may wait on the Wii; then the game's port thread
  waits.
- The game makes one update a frame for each GBA: 104, 96, 64 or 48 bytes with 1, 2, 3 or 4 linked. File uploads use the
  same updates, so a file holds up that player's picture: 2 KB with three linked is about 0.6 s, on a real GBA too.

## What it wastes

- **Repeats.** The DS writes its reply when the previous command arrives (`queueReply`, `ds/arm7/source/main.c`), so a
  confirmation comes one send late, and at least every other send repeats data.
- **A loss stops everything.** `takeStream` drops what comes after a gap.
- **Old updates are not skipped.** A DS that is behind still gets every old position first.

In the link tests 17-46 % of commands went unanswered, and the radio differed a lot between runs.

## Changes, in order

| Step | Gain | Risk |
|---|---|---|
| 1. New data in every send. The DS keeps pieces that come early and says which are missing | up to about twice the data in the same airtime (estimate) | low: the GBA program sees the same bytes |
| 2. Only what changed since the update before, rebuilt on the DS | smaller updates; the saving is not measured | low: same bytes again. Needs about 100 bytes on the DS |
| 3. Live updates as the newest state, skipping old ones | a loss no longer adds delay | higher, see below |

All need a new DS program and a new Wii build. GBAs on a cable are not touched: the packing is in our radio code only.

**Before step 3:** find out what in an update happens only once (sounds, messages, file pieces, acknowledgements). Those must
stay in order and complete. The GBA program must also be shown to come out the same when it misses positions.

Also possible: keep room layouts (0x0600C000, 0x0600E000) on the DS and send only a name the next time. Helps only on
re-entry, and the game still paces the upload itself unless its timing is changed.

## Using the DS's memory and processor

The DS has 4 MB and a faster processor than a GBA, but the lag is in the radio, so neither helps by itself. What could:

- **Even pacing:** hold a few updates and hand them to the GBA program one a frame instead of in clumps. Smoother, but
  everything on the DS is later by what is held. Only after step 2, with as few held as that needs.
- **Recovery data:** in place of plain repeats, data from which the DS works out a lost piece. Belongs with step 1.
- **Graphics kept on the DS:** the files sent when it links took about 17 s in release6, those of a stage about 3.5 s. The
  game paces them itself, one piece a frame, so this needs a change to the game's timing for DS players.
- **Not guessing:** moving Link on the DS before the Wii answers would hide delay, but show wrong positions at walls, hits
  and doors, and departs from the original.

## Measure first

`build/wii/release6` logs, for each DS: `age` (how late updates arrive), `records` (how much changes between updates), `file`
(time and tries of each upload).

- Late mostly during files: step 1.
- Late all the time, few words changed: step 2.
- Late in bursts, with long silences: step 3.

**First result (2027-01-01, release6, two DSes, both in a house, the user sees frequent stutter):** about half the updates
take 2 frames or more (36-61 % over 40 s stretches). 10 or more: 0-6 % on DS 1, 3 % on DS 2 but 18 % in its worst stretch;
oldest 0.28 s and 0.65 s. No files were being sent, and
a house's layouts are only 88-352 bytes, so keeping them on the DS gains nothing. Of an update's 24 words 3-4 changed (10-11
of 96 bytes). So **step 2 first**: an update would be about 15-20 bytes (estimate), and one command that gets through
could bring a DS up to date. With one DS 86 % were under 2 frames and it answered about 130 sends a second; with two, 80-100
each. Not known: how regular the stutter is (the log has 5 s totals).

**With step 2 (release7, same house, two DSes):** under 2 frames 81-85 % on DS 1 and 70-75 % on DS 2 (release6: 39-64 %); 10 or
more: none (release6: up to 18 %); oldest 0.16 s and 0.23 s. An update is 20 bytes instead of 96 while standing still. Another day's
radio, so only roughly comparable. The user: a little better, not a smooth 60 a second. What is left is mostly 2-4 frames late,
and 2-5 % later: the even pacing above, or step 1. Put off; other work comes first.

Compare settings only within one run, in turns; the radio changes too much between runs.

## Not worth it

- **The home Wi-Fi:** the original DS only does open or WEP networks, and joining by Download Play would be lost.
- **Our own DS version instead of the GBA program:** much work, and it may behave differently.

## Faster loading, in detail

Not planned yet; changes the game's timing for DS players. Now: `fn_80304FB0` (`src/game/tu_80301CD0.cpp`) sends each queued
file as one record a frame (kinds 6, 7, 8), then waits up to 60 frames for the GBA program's acknowledgement.

1. **Wii, game side** (a patch in `tools/wii_patch.py`): for a DS player, hand the whole file to the radio code at once and
   go straight to waiting for the acknowledgement, with no 60-frame limit while it is on its way. GBAs keep the original path.
2. **Radio:** a new op with the file's number, address and bytes. Live updates of the other players go first. DSes that need the
   same file could take it from the same sends.
3. **DS:** keep the file, and feed it to the GBA program as the records it expects, as fast as it takes them. Its
   acknowledgement goes back as now.
4. **Next time:** the Wii sends only the number. The DS says on joining which files it has; they last until it is turned off.

**A whole level at once** (the user's idea, 2027-01-01): possible, and small. A level needs a background set (about 18 KB) and the
room layouts of its `boss<NNN>.arc` (`d_map<NNN>_<screen>_mmm_<1|2>_<1-7>.szs`, at most 686 bytes each; without repeats 3.6 KB for a typical level, 14 KB for the largest, 333 KB for all 77). Send the set when
the level starts and the layouts behind it while there is room; a room's upload then is only a number. All 146 files every
level draws on are 600 KB, so the DS could hold the lot. It shortens level starts, not the lag in rooms: those layouts
already take 0.1 s, and live updates can't be sent ahead.

**DSi:** its extra memory isn't needed for this. Some DS games do have extras on a DSi (the user, 2027-01-01): their
cartridges are marked for it, and the DSi starts them in its own mode, with 16 MB, a faster processor and WPA Wi-Fi. Whether
those games use the extra memory isn't known here. A Download Play program like ours should start in DS mode, without any of
it (not checked). Using it would likely take a separate program started from the DSi itself, not one sent by the Wii.

To find out first: what the game holds back until the files are in, so that nothing starts too early; and whether the GBA
program depends on a record a frame. A GBA in the same session still loads at its own speed.
