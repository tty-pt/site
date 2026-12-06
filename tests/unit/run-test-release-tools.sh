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

cat > "$WS/bin/bark" <<'EOF'
#!/bin/sh
if [ "${MOCK_GH_MODE:-green}" = "fail" ]; then
	echo "MOCK_BARK_FAILED" >&2
	exit 1
fi
exit 0
EOF
chmod +x "$WS/bin/bark"
PATH="$WS/bin:$PATH"
export PATH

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

# --- 3. release-wave.sh plan & bump classification tests ---
mk_semver_repo() {
	name="$1"
	ver="$2"
	git init --bare -q "$WS/remotes/$name.git"
	mkdir -p "$WS/ext/$name/include" "$WS/ext/$name/src" "$WS/ext/$name/npm/include"
	git -C "$WS/ext/$name" init -q -b main
	git -C "$WS/ext/$name" config user.name test
	git -C "$WS/ext/$name" config user.email test@example.com
	git -C "$WS/ext/$name" remote add origin "$WS/remotes/$name.git"
	printf 'Name: %s\nVersion: %s\n' "$name" "$ver" > "$WS/ext/$name/$name.pc"
	cp "$WS/ext/$name/$name.pc" "$WS/ext/$name/npm/$name.pc"
	printf '{\n  "name": "@test/%s",\n  "version": "%s"\n}\n' "$name" "$ver" > "$WS/ext/$name/npm/package.json"
	printf 'int api_v1(void);\n' > "$WS/ext/$name/include/api.h"
	cp "$WS/ext/$name/include/api.h" "$WS/ext/$name/npm/include/api.h"
	printf 'int api_v1(void) { return 1; }\n' > "$WS/ext/$name/src/api.c"
	printf '## [%s] - 2026-12-01\n\n- init\n' "$ver" > "$WS/ext/$name/CHANGELOG.md"
	printf '# %s\n' "$name" > "$WS/ext/$name/README.md"
	git -C "$WS/ext/$name" add -A
	git -C "$WS/ext/$name" commit -q -m "init $name v$ver"
	git -C "$WS/ext/$name" tag -a "v$ver" -m "Release v$ver"
	git -C "$WS/ext/$name" push -q -u origin main "v$ver"
}

mk_semver_repo libdoc   1.2.0
mk_semver_repo libpatch 1.2.0
mk_semver_repo libminor 1.2.0

# libdoc: docs-only change
printf '\nmore docs\n' >> "$WS/ext/libdoc/README.md"
git -C "$WS/ext/libdoc" commit -q -am "docs: update README"

# libpatch: src-only change -> patch v1.2.1
printf 'int helper(void) { return 2; }\n' >> "$WS/ext/libpatch/src/api.c"
git -C "$WS/ext/libpatch" commit -q -am "fix: add internal helper"

# libminor: include/* change -> minor v1.3.0
printf 'int api_v2(void);\n' >> "$WS/ext/libminor/include/api.h"
git -C "$WS/ext/libminor" commit -q -am "feat: export api_v2"

cat > "$WS/scripts/release-dag-plan.tsv" <<'EOF'
0	libdoc	ext/libdoc	pc,npm,changelog
0	libpatch	ext/libpatch	pc,npm,changelog
1	libminor	ext/libminor	pc,npm,changelog
EOF

plan_out=$(RELEASE_DAG="$WS/scripts/release-dag-plan.tsv" sh "$WS/scripts/release-wave.sh" plan --porcelain)
if printf '%s\n' "$plan_out" | grep -q '^0	libdoc	'; then
	echo "FAIL: docs-only repo libdoc appeared in porcelain release plan" >&2
	exit 1
fi
printf '%s\n' "$plan_out" | grep -q '^0	libpatch	ext/libpatch	needs-bump	v1.2.0	v1.2.1	' || {
	echo "FAIL: expected libpatch needs-bump v1.2.0 -> v1.2.1, got: $plan_out" >&2
	exit 1
}
printf '%s\n' "$plan_out" | grep -q '^1	libminor	ext/libminor	needs-bump	v1.2.0	v1.3.0	' || {
	echo "FAIL: expected libminor needs-bump v1.2.0 -> v1.3.0, got: $plan_out" >&2
	exit 1
}
echo "PASS: release-wave.sh plan classifies docs-only, patch, and minor accurately"

# Dry-run bump with --allow-undocumented-api must NOT create tags or commits
RELEASE_DAG="$WS/scripts/release-dag-plan.tsv" sh "$WS/scripts/release-wave.sh" bump --allow-undocumented-api >/dev/null 2>&1
if [ -n "$(git -C "$WS/ext/libpatch" tag -l v1.2.1)" ]; then
	echo "FAIL: bump dry-run created tag v1.2.1!" >&2
	exit 1
fi
echo "PASS: release-wave.sh bump dry-run leaves repos untouched"

# Dirty repo must fail closed with exit 3 unless --allow-dirty
echo "dirty" >> "$WS/ext/libdoc/README.md"
set +e
RELEASE_DAG="$WS/scripts/release-dag-plan.tsv" sh "$WS/scripts/release-wave.sh" plan --allow-undocumented-api >/dev/null 2>&1
rc=$?
set -e
if [ "$rc" -ne 3 ]; then
	echo "FAIL: dirty repo returned exit $rc (expected 3)" >&2
	exit 1
fi
git -C "$WS/ext/libdoc" checkout -- README.md
echo "PASS: release-wave.sh plan fails closed on dirty repo (exit 3)"

# API change in libminor without README.md / CHANGELOG.md must fail closed (exit 4)
# BEFORE mutating even Wave 0 libpatch!
set +e
doc_err=$(RELEASE_DAG="$WS/scripts/release-dag-plan.tsv" sh "$WS/scripts/release-wave.sh" check-docs 2>&1)
rc=$?
set -e
if [ "$rc" -ne 4 ]; then
	echo "FAIL: check-docs on undocumented API change returned exit $rc (expected 4)" >&2
	exit 1
fi
printf '%s\n' "$doc_err" | grep -q 'README.md, CHANGELOG.md' || {
	echo "FAIL: check-docs diagnostic missing README.md, CHANGELOG.md: $doc_err" >&2
	exit 1
}
set +e
RELEASE_DAG="$WS/scripts/release-dag-plan.tsv" sh "$WS/scripts/release-wave.sh" bump --apply >/dev/null 2>&1
rc=$?
set -e
if [ "$rc" -ne 4 ]; then
	echo "FAIL: bump --apply on undocumented API change returned exit $rc (expected 4)" >&2
	exit 1
fi
if [ -n "$(git -C "$WS/ext/libpatch" tag -l v1.2.1)" ] || [ -n "$(git -C "$WS/ext/libminor" tag -l v1.3.0)" ]; then
	echo "FAIL: bump --apply mutated repos despite exit-4 API-doc failure!" >&2
	exit 1
fi
echo "PASS: undocumented API change fails closed (exit 4) before mutating any repo"

# Bypass flag --allow-undocumented-api must succeed on check-docs
RELEASE_DAG="$WS/scripts/release-dag-plan.tsv" sh "$WS/scripts/release-wave.sh" check-docs --allow-undocumented-api >/dev/null 2>&1
echo "PASS: --allow-undocumented-api explicitly bypasses API-doc gate"

# Update libminor README.md + CHANGELOG.md (## [Unreleased]) and add libminor_pre (pre-written ## [1.3.0])
printf '\n## API\n- `api_v2()` added.\n' >> "$WS/ext/libminor/README.md"
cat > "$WS/ext/libminor/CHANGELOG.md" <<'EOF'
# Changelog

## [Unreleased]

### Added
- Exported `api_v2()` in `include/api.h`.

## [1.2.0] - 2026-12-01

- init
EOF
git -C "$WS/ext/libminor" commit -q -am "docs: document api_v2 in README and CHANGELOG"

mk_semver_repo libminor_pre 1.2.0
printf 'int api_v2(void);\n' >> "$WS/ext/libminor_pre/include/api.h"
printf '\n## API\n- `api_v2()` added.\n' >> "$WS/ext/libminor_pre/README.md"
cat > "$WS/ext/libminor_pre/CHANGELOG.md" <<'EOF'
# Changelog

## [1.3.0] - 2026-12-05

### Added
- Hand-curated `api_v2()` documentation.

## [1.2.0] - 2026-12-01

- init
EOF
git -C "$WS/ext/libminor_pre" commit -q -am "feat: export api_v2 with docs"
printf 'staged.pc\n' > "$WS/ext/libminor_pre/npm/.gitignore"
git -C "$WS/ext/libminor_pre" add npm/.gitignore
git -C "$WS/ext/libminor_pre" commit -q -m "chore: ignore staged npm pc"
printf 'Name: libminor_pre\nVersion: 1.2.0\n' > "$WS/ext/libminor_pre/npm/staged.pc"
printf '1\tlibminor_pre\text/libminor_pre\tpc,npm,changelog\n' >> "$WS/scripts/release-dag-plan.tsv"

# Now check-docs and live bump --apply must pass cleanly
RELEASE_DAG="$WS/scripts/release-dag-plan.tsv" sh "$WS/scripts/release-wave.sh" check-docs >/dev/null
RELEASE_DAG="$WS/scripts/release-dag-plan.tsv" sh "$WS/scripts/release-wave.sh" bump --apply >/dev/null

# Assert every bumped repo committed its changes cleanly (no dirty files left behind)
for pair in "libpatch:v1.2.1" "libminor:v1.3.0" "libminor_pre:v1.3.0"; do
	r="${pair%%:*}"
	t="${pair#*:}"
	st=$(git -C "$WS/ext/$r" status --porcelain)
	if [ -n "$st" ]; then
		echo "FAIL: $r has uncommitted changes after bump --apply: $st" >&2
		exit 1
	fi
	subj=$(git -C "$WS/ext/$r" log -1 --format=%s)
	if [ "$subj" != "chore(release): $t" ]; then
		echo "FAIL: $r HEAD commit is '$subj' (expected 'chore(release): $t')" >&2
		exit 1
	fi
	[ "$(git -C "$WS/ext/$r" describe --tags --exact-match HEAD)" = "$t" ]
done

grep -q '^Version: 1.2.1$' "$WS/ext/libpatch/libpatch.pc"
grep -q '^Version: 1.2.1$' "$WS/ext/libpatch/npm/libpatch.pc"
grep -q '"version": "1.2.1"' "$WS/ext/libpatch/npm/package.json"
grep -q '^## \[1.2.1\]' "$WS/ext/libpatch/CHANGELOG.md"
sh "$ROOT/scripts/release-preflight.sh" --changelog-file "$WS/ext/libpatch/CHANGELOG.md" >/dev/null

# libminor: ## [Unreleased] must be promoted to ## [1.3.0] preserving curated notes without duplication
grep -q '^Version: 1.3.0$' "$WS/ext/libminor/libminor.pc"
grep -q '"version": "1.3.0"' "$WS/ext/libminor/npm/package.json"
cmp -s "$WS/ext/libminor/include/api.h" "$WS/ext/libminor/npm/include/api.h"
grep -q 'Exported `api_v2()`' "$WS/ext/libminor/CHANGELOG.md"
if grep -qi '\[unreleased\]' "$WS/ext/libminor/CHANGELOG.md"; then
	echo "FAIL: [Unreleased] was not promoted in libminor/CHANGELOG.md" >&2
	exit 1
fi
[ "$(grep -c '^## \[1\.3\.0\]' "$WS/ext/libminor/CHANGELOG.md")" -eq 1 ]
sh "$ROOT/scripts/release-preflight.sh" --changelog-file "$WS/ext/libminor/CHANGELOG.md" >/dev/null

# libminor_pre: pre-written ## [1.3.0] must be preserved verbatim with zero duplication
grep -q 'Hand-curated `api_v2()`' "$WS/ext/libminor_pre/CHANGELOG.md"
[ "$(grep -c '^## \[1\.3\.0\]' "$WS/ext/libminor_pre/CHANGELOG.md")" -eq 1 ]
if git -C "$WS/ext/libminor_pre" ls-files --error-unmatch npm/staged.pc >/dev/null 2>&1; then
	echo "FAIL: gitignored npm/staged.pc must not be staged by bump --apply" >&2
	exit 1
fi
sh "$ROOT/scripts/release-preflight.sh" --changelog-file "$WS/ext/libminor_pre/CHANGELOG.md" >/dev/null
echo "PASS: release-wave.sh bump --apply commits cleanly, promotes [Unreleased], preserves pre-written versions, updates .pc/package.json/npm-include, and tags release commit"

# Push waves and verify annotated tags peel cleanly so plan/push become idempotent no-ops
RELEASE_DAG="$WS/scripts/release-dag-plan.tsv" sh "$WS/scripts/release-wave.sh" push --wave 0 --apply --no-wait --no-gh >/dev/null
RELEASE_DAG="$WS/scripts/release-dag-plan.tsv" sh "$WS/scripts/release-wave.sh" push --wave 1 --apply --no-wait --no-gh >/dev/null
post_plan=$(RELEASE_DAG="$WS/scripts/release-dag-plan.tsv" sh "$WS/scripts/release-wave.sh" plan --porcelain)
if [ -n "$post_plan" ]; then
	echo "FAIL: expected empty plan after pushing annotated tags, got: $post_plan" >&2
	exit 1
fi
push_noop=$(RELEASE_DAG="$WS/scripts/release-dag-plan.tsv" sh "$WS/scripts/release-wave.sh" push --wave 1 --no-wait --no-gh)
if printf '%s\n' "$push_noop" | grep -q 'would push'; then
	echo "FAIL: annotated tag push was not idempotent: $push_noop" >&2
	exit 1
fi
echo "PASS: annotated tag push + remote_tag_commit peeling are idempotent"

# Verify --republish queues already-pushed tags without pushing git again
repub_dry=$(RELEASE_DAG="$WS/scripts/release-dag-plan.tsv" sh "$WS/scripts/release-wave.sh" push --wave 1 --republish --no-wait --no-gh)
printf '%s\n' "$repub_dry" | grep -q 'would resume publish libminor v1.3.0 (republish)' || {
	echo "FAIL: --republish did not queue libminor v1.3.0: $repub_dry" >&2
	exit 1
}
echo "PASS: --republish queues already-pushed tags cleanly"

# Verify live-state resume detects pushed-but-unpublished tags (e.g. mid-wave failure recovery)
cat > "$WS/bin/curl" <<'EOF'
#!/bin/sh
# Simulate libminor published on npm (1.3.0) while libminor_pre is still unpublished
case "$*" in
  *libminor_pre*) exit 22 ;;
  *libminor*) printf '{"versions":{"1.3.0":{}}}\n'; exit 0 ;;
  *) exit 22 ;;
esac
EOF
chmod +x "$WS/bin/curl"
resume_dry=$(RELEASE_DAG="$WS/scripts/release-dag-plan.tsv" sh "$WS/scripts/release-wave.sh" push --wave 1 --no-wait --no-mac)
printf '%s\n' "$resume_dry" | grep -q 'OK   libminor ' || {
	echo "FAIL: already-live libminor should be OK, got: $resume_dry" >&2
	exit 1
}
printf '%s\n' "$resume_dry" | grep -q 'would resume publish libminor_pre v1.3.0 (live=unpublished)' || {
	echo "FAIL: unpublished libminor_pre should be resumed, got: $resume_dry" >&2
	exit 1
}
rm -f "$WS/bin/curl"
echo "PASS: live-state resume skips published repos and resumes unpublished tags"

echo "run-test-release-tools: ALL PASS"
