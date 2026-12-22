#!/bin/bash
# GameCube timebase on the Wii kernel, headless Dolphin (HLE; its clock is not real time, but usleep,
# the timebase and the alarms share it). PASS: exits 0 (power off) only if every check held.
set -e
cd "$(dirname "$0")"; here=$PWD; W=${1:-/tmp/wii_time}; mkdir -p "$W/user"; cd "$W"
export PATH=$DEVKITPPC/bin:$DEVKITPRO/tools/bin:$PATH
R=$here/../..
powerpc-eabi-gcc -O2 -DGEKKO -mrvl -mcpu=750 -meabi -mhard-float -I$DEVKITPRO/libogc/include -I$R/include \
  -c "$here/t.c" $R/src/wii/sdk_shim.c $R/src/wii/os_shim.c
powerpc-eabi-gcc -O2 -DGEKKO -mrvl -mcpu=750 -meabi -mhard-float -I$R/libs/sdk/include -c "$here/probe.c"
powerpc-eabi-gcc -mrvl t.o sdk_shim.o os_shim.o probe.o $R/src/wii/hw_symbols.ld -L$DEVKITPRO/libogc/lib/wii -logc -lm -o t.elf
elf2dol t.elf t.dol
systemd-run --user --scope -q -p MemoryMax=3G -p MemorySwapMax=0 timeout -s KILL 40 \
  dolphin-emu-nogui -u "$W/user" -p headless -v Null -e "$W/t.dol" >/dev/null 2>&1 \
  && echo "PASS: GameCube timebase, calendar and alarms" || { echo "FAIL (hang or error)"; exit 1; }
