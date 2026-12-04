#!/bin/sh
# tests/unit/run-test-mk-guards.sh — Unit tests for libstele/mk/include.mk INSTALL_BIN safety guard.
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
MK_DIR="$ROOT/external/libstele/mk"
TMP=$(mktemp -d "${TMPDIR:-/tmp}/test-mk-guards.XXXXXX")
trap 'rm -rf "$TMP"' EXIT

mkdir -p "$TMP/proj/src" "$TMP/proj/include" "$TMP/dest"
cat > "$TMP/proj/src/test.c" <<'EOF'
int main(void) { return 0; }
EOF
cp "$TMP/proj/src/test.c" "$TMP/proj/src/mytool.c"

run_case() {
	mk_cmd="$1"
	bin_name="$2"
	expect="$3" # pass | fail
	dest="$TMP/dest/${mk_cmd}-${bin_name:-empty}"
	rm -rf "$dest"
	mkdir -p "$dest"

	cat > "$TMP/proj/Makefile" <<EOF
all = ${bin_name:-mytool}
INSTALL_BIN := ${bin_name}
MPATH := $MK_DIR
include $MK_DIR/include.mk
EOF

	if (cd "$TMP/proj" && "$mk_cmd" clean >/dev/null 2>&1 || true; cd "$TMP/proj" && "$mk_cmd" DESTDIR="$dest" PREFIX=/usr/local all install >/dev/null 2>&1); then
		rc=0
	else
		rc=1
	fi

	if [ "$expect" = "fail" ]; then
		if [ "$rc" -eq 0 ]; then
			echo "FAIL [$mk_cmd]: INSTALL_BIN='$bin_name' unexpectedly succeeded" >&2
			exit 1
		fi
		if [ -e "$dest/usr/local/bin/$bin_name" ]; then
			echo "FAIL [$mk_cmd]: forbidden binary was installed into $dest/usr/local/bin/$bin_name" >&2
			exit 1
		fi
		echo "PASS [$mk_cmd]: INSTALL_BIN='$bin_name' refused cleanly"
	else
		if [ "$rc" -ne 0 ]; then
			echo "FAIL [$mk_cmd]: INSTALL_BIN='$bin_name' unexpectedly failed" >&2
			exit 1
		fi
		if [ -n "$bin_name" ] && [ ! -x "$dest/usr/local/bin/$bin_name" ]; then
			echo "FAIL [$mk_cmd]: expected binary $dest/usr/local/bin/$bin_name missing" >&2
			exit 1
		fi
		echo "PASS [$mk_cmd]: INSTALL_BIN='$bin_name' installed cleanly"
	fi
}

MAKES="make"
if command -v bmake >/dev/null 2>&1; then
	MAKES="$MAKES bmake"
fi

for m in $MAKES; do
	run_case "$m" "test" "fail"
	run_case "$m" "sh" "fail"
	run_case "$m" "mytool" "pass"
	run_case "$m" "" "pass"
done

echo "run-test-mk-guards: ALL PASS"
