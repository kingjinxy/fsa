#!/bin/bash
# Link the port: tools/wii_compile_check.sh's objects, with the Dolphin->libogc renames applied to
# the game and engine objects and the game's main renamed to game_main.
# usage: tools/wii_link.sh objdir   ->  objdir/fsa.elf and objdir/fsa.dol
set -e
cd "$(dirname "$0")/.."; O=$1; export PATH=$DEVKITPPC/bin:$DEVKITPRO/tools/bin:$PATH
rm -rf "$O/link"; mkdir -p "$O/link"
sed -n 's/^#define \(\w\+\) \(\w\+\)$/\1 \2/p' include/wii/dolphin_compat_names.h > "$O/link/renames"
# a name our own objects define is not renamed: the shim is the implementation
powerpc-eabi-nm --defined-only -j "$O"/shim/*.o "$O"/*.o "$O"/jsystem/*.o "$O"/srcjsystem/*.o 2>/dev/null | sort -u > "$O/link/defined"
awk 'NR==FNR { own[$1]=1; next } !($1 in own)' "$O/link/defined" "$O/link/renames" > "$O/link/renames.0"
mv "$O/link/renames.0" "$O/link/renames"
echo "main game_main" >> "$O/link/renames"
# objcopy takes one source per target: any further name for the same function is a linker alias.
aliases=$(awk '{ if (seen[$2]++) printf "-Wl,--defsym=%s=%s ", $1, $2 }' "$O/link/renames")
awk '!seen[$2]++' "$O/link/renames" > "$O/link/renames.1"
for d in . jsystem srcjsystem; do
  for f in "$O"/$d/*.o; do powerpc-eabi-objcopy --redefine-syms="$O/link/renames.1" "$f" "$O/link/$(basename "$d" | tr . g)_$(basename "$f")"; done
done
powerpc-eabi-g++ -DGEKKO -mrvl -mcpu=750 -meabi -mhard-float -fno-exceptions -fno-rtti -Wl,--wrap=PAD_Read,--wrap=__libogc_panic,--wrap=SYS_Report,--wrap=VIDEO_Configure,--wrap=LCStoreBlocks,--wrap=LCQueueWait,--wrap=GX_CopyDisp,--wrap=GX_SetCopyFilter,--wrap=GBAReset,--wrap=GBAGetStatus,--wrap=GBARead,--wrap=GBAWrite,--wrap=GBAJoyBoot,--wrap=KMutexUnlock,--wrap=KCondVarWait,--wrap=KIrqDispatch \
  "$O"/link/*.o "$O"/shim/*.o -T src/wii/hw_symbols.ld -T rvl.ld $aliases -Wl,-Map,"$O/fsa.map" \
  -L$DEVKITPRO/libogc/lib/wii -lfat -lwiiuse -lbte -logc -lm -o "$O/fsa.elf"
# A weak declaration nothing defines links silently as a call to nowhere. (A pure virtual call
# crashes on the GameCube too.)
weak=$(comm -23 <(powerpc-eabi-nm "$O"/link/*.o "$O"/shim/*.o | awk '$1=="w"||$1=="v"{print $2}' | sort -u) \
  <(powerpc-eabi-nm "$O/fsa.elf" | awk 'NF==3{print $3}' | sort -u) | grep -vx __cxa_pure_virtual || true)
[ -z "$weak" ] || { echo "undefined weak references: $weak"; exit 1; }
elf2dol "$O/fsa.elf" "$O/fsa.dol"
powerpc-eabi-size "$O/fsa.elf"
