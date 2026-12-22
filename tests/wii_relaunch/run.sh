#!/bin/bash
# OS_RESET_RESTART test in headless Dolphin (HLE; says nothing about real hardware).
# b.dol: checks the reset code, .data and the save region, then powers off.
# a.dol embeds b, saves a pattern at 0x80700000 and restarts into b.
# PASS: a exits 0 within seconds; b alone and a without the hook must NOT exit (control).
# usage: tests/wii_relaunch/run.sh [workdir]   (needs devkitPPC, dolphin-emu-nogui)
set -e
cd "$(dirname "$0")"; here=$PWD; W=${1:-/tmp/wii_relaunch}; mkdir -p "$W/user"
export PATH=$DEVKITPPC/bin:$DEVKITPRO/tools/bin:$PATH
CF="-O2 -DGEKKO -mrvl -mcpu=750 -meabi -mhard-float -I$DEVKITPRO/libogc/include -I$here/../../include"
SRC=$here/../../src/wii; LD="-L$DEVKITPRO/libogc/lib/wii -logc -lm"; cd "$W"
powerpc-eabi-gcc $CF "$here/b.c" $SRC/relaunch.c $SRC/sdk_shim.c $SRC/os_shim.c $LD -o b.elf; elf2dol b.elf b.dol
powerpc-eabi-objcopy -I binary -O elf32-powerpc -B powerpc b.dol b_dol.o
powerpc-eabi-gcc $CF "$here/a.c" b_dol.o $SRC/relaunch.c $SRC/sdk_shim.c $SRC/os_shim.c $LD -o a.elf; elf2dol a.elf a.dol
sed '/OSRelaunchFromMemory/d;/!OSRestartHook/d' "$here/a.c" > a2.c
powerpc-eabi-gcc $CF a2.c $SRC/relaunch.c $SRC/sdk_shim.c $SRC/os_shim.c $LD -o a2.elf; elf2dol a2.elf a2.dol
run() { systemd-run --user --scope -q -p MemoryMax=3G -p MemorySwapMax=0 timeout -s KILL ${2:-15} \
        dolphin-emu-nogui -u "$W/user" -p headless -v Null -e "$W/$1.dol" >/dev/null 2>&1; }
for c in b a2; do run $c 8 && { echo "FAIL: control $c exited"; exit 1; } || true; done
run a && echo "PASS: restart reached b with the reset code, .data and save region" || { echo "FAIL: a did not reach b"; exit 1; }
