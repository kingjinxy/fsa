# Wii OS shim

Dolphin OS calls over libogc's tuxedo kernel (`KThread`, `KRMutex`, `KCondVar`, in `/opt/devkitpro/libogc/include/tuxedo`). Code: `include/wii/os_shim.h`, `src/wii/os_shim.c`. **Compiled with devkitPPC; never run on hardware or in Dolphin.**

## What libogc turned out to be

The installed libogc (cloned 2026-12-05) is the new tuxedo kernel. Three facts shaped the shim:
- `LWP_CreateThread` **starts the thread at once**, but `OSCreateThread` leaves it suspended until `OSResumeThread`. The shim uses `KThreadPrepare` and `KThreadResume` directly, which split the two the way the OS does.
- libogc's `MQ_Send` has no blocking path (the compat layer returns FALSE). The game does 44 sends, so message queues are written in the caller's buffer with interrupts off and `KThrQueueBlock`, as the OS does. Not on `KMutex`: the game sends from the retrace interrupt, and a kernel lock taken there can end up released by the wrong thread, which makes the kernel spin forever (`tests/wii_os`).
- Priorities: the kernel uses 0 as highest like the OS, with range 0-0x7f. The shim maps OS priority `p` to `p*4` (OS 16 -> 64; the kernel's main thread is 0x3f).

## Done (compiles)

| Area | Functions |
|---|---|
| Threads | `OSCreateThread`, `OSResumeThread`, `OSSuspendThread`, `OSGetCurrentThread`, `OSYieldThread`, `OSExitThread`, `OSJoinThread`, `OSIsThreadTerminated`, `OSCancelThread`, `OSDetachThread`, `OSGetThreadPriority`, `OSGetTime`, `OSGetTick`, `OSInitThreadQueue`, `OSSleepThread`, `OSWakeupThread` |
| Mutex, cond | `OSInitMutex`, `OSLockMutex`, `OSUnlockMutex`, `OSTryLockMutex` (recursive, as the OS), `OSInitCond`, `OSWaitCond`, `OSSignalCond` |
| Messages | `OSInitMessageQueue`, `OSSendMessage`, `OSJamMessage`, `OSReceiveMessage` |
| Alarms | `OSCreateAlarm`, `OSSetAlarm`, `OSSetAbsAlarm`, `OSSetPeriodicAlarm`, `OSCancelAlarm` on the kernel's tick tasks. Handlers get a NULL context (the callers ignore it); a periodic alarm whose start is already past fires at its next period boundary, as the OS does. `OSCancelAlarms(tag)` is not done. |
| Interrupts | `OSDisableInterrupts`, `OSEnableInterrupts`, `OSRestoreInterrupts` (the level is the MSR[EE] bit, not 0 or 1) |

## Not done, and why

- **`OSCancelThread` (5 callers, read 2026-12-21).** Done as "suspend for good": the kernel never makes a suspended thread runnable again, even when the queue it waits on is signalled (`KThrQueueUnblockCommon` checks `suspend`), so the thread stops running as the cancel intends. `OSIsThreadTerminated` then reports it terminated. It is also taken off the wait queue and the kernel's thread list (`forget`, 2026-12-30): left on them, the movie threads' records, used again, closed the list into a ring and stopped the processor. **Difference from the OS:** it does not release mutexes the thread holds. Callers:
  - `THPReadThread`, `THPVideoDecodeThread`, `THPAudioDecodeThread` `::cancel()` (`thp_read_thread_80427D2C.cpp`, 3 calls): stop a movie's threads, which only block in message queues. Queues hold no lock (interrupts are off instead), so a cancel can't leave one locked.
  - `JKRThread::~JKRThread` (`JKRThread.cpp:68`): detach, cancel, then free the stack and thread record. The cancelled thread is on no queue afterwards.
  - `shutdownForReset` (`tu_802B1558.cpp:74`): cancels the **GX thread** before a reset. libogc's GX has no separate GX thread (`GXGetCurrentGXThread` / `GXSetCurrentGXThread`), so this call goes away with the GX layer; the reset path itself needs a Wii design (home-button reset).
- **Time: done, with a GameCube timebase (2026-12-21, replaces the earlier "follow the console" version).** The game sees the GameCube's clocks on every console: `OS_BUS_CLOCK` 162 MHz, `OS_CORE_CLOCK` 486 MHz, `OS_TIMER_CLOCK` 40.5 MHz (fixed in `os_shim.h`). The kernel keeps libogc's `PPC_TIMER_CLOCK` (60.75 MHz on the Wii), so `OSGetTime`/`OSGetTick` convert kernel to game ticks (x 2/3, split so a 64-bit product can't overflow) and the alarms convert game to kernel ticks (x 3/2). Everything derived from the clock then means what it meant on the GameCube: save stamps, `OSTicksToCalendarTime`, the tick conversion macros and tick literals in the game (the earlier "not yet checked: plain literals" concern is gone). The game's own headers read the clocks from low memory (`__OSBusClock` at 0x800000F8, core at 0x800000FC), so `OSTimeInit()` must run first in `main`; `__OSBusClock` and the other `AT_ADDRESS` symbols are defined by `src/wii/hw_symbols.ld` (next section). **Tested:** `tests/wii_time/run.sh` (headless Dolphin; `usleep`, the timebase and the alarms share its clock): one second of `usleep` is 40.5 M game ticks, the macros, `OSTicksToCalendarTime(366 days)` is 2001-01-01, a one-shot alarm fires after 1 s of game ticks and a periodic one every 0.5 s; a control with the Wii's 60.75 M hangs. **Not tested:** a console; that writing the GameCube values into 0x800000F8/FC upsets nothing else on the Wii (IOS, libogc and libfat don't read them as far as I found; unverified).
- **Done 2026-12-22** (`tests/wii_os`):
  - `OSDisableScheduler`/`OSEnableScheduler`: the caller runs at the kernel's highest priority until the matching enable.
  - Arena: the game gets everything libogc had left of MEM1 (about 23.5 MiB in the test program; less with the full game
    linked, not measured), and libogc's `malloc` moves to MEM2. `OSInitAlloc` is the SDK's `OSAlloc.c`.
  - Exception contexts, `OSSetErrorHandler`, `OSSetSwitchThreadCallback`: stored or ignored. A crash shows libogc's
    exception screen, not the game's `JUTException` one.
  - **Fixed:** `OSResumeThread` never started a thread (it lowered the suspend count before `KThreadResume`, which then
    did nothing). Threads, messages, mutex, condition and join are now exercised by the test.
- Still missing: `OSSetThreadPriority`, `OSIsThreadSuspended` (no caller in the link yet).
- `OSSleepThread`/`OSWakeupThread` suspend and resume the thread directly. If the thread is also suspended by someone else, a wakeup would resume it early. Fine for the two sleep call sites; recheck them.

## Check on hardware or in Dolphin

1. A thread created and then resumed runs only after the resume.
2. Priority order of two threads matches the original.
3. A blocking send on a full queue wakes when a receiver takes a message.
4. `OSWaitCond` with a mutex locked twice.

## Compiling the game against it (2026-12-21)

`tools/wii_compile_check.sh` compiles every `src/game/*.cpp` with devkitPPC
(`-mrvl`, the game's own include order, `-DNDEBUG=1`, `wii/mwcc_compat.h`
force-included for `__fres`, `__fsel`, `__cntlzw`, `__dcbz`, `__sync`,
`__rlwimi`, `__abs`, `__memcpy`, `sqrtf`). **506 of 528 units compile to objects**
(the GameCube build stays untouched: every header edit is neutral for MWCC,
but it has not been rebuilt here, there is no `build/` yet).

Header fixes GCC needed (all valid for MWCC too): `this->` on `JSUTree`'s
dependent-base members; `typename` in `JASMemPool`'s lock; the pool's
`operator new/delete` take `__SIZE_TYPE__` (GCC rejects `u32 = unsigned long`
as a class deallocation function); the `TVec3f::set` MWCC-only specialization is
`#ifdef __MWERKS__`.

**22 units still fail:** 18 `jump to case label` (a declaration with an
initializer crossed by a `case`, MWCC allows it; each needs braces in the
source), `thp_read_thread_80427D2C` (THPDec's `#error "needs portable body"`;
34 such sites, plus 32 files in total), `act_ganon` (a template-specialization
line), `tu_80400DC4` (the extracted `msg_data.inc` isn't generated yet), and
`act_terrorpin`, `gba_connect_error_window`, `actor_sound_obj`, `audio_mgr`
(not yet looked at).

**Unresolved symbols of the 506 objects:** 593 not defined by the game objects
themselves; 212 of those are C names. After the rename header and the shim,
115 are still open:
- 68 `lbl_`/`fn_`/data names, owned by units that aren't compiled here;
- ~20 libc/libm (`memcpy`, `strlen`, `sin`, `qsort`, `snprintf`, ...), newlib has them;
- 16 CARD, 6 GBA, 5 DVD, deliberately not renamed (see the port plan);
- 26 real SDK gaps, to do by hand: `OSPanic`, `OSGetResetCode`, `OSTicksToCalendarTime`,
  `OSGet/SetProgressiveMode`, `OSSetBootDol`, `OSSetSaveRegion`, `DCFlushRange`,
  `DCStoreRange`, `VIWaitForRetrace`, `VIGetDTVStatus`, `GXInvalidateVtxCache`
  (`GX_InvVtxCache`), `GXSetProjection`, `GXSetIndTexMtx`, `GXLoadLightObjImm`,
  `GXSetZScaleOffset`, `GXDrawSphere1`, `C_MTXOrtho`, `C_MTXLightOrtho`, `C_VECReflect`,
  `PSMTXMultVec(SR)`, `PSVECCrossProduct/Distance/Mag`.

Nothing was linked or run: this is a compile and symbol check only.

### SDK gaps, second pass (2026-12-21)

24 of the 26 gaps are closed (compile and symbol check only, not run):
- renames, arguments checked against both headers (`tools/wii_compat_map.py` `EXTRA`):
  `GXInvalidateVtxCache`, `GXSetProjection`, `GXSetIndTexMtx`, `GXLoadLightObjImm`,
  `C_MTXOrtho`, `C_MTXLightOrtho`, `PSMTXMultVec(SR)` (to the `ps_` functions, libogc's
  plain names are macros), `PSVECCrossProduct`;
- `src/wii/sdk_shim.c`: `OSPanic`, `OSTicksToCalendarTime` (2000 epoch, via `gmtime_r`),
  `DCFlushRange`/`DCStoreRange` (libogc's are static inlines), `VIGetDTVStatus`
  (component cable), `VIWaitForRetrace`, `PSVECMag`, `PSVECDistance`, `C_VECReflect`
  (Dolphin's own body).

Behavior that differs from the GameCube, to decide later:
- `OSGet/SetProgressiveMode`: GC keeps the flag in SRAM across boots; here it starts
  from the Wii's own progressive-scan setting and is not persisted yet (belongs with the
  port's options file).
- Reset: corrected below (the first version of this note, "always 0, no soft reset", was wrong).

Still open: `GXDrawSphere1` (one caller) and `GXSetZScaleOffset`. Both write GX's
internal state (FIFO, BP/XF registers) that libogc doesn't expose; port Dolphin's
bodies against libogc's own `__gx` state or find the equivalent.

### Reset (OSResetSystem), 2026-12-21

Dolphin's `reset` argument is `OS_RESET_RESTART` 0, `HOTRESET` 1, `SHUTDOWN` 2; the game passes
`TRUE` for 1. libogc's `SYS_ResetSystem` uses the same numbers with different meanings
(`SYS_HOTRESET` restarts the application), so it is not a rename; `OSResetSystem` is in
`src/wii/sdk_shim.c`.

| Call site | Args | Meaning | Wii |
|---|---|---|---|
| `fn_802B1BE0` from boot_loader (x3), game_root | 0, 0, no | reset button / combo: restart the game | RESTART |
| `fn_802B1BE0` from tu_80400DC4 | 1, 0x80000000 | disc error | menu |
| `fn_802B1610` (no disc) | 1, 0x80000000 | disc removed | menu |
| `fn_802B1610` (progressive on) | 0, 0 | restart so the video mode applies | RESTART |
| `GameMode::fn_803DD764` | 0, 0 after `OSSetBootDol(framework.dol)` | boot the second DOL | RESTART into another DOL |
| save_screen, file_select | 1, 1, force menu | "quit" | menu |

Hot resets leave to the console menu (`SYS_RETURNTOMENU`). `RESTART` has no libogc
equivalent: it calls `OSRestartHook(resetCode)` if the launcher set one, else it also
leaves to the menu. A relaunch must keep MEM1 `0x80700000-0x8070001F` (the game's save
region survives the reset there) and set `OSBootResetCode` for the new run, which the boot
code reads with `OSGetResetCode` (0 = cold boot; it skips steps otherwise).

**`/DOL/framework.dol` (checked 2026-12-21, USA RVZ via `dolphin-tool extract -l`):** the disc has
187 entries (`CVS/`, `GC4Sword_usa/...`, `opening.bnr`) and no `.dol` file or `DOL/` directory, so
`DVDOpen("/DOL/framework.dol")` fails on the retail disc and `GameMode::fn_803DD764` never reaches
`OSSetBootDol`/`OSResetSystem`. That state (7) is entered from a menu choice (`field_0x9e == 2`) and a
countdown (`fn_803DD8E8`); on a real disc it ends in the black screen of an endless wait. A leftover
from development, as far as the disc shows. The port needs no second DOL: with the files on SD/USB the
open fails the same way, which is the faithful result. Whether that menu choice is reachable in play
is unchecked.

### RESTART: the relaunch (2026-12-21)

Decision: the faithful option, a real reload. `src/wii/relaunch.c`:
- `OSRelaunchInit(path)` (call first in `main`, file system up) reads the DOL (`path`, or
  `argv[0]` if NULL) into the top of MEM2 behind a small stub and lowers the MEM2 arena
  below it. `OSRelaunchFromMemory` is the same from an image already in memory.
- On `OSResetSystem(OS_RESET_RESTART, code, _)`: write `{magic, code, image base, size}` at
  `0x80700020` (just after the 0x20-byte game save region, which no DOL section reaches),
  shut the IOS subsystems down, disable interrupts and call the stub from MEM2.
- The stub (position independent asm, `relaunch_stub`): interrupts off, copy the 18 DOL
  sections to their load addresses, zero the bss, `dcbst`/`icbi` every touched line, jump to
  the entry. MEM1 `0x80700000-0x8070001F` survives because nothing writes it.
- The relaunched run's `OSRelaunchInit` finds the magic, takes the image back (so it needs
  no file system read) and sets `OSBootResetCode`, which `OSGetResetCode` returns.

**Tested:** `tests/wii_relaunch/run.sh`, headless Dolphin 2503 (HLE, JIT). `a.dol` embeds
`b.dol`, stores a pattern in the save region and restarts with code 0x1234; `b` powers off
only if the code, a non-zero `.data` word and the pattern are right. PASS in under a second;
both controls (`b` alone; `a` without the hook) do not exit.

**Not tested, and what could differ on a console:** real IOS (a shut-down subsystem that
isn't cleanly re-opened, leaked handles), MEM2 execution and cache behavior, the hardware
state of VI, AI, DSP and the GP FIFO at the jump (the game's own `shutdownForReset` stops
video and GX before this; the audio DMA is stopped in `OSResetSystem`), and
`OSRelaunchInit` reading from SD/USB (a Dolphin SD image didn't boot in my attempts, so
only the in-memory path ran). libfat caches writes: a restart (and any quit) loses
unsynced data, so the port's save writer must `fsync`/unmount first.


### Reset button (2026-12-21)

The game reads it only through `OSGetResetSwitchState()` in `JUTGamePad::checkResetSwitch`
(each frame): a press sets `sResetSwitchPushing`, the release sets `sResetOccurred` and runs the
callback, which restarts the game (`fn_802B1BE0(0, 0)`, now the relaunch). `src/wii/sdk_shim.c`:
`OSGetResetSwitchState` is true while `SYS_ResetButtonDown()` (the PI register bit, same as the
GameCube) or for one poll after libogc's reset callback (the IOS event); the callback is hooked
on the first poll. Without the pulse a press shorter than a frame could go unseen.
**Not tested:** Dolphin can't be driven here without keystrokes (rule), so only the build and the
logic were checked. Check on a console: the level bit really holds while the button is down, and
that libogc's handler doesn't also leave the application (it sets `__sys_powerstate = 1`, which
`SYS_MainLoop`-style code reads; the port doesn't call it).
### Power button (2026-12-21)

libogc reports it through `SYS_SetPowerCallback` and does nothing without one. The shim hooks it
with the reset button (first poll of `OSGetResetSwitchState`) and shows it to the game as a reset
press, so the game's own `shutdownForReset` (pads, GX, video) runs and its reset callback calls
`OSResetSystem`; that powers off (`SYS_POWEROFF`: standby or idle per the console's setting)
instead of restarting or leaving to the menu. If the game doesn't call `OSResetSystem` within
`POWER_GRACE_SECS` (5) of the press, the next poll powers off anyway: the game ignores resets in
some states (for example `fn_802B1610` returns while `field_0x9` is set, during a save), and a
power button that does nothing is worse. **Consequence:** that fallback doesn't wait for the
save writer; unsynced libfat data is lost (see the relaunch note), and the save writer is to
bracket its writes with the save window (below).
**Tested:** `tests/wii_power/run.sh` (headless Dolphin, `SYS_DoPowerCB()` stands in for the press):
event then reset powers off, event with no reset powers off after the grace period, no event
doesn't exit. **Not tested:** a real power-button press, and standby/idle on a console.

### Save window (2026-12-21)

`OSSaveWindowBegin()` / `OSSaveWindowEnd()` (`sdk_shim.h`, nesting counter). The save writer brackets each
write to the save file, **including the `fsync`**, with them. While a window is open:
- `OSResetSystem` waits for it to close, up to `SAVE_WAIT_SECS` (10), like the SDK's card shutdown hook
  waits for the card; then it goes on;
- the power-button fallback waits past `POWER_GRACE_SECS` (5), up to `POWER_MAX_SECS` (15), and then
  powers off regardless (the console itself would cut power on a held button).
**There is no save writer yet** (the CARD calls are not renamed on purpose, see the port plan; it
does not exist in `src/wii`), so nothing calls Begin/End. When the CARD-to-file shim is written it
must open the window for every `CARDWrite`/`CARDCreate`/`CARDDelete`/`CARDFormat` family call and
close it after the `fsync` (and for async calls, after the completion callback's data is on disk).
**Tested:** `tests/wii_power/run.sh` (headless Dolphin): a 4 s window delays a reset, an 8 s window
delays the power fallback, compared with the same run without a window. **Not tested:** the 10 s and
15 s caps themselves; a window left open by a crashed writer would hold a reset for 10 s.

### Hardware and low-memory symbols (2026-12-21)

GCC has no `AT_ADDRESS`, so the headers' `x AT_ADDRESS(addr)` variables (hardware registers, low-memory OS
globals, the GX FIFO) need the linker to put them at their addresses. `src/wii/hw_symbols.ld`
(45 `PROVIDE(sym = addr)` lines, generated from the headers by `tools/wii_hw_symbols.py --write`) is passed
to the linker as an input file. The same unit defines `__OSBusClock`/`__OSCoreClock`, so the game's
`OS_TIMER_CLOCK` reads what `OSTimeInit()` stored.

**A bug this exposed:** every one of the 506 compiled game objects defined its own `__OSBusClock`,
`__OSCoreClock` and `__OSTVMode`. `libs/sdk/include/dolphin/os.h` defined `AT_ADDRESS` as an *object-like*
empty macro for non-MWCC compilers, so `AT_ADDRESS(0x800000F8)` left `(0x800000F8)` behind and the
declaration became a variable initialised to its own address (a duplicate definition per object, not the
low-memory word; my `-w` build hid the warning). Fixed: the macro is function-like and empty, and the three
declarations are `extern` for GCC (`AT_ADDRESS_DECL`, empty under MWCC, so the MWCC text is unchanged).
`tools/wii_hw_symbols.py --check DIR` (run by `tools/wii_compile_check.sh`) now fails if an object
*defines* one of the 45 names, since `PROVIDE` would silently lose to such a definition.

**Tested:** the game's own object reads `__OSBusClock` with `ADDR16_HA/LO` (no small-data relocation, so
an absolute symbol links); `tests/wii_time` links the SDK-header unit `probe.c` with `hw_symbols.ld` and
its `OS_TIMER_CLOCK`/`OS_CORE_CLOCK`/`OS_BUS_CLOCK` equal the GameCube constants in headless Dolphin.
**Not checked:** the other 42 symbols aren't referenced by any compiled game unit yet; whether each is
meaningful on the Wii (the GC-style registers at 0xCC00xxxx exist there, but they belong to the SDK
sources the shims replace, not to game code). GX FIFO writes (`GXFIFO` at 0xCC008000) are what libogc
uses on the Wii too. Compiling with `-msdata=eabi` could turn an absolute symbol into a small-data
access that doesn't link; the build must not use it for these.

## Timebase compared with Nintendont (2026-12-22)

Source: `FIX94/Nintendont`, `kernel/PatchTimers.c`, `GCNCard.c`, `Patch.c` (GitHub). Not read: `DI.c`, `EXI.c`, DVD patches.

Nintendont has no source for the games it runs, so it scans each DOL for GC clock constants (bus, CPU, ticks per
second/ms/60 Hz, float and `lis`/`ori`/`addi` forms) and rewrites them to Wii values, plus per-game patches (Kirby, Sonic
Mega Collection audio rate, Majora's Mask). We have the source, so we keep the GC constants in the game and convert in
`OSGetTime` (see "the time base"). Decision: stay with our approach.

Check: a grep of `src`, `include` and `libs` (outside `src/wii`, `include/wii`) for 40500000, 0x269FB20, 162000000,
0x9A7EC80, 486000000, 0x1CF7C580, 40500 and the `lis`/`ori` low halves found nothing. All timing goes through
`OS_BUS_CLOCK`/`OS_CORE_CLOCK`/`OS_TIMER_CLOCK` (read from 0x800000F8/FC, written by `OSTimeInit`) and 80
`OSGetTime`/`OSGetTick` call sites. Not covered: constants folded into the original binary; only a hardware run shows those.

Other differences: Nintendont's CARD is an in-memory image written back to a file, ours is `.gci` files synced inside a
save window; equivalent for FSA (one card, one file). Its `__CARDStat` timeout NOPs and `__CARDUnlock` patches do not
apply because we replace the CARD API. Its Wii U fast-CPU mode (5x core clock) has no counterpart: we report 486 MHz everywhere.
