#!/bin/bash
# Arena, scheduler-lock and thread shims in headless Dolphin.  usage: tests/wii_os/run.sh [workdir]
set -e
here=$(cd "$(dirname "$0")" && pwd); root=$here/../..; W=${1:-/tmp/wii_os}; mkdir -p "$W/user/Config"; W=$(realpath "$W")
export PATH=$DEVKITPPC/bin:$PATH
cd "$W"
powerpc-eabi-gcc -O2 -Wall -DGEKKO -mrvl -mcpu=750 -meabi -mhard-float -I$DEVKITPRO/libogc/include -I$root/include \
  "$here/t.c" "$root/src/wii/os_shim.c" -L$DEVKITPRO/libogc/lib/wii -logc -lm -o t.elf
printf '[Logs]\nOSREPORT = True\nOSREPORT_HLE = True\n' > user/Config/Logger.ini
systemd-run --user --scope -q -p MemoryMax=3G -p MemorySwapMax=0 timeout -s KILL 20 \
  dolphin-emu-nogui -u "$W/user" -p headless -v Null -e "$W/t.elf" >out.txt 2>&1 || true
grep -a "FAIL\|RESULT" out.txt | sed 's/.*OSREPORT\]: //'
grep -aq "RESULT 0 failures" out.txt
