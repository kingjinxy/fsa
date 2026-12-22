#!/bin/bash
# Host test of the DVD shim against the extracted disc in orig/ (sys/ and files/).
set -e
cd "$(dirname "$0")/../.."
W=${1:-/tmp}; mkdir -p "$W/nofiles"; cp -r orig/sys "$W/nofiles/"
gcc -m32 -Wall -Wno-pointer-sign -pthread -Ilibs/sdk/include -Iinclude tests/wii_dvd/test.c src/wii/dvd_shim.c -o "$W/wii_dvd_test"
"$W/wii_dvd_test" "$PWD/orig" "$W/nofiles"
