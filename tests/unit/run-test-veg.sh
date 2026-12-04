#!/bin/sh
set -eu
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
BIN=$(mktemp /tmp/test_veg.XXXXXX)
trap 'rm -f "$BIN"' EXIT
cc -std=c11 -Wall -Wextra -Werror -O2 \
	-I"$ROOT/mods/nd/seven" \
	"$ROOT/tests/unit/test_veg.c" -lm -o "$BIN"
"$BIN"
