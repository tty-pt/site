#!/bin/sh
set -eu
ROOT=$(CDPATH= cd -- "$(dirname "$0")/../.." && pwd)
BIN="/tmp/test_auth_cred_$$"
trap 'rm -f "$BIN"' EXIT
${CC:-clang} -std=c99 -Wall -Wextra -Werror -O2 \
	"$ROOT/tests/unit/test_auth_cred.c" \
	"$ROOT/mods/auth/auth_cred.c" \
	-o "$BIN"
"$BIN"
