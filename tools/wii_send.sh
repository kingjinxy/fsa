#!/bin/sh
# Send a build to a Wii sitting in the Homebrew Channel; game files stay on its card.
# usage: tools/wii_send.sh wii-address [fsa.dol]
exec env WIILOAD="tcp:$1" "$DEVKITPRO/tools/bin/wiiload" "${2:-build/wii/card/apps/fsa/boot.dol}"
