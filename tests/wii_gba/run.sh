#!/bin/bash
# GBA library test: headless Dolphin with a TCP GBA on port 1, DSP low-level emulation.
# SIDEV=13 puts Dolphin's built-in GBA on the port instead; it needs a real GBA BIOS in <workdir>/user/GBA.
# PROGRAM=orig/agb/client_thread.bin sends the game's GBA program in place of the junk one.
# usage: tests/wii_gba/run.sh objdir [workdir]   (objdir: tools/wii_compile_check.sh output)
set -e
here=$(cd "$(dirname "$0")" && pwd); root=$here/../..; O=$(realpath "$1"); W=${2:-/tmp/wii_gba}
mkdir -p "$W/user/Config"; W=$(realpath "$W"); export PATH=$DEVKITPPC/bin:$PATH; cd "$W"
M="-DGEKKO -mrvl -mcpu=750 -meabi -mhard-float"
D=
if [ -n "$PROGRAM" ]; then od -An -v -tu1 "$root/$PROGRAM" | sed 's/[0-9]\+/&,/g' > program.inc; D="-DREAL_PROGRAM -I$W"; fi
powerpc-eabi-gcc $M $D -O2 -Wall -I$DEVKITPRO/libogc/include -I$root/include -c "$here/t.c" -o t.o
powerpc-eabi-gcc $M t.o $O/shim/{GBA,GBAXfer,GBARead,GBAWrite,GBAKey,GBAJoyBoot,GBAGetProcessStatus,gba_si}.o \
  $O/shim/{dsp,dsp_task,dsp_debug,os_shim,sdk_shim,relaunch,card_shim}.o -T $root/src/wii/hw_symbols.ld -T rvl.ld \
  -Wl,--defsym=OSReport=SYS_Report -L$DEVKITPRO/libogc/lib/wii -lfat -logc -lm -o t.elf
printf '[Logs]\nOSREPORT = True\nOSREPORT_HLE = True\n' > user/Config/Logger.ini
rm -f gba.txt; fake=; [ "${SIDEV:-5}" = 13 ] || { python3 -I "$here/fake_gba.py" "$W/gba.txt" & fake=$!; }
systemd-run --user --scope -q -p MemoryMax=3G -p MemorySwapMax=0 timeout -s KILL 90 \
  dolphin-emu-nogui -u "$W/user" -p headless -v Null -e "$W/t.elf" -C Dolphin.Core.DSPHLE=False \
  -C Dolphin.Core.SIDevice0=${SIDEV:-5} -C Dolphin.Interface.UsePanicHandlers=False >out.txt 2>&1 || true
[ -z "$fake" ] || { sleep 1; kill $fake 2>/dev/null || true; wait $fake 2>/dev/null || true; }
grep -a "OSREPORT" out.txt | sed 's/.*OSREPORT\]: //' | head -20; cat gba.txt 2>/dev/null || true
if [ "${SIDEV:-5}" = 13 ]; then grep -q "joyboot ended 0" out.txt
else grep -q "program bytes matching 4092 of 4092" gba.txt; fi
