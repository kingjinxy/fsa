#!/bin/sh
# Lay out an SD card for the Homebrew Channel: copy the contents of build/wii/card to the card's root.
# usage: tools/wii_package.sh objdir   (after tools/wii_link.sh objdir; game files come from orig/)
# The result holds the game's files: never commit or share it.
set -e
cd "$(dirname "$0")/.."; card=build/wii/card
rm -rf "$card"; mkdir -p "$card/apps/fsa" "$card/fsa/sys"
cp "$1/fsa.dol" "$card/apps/fsa/boot.dol"
cp orig/sys/fst.bin orig/sys/boot.bin "$card/fsa/sys/"
cp -r orig/files "$card/fsa/files"
touch "$card/fsa/netlog" # test build: log over Wi-Fi (src/wii/diag.c); delete to turn off
[ -z "$LOCKSTEP" ] || touch "$card/fsa/record" # log for tools/lockstep.py
cat > "$card/apps/fsa/meta.xml" <<XML
<?xml version="1.0" encoding="UTF-8"?>
<app version="1">
  <name>Four Swords Adventures</name>
  <coder>personal port</coder>
  <version>$(git rev-parse --short HEAD)</version>
  <short_description>Test build</short_description>
</app>
XML
du -sh "$card"
