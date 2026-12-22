#!/bin/bash
# Host test of the movie-audio resampler.
set -e
cd "$(dirname "$0")/../.."
gcc -O2 -Wall -Iinclude tests/wii_resample/test.c -lm -o "${1:-/tmp}/wii_resample_test"
"${1:-/tmp}/wii_resample_test"
