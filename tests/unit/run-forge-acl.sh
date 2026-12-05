#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
BIN="/tmp/test_forge_acl_$$"
trap 'rm -f "$BIN"' EXIT
${CC:-clang} -std=c99 -Wall -Wextra -Werror -O2 \
	"$ROOT/tests/unit/test_forge_acl.c" \
	"$ROOT/mods/forge/forge_acl.c" \
	-o "$BIN"
"$BIN"
