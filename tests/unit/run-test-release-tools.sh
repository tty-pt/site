#!/bin/sh
# tests/unit/run-test-release-tools.sh — Unit tests for release-preflight.sh CHANGELOG
# SemVer validation and release-wave.sh wave gating (using temp git remotes + mock gh).
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
TMP=$(mktemp -d "${TMPDIR:-/tmp}/test-release-tools.XXXXXX")
trap 'rm -rf "$TMP"' EXIT
export RELEASE_SSH_CTL=0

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

# --- 4. Phase 2: Wave-batch publishing (--defer-indexed + --batch) ---
mkdir -p "$WS/mock-ci/bin"
cat > "$WS/mock-ci/bin/ttypt-pkg-publish" <<'EOF'
#!/bin/sh
fmt=""
batch=0
while [ $# -gt 0 ]; do
	case "$1" in
		--batch)  batch=1; shift ;;
		--format) fmt="$2"; shift 2 ;;
		*)        shift ;;
	esac
done
printf 'batch=%s format=%s\n' "$batch" "$fmt" >> "$MOCK_BATCH_LOG"
exit 0
EOF
chmod +x "$WS/mock-ci/bin/ttypt-pkg-publish"

cat > "$WS/bin/bark" <<'EOF'
#!/bin/sh
if [ "${MOCK_GH_MODE:-green}" = "fail" ]; then
	echo "MOCK_BARK_FAILED" >&2
	exit 1
fi
repo=""
out=""
defer=0
finalize=0
trigger_mac=0
while [ $# -gt 0 ]; do
	case "$1" in
		--repo)          repo=$(basename "$2"); shift 2 ;;
		--out)           out="$2"; shift 2 ;;
		--defer-indexed) defer=1; shift ;;
		--finalize-npm)  finalize=1; shift ;;
		--trigger-mac)   trigger_mac=1; shift ;;
		*)               shift ;;
	esac
done
if [ -n "${MOCK_BARK_LOG:-}" ]; then
	printf 'repo=%s defer=%s finalize=%s trigger_mac=%s out=%s\n' "$repo" "$defer" "$finalize" "$trigger_mac" "$out" >> "$MOCK_BARK_LOG"
fi
if [ -n "$out" ] && [ "$defer" -eq 1 ]; then
	mkdir -p "$out/${repo}-deb-amd64" "$out/${repo}-rpm-x86_64" "$out/bark-open/${repo}"
	printf 'deb' > "$out/${repo}-deb-amd64/${repo}.deb"
	printf 'rpm' > "$out/${repo}-rpm-x86_64/${repo}.rpm"
	printf '{"version":"1.3.0"}\n' > "$out/bark-open/${repo}/manifest.json"
fi
if [ -n "${MOCK_W1_SIGNAL:-}" ] && [ "$repo" = "libmac1" ] && [ "$finalize" -eq 0 ]; then
	touch "$MOCK_W1_SIGNAL"
fi
exit 0
EOF
chmod +x "$WS/bin/bark"

# Wave 1 has 2 repos (libminor, libminor_pre): batch mode must invoke ttypt-pkg-publish --batch once per present format
: > "$WS/batch-calls.log"
: > "$WS/bark-calls.log"
MOCK_BATCH_LOG="$WS/batch-calls.log" MOCK_BARK_LOG="$WS/bark-calls.log" \
	BARK_CI_DIR="$WS/mock-ci" RELEASE_DAG="$WS/scripts/release-dag-plan.tsv" \
	sh "$WS/scripts/release-wave.sh" push --wave 1 --apply --republish --no-wait --no-gh >/dev/null

[ "$(grep -c 'defer=1' "$WS/bark-calls.log")" -eq 2 ] || {
	echo "FAIL: expected 2 repos with --defer-indexed, got: $(cat "$WS/bark-calls.log")" >&2; exit 1
}
for bf in deb rpm bark-open; do
	[ "$(grep -c "^batch=1 format=${bf}$" "$WS/batch-calls.log")" -eq 1 ] || {
		echo "FAIL: expected exactly 1 batch publish for $bf, got: $(cat "$WS/batch-calls.log")" >&2; exit 1
	}
done
if grep -q 'format=apk' "$WS/batch-calls.log"; then
	echo "FAIL: unexpected batch publish for absent format apk" >&2; exit 1
fi
echo "PASS: wave-batch publishing runs --batch once per present indexed format across multi-repo wave"

# --no-batch must bypass batch publishing and omit --defer-indexed
: > "$WS/batch-calls.log"
: > "$WS/bark-calls.log"
MOCK_BATCH_LOG="$WS/batch-calls.log" MOCK_BARK_LOG="$WS/bark-calls.log" \
	BARK_CI_DIR="$WS/mock-ci" RELEASE_DAG="$WS/scripts/release-dag-plan.tsv" \
	sh "$WS/scripts/release-wave.sh" push --wave 1 --apply --republish --no-batch --no-wait --no-gh >/dev/null
[ ! -s "$WS/batch-calls.log" ] || {
	echo "FAIL: --no-batch should not call ttypt-pkg-publish --batch, got: $(cat "$WS/batch-calls.log")" >&2; exit 1
}
[ "$(grep -c 'defer=0' "$WS/bark-calls.log")" -eq 2 ] || {
	echo "FAIL: --no-batch should pass defer=0, got: $(cat "$WS/bark-calls.log")" >&2; exit 1
}
echo "PASS: --no-batch disables wave-batch publishing"

# --- 5. Phase 2: Two-Track Async Apple Execution ---
mk_mac_repo() {
	name="$1"
	fmts="$2"
	addon="$3"
	git init --bare -q "$WS/remotes/$name.git"
	mkdir -p "$WS/ext/$name"
	git -C "$WS/ext/$name" init -q -b main
	git -C "$WS/ext/$name" config user.name test
	git -C "$WS/ext/$name" config user.email test@example.com
	git -C "$WS/ext/$name" remote add origin "$WS/remotes/$name.git"
	printf 'publish_to=%s\nnode_addon=%s\n' "$fmts" "$addon" > "$WS/ext/$name/.ttypt-pkg.env"
	git -C "$WS/ext/$name" add .ttypt-pkg.env
	git -C "$WS/ext/$name" commit -q -m "init $name"
	git -C "$WS/ext/$name" push -q -u origin main
	printf 'v2\n' > "$WS/ext/$name/file.txt"
	git -C "$WS/ext/$name" add file.txt
	git -C "$WS/ext/$name" commit -q -m "release v1.0.0"
	git -C "$WS/ext/$name" tag v1.0.0
}

mk_mac_repo libmac0 "deb,brew,ios-lib" "true"
mk_mac_repo libmac1 "deb,brew" "false"

cat > "$WS/scripts/release-dag-mac.tsv" <<'EOF'
0	libmac0	ext/libmac0	changelog
1	libmac1	ext/libmac1	changelog
EOF

cat > "$WS/bin/mock-gh-mac" <<'EOF'
#!/bin/sh
if [ "$1" = "workflow" ] && [ "$2" = "run" ]; then
	repo=""
	tag=""
	fmts=""
	shift 2
	while [ $# -gt 0 ]; do
		case "$1" in
			-f)
				case "$2" in
					repo=*)    repo="${2#repo=}" ;;
					tag=*)     tag="${2#tag=}" ;;
					formats=*) fmts="${2#formats=}" ;;
				esac
				shift 2 ;;
			*) shift ;;
		esac
	done
	ts=$(date -u +%Y-%m-%dT%H:%M:%SZ)
	printf 'DISPATCH %s %s %s\n' "$repo" "$tag" "$fmts" >> "$MOCK_MAC_EVENTS"
	printf '%s|%s|%s\n' "$repo" "$tag" "$ts" >> "$MOCK_MAC_DISPATCHED"
	exit 0
fi
if [ "$1" = "run" ] && [ "$2" = "list" ]; then
	# Hold libmac0 in_progress until Track A advances and starts Wave 1 local publish (libmac1).
	# Passing proves Track A did NOT block on Wave 0 macOS!
	python3 - "$MOCK_MAC_DISPATCHED" "$MOCK_W1_SIGNAL" <<'PY'
import json, os, sys
disp_file, w1_sig = sys.argv[1], sys.argv[2]
w1_done = os.path.exists(w1_sig)
runs = []
if os.path.isfile(disp_file):
    for idx, raw in enumerate(open(disp_file, encoding="utf-8"), 1):
        raw = raw.strip()
        if not raw:
            continue
        r, t, ts = raw.split("|", 2)
        if r == "libmac0" and not w1_done:
            runs.append({"status": "in_progress", "conclusion": "", "databaseId": 100 + idx, "displayTitle": f"macos-sign {r} {t}", "createdAt": ts})
        else:
            runs.append({"status": "completed", "conclusion": "success", "databaseId": 100 + idx, "displayTitle": f"macos-sign {r} {t}", "createdAt": ts})
print(json.dumps(runs))
PY
	exit 0
fi
exit 0
EOF
chmod +x "$WS/bin/mock-gh-mac"

: > "$WS/mac-events.log"
: > "$WS/mac-dispatched.txt"
: > "$WS/bark-mac.log"
rm -f "$WS/w1-local-started"

MOCK_MAC_EVENTS="$WS/mac-events.log" \
MOCK_MAC_DISPATCHED="$WS/mac-dispatched.txt" \
MOCK_W1_SIGNAL="$WS/w1-local-started" \
MOCK_BARK_LOG="$WS/bark-mac.log" \
RELEASE_SYNC_TAP=0 \
GH_CMD="$WS/bin/mock-gh-mac" \
RELEASE_DAG="$WS/scripts/release-dag-mac.tsv" \
	sh "$WS/scripts/release-wave.sh" advance --from 0 --to 1 --apply --trigger-mac --poll 1 --timeout 15 >/dev/null

# Verify Track A did NOT pass --trigger-mac
if grep -q 'trigger_mac=1' "$WS/bark-mac.log"; then
	echo "FAIL: Track A should not pass --trigger-mac when async Track B is active: $(cat "$WS/bark-mac.log")" >&2; exit 1
fi
# Verify strict topological dispatch order on Track B (libmac0 before libmac1)
line0=$(grep -n '^DISPATCH libmac0 v1.0.0 brew,ios-lib$' "$WS/mac-events.log" | cut -d: -f1)
line1=$(grep -n '^DISPATCH libmac1 v1.0.0 brew$' "$WS/mac-events.log" | cut -d: -f1)
if [ -z "$line0" ] || [ -z "$line1" ] || [ "$line0" -ge "$line1" ]; then
	echo "FAIL: Track B did not dispatch in topological wave order: $(cat "$WS/mac-events.log")" >&2; exit 1
fi
# Verify --finalize-npm ran for addon libmac0 and NOT for non-addon libmac1
grep -q 'repo=libmac0 .*finalize=1' "$WS/bark-mac.log" || {
	echo "FAIL: Track B did not run --finalize-npm for addon libmac0: $(cat "$WS/bark-mac.log")" >&2; exit 1
}
if grep -q 'repo=libmac1 .*finalize=1' "$WS/bark-mac.log"; then
	echo "FAIL: Track B unexpectedly ran --finalize-npm for non-addon libmac1: $(cat "$WS/bark-mac.log")" >&2; exit 1
fi
echo "PASS: Two-Track Async Apple overlaps Track A wave 1 with wave 0 macOS, preserves topological dispatch order, and finalizes addon npm"

# --- 6. Phase 4: --all, --cascade, and --from/--to in plan/bump ---
mk_phase4_repo() {
	name="$1"
	tag="$2"
	git init --bare -q "$WS/remotes/$name.git"
	mkdir -p "$WS/ext/$name"
	git -C "$WS/ext/$name" init -q -b main
	git -C "$WS/ext/$name" config user.name test
	git -C "$WS/ext/$name" config user.email test@example.com
	git -C "$WS/ext/$name" remote add origin "$WS/remotes/$name.git"
	printf 'int %s(void) { return 0; }\n' "$name" > "$WS/ext/$name/main.c"
	printf '# Changelog\n\n## [%s] - 2026-01-01\n\n### Added\n- Initial\n' "${tag#v}" > "$WS/ext/$name/CHANGELOG.md"
	git -C "$WS/ext/$name" add main.c CHANGELOG.md
	git -C "$WS/ext/$name" commit -q -m "init $name"
	git -C "$WS/ext/$name" tag -a "$tag" -m "Release $tag"
	git -C "$WS/ext/$name" push -q -u origin main "refs/tags/$tag"
}

mk_phase4_repo libbase v1.0.0
printf 'int libbase(void) { return 1; }\n' > "$WS/ext/libbase/main.c"
git -C "$WS/ext/libbase" commit -q -am "fix: libbase"

mk_phase4_repo libpushed v1.0.0
printf 'int libpushed(void) { return 2; }\n' > "$WS/ext/libpushed/main.c"
git -C "$WS/ext/libpushed" commit -q -am "chore(release): v1.0.1"
git -C "$WS/ext/libpushed" tag -a v1.0.1 -m "Release v1.0.1"

mk_phase4_repo libmid v1.0.0
printf 'deps=libbase\n' > "$WS/ext/libmid/.ttypt-pkg.env"
git -C "$WS/ext/libmid" add .ttypt-pkg.env
git -C "$WS/ext/libmid" commit -q -m "add pkg env"
git -C "$WS/ext/libmid" tag -a v1.0.1 -m "Release v1.0.1"
git -C "$WS/ext/libmid" push -q origin main refs/tags/v1.0.1

mk_phase4_repo libtop v1.0.0
printf '{"name":"@tty-pt/top","version":"1.0.0","dependencies":{"@tty-pt/mid":"^1.0.0"}}\n' > "$WS/ext/libtop/package.json"
git -C "$WS/ext/libtop" add package.json
git -C "$WS/ext/libtop" commit -q -m "add package.json"
git -C "$WS/ext/libtop" tag -a v1.0.1 -m "Release v1.0.1"
git -C "$WS/ext/libtop" push -q origin main refs/tags/v1.0.1
printf 'docs update\n' > "$WS/ext/libtop/README.md"
git -C "$WS/ext/libtop" add README.md
git -C "$WS/ext/libtop" commit -q -m "docs: readme"

mk_phase4_repo libindep v1.0.0

cat > "$WS/scripts/release-dag-p4.tsv" <<'EOF'
0	libbase	ext/libbase	changelog
0	libpushed	ext/libpushed	changelog
1	libmid	ext/libmid	changelog
1	libindep	ext/libindep	changelog
2	libtop	ext/libtop	npm,changelog
EOF

# 6a. --cascade promotes transitive dependents (libmid <- libbase, libtop <- libmid), leaves libindep clean and libpushed needs-push
p4_casc=$(RELEASE_DAG="$WS/scripts/release-dag-p4.tsv" sh "$WS/scripts/release-wave.sh" plan --cascade --porcelain)
printf '%s\n' "$p4_casc" | grep -q '^0	libbase	ext/libbase	needs-bump	v1.0.0	v1.0.1	patch' || {
	echo "FAIL: cascade missing libbase: $p4_casc" >&2; exit 1
}
printf '%s\n' "$p4_casc" | grep -q '^0	libpushed	ext/libpushed	needs-push	v1.0.1	v1.0.1	' || {
	echo "FAIL: cascade altered libpushed: $p4_casc" >&2; exit 1
}
printf '%s\n' "$p4_casc" | grep -q '^1	libmid	ext/libmid	needs-bump	v1.0.1	v1.0.2	cascade (libbase)' || {
	echo "FAIL: cascade did not promote libmid: $p4_casc" >&2; exit 1
}
printf '%s\n' "$p4_casc" | grep -q '^2	libtop	ext/libtop	needs-bump	v1.0.1	v1.0.2	cascade (libmid)' || {
	echo "FAIL: cascade did not transitively promote libtop: $p4_casc" >&2; exit 1
}
if printf '%s\n' "$p4_casc" | grep -q 'libindep'; then
	echo "FAIL: cascade unexpectedly promoted unrelated libindep: $p4_casc" >&2; exit 1
fi
echo "PASS: plan --cascade propagates transitive dependencies without touching unrelated or needs-push repos"

# 6b. --all promotes clean and docs-only repos while never double-bumping needs-push
p4_all=$(RELEASE_DAG="$WS/scripts/release-dag-p4.tsv" sh "$WS/scripts/release-wave.sh" plan --all --porcelain)
printf '%s\n' "$p4_all" | grep -q '^1	libindep	ext/libindep	needs-bump	v1.0.0	v1.0.1	forced (--all)' || {
	echo "FAIL: --all did not promote clean libindep: $p4_all" >&2; exit 1
}
printf '%s\n' "$p4_all" | grep -q '^2	libtop	ext/libtop	needs-bump	v1.0.1	v1.0.2	forced (--all)' || {
	echo "FAIL: --all did not promote docs-only libtop: $p4_all" >&2; exit 1
}
printf '%s\n' "$p4_all" | grep -q '^0	libpushed	ext/libpushed	needs-push	v1.0.1	v1.0.1	' || {
	echo "FAIL: --all double-bumped needs-push libpushed: $p4_all" >&2; exit 1
}
echo "PASS: plan --all promotes clean/docs-only repos without double-bumping needs-push"

# 6c. --from / --to filters plan scope
p4_slice=$(RELEASE_DAG="$WS/scripts/release-dag-p4.tsv" sh "$WS/scripts/release-wave.sh" plan --all --from 1 --to 1 --porcelain)
if printf '%s\n' "$p4_slice" | grep -qE '^(0|2)	'; then
	echo "FAIL: --from 1 --to 1 leaked out-of-range wave: $p4_slice" >&2; exit 1
fi
[ "$(printf '%s\n' "$p4_slice" | grep -c '^1	')" -eq 2 ] || {
	echo "FAIL: --from 1 --to 1 expected 2 wave-1 entries: $p4_slice" >&2; exit 1
}
echo "PASS: --from/--to slices plan scope accurately"

# 6d. bump --all --apply bumps clean & docs-only repos cleanly and leaves needs-push untouched
RELEASE_DAG="$WS/scripts/release-dag-p4.tsv" sh "$WS/scripts/release-wave.sh" bump --all --apply >/dev/null
[ "$(git -C "$WS/ext/libindep" describe --tags --abbrev=0)" = "v1.0.1" ] || {
	echo "FAIL: libindep not tagged v1.0.1 after bump --all --apply" >&2; exit 1
}
[ "$(git -C "$WS/ext/libpushed" describe --tags --abbrev=0)" = "v1.0.1" ] || {
	echo "FAIL: libpushed tag changed after bump --all --apply" >&2; exit 1
}
[ "$(git -C "$WS/ext/libtop" describe --tags --abbrev=0)" = "v1.0.2" ] || {
	echo "FAIL: libtop not tagged v1.0.2 after bump --all --apply" >&2; exit 1
}
grep -q '"version":"1.0.2"' "$WS/ext/libtop/package.json" || {
	echo "FAIL: libtop package.json not bumped to 1.0.2" >&2; exit 1
}
sh "$ROOT/scripts/release-preflight.sh" --changelog-file "$WS/ext/libindep/CHANGELOG.md" >/dev/null
sh "$ROOT/scripts/release-preflight.sh" --changelog-file "$WS/ext/libtop/CHANGELOG.md" >/dev/null
echo "PASS: bump --all --apply bumps clean/docs-only repos with valid SemVer CHANGELOGs and preserves needs-push"

echo "run-test-release-tools: ALL PASS"
