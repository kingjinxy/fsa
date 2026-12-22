#!/bin/bash
# Host test of the CARD-to-file shim: replays the game's card calls against a temp directory.
set -e
cd "$(dirname "$0")/../.."
gcc -m32 -Wall -Wno-pointer-sign -Ilibs/sdk/include -Iinclude tests/wii_card/test.c src/wii/card_shim.c -o "${1:-/tmp}/wii_card_test"
"${1:-/tmp}/wii_card_test" "${1:-/tmp}"
