#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
BIN=$(mktemp /tmp/test_nd_seven_scene.XXXXXX)
trap 'rm -f "$BIN"' EXIT

cc -O2 -Wall -Wextra -Werror \
	-I"$ROOT/mods/nd/seven" \
	-I"$ROOT/external/nd-mob-gl/include" \
	-I"$ROOT/external/nd-mob/include" \
	-I"$ROOT/external/nd-plant/include" \
	-I"$ROOT/external/nd-seven/include" \
	-I"$ROOT/external/nd-world/include" \
	-I"$ROOT/external/libcorolla/include" \
	-I"$ROOT/external/libchaff/include" \
	"$ROOT/mods/nd/seven/nd_seven_scene.c" \
	"$ROOT/tests/unit/test_nd_seven_scene.c" \
	-lm -o "$BIN"
"$BIN"
