#!/bin/sh
# usage: tests/wii_ds/run.sh download_station.nds [client.nds]
cd "$(dirname "$0")/../.." && mkdir -p build/wii_ds && cc -Wall -g -fsanitize=address,undefined tests/wii_ds/test.c src/wii/ds_image.c -o build/wii_ds/test && build/wii_ds/test "$1" "${2:-ds/fsa_client.nds}"
# the radio, against simulated DSes: how many download, how many play, tries
cc -O2 -w -fsigned-char -Itests/wii_ds/fake -Iinclude -Isrc/wii tests/wii_ds/flow.c src/wii/ds_image.c -o build/wii_ds/flow || exit 1
for t in "1 0 50" "1 3 10" "2 2 10" "3 1 10"; do build/wii_ds/flow $t & p="$p $!"; done
for i in $p; do wait $i || exit 1; done
# the pretend GBA (src/wii/ds_gba.c) against the game's checks
cc -O1 -g -w -fsanitize=address,undefined -DDS_TEST -Itests/wii_ds/fake -Iinclude tests/wii_ds/gba.c -o build/wii_ds/gba && build/wii_ds/gba
