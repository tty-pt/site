#!/bin/sh
# tests/unit/run-test-squash-guards.sh — Unit tests for hardened scripts/squash-since.sh
# (protects .business / patent_sealed repos, skips archived repos, verifies tree identity).
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
TMP=$(mktemp -d "${TMPDIR:-/tmp}/test-squash-guards.XXXXXX")
trap 'rm -rf "$TMP"' EXIT

git_cfg() {
	git -C "$1" config user.name test
	git -C "$1" config user.email test@example.com
}

mk_sub() {
	dir="$1"
	mkdir -p "$dir"
	git -C "$dir" init -q -b main
	git_cfg "$dir"
	echo "base" > "$dir/a.txt"
	git -C "$dir" add a.txt
	git -C "$dir" commit -q -m "base"
}

mk_sub "$TMP/remotes/pub"
mk_sub "$TMP/remotes/arch"
mk_sub "$TMP/remotes/biz"

WS="$TMP/site"
mkdir -p "$WS/scripts"
git -C "$WS" init -q -b main
git_cfg "$WS"
cp "$ROOT/scripts/squash-since.sh" "$WS/scripts/squash-since.sh"
chmod +x "$WS/scripts/squash-since.sh"

git -C "$WS" -c protocol.file.allow=always submodule add -q "$TMP/remotes/pub" external/pub
git -C "$WS" -c protocol.file.allow=always submodule add -q "$TMP/remotes/arch" external/arch
git -C "$WS" -c protocol.file.allow=always submodule add -q "$TMP/remotes/biz" .business

cat > "$WS/scripts/release-dag.tsv" <<'EOF'
0	pub	external/pub	changelog
-	arch	external/arch	archived,changelog
1	site	.	root,changelog
EOF
echo "root-base" > "$WS/root.txt"
git -C "$WS" add .
git -C "$WS" commit -q -m "base snapshot"
BASE_REF=$(git -C "$WS" rev-parse HEAD)

# Make 2 commits in each submodule + 2 commits in root
for s in external/pub external/arch .business; do
	git_cfg "$WS/$s"
	echo "c1" >> "$WS/$s/a.txt"
	git -C "$WS/$s" commit -q -am "c1 in $s"
	echo "c2" >> "$WS/$s/a.txt"
	git -C "$WS/$s" commit -q -am "c2 in $s"
done

echo "root-1" >> "$WS/root.txt"
git -C "$WS" add external/pub external/arch .business root.txt
git -C "$WS" commit -q -m "root c1"
echo "root-2" >> "$WS/root.txt"
git -C "$WS" add root.txt
git -C "$WS" commit -q -m "root c2"

PUB_TREE_BEFORE=$(git -C "$WS/external/pub" rev-parse HEAD^{tree})
BIZ_HEAD_BEFORE=$(git -C "$WS/.business" rev-parse HEAD)
ARCH_HEAD_BEFORE=$(git -C "$WS/external/arch" rev-parse HEAD)
ROOT_HEAD_BEFORE=$(git -C "$WS" rev-parse HEAD)

# 1. Dry-run must leave everything untouched and print skip notices
out=$(cd "$WS" && bash scripts/squash-since.sh "$BASE_REF" --dry-run)
printf '%s\n' "$out" | grep -q '\[skip-protected\] \.business' || { echo "FAIL: .business not skipped as protected"; exit 1; }
printf '%s\n' "$out" | grep -q '\[skip-archived\] external/arch' || { echo "FAIL: external/arch not skipped as archived"; exit 1; }
[ "$(git -C "$WS" rev-parse HEAD)" = "$ROOT_HEAD_BEFORE" ] || { echo "FAIL: dry-run mutated root HEAD"; exit 1; }
echo "PASS: squash-since.sh --dry-run skips protected & archived repos without mutating"

# 2. Real squash in fixture: pub squashed & tree-identical, .business & arch untouched
(cd "$WS" && bash scripts/squash-since.sh "$BASE_REF" >/dev/null)

PUB_TREE_AFTER=$(git -C "$WS/external/pub" rev-parse HEAD^{tree})
PUB_COUNT_AFTER=$(git -C "$WS/external/pub" rev-list --count HEAD)
BIZ_HEAD_AFTER=$(git -C "$WS/.business" rev-parse HEAD)
ARCH_HEAD_AFTER=$(git -C "$WS/external/arch" rev-parse HEAD)
ROOT_COUNT_AFTER=$(git -C "$WS" rev-list --count "${BASE_REF}..HEAD")

[ "$PUB_TREE_AFTER" = "$PUB_TREE_BEFORE" ] || { echo "FAIL: pub tree changed!"; exit 1; }
[ "$PUB_COUNT_AFTER" -eq 2 ] || { echo "FAIL: pub commit count expected 2 (base+squashed), got $PUB_COUNT_AFTER"; exit 1; }
[ "$BIZ_HEAD_AFTER" = "$BIZ_HEAD_BEFORE" ] || { echo "FAIL: .business history was modified!"; exit 1; }
[ "$ARCH_HEAD_AFTER" = "$ARCH_HEAD_BEFORE" ] || { echo "FAIL: archived repo history was modified!"; exit 1; }
[ "$ROOT_COUNT_AFTER" -eq 1 ] || { echo "FAIL: root commit count since base expected 1, got $ROOT_COUNT_AFTER"; exit 1; }
git -C "$WS" diff --ignore-submodules=all --quiet "$ROOT_HEAD_BEFORE" HEAD || { echo "FAIL: root file diff!"; exit 1; }

echo "PASS: squash-since.sh squashed public repo with verified tree identity and preserved private & archived repos"
echo "run-test-squash-guards: ALL PASS"
