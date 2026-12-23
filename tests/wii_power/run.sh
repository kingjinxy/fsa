#!/bin/bash
# Power-button mapping in headless Dolphin (HLE). SYS_DoPowerCB() stands in for the press.
# PASS: modes 1-4 power off, 3 and 4 only after the save window; the control (mode 0) does not.
set -e
cd "$(dirname "$0")"; here=$PWD; W=${1:-/tmp/wii_power}; mkdir -p "$W/user"; cd "$W"
export PATH=$DEVKITPPC/bin:$DEVKITPRO/tools/bin:$PATH
CF="-O2 -DGEKKO -mrvl -mcpu=750 -meabi -mhard-float -I$DEVKITPRO/libogc/include -I$here/../../include"
SRC=$here/../../src/wii
for m in 0 1 2 3 4; do
  powerpc-eabi-gcc $CF -DMODE=$m "$here/p.c" $SRC/sdk_shim.c $SRC/os_shim.c -L$DEVKITPRO/libogc/lib/wii -logc -lm -o p$m.elf
  elf2dol p$m.elf p$m.dol
done
run() { systemd-run --user --scope -q -p MemoryMax=3G -p MemorySwapMax=0 timeout -s KILL $2 \
        dolphin-emu-nogui -u "$W/user" -p headless -v Null -e "$W/$1.dol" >/dev/null 2>&1; }
elapsed() { local a=$(date +%s.%N); run $1 $2 || { echo "FAIL: $1 did not exit" >&2; exit 1; }
  python3 -c "print($(date +%s.%N) - $a)"; }
run p0 8 && { echo "FAIL: control exited"; exit 1; } || true
t1=$(elapsed p1 15); echo "PASS: event -> power off ($t1 s)"
t2=$(elapsed p2 15); echo "PASS: event, reset -> power off ($t2 s)"
# Dolphin's clock isn't real time, so compare with the runs that have no save window.
t3=$(elapsed p3 30); t4=$(elapsed p4 30)
python3 -c "
import sys
ok=True
for n,w,b in (('polling waits for the save window',$t3,$t1),('reset waits for the save window',$t4,$t2)):
    good = w > b + 1.5
    print(('PASS: ' if good else 'FAIL: ')+n+f' ({w:.1f} s vs {b:.1f} s without)')
    ok &= good
sys.exit(0 if ok else 1)"
