#!/bin/sh
set -eu

. "$(dirname "$0")/common.sh"
unit_tmpdir

"$UNIT_CC" -std=c11 -O2 -Wall -Wextra -Werror \
	-I"$REPO_ROOT/mods/nd/seven" \
	-I"$REPO_ROOT/external/libchaff/include" \
	-I"$REPO_ROOT/external/nd-world/include" \
	-I"$REPO_ROOT/external/nd-seven/include" \
	-I"$REPO_ROOT/external/nd-plant/include" \
	-I"$REPO_ROOT/external/nd-stone/include" \
	-I"$REPO_ROOT/external/libcorolla/include" \
	-o "$UNIT_TMPDIR/test_nd_flora_world" \
	"$REPO_ROOT/tests/unit/test_nd_flora_world.c" \
	"$REPO_ROOT/mods/nd/seven/nd_flora_world.c" \
	"$REPO_ROOT/mods/nd/seven/nd_room_objects.c" \
	-lm -lpthread

"$UNIT_TMPDIR/test_nd_flora_world"
