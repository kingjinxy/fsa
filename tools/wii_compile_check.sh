#!/bin/bash
# Compile every src/game unit with devkitPPC (Wii) and list what fails.
# usage: tools/wii_compile_check.sh [outdir]   (default: build/wii_check)
# Same -D/-I as cflags_game; wii/mwcc_compat.h supplies MWCC's intrinsics.
cd "$(dirname "$0")/.." || exit 1
out=${1:-build/wii_check}; mkdir -p "$out"
export PATH=$DEVKITPPC/bin:$PATH
ls src/game/*.cpp | xargs -P6 -I{} sh -c 'b=$(basename {} .cpp);
  powerpc-eabi-g++ -mrvl -DGEKKO -D__wii__ -DNDEBUG=1 -fpermissive -w -fno-exceptions -fno-rtti -std=gnu++17 \
  -include wii/mwcc_compat.h -Ilibs/sdk/include -Ilibs/sdk/msl_include -Iinclude -Isrc -Ibuild/G4SE01/include \
  -c {} -o '"$out"'/$b.o > '"$out"'/$b.log 2>&1 || echo "FAIL $b"' | sort
echo "compiled: $(ls "$out"/*.o | wc -l) of $(ls src/game/*.cpp | wc -l)"
# AT_ADDRESS variables must stay declarations: src/wii/hw_symbols.ld defines them at their addresses.
python3 -I tools/wii_hw_symbols.py --check "$out"
