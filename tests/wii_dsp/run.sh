#!/bin/bash
# Boot the game's DSP program and play a sine from the MEM2 'ARAM' through it, in headless Dolphin with low-level DSP emulation.
# usage: tests/wii_dsp/run.sh objdir [workdir]   (objdir: tools/wii_compile_check.sh output)
set -e
here=$(cd "$(dirname "$0")" && pwd); root=$here/../..; O=$(realpath "$1"); W=${2:-/tmp/wii_dsp}
mkdir -p "$W/user/Config"; W=$(realpath "$W"); export PATH=$DEVKITPPC/bin:$PATH; cd "$W"
M="-DGEKKO -mrvl -mcpu=750 -meabi -mhard-float -fno-exceptions -fno-rtti"
powerpc-eabi-g++ $M -O2 -Wall -I$DEVKITPRO/libogc/include -I$root/include -c "$here/t.cpp" -o t.o
powerpc-eabi-g++ $M -O2 -w -D__wii__ -DNDEBUG=1 -fpermissive -fsigned-char -fno-access-control -std=gnu++17 \
  -include $root/include/wii/mwcc_compat.h -I$root/libs/sdk/include -I$root/libs/sdk/msl_include -c "$here/voice.cpp" -o voice.o
J=$O/jsystem/JSystem_JAudio
powerpc-eabi-g++ $M t.o voice.o ${J}_Task_{dsptask,osdsp,osdsp_task,dspproc}.o ${J}_System_JASDSPInterface.o \
  $O/shim/{dsp,dsp_task,dsp_debug,os_shim,ar_shim}.o -T $root/src/wii/hw_symbols.ld -T rvl.ld -Wl,--defsym=OSReport=SYS_Report \
  -L$DEVKITPRO/libogc/lib/wii -logc -lm -o t.elf
printf '[Logs]\nOSREPORT = True\nOSREPORT_HLE = True\n' > user/Config/Logger.ini
systemd-run --user --scope -q -p MemoryMax=3G -p MemorySwapMax=0 timeout -s KILL 60 \
  dolphin-emu-nogui -u "$W/user" -p headless -v Null -e "$W/t.elf" -C Dolphin.Core.DSPHLE=False \
  -C Dolphin.Interface.UsePanicHandlers=False >out.txt 2>&1 || true
grep -a "OSREPORT" out.txt | sed 's/.*OSREPORT\]: //' | head -20
grep -aq "RESULT subframes 7+7, sine outputs PCM 1 ADPCM 1" out.txt
