#!/bin/sh
set -eu

REPO_ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
TMPFILE=$(mktemp /tmp/test-man-XXXXXX)
trap 'rm -f "$TMPFILE"' EXIT INT TERM

echo "=== Testing man(7) parser ==="
clang -Wall -Wextra -Werror -I"$REPO_ROOT" \
	"$REPO_ROOT/mods/software/man.c" \
	"$REPO_ROOT/tests/unit/test-man.c" \
	-o "$TMPFILE"
"$TMPFILE" "$REPO_ROOT"
echo "man(7) parser tests: ALL PASS"
