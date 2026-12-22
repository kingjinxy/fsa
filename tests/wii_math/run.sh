#!/bin/bash
# Compare the port's math stand-ins with the originals in orig/sys/main.dol, in headless Dolphin.
# usage: tests/wii_math/run.sh workdir
set -e
here=$(cd "$(dirname "$0")" && pwd); root=$here/../..; mkdir -p "$1"; W=$(realpath "$1")
export PATH=$DEVKITPPC/bin:$PATH
DEFS=$(python3 -I "$root/tests/wii_thp/pack.py" "$W" "$root/orig/sys/main.dol")
M="-DGEKKO -mrvl -mcpu=750 -meabi -mhard-float -O2"
OGC="-I$DEVKITPRO/libogc/include -I$root/include"
SDK="-D__wii__ -I$root/libs/sdk/include -I$root/include"
cd "$root"
powerpc-eabi-gcc $M -Wall $DEFS $OGC -c "$here/t.c" -o "$W/t.o"
powerpc-eabi-gcc $M -w $OGC -ffp-contract=off -c src/wii/mtx_ps.c -o "$W/mtx_ps.o"
for f in src/wii/sdk_shim.c src/wii/os_shim.c src/wii/relaunch.c src/wii/gx_shim.c; do
  powerpc-eabi-gcc $M -w $OGC -c $f -o "$W/$(basename $f .c).o"; done
powerpc-eabi-gcc $M -w $SDK -c src/wii/card_shim.c -o "$W/card_shim.o"
for f in src/wii/sdk_code.c libs/sdk/dolphin/pad/Padclamp.c libs/sdk/dolphin/gd/GDBase.c libs/sdk/dolphin/gd/GDGeometry.c; do
  powerpc-eabi-gcc $M -w -std=gnu17 -ffp-contract=off -fsigned-char $SDK -I$root/libs/sdk/msl_include -c $f -o "$W/$(basename $f .c).o"; done
cp orig/sys/main.dol "$W/main.dol"; cd "$W"
powerpc-eabi-objcopy -I binary -O elf32-powerpc -B powerpc main.dol dol.o
powerpc-eabi-gcc $M *.o -L$DEVKITPRO/libogc/lib/wii -lfat -logc -lm -o t.elf -Wl,--section-start,.init=0x80A00000
rm -rf user; mkdir -p user/Config
printf '[Logs]\nOSREPORT = True\nOSREPORT_HLE = True\n' > user/Config/Logger.ini
systemd-run --user --scope -q -p MemoryMax=3G -p MemorySwapMax=0 timeout -s KILL ${TIMEOUT:-120} \
  dolphin-emu-nogui -u "$W/user" -p headless -v Null -e "$W/t.elf" \
  -C Dolphin.Interface.UsePanicHandlers=False >out.txt 2>&1 || true
grep -a "differ\|RESULT" out.txt | sed 's/.*OSREPORT\]: //'
grep -aq "RESULT 0 differences" out.txt
