#!/bin/sh
set -eu
ROOT="$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)"
BIN="$(mktemp "${TMPDIR:-/tmp}/test_forge_hl.XXXXXX")"
trap 'rm -f "$BIN"' EXIT
clang -std=c99 -Wall -Wextra -Werror -O2 \
	-I"$ROOT/mods/forge" \
	-o "$BIN" \
	"$ROOT/tests/unit/test_forge_hl.c" \
	"$ROOT/mods/forge/forge_hl.c"
"$BIN"
