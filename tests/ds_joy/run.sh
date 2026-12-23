#!/bin/bash
# The DS client's link core against the console's side of the protocol, on this PC.
# usage: tests/ds_joy/run.sh
set -e
root=$(cd "$(dirname "$0")/../.." && pwd); out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
gcc -std=c11 -O1 -g -Wall -Wextra -fsanitize=address,undefined -I"$root/ds/source" "$root/tests/ds_joy/test.c" "$root/ds/source/joy.c" -o "$out/t"
"$out/t"
