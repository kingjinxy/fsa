#!/bin/sh
# -> build/wii_ds/apps/{fsa_ds_test,fsa_ds_test21}/boot.dol
cd "$(dirname "$0")/../../.." || exit 1
for v in "" 21; do
  out=build/wii_ds/apps/fsa_ds_test$v; mkdir -p $out
  "$DEVKITPPC/bin/powerpc-eabi-gcc" -mrvl -DGEKKO -mcpu=750 -meabi -mhard-float -O2 -Wall -fsigned-char ${v:+-DIOS21} \
    -I"$DEVKITPRO/libogc/include" -Iinclude -Isrc/wii tests/wii_ds/app/main.c src/wii/ds_host.c src/wii/ds_image.c \
    -Wl,--wrap=SYS_Report -L"$DEVKITPRO/libogc/lib/wii" -lfat -lwiiuse -lbte -logc -lm -o $out/fsa_ds_test.elf || exit 1
  "$DEVKITPRO/tools/bin/elf2dol" $out/fsa_ds_test.elf $out/boot.dol
done
