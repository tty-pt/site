#!/bin/sh
set -eu
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
TMPBIN="$(mktemp /tmp/test_nd_seven_boot.XXXXXX)"
trap 'rm -f "$TMPBIN"' EXIT
cc -Wall -Wextra -Werror -O2 \
	-I"$ROOT/mods/nd/seven" \
	"$ROOT/tests/unit/test_nd_seven_boot.c" \
	"$ROOT/mods/nd/seven/nd_seven_boot.c" \
	-o "$TMPBIN"
"$TMPBIN"
