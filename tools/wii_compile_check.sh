#!/bin/bash
# Compile every src/game unit and every JSystem unit configure.py builds with devkitPPC (Wii) and list what fails.
# usage: tools/wii_compile_check.sh [outdir]   (default: build/wii_check)
# Objects: outdir (game), outdir/jsystem (libs/jsystem), outdir/srcjsystem (src/JSystem), outdir/shim (src/wii).
# Link analysis: tools/wii_unresolved.py outdir outdir/jsystem outdir/srcjsystem outdir/shim
# MWCC does not enforce private access in these, and C is pre-C23 (`()` = any arguments).
# Same -D/-I as the real build; wii/mwcc_compat.h supplies MWCC's intrinsics.
cd "$(dirname "$0")/.." || exit 1
out=${1:-build/wii_check}; mkdir -p "$out/jsystem" "$out/srcjsystem"
export PATH=$DEVKITPPC/bin:$PATH
# Optimised, or the code is too big to leave the game its memory. The -f flags turn off GCC
# assumptions that code written for MWCC breaks (type punning, overflow, `this == NULL`, stores
# in operator new).
OPT="-O2 -fno-strict-aliasing -fwrapv -fno-delete-null-pointer-checks -fno-lifetime-dse -fno-devirtualize -fno-devirtualize-speculatively -fstack-reuse=none -fno-aggressive-loop-optimizations"
# Falling off a non-void function or returning a local's address must not build (fix in wii_patch.py);
# the other -Wno flags silence the thousands of harmless ones.
WARN="-Werror=return-type -Werror=return-local-addr -Wno-register -Wno-multichar -Wno-template-body \
  -Wno-builtin-declaration-mismatch -Wno-template-id-cdtor -Wno-endif-labels"
CF="$OPT -mrvl -DGEKKO -D__wii__ -DNDEBUG=1 -fsigned-char -fpermissive $WARN -fno-exceptions -fno-rtti -include $PWD/include/wii/mwcc_compat.h"
# compile <dir> <objdir> <label> <include flags...>: objects are named after the path below <dir>.
compile() {
  local src=$1 obj=$2 label=$3 list=$4; shift 4
  echo "$list" | PATCH="$out/patched" CF="$CF $*" SRC="$src" OBJ="$obj" xargs -P${J:-6} -I{} sh -c '
    n=${1#$SRC/}; b=$(echo "${n%.*}" | tr / _)
    # libs/jsystem .c files are C++ to the original build too (cflags_jsystem_mkdd has -lang=c++).
    case $1 in libs/jsystem/*.c) cc="powerpc-eabi-g++ -std=gnu++17 -fno-access-control -x c++";;
      *.c) cc="powerpc-eabi-gcc -std=gnu17";; *) cc="powerpc-eabi-g++ -std=gnu++17 -fno-access-control";; esac
    # a fixed copy from wii_patch.py, if there is one
    src=$1; flags=; [ -f "$PATCH/$1" ] && src=$PATCH/$1 flags="-iquote $(dirname $1)"
    # other files call the inline math helpers of this file; MWCC emits them, GCC drops unused inlines.
    case $1 in */act_sword_soldier.cpp) cc="$cc -fkeep-inline-functions";; esac
    $cc $CF $flags -c $src -o $OBJ/$b.o > $OBJ/$b.log 2>&1 || echo "FAIL $n"' sh {} | sort
  echo "$label compiled: $(ls "$obj"/*.o 2>/dev/null | wc -l) of $(echo "$list" | wc -l)"
}
# The game's long character constants are rewritten for GCC in a copy (tools/wii_multichar.py).
rm -rf "$out/gamesrc"; python3 -I tools/wii_multichar.py "$out/gamesrc" src/game/*.cpp || exit 1
rm -rf "$out/patched"; python3 -I tools/wii_patch.py "$out" || exit 1
compile "$out/gamesrc" "$out" game "$(ls "$out"/gamesrc/*.cpp)" -iquote src/game -Ilibs/sdk/include -Ilibs/sdk/msl_include -Iinclude -Isrc -Ibuild/G4SE01/include
units=$(python3 -I tools/wii_jsystem_units.py)
# JASWaveBank.cpp: not one of configure.py's units, but the port's link needs its isLoading().
units="$units
libs JSystem/JAudio/System/JASWaveBank.cpp"
compile libs/jsystem "$out/jsystem" libs/jsystem "$(echo "$units" | sed -n 's|^libs |libs/jsystem/|p')" -Ilibs/sdk/include -Ilibs/sdk/msl_include -Ibuild/G4SE01/include
M=src/PowerPC_EABI_Support/MSL
compile src/JSystem "$out/srcjsystem" src/JSystem "$(echo "$units" | sed -n 's|^src |src/|p')" -Iinclude -Isrc -I$M/MSL_C/MSL_Common/Include \
  -I$M/MSL_C/MSL_Common_Embedded/Math/Include -I$M/MSL_C/PPC_EABI/Include -I$M/MSL_C++/MSL_Common/Include \
  -Isrc/PowerPC_EABI_Support/Runtime/Inc -idirafter libs/sdk/include -Ibuild/G4SE01/include -ffp-contract=off
# The shims. card_shim.c, sdk_code.c and the SDK's Padclamp.c and OSAlloc.c use the SDK's headers; the others libogc's.
mkdir -p "$out/shim"
for f in src/wii/*.c libs/sdk/dolphin/pad/Padclamp.c libs/sdk/dolphin/os/OSAlloc.c libs/sdk/dolphin/gd/GDBase.c libs/sdk/dolphin/gd/GDGeometry.c libs/sdk/dolphin/dsp/dsp.c libs/sdk/dolphin/dsp/dsp_task.c libs/sdk/dolphin/dsp/dsp_debug.c libs/sdk/dolphin/gba/*.c; do
  inc="-I$DEVKITPRO/libogc/include -Iinclude"
  case $f in *card_shim.c|*dvd_shim.c|*sdk_code.c|*Padclamp.c|*OSAlloc.c|*/gd/*.c|*/dsp/*.c|*/gba/*.c)
    inc="-Ilibs/sdk/include -Iinclude"
    case $f in *card_shim.c|*dvd_shim.c) ;; *) false;; esac || inc="$inc -Ilibs/sdk/msl_include -std=gnu17";; esac
  case $f in */gba/*.c) inc="$inc -include string.h -Ibuild/G4SE01/include";; esac
  # the SDK's matrix code multiplies and adds separately (no fused contraction)
  case $f in *mtx_ps.c|*sdk_code.c|*gx_sphere.c) inc="$inc -ffp-contract=off";; esac
  powerpc-eabi-gcc -mrvl -DGEKKO -D__wii__ -O2 -w -fsigned-char $inc -c $f -o "$out/shim/$(basename $f .c).o" || echo "FAIL $f"
done
powerpc-eabi-g++ $CF -std=gnu++17 -fno-access-control -Ilibs/sdk/include -Ilibs/sdk/msl_include -c src/wii/jsys_shim.cpp -o "$out/shim/jsys_shim.o" || echo "FAIL jsys_shim"
# Data no source defines, generated from the user's own main.dol (into the output directory only).
python3 -I tools/wii_data.py "$out/wii_data.c" && powerpc-eabi-gcc -mrvl -DGEKKO -O2 -c "$out/wii_data.c" -o "$out/shim/wii_data.o" || echo "FAIL wii_data"
# AT_ADDRESS variables must stay declarations: src/wii/hw_symbols.ld defines them at their addresses.
python3 -I tools/wii_hw_symbols.py --check "$out"
