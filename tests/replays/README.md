Controller 1 recordings for the port (src/wii/diag.c), counted in pad reads. Put one on the card as `fsa/replay.txt` to
play it; with a file `fsa/record` present, changes are logged as `PAD` lines (in `fsa/log.txt` on a Wii, in Dolphin's
OSREPORT output), which are the replay format. They assume the same build, start-up from power on and no save.

- `lake_hylia_house.txt` (USA G4SE01 port, Dolphin, 2026-12-23): new game, prologue, Lake Hylia, all four Links into
  the old man's house; ends with the on-screen GBA view. About 12 minutes. A full second run reached the same view. In that room, walking to
  the left or right edge scrolls the view (16 GBA pixels in all).
