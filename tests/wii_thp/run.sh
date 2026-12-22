#!/bin/bash
# Compare our THPVideoDecode with the original's, in headless Dolphin.
# usage: tests/wii_thp/run.sh workdir movie.thp...   (needs orig/sys/main.dol; movies from your own disc)
set -e
here=$(cd "$(dirname "$0")" && pwd); root=$here/../..; W=$(realpath "$1"); shift; mkdir -p "$W/user"
export PATH=$DEVKITPPC/bin:$DEVKITPRO/tools/bin:$PATH
DEFS=$(python3 -I "$here/pack.py" "$W" "$root/orig/sys/main.dol" "$@")
M="-DGEKKO -mrvl -mcpu=750 -meabi -mhard-float"
cd "$root"
powerpc-eabi-gcc $M -O2 -fgnu89-inline -w -D__wii__ -DNDEBUG=1 -include wii/mwcc_compat.h -Ilibs/sdk/include \
  -Ilibs/sdk/msl_include -Iinclude -c libs/sdk/dolphin/thp/THPDec.c -o "$W/dec.o"
powerpc-eabi-gcc $M -O2 -Wall $DEFS -I$DEVKITPRO/libogc/include -c "$here/t.c" -o "$W/t.o"
cp orig/sys/main.dol "$W/main.dol"; cd "$W"
powerpc-eabi-objcopy -I binary -O elf32-powerpc -B powerpc main.dol dol.o
fail=0
for c in part*.bin; do
  cp $c chunk.bin
  powerpc-eabi-objcopy -I binary -O elf32-powerpc -B powerpc chunk.bin movie.o
  powerpc-eabi-gcc $M t.o dec.o dol.o movie.o -L$DEVKITPRO/libogc/lib/wii -logc -lm -o t.elf \
    -Wl,--section-start,.init=0x80A00000
  rm -rf user/Logs; mkdir -p user/Config user/Logs
  printf '[Options]\nWriteToFile = True\nVerbosity = 4\n[Logs]\nOSREPORT = True\nOSREPORT_HLE = True\n' > user/Config/Logger.ini
  systemd-run --user --scope -q -p MemoryMax=3G -p MemorySwapMax=0 timeout -s KILL ${TIMEOUT:-900} \
    dolphin-emu-nogui -u "$W/user" -p headless -v Null -e "$W/t.elf" \
    -C Dolphin.Interface.UsePanicHandlers=False >user/dolphin.txt 2>&1 || true
  r=$(grep -ah "RESULT\|frame " user/Logs/*.log 2>/dev/null | sed 's/.*: \(frame\|RESULT\)/\1/') || true
  echo "$c: ${r:-no result}"
  grep -q "RESULT .* 0 bad" <<<"$r" || fail=1
done
[ $fail = 0 ] && echo PASS || { echo FAIL; exit 1; }
