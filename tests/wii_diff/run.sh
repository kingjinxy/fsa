#!/bin/bash
# Differential tests: originals from orig/sys/main.dol against the port's GCC build, in headless Dolphin.
# usage: tests/wii_diff/run.sh [workdir]
set -e
here=$(cd "$(dirname "$0")" && pwd); root=$here/../..; W=${1:-/tmp/wii_diff}; mkdir -p "$W/user/Config"; W=$(realpath "$W")
export PATH=$DEVKITPPC/bin:$PATH
DEFS=$(python3 -I "$root/tests/wii_thp/pack.py" "$W" "$root/orig/sys/main.dol")
M="-DGEKKO -mrvl -mcpu=750 -meabi -mhard-float -O2"
GAME="-D__wii__ -DNDEBUG=1 -fpermissive -w -fno-exceptions -fno-rtti -fno-access-control -fsigned-char -std=gnu++17 \
  -include $root/include/wii/mwcc_compat.h -I$root/libs/sdk/include -I$root/libs/sdk/msl_include -I$root/include -I$root/src"
cd "$root"
powerpc-eabi-g++ $M $GAME -c src/game/tu_803BACF8.cpp -o "$W/unit.o"
powerpc-eabi-g++ $M -Wall $DEFS -fno-exceptions -fno-rtti -I$DEVKITPRO/libogc/include -c "$here/save.cpp" -o "$W/save.o"
cp orig/sys/main.dol "$W/main.dol"; cd "$W"
powerpc-eabi-objcopy -I binary -O elf32-powerpc -B powerpc main.dol dol.o
# the game's globals the unit reads are the original's, so both versions see the same values
powerpc-eabi-g++ $M save.o unit.o dol.o -L$DEVKITPRO/libogc/lib/wii -logc -lm -o t.elf -Wl,--section-start,.init=0x80A00000 \
  -Wl,--defsym=lbl_8050EC80=0x8050EC80 -Wl,--defsym=lbl_8051C1A0=0x8051C1A0 -Wl,--defsym=lbl_80529DEC=0x80529DEC
printf '[Logs]\nOSREPORT = True\nOSREPORT_HLE = True\n' > user/Config/Logger.ini
systemd-run --user --scope -q -p MemoryMax=3G -p MemorySwapMax=0 timeout -s KILL ${TIMEOUT:-300} \
  dolphin-emu-nogui -u "$W/user" -p headless -v Null -e "$W/t.elf" -C Dolphin.Interface.UsePanicHandlers=False >out.txt 2>&1 || true
grep -a "OSREPORT" out.txt | sed 's/.*OSREPORT\]: //'
grep -aq "RESULT writer 0 of .* loader 0 of" out.txt
