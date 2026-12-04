#!/bin/sh
# tests/unit/run-test-release-tools.sh — Unit tests for release-preflight.sh CHANGELOG
# SemVer validation and release-wave.sh wave gating (using temp git remotes + mock gh).
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
TMP=$(mktemp -d "${TMPDIR:-/tmp}/test-release-tools.XXXXXX")
trap 'rm -rf "$TMP"' EXIT

# --- 1. CHANGELOG.md SemVer ordering tests ---
cat > "$TMP/good.md" <<'EOF'
# Changelog
## [Unreleased]
- wip
## [1.4.4] - 2026-12-03
- fix
## [1.4.3] - 2026-12-01
- init
EOF

cat > "$TMP/reversed.md" <<'EOF'
# Changelog
## [1.4.3] - 2026-12-01
## [1.4.4] - 2026-12-03
EOF

cat > "$TMP/bad-unreleased.md" <<'EOF'
# Changelog
## [1.0.0] - 2026-12-01
## [Unreleased]
EOF

sh "$ROOT/scripts/release-preflight.sh" --changelog-file "$TMP/good.md" >/dev/null
echo "PASS: valid descending CHANGELOG accepted"

if sh "$ROOT/scripts/release-preflight.sh" --changelog-file "$TMP/reversed.md" >/dev/null 2>&1; then
	echo "FAIL: reversed CHANGELOG was not rejected" >&2
	exit 1
fi
echo "PASS: reversed CHANGELOG rejected"

if sh "$ROOT/scripts/release-preflight.sh" --changelog-file "$TMP/bad-unreleased.md" >/dev/null 2>&1; then
	echo "FAIL: misplaced [Unreleased] CHANGELOG was not rejected" >&2
	exit 1
fi
echo "PASS: misplaced [Unreleased] CHANGELOG rejected"

# --- 2. release-wave.sh dry-run, red-halt, and green-advance tests ---
WS="$TMP/ws"
mkdir -p "$WS/scripts" "$WS/remotes" "$WS/bin"
cp "$ROOT/scripts/release-wave.sh" "$WS/scripts/release-wave.sh"
chmod +x "$WS/scripts/release-wave.sh"

mk_repo() {
	name="$1"
	git init --bare -q "$WS/remotes/$name.git"
	mkdir -p "$WS/ext/$name"
	git -C "$WS/ext/$name" init -q -b main
	git -C "$WS/ext/$name" config user.name test
	git -C "$WS/ext/$name" config user.email test@example.com
	git -C "$WS/ext/$name" remote add origin "$WS/remotes/$name.git"
	echo "v1" > "$WS/ext/$name/file.txt"
	git -C "$WS/ext/$name" add file.txt
	git -C "$WS/ext/$name" commit -q -m "init $name"
	git -C "$WS/ext/$name" push -q -u origin main
	echo "v2" > "$WS/ext/$name/file.txt"
	git -C "$WS/ext/$name" commit -q -am "release v1.0.0"
	git -C "$WS/ext/$name" tag v1.0.0
}

mk_repo libalpha
mk_repo libbeta

cat > "$WS/scripts/release-dag.tsv" <<'EOF'
0	libalpha	ext/libalpha	changelog
1	libbeta	ext/libbeta	changelog
EOF

cat > "$WS/bin/mock-gh" <<'EOF'
#!/bin/sh
if [ "$1" = "run" ] && [ "$2" = "list" ]; then
	if [ "${MOCK_GH_MODE:-green}" = "fail" ]; then
		echo '[{"status":"completed","conclusion":"failure","databaseId":42}]'
	else
		echo '[{"status":"completed","conclusion":"success","databaseId":99}]'
	fi
	exit 0
fi
if [ "$1" = "run" ] && [ "$2" = "view" ]; then
	echo "MOCK_FAILED_JOB_LOG"
	exit 0
fi
exit 0
EOF
chmod +x "$WS/bin/mock-gh"

# 2a. Dry-run must NOT push anything
GH_CMD="$WS/bin/mock-gh" sh "$WS/scripts/release-wave.sh" push --wave 0 >/dev/null
if [ -n "$(git -C "$WS/remotes/libalpha.git" tag -l v1.0.0)" ]; then
	echo "FAIL: dry-run pushed tag v1.0.0!" >&2
	exit 1
fi
echo "PASS: release-wave.sh push dry-run leaves remote untouched"

# 2b. Red wave 0 must halt before wave 1 is pushed
if MOCK_GH_MODE=fail GH_CMD="$WS/bin/mock-gh" sh "$WS/scripts/release-wave.sh" advance --from 0 --to 1 --apply --poll 1 --timeout 5 >/dev/null 2>&1; then
	echo "FAIL: release-wave.sh advance did not halt on red wave 0" >&2
	exit 1
fi
if [ -n "$(git -C "$WS/remotes/libbeta.git" tag -l v1.0.0)" ]; then
	echo "FAIL: wave 1 (libbeta) was pushed despite wave 0 failure!" >&2
	exit 1
fi
echo "PASS: release-wave.sh advance halted on red wave 0 without pushing wave 1"

# 2c. Green advance pushes wave 1 cleanly
MOCK_GH_MODE=green GH_CMD="$WS/bin/mock-gh" sh "$WS/scripts/release-wave.sh" advance --from 0 --to 1 --apply --poll 1 --timeout 5 >/dev/null
if [ -z "$(git -C "$WS/remotes/libbeta.git" tag -l v1.0.0)" ]; then
	echo "FAIL: wave 1 (libbeta) tag v1.0.0 was not pushed on green advance" >&2
	exit 1
fi
echo "PASS: release-wave.sh advance pushed wave 1 after wave 0 green"

echo "run-test-release-tools: ALL PASS"
