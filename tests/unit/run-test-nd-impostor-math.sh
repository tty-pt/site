#!/bin/sh
set -eu
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
TMPBIN="$(mktemp /tmp/test_nd_impostor_math.XXXXXX)"
trap 'rm -f "$TMPBIN"' EXIT
cc -Wall -Wextra -Werror -O2 \
	-I"$ROOT/mods/nd/seven" \
	-I"$ROOT/external/nd-plant/include" \
	"$ROOT/tests/unit/test_nd_impostor_math.c" \
	"$ROOT/mods/nd/seven/nd_seven_impostor_math.c" \
	-lm \
	-o "$TMPBIN"
"$TMPBIN"
