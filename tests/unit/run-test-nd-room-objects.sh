#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
BIN=$(mktemp /tmp/test_nd_room_objects.XXXXXX)
trap 'rm -f "$BIN"' EXIT

${CC:-cc} -std=c99 -O2 -Wall -Wextra -Werror \
	-I"$ROOT/mods/nd/seven" \
	-I"$ROOT/external/libchaff/include" \
	-I"$ROOT/external/nd-world/include" \
	-I"$ROOT/external/nd-seven/include" \
	-I"$ROOT/external/nd-plant/include" \
	"$ROOT/mods/nd/seven/nd_room_objects.c" \
	"$ROOT/mods/nd/seven/nd_flora_world.c" \
	"$ROOT/tests/unit/test_nd_room_objects.c" \
	-lm -o "$BIN"

"$BIN"
