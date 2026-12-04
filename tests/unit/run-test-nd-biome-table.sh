#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
BIN=$(mktemp /tmp/test_nd_biome_table.XXXXXX)
trap 'rm -f "$BIN"' EXIT

${CC:-cc} -std=c99 -O2 -Wall -Wextra -Werror \
	-I"$ROOT/mods/nd/seven" \
	-I"$ROOT/external/nd-world/include" \
	"$ROOT/tests/unit/test_nd_biome_table.c" \
	-lm -o "$BIN"

"$BIN"
