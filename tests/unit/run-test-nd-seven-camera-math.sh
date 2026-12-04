#!/bin/sh
set -eu
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BIN="/tmp/test_nd_seven_camera_math"
cc -O2 -Wall -Wextra -Werror \
	-I"$ROOT/mods/nd/seven" \
	-I"$ROOT/mods/nd" \
	-I"$ROOT/external/nd-seven/include" \
	-I"$ROOT/external/nd-world/include" \
	-I"$ROOT/external/libareole/include" \
	-I"$ROOT/external/liblamina/include" \
	-I"$ROOT/external/libcorolla/include" \
	-I"$ROOT/external/libchaff/include" \
	-I"$ROOT/external/nd-mob/include" \
	-I"$ROOT/external/nd-mob-gl/include" \
	-I"$ROOT/include" \
	"$ROOT/tests/unit/test_nd_seven_camera_math.c" \
	"$ROOT/mods/nd/seven/nd_seven_camera_math.c" \
	"$ROOT/external/libareole/src/areole.c" \
	"$ROOT/external/libcorolla/src/corolla.c" \
	-lm -o "$BIN"
"$BIN"
rm -f "$BIN"
