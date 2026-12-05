#!/bin/sh
# mods/forge/test.sh — Live end-to-end verification of Phases 1–3 self-hosted Git forge.
# Runs an isolated axil + forge-git-worker + bare repos + real git clone/push +
# PAT scopes/revocation + post-receive doc sync & leak gate + SSH helpers +
# Phase 2 web code browser + Phase 3 issues, --shared forks, PRs & bare-repo merge.
set -eu

MOD_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
SITE_ROOT="$(CDPATH= cd -- "$MOD_DIR/../.." && pwd)"

TMP="$(mktemp -d "${TMPDIR:-/tmp}/ttypt-forge-test.XXXXXX")"
WORKER_PID=""
AXIL_PID=""

cleanup() {
	[ -n "$AXIL_PID" ]   && kill "$AXIL_PID"   2>/dev/null || true
	[ -n "$WORKER_PID" ] && kill "$WORKER_PID" 2>/dev/null || true
	wait 2>/dev/null || true
	rm -rf "$TMP"
}
trap cleanup EXIT HUP INT TERM

pass() { printf 'PASS: %s\n' "$1"; }
fail() { printf 'FAIL: %s\n' "$1" >&2; exit 1; }

GIT_ROOT="$TMP/git"
AUTH_DIR="$TMP/auth"
SOFT_DIR="$TMP/software"
REL_DIR="$TMP/releases"
STATE_DIR="$TMP/state"
SOCK_PATH="$TMP/git.sock"
WORK_DIR="$TMP/work"
mkdir -p "$GIT_ROOT" "$AUTH_DIR" "$SOFT_DIR" "$REL_DIR" "$STATE_DIR" "$WORK_DIR"

# Build tiny credential CLI helper in $TMP using auth_cred.c directly
cat > "$TMP/cred_ctl.c" <<'EOF'
#define _POSIX_C_SOURCE 200809L
#include "auth_cred.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
	if (argc < 3) return 2;
	const char *dir = argv[1];
	const char *cmd = argv[2];
	if (strcmp(cmd, "add-key") == 0 && argc == 6) {
		auth_ssh_key_t k;
		if (auth_ssh_key_add(dir, argv[3], argv[4], argv[5], &k) != 0)
			return 1;
		printf("%s\n", k.id);
		return 0;
	}
	if (strcmp(cmd, "create-pat") == 0 && argc == 6) {
		uint32_t scopes = 0;
		if (strstr(argv[5], "read"))  scopes |= AUTH_SCOPE_GIT_READ;
		if (strstr(argv[5], "write")) scopes |= AUTH_SCOPE_GIT_WRITE;
		char raw[AUTH_CRED_PAT_RAW_MAX];
		auth_pat_t p;
		if (auth_pat_create(dir, argv[3], argv[4], scopes, 0,
		                    raw, sizeof(raw), &p) != 0)
			return 1;
		printf("%s %s\n", p.id, raw);
		return 0;
	}
	if (strcmp(cmd, "revoke-pat") == 0 && argc == 5) {
		return auth_pat_revoke(dir, argv[3], argv[4]) == 0 ? 0 : 1;
	}
	return 2;
}
EOF
clang -std=c99 -Wall -Wextra -Werror -O2 \
	-I"$SITE_ROOT/mods/auth" \
	-o "$TMP/cred_ctl" "$TMP/cred_ctl.c" "$SITE_ROOT/mods/auth/auth_cred.c"

# Ensure forge artifacts are built
[ -x "$MOD_DIR/forge-git-worker" ] || fail "forge-git-worker not built"
[ -x "$MOD_DIR/ttypt-ssh-keys" ]   || fail "ttypt-ssh-keys not built"
[ -x "$MOD_DIR/ttypt-git-shell" ]  || fail "ttypt-git-shell not built"
[ -f "$MOD_DIR/forge.so" ]         || fail "forge.so not built"

AXIL_BIN="$SITE_ROOT/external/axil/bin/axil"
[ -x "$AXIL_BIN" ] || AXIL_BIN="$(command -v axil)" || fail "axil binary not found"

# ── Provision public and private bare repos ─────────────────────────
sh "$SITE_ROOT/scripts/forge-init-repo.sh" \
	--git-root "$GIT_ROOT" --org tty-pt --repo demo \
	--owner alice --private 0 --software-id demo \
	--collaborators bob >/dev/null

sh "$SITE_ROOT/scripts/forge-init-repo.sh" \
	--git-root "$GIT_ROOT" --org tty-pt --repo secret \
	--owner alice --private 1 --software-id secret \
	--readers reader1 >/dev/null

# Verify directory permissions set by forge-init-repo.sh
pub_perm="$(stat -c '%a' "$GIT_ROOT/tty-pt/demo.git")"
priv_perm="$(stat -c '%a' "$GIT_ROOT/tty-pt/secret.git")"
[ "$pub_perm" = "755" ]  || fail "expected public repo 755, got $pub_perm"
[ "$priv_perm" = "700" ] || fail "expected private repo 700, got $priv_perm"
pass "forge-init-repo.sh provisioned public (0755) & private (0700) repos"

# Seed initial commits into both bare repos locally (non-network bootstrap)
seed_repo() {
	bare="$1"
	msg="$2"
	sdir="$TMP/seed_$(basename "$bare")"
	mkdir -p "$sdir"
	git -C "$sdir" init -b main >/dev/null 2>&1 || { git -C "$sdir" init >/dev/null; git -C "$sdir" checkout -b main >/dev/null 2>&1; }
	git -C "$sdir" config user.name "Alice"
	git -C "$sdir" config user.email "alice@tty.pt"
	printf '# Initial %s\n' "$msg" > "$sdir/README.md"
	git -C "$sdir" add README.md
	git -C "$sdir" commit -m "initial" >/dev/null
	git -C "$sdir" remote add origin "$bare"
	TTYPT_SOFTWARE_DIR="$SOFT_DIR" TTYPT_DISABLE_MIRROR=1 \
		git -C "$sdir" push -u origin main >/dev/null 2>&1
}
seed_repo "$GIT_ROOT/tty-pt/demo.git" "demo"
seed_repo "$GIT_ROOT/tty-pt/secret.git" "secret"

# ── Mint test SSH key & PATs ────────────────────────────────────────
PUBKEY="ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIOMqqnkVzrm0SdG6UOoqKLsabgH5C9okWi0dh2l9GKJl alice@tty.pt"
"$TMP/cred_ctl" "$AUTH_DIR" add-key alice laptop "$PUBKEY" >/dev/null

read -r PAT_RO_ID PAT_RO <<EOF
$("$TMP/cred_ctl" "$AUTH_DIR" create-pat reader1 ro-tok read)
EOF
read -r PAT_BOB_ID PAT_BOB <<EOF
$("$TMP/cred_ctl" "$AUTH_DIR" create-pat bob bob-tok read,write)
EOF
read -r PAT_ALICE_ID PAT_ALICE <<EOF
$("$TMP/cred_ctl" "$AUTH_DIR" create-pat alice alice-tok read,write)
EOF
[ -n "$PAT_RO" ] && [ -n "$PAT_BOB" ] && [ -n "$PAT_ALICE" ] || fail "PAT minting failed"

# ── Start privsep forge-git-worker & isolated axil ──────────────────
TTYPT_SOFTWARE_DIR="$SOFT_DIR" \
TTYPT_LEAK_REGEX="FORBIDDEN_INTERNAL_TOKEN" \
TTYPT_DISABLE_MIRROR=1 \
"$MOD_DIR/forge-git-worker" \
	-s "$SOCK_PATH" -g "$GIT_ROOT" -a "$AUTH_DIR" \
	> "$TMP/worker.log" 2>&1 &
WORKER_PID=$!

for _ in $(seq 1 50); do
	[ -S "$SOCK_PATH" ] && break
	sleep 0.05
done
[ -S "$SOCK_PATH" ] || { cat "$TMP/worker.log" >&2; fail "forge-git-worker socket did not appear"; }

# Pick a free ephemeral port and collect external/*/lib into LD_LIBRARY_PATH
TEST_PORT=$((18100 + ($$ % 800)))
EXT_LD=""
for d in "$SITE_ROOT"/external/*/lib; do
	[ -d "$d" ] && EXT_LD="${EXT_LD:+$EXT_LD:}$d"
done
AUTH_SKIP_CONFIRM=1 \
FORGE_GIT_SOCK="$SOCK_PATH" \
TTYPT_GIT_ROOT="$GIT_ROOT" \
TTYPT_RELEASES_DIR="$REL_DIR" \
TTYPT_FORGE_STATE_DIR="$STATE_DIR" \
TTYPT_FORGE_HOOK_SRC="$MOD_DIR/hooks/post-receive" \
LD_LIBRARY_PATH="${EXT_LD}${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
"$AXIL_BIN" -C "$SITE_ROOT" -p "$TEST_PORT" -m "mods/forge/forge" \
	> "$TMP/axil.log" 2>&1 &
AXIL_PID=$!

for _ in $(seq 1 60); do
	if curl -sf --max-time 1 "http://127.0.0.1:$TEST_PORT/git" >/dev/null 2>&1; then
		break
	fi
	sleep 0.1
done
curl -sf --max-time 1 "http://127.0.0.1:$TEST_PORT/git" | grep -q "tty-pt/demo" || {
	cat "$TMP/axil.log" >&2
	fail "isolated axil /git index did not list tty-pt/demo"
}
pass "GET /git index served via mods/forge/forge.so"

BASE="http://127.0.0.1:$TEST_PORT"

# ── 1. Public anonymous clone ───────────────────────────────────────
git clone -q "$BASE/git/tty-pt/demo.git" "$WORK_DIR/demo-anon"
grep -q "Initial demo" "$WORK_DIR/demo-anon/README.md" || fail "public clone content mismatch"
pass "public anonymous git clone"

# ── 2. Anonymous push to public repo rejected (401) ─────────────────
git -C "$WORK_DIR/demo-anon" config user.name "Anon"
git -C "$WORK_DIR/demo-anon" config user.email "anon@example.com"
printf 'anon edit\n' >> "$WORK_DIR/demo-anon/README.md"
git -C "$WORK_DIR/demo-anon" commit -am "anon attempt" >/dev/null
if GIT_TERMINAL_PROMPT=0 git -C "$WORK_DIR/demo-anon" push origin main >/dev/null 2>&1; then
	fail "anonymous push to public repo unexpectedly succeeded"
fi
pass "anonymous git push rejected (401)"

# ── 3. Anonymous clone of private repo rejected (401) ───────────────
if GIT_TERMINAL_PROMPT=0 git clone -q "$BASE/git/tty-pt/secret.git" "$WORK_DIR/secret-anon" >/dev/null 2>&1; then
	fail "anonymous clone of private repo unexpectedly succeeded"
fi
pass "private repo anonymous clone rejected (401)"

# ── 4. Read-only PAT clones private repo, cannot push (403) ─────────
GIT_TERMINAL_PROMPT=0 git clone -q \
	"http://reader1:${PAT_RO}@127.0.0.1:$TEST_PORT/git/tty-pt/secret.git" \
	"$WORK_DIR/secret-ro"
grep -q "Initial secret" "$WORK_DIR/secret-ro/README.md" || fail "private clone mismatch"
pass "read-only PAT clones private repo"

# Verify HTTP status is specifically 403 when read-only PAT requests receive-pack
ro_status="$(curl -s -o /dev/null -w '%{http_code}' -u "reader1:$PAT_RO" \
	"$BASE/git/tty-pt/secret.git/info/refs?service=git-receive-pack")"
[ "$ro_status" = "403" ] || fail "expected 403 for read-only PAT write, got $ro_status"
pass "read-only PAT blocked from write with 403"

# ── 5. Collaborator read+write PAT pushes to public repo + doc sync ─
GIT_TERMINAL_PROMPT=0 git clone -q \
	"http://bob:${PAT_BOB}@127.0.0.1:$TEST_PORT/git/tty-pt/demo.git" \
	"$WORK_DIR/demo-bob"
git -C "$WORK_DIR/demo-bob" config user.name "Bob"
git -C "$WORK_DIR/demo-bob" config user.email "bob@tty.pt"
mkdir -p "$WORK_DIR/demo-bob/docs"
printf '# Demo v2\nClean public documentation.\n' > "$WORK_DIR/demo-bob/README.md"
printf '# Guide\nStep 1.\n' > "$WORK_DIR/demo-bob/docs/guide.md"
git -C "$WORK_DIR/demo-bob" add README.md docs/guide.md
git -C "$WORK_DIR/demo-bob" commit -m "docs update" >/dev/null
GIT_TERMINAL_PROMPT=0 git -C "$WORK_DIR/demo-bob" push -q origin main
pass "collaborator PAT git push over Smart HTTP"

# Verify post-receive doc sync & 0644 perms
grep -q "Clean public documentation." "$SOFT_DIR/demo/README.md" || fail "post-receive did not sync README.md"
grep -q "Step 1." "$SOFT_DIR/demo/docs/guide.md" || fail "post-receive did not sync docs/guide.md"
doc_perm="$(stat -c '%a' "$SOFT_DIR/demo/README.md")"
[ "$doc_perm" = "644" ] || fail "expected synced doc perm 644, got $doc_perm"
pass "post-receive synced public README.md + docs/guide.md with 0644 perms"

# Verify non-member collaborator bob is denied on private repo (403)
bob_priv="$(curl -s -o /dev/null -w '%{http_code}' -u "bob:$PAT_BOB" \
	"$BASE/git/tty-pt/secret.git/info/refs?service=git-upload-pack")"
[ "$bob_priv" = "403" ] || fail "expected 403 for bob on private repo, got $bob_priv"
pass "non-member PAT denied private repo with 403"

# ── 6. Leak gate blocks poisoned doc sync ───────────────────────────
printf '# Poisoned\nContains FORBIDDEN_INTERNAL_TOKEN here.\n' > "$WORK_DIR/demo-bob/README.md"
git -C "$WORK_DIR/demo-bob" commit -am "leak test" >/dev/null
GIT_TERMINAL_PROMPT=0 git -C "$WORK_DIR/demo-bob" push -q origin main
if grep -q "FORBIDDEN_INTERNAL_TOKEN" "$SOFT_DIR/demo/README.md"; then
	fail "leak gate failed to block poisoned README.md sync"
fi
grep -q "Clean public documentation." "$SOFT_DIR/demo/README.md" || fail "previous clean README lost on leak block"
pass "post-receive leak gate blocked poisoned doc sync"

# ── 7. Private repo push does NOT sync to software dir ──────────────
GIT_TERMINAL_PROMPT=0 git clone -q \
	"http://alice:${PAT_ALICE}@127.0.0.1:$TEST_PORT/git/tty-pt/secret.git" \
	"$WORK_DIR/secret-alice"
git -C "$WORK_DIR/secret-alice" config user.name "Alice"
git -C "$WORK_DIR/secret-alice" config user.email "alice@tty.pt"
printf '# Top Secret\n' > "$WORK_DIR/secret-alice/README.md"
git -C "$WORK_DIR/secret-alice" commit -am "secret update" >/dev/null
GIT_TERMINAL_PROMPT=0 git -C "$WORK_DIR/secret-alice" push -q origin main
[ ! -e "$SOFT_DIR/secret/README.md" ] || fail "private repo unexpectedly synced to software dir"
pass "private repo push succeeded and never synced to var/software"

# ── 8. Revoked PAT rejected (401) ───────────────────────────────────
"$TMP/cred_ctl" "$AUTH_DIR" revoke-pat bob "$PAT_BOB_ID"
rev_status="$(curl -s -o /dev/null -w '%{http_code}' -u "bob:$PAT_BOB" \
	"$BASE/git/tty-pt/demo.git/info/refs?service=git-receive-pack")"
[ "$rev_status" = "401" ] || fail "expected 401 after PAT revoke, got $rev_status"
pass "revoked PAT rejected with 401"

# ── 9. ttypt-ssh-keys helper ────────────────────────────────────────
KEY_TYPE="$(printf '%s' "$PUBKEY" | awk '{print $1}')"
KEY_B64="$(printf '%s' "$PUBKEY" | awk '{print $2}')"
ssh_line="$(TTYPT_AUTH_DIR="$AUTH_DIR" TTYPT_GIT_SHELL="$MOD_DIR/ttypt-git-shell" \
	"$MOD_DIR/ttypt-ssh-keys" "SHA256:ignored" "$KEY_TYPE" "$KEY_B64")"
case "$ssh_line" in
	"command=\"$MOD_DIR/ttypt-git-shell alice\",no-port-forwarding,no-X11-forwarding,no-agent-forwarding,no-pty $KEY_TYPE $KEY_B64")
		pass "ttypt-ssh-keys emitted exact locked-down forced command"
		;;
	*)
		fail "unexpected ttypt-ssh-keys output: $ssh_line"
		;;
esac

unknown_line="$(TTYPT_AUTH_DIR="$AUTH_DIR" \
	"$MOD_DIR/ttypt-ssh-keys" "SHA256:ignored" "ssh-ed25519" "AAAA_UNKNOWN_KEY_DATA")"
[ -z "$unknown_line" ] || fail "ttypt-ssh-keys returned output for unknown key"
pass "ttypt-ssh-keys returned empty for unknown key"

# ── 10. ttypt-git-shell ACL + injection defense + real plumbing ─────
if TTYPT_GIT_ROOT="$GIT_ROOT" "$MOD_DIR/ttypt-git-shell" alice >/dev/null 2>&1; then
	fail "ttypt-git-shell allowed interactive session"
fi
if SSH_ORIGINAL_COMMAND="git-upload-pack 'tty-pt/demo.git'; id" \
	TTYPT_GIT_ROOT="$GIT_ROOT" "$MOD_DIR/ttypt-git-shell" alice >/dev/null 2>&1; then
	fail "ttypt-git-shell allowed shell injection"
fi
if SSH_ORIGINAL_COMMAND="git-receive-pack 'tty-pt/secret.git'" \
	TTYPT_GIT_ROOT="$GIT_ROOT" "$MOD_DIR/ttypt-git-shell" reader1 >/dev/null 2>&1; then
	fail "ttypt-git-shell allowed unauthorized write by reader1"
fi
if SSH_ORIGINAL_COMMAND="git-upload-pack '../etc/passwd'" \
	TTYPT_GIT_ROOT="$GIT_ROOT" "$MOD_DIR/ttypt-git-shell" alice >/dev/null 2>&1; then
	fail "ttypt-git-shell allowed path traversal"
fi
# Real git-upload-pack protocol handshake (send flush pkt '0000' -> advertises refs/heads/main)
upload_out="$(printf '0000' | SSH_ORIGINAL_COMMAND="git-upload-pack 'tty-pt/secret.git'" \
	TTYPT_GIT_ROOT="$GIT_ROOT" "$MOD_DIR/ttypt-git-shell" reader1)"
printf '%s' "$upload_out" | grep -q "refs/heads/main" || fail "ttypt-git-shell git-upload-pack did not advertise refs/heads/main"
pass "ttypt-git-shell enforced ACL/injection blocks & executed real git-upload-pack"

# ── 11. Phase 2 Web Code Browser E2E (tree, blob, raw, commits, commit, compare, refs, archive, releases) ──
# Push a C source file and an annotated tag v1.0.0 via Alice's PAT so we test rich Phase 2 views
GIT_TERMINAL_PROMPT=0 git clone -q \
	"http://alice:${PAT_ALICE}@127.0.0.1:$TEST_PORT/git/tty-pt/demo.git" \
	"$WORK_DIR/demo-p2"
git -C "$WORK_DIR/demo-p2" config user.name "Alice"
git -C "$WORK_DIR/demo-p2" config user.email "alice@tty.pt"
mkdir -p "$WORK_DIR/demo-p2/src"
cat > "$WORK_DIR/demo-p2/src/hello.c" <<'CEOF'
#include <stdio.h>
/* XSS check: <script>alert(1)</script> */
int main(void) { return 0; }
CEOF
printf '# Demo Project\nSelf-hosted pure-C demo.\n' > "$WORK_DIR/demo-p2/README.md"
git -C "$WORK_DIR/demo-p2" add src/hello.c README.md
git -C "$WORK_DIR/demo-p2" commit -m "add hello.c" >/dev/null
git -C "$WORK_DIR/demo-p2" tag -a v1.0.0 -m "First stable release"
printf 'int main(void) { return 7; }\n' > "$WORK_DIR/demo-p2/src/hello.c"
git -C "$WORK_DIR/demo-p2" commit -am "return 7" >/dev/null
GIT_TERMINAL_PROMPT=0 git -C "$WORK_DIR/demo-p2" push -q origin main --tags
HEAD_SHA="$(git -C "$WORK_DIR/demo-p2" rev-parse HEAD)"

# Seed a fake release metadata directory for /releases verification
mkdir -p "$REL_DIR/demo/v1.0.0/npm" "$REL_DIR/demo/v1.0.0/bark"
printf 'deadbeef  demo-v1.0.0-linux-x64.tar.gz\n' > "$REL_DIR/demo/v1.0.0/SHA256SUMS"

# 11a. Index hides private repos from anonymous users
idx_html="$(curl -sf "$BASE/git")"
printf '%s' "$idx_html" | grep -q "tty-pt/demo" || fail "/git missing public repo"
if printf '%s' "$idx_html" | grep -q "tty-pt/secret"; then
	fail "/git leaked private repo to anonymous user"
fi
priv_code="$(curl -s -o /dev/null -w '%{http_code}' "$BASE/git/tty-pt/secret")"
[ "$priv_code" = "303" ] || fail "expected 303 login redirect on private web repo, got $priv_code"
pass "web index lists public repos and enforces fail-closed private ACL"

# 11b. Repo overview & subdirectory tree
ov_html="$(curl -sf "$BASE/git/tty-pt/demo")"
printf '%s' "$ov_html" | grep -q "src/" || fail "repo overview missing src/ dir"
printf '%s' "$ov_html" | grep -q "Self-hosted pure-C demo." || fail "repo overview missing rendered README"
sub_html="$(curl -sf "$BASE/git/tty-pt/demo/tree/main/src")"
printf '%s' "$sub_html" | grep -q "hello.c" || fail "subdir tree missing hello.c"
pass "repo overview & subdir tree views rendered"

# 11c. Syntax-highlighted blob + XSS escape + raw endpoint
blob_html="$(curl -sf "$BASE/git/tty-pt/demo/blob/v1.0.0/src/hello.c")"
printf '%s' "$blob_html" | grep -q 'class="hl-kw"' || fail "blob missing C keyword highlight"
printf '%s' "$blob_html" | grep -q 'id="L1"' || fail "blob missing line anchors"
if printf '%s' "$blob_html" | grep -q '<script>alert(1)</script>'; then
	fail "blob failed to HTML-escape script tag"
fi
raw_body="$(curl -sf "$BASE/git/tty-pt/demo/raw/main/src/hello.c")"
printf '%s' "$raw_body" | grep -q "return 7;" || fail "raw blob content mismatch"
pass "syntax-highlighted blob (XSS-safe) & raw endpoint verified"

# 11d. Commits list, single commit diff, compare, refs
commits_html="$(curl -sf "$BASE/git/tty-pt/demo/commits/main")"
printf '%s' "$commits_html" | grep -q "return 7" || fail "commits page missing latest commit"
commit_html="$(curl -sf "$BASE/git/tty-pt/demo/commit/$HEAD_SHA")"
printf '%s' "$commit_html" | grep -q "forge-diff-add" || fail "commit diff missing added line styling"
printf '%s' "$commit_html" | grep -q "return 7;" || fail "commit diff missing patch body"
cmp_html="$(curl -sf "$BASE/git/tty-pt/demo/compare/v1.0.0..main")"
printf '%s' "$cmp_html" | grep -q "forge-diff-add" || fail "compare view missing diff"
refs_html="$(curl -sf "$BASE/git/tty-pt/demo/refs")"
printf '%s' "$refs_html" | grep -q "v1.0.0" || fail "refs view missing tag v1.0.0"
pass "commits, commit diff, compare & refs views verified"

# 11e. Deterministic .tar.gz archive (valid tarball + identical sha256 on repeat fetch)
curl -sf "$BASE/git/tty-pt/demo/archive/v1.0.0.tar.gz" -o "$TMP/a1.tar.gz"
curl -sf "$BASE/git/tty-pt/demo/archive/v1.0.0.tar.gz" -o "$TMP/a2.tar.gz"
cmp -s "$TMP/a1.tar.gz" "$TMP/a2.tar.gz" || fail "archive .tar.gz is not byte-for-byte deterministic"
tar -tzf "$TMP/a1.tar.gz" | grep -q "demo-v1.0.0/src/hello.c" || fail "archive missing expected entry"
pass "deterministic .tar.gz archive verified (byte-identical + valid tar)"

# 11f. Releases view with SHA256SUMS + OS/npm/Bark links
rel_html="$(curl -sf "$BASE/git/tty-pt/demo/releases")"
printf '%s' "$rel_html" | grep -q "demo-v1.0.0.tar.gz" || fail "releases missing source tarball link"
printf '%s' "$rel_html" | grep -q "deadbeef" || fail "releases missing SHA256SUMS"
printf '%s' "$rel_html" | grep -q "/bark/open/demo/manifest" || fail "releases missing Bark link"
printf '%s' "$rel_html" | grep -q "/npm/" || fail "releases missing npm link"
pass "releases view verified (tarball + SHA256SUMS + OS/npm/Bark links)"

# ── 12. Phase 3 Live HTTP E2E (Issues, --shared Fork, Cross-Fork PR, Merge, Patch PR) ──
OWN_USER="fown$$"
DEV_USER="fdev$$"
OWN_COOKIE="$TMP/own.cookie"
DEV_COOKIE="$TMP/dev.cookie"

sh "$SITE_ROOT/scripts/forge-init-repo.sh" \
	--git-root "$GIT_ROOT" --org tty-pt --repo collab \
	--owner "$OWN_USER" --private 0 --software-id collab >/dev/null
seed_repo "$GIT_ROOT/tty-pt/collab.git" "collab"

# Register owner and external contributor via mods/auth
own_reg="$(curl -s -o /dev/null -w '%{http_code}' -c "$OWN_COOKIE" -X POST "$BASE/auth/register" \
	-d "username=$OWN_USER&password=pass1234&password2=pass1234&email=own@tty.pt")"
[ "$own_reg" = "303" ] || fail "owner register expected 303, got $own_reg"
dev_reg="$(curl -s -o /dev/null -w '%{http_code}' -c "$DEV_COOKIE" -X POST "$BASE/auth/register" \
	-d "username=$DEV_USER&password=pass1234&password2=pass1234&email=dev@tty.pt")"
[ "$dev_reg" = "303" ] || fail "dev register expected 303, got $dev_reg"

extract_csrf() {
	printf '%s' "$1" | grep -o 'name="csrf_token" value="[^"]*"' | head -n1 | sed 's/.*value="//;s/"//'
}

# 12a. Issues: CSRF gate, create, view Markdown, comment, search, close
inew_html="$(curl -sf -b "$DEV_COOKIE" -c "$DEV_COOKIE" "$BASE/git/tty-pt/collab/issues/new")"
CSRF_DEV="$(extract_csrf "$inew_html")"
[ -n "$CSRF_DEV" ] || fail "missing CSRF token on /issues/new"

bad_csrf_code="$(curl -s -o /dev/null -w '%{http_code}' -b "$DEV_COOKIE" -X POST \
	"$BASE/git/tty-pt/collab/issues/new" \
	-d "csrf_token=deadbeef&title=Nope&body=bad")"
[ "$bad_csrf_code" = "403" ] || fail "expected 403 on bad CSRF, got $bad_csrf_code"

icreate_hdr="$TMP/icreate.hdr"
icreate_code="$(curl -s -D "$icreate_hdr" -o /dev/null -w '%{http_code}' -b "$DEV_COOKIE" -X POST \
	"$BASE/git/tty-pt/collab/issues/new" \
	--data-urlencode "csrf_token=$CSRF_DEV" \
	--data-urlencode "title=Parser crash on empty line" \
	--data-urlencode "labels=bug,core" \
	--data-urlencode "assignee=$OWN_USER" \
	--data-urlencode "body=Found **critical** parser bug.")"
[ "$icreate_code" = "303" ] || fail "issue create expected 303, got $icreate_code"
ISSUE_LOC="$(awk 'BEGIN{IGNORECASE=1}/^Location:/{gsub(/\r/,"",$2); print $2; exit}' "$icreate_hdr")"
[ "$ISSUE_LOC" = "/git/tty-pt/collab/issues/1" ] || fail "unexpected issue location: $ISSUE_LOC"

idet_html="$(curl -sf -b "$DEV_COOKIE" -c "$DEV_COOKIE" "$BASE$ISSUE_LOC")"
printf '%s' "$idet_html" | grep -q "Parser crash on empty line" || fail "issue detail missing title"
printf '%s' "$idet_html" | grep -q "<strong>critical</strong>" || fail "issue detail missing rendered Markdown"
printf '%s' "$idet_html" | grep -q "bug,core" || fail "issue detail missing labels"
CSRF_DEV="$(extract_csrf "$idet_html")"

icom_code="$(curl -s -o /dev/null -w '%{http_code}' -b "$DEV_COOKIE" -X POST \
	"$BASE$ISSUE_LOC/comment" \
	--data-urlencode "csrf_token=$CSRF_DEV" \
	--data-urlencode "body=Confirmed with unit test.")"
[ "$icom_code" = "303" ] || fail "issue comment expected 303, got $icom_code"
curl -sf "$BASE$ISSUE_LOC" | grep -q "Confirmed with unit test." || fail "issue comment missing"

curl -sf "$BASE/git/tty-pt/collab/issues?q=parser&label=bug" | grep -q "Parser crash on empty line" || fail "issue search failed"
if curl -sf "$BASE/git/tty-pt/collab/issues?q=nonexistent_xyz" | grep -q "Parser crash on empty line"; then
	fail "issue search returned false positive"
fi

ist_code="$(curl -s -o /dev/null -w '%{http_code}' -b "$DEV_COOKIE" -X POST \
	"$BASE$ISSUE_LOC/state" \
	--data-urlencode "csrf_token=$CSRF_DEV" \
	--data-urlencode "state=closed")"
[ "$ist_code" = "303" ] || fail "issue close expected 303, got $ist_code"
curl -sf "$BASE/git/tty-pt/collab/issues?state=closed" | grep -q "Parser crash on empty line" || fail "closed issue missing from ?state=closed"
pass "Phase 3 issues CRUD, CSRF protection, Markdown, comments, search & close verified"

# 12b. Bounded zero-bloat bare fork (--shared)
ov_dev="$(curl -sf -b "$DEV_COOKIE" -c "$DEV_COOKIE" "$BASE/git/tty-pt/collab")"
printf '%s' "$ov_dev" | grep -q '/git/tty-pt/collab/fork' || fail "repo overview missing Fork form for non-owner"
CSRF_DEV="$(extract_csrf "$ov_dev")"

fork_hdr="$TMP/fork.hdr"
fork_code="$(curl -s -D "$fork_hdr" -o /dev/null -w '%{http_code}' -b "$DEV_COOKIE" -X POST \
	"$BASE/git/tty-pt/collab/fork" \
	--data-urlencode "csrf_token=$CSRF_DEV")"
[ "$fork_code" = "303" ] || fail "fork expected 303, got $fork_code"
FORK_LOC="$(awk 'BEGIN{IGNORECASE=1}/^Location:/{gsub(/\r/,"",$2); print $2; exit}' "$fork_hdr")"
[ "$FORK_LOC" = "/git/$DEV_USER/collab" ] || fail "unexpected fork location: $FORK_LOC"
[ -f "$GIT_ROOT/$DEV_USER/collab.git/objects/info/alternates" ] || fail "fork missing --shared alternates file"

dup_fork="$(curl -s -o /dev/null -w '%{http_code}' -b "$DEV_COOKIE" -X POST \
	"$BASE/git/tty-pt/collab/fork" \
	--data-urlencode "csrf_token=$CSRF_DEV")"
[ "$dup_fork" = "409" ] || fail "duplicate fork expected 409, got $dup_fork"
pass "Phase 3 zero-bloat --shared bare fork & duplicate guard verified"

# 12c. Push feature branch to fork, open cross-fork PR, line review, ACL gate & bare-repo merge
read -r PAT_DEV_ID PAT_DEV <<EOF
$("$TMP/cred_ctl" "$AUTH_DIR" create-pat "$DEV_USER" dev-tok read,write)
EOF
[ -n "$PAT_DEV" ] || fail "dev PAT mint failed"

GIT_TERMINAL_PROMPT=0 git clone -q \
	"http://${DEV_USER}:${PAT_DEV}@127.0.0.1:$TEST_PORT/git/${DEV_USER}/collab.git" \
	"$WORK_DIR/collab-fork"
git -C "$WORK_DIR/collab-fork" config user.name "Dev"
git -C "$WORK_DIR/collab-fork" config user.email "dev@tty.pt"
git -C "$WORK_DIR/collab-fork" checkout -q -b feat-hello
printf 'int feat_value(void) { return 42; }\n' > "$WORK_DIR/collab-fork/feat.c"
git -C "$WORK_DIR/collab-fork" add feat.c
git -C "$WORK_DIR/collab-fork" commit -qm "add feat_value"
GIT_TERMINAL_PROMPT=0 git -C "$WORK_DIR/collab-fork" push -q origin feat-hello

pnew_html="$(curl -sf -b "$DEV_COOKIE" -c "$DEV_COOKIE" "$BASE/git/tty-pt/collab/pulls/new")"
CSRF_DEV="$(extract_csrf "$pnew_html")"
pcreate_hdr="$TMP/pcreate.hdr"
pcreate_code="$(curl -s -D "$pcreate_hdr" -o /dev/null -w '%{http_code}' -b "$DEV_COOKIE" -X POST \
	"$BASE/git/tty-pt/collab/pulls/new" \
	--data-urlencode "csrf_token=$CSRF_DEV" \
	--data-urlencode "title=Add feat_value helper" \
	--data-urlencode "base_ref=main" \
	--data-urlencode "head_org=$DEV_USER" \
	--data-urlencode "head_repo=collab" \
	--data-urlencode "head_ref=feat-hello" \
	--data-urlencode "body=Adds **feat.c** cleanly.")"
[ "$pcreate_code" = "303" ] || fail "PR create expected 303, got $pcreate_code"
PR_LOC="$(awk 'BEGIN{IGNORECASE=1}/^Location:/{gsub(/\r/,"",$2); print $2; exit}' "$pcreate_hdr")"

pr_html="$(curl -sf -b "$DEV_COOKIE" -c "$DEV_COOKIE" "$BASE$PR_LOC")"
printf '%s' "$pr_html" | grep -q "Ready to merge cleanly" || fail "PR detail missing clean mergeability status"
printf '%s' "$pr_html" | grep -q "forge-diff-add" || fail "PR detail missing diff highlight"
printf '%s' "$pr_html" | grep -q "feat_value" || fail "PR detail missing diff body"
CSRF_DEV="$(extract_csrf "$pr_html")"

# Line-level review comment
rev_code="$(curl -s -o /dev/null -w '%{http_code}' -b "$DEV_COOKIE" -X POST \
	"$BASE$PR_LOC/comment" \
	--data-urlencode "csrf_token=$CSRF_DEV" \
	--data-urlencode "verdict=approve" \
	--data-urlencode "file_path=feat.c" \
	--data-urlencode "line_num=1" \
	--data-urlencode "body=Clean pure C.")"
[ "$rev_code" = "303" ] || fail "PR review comment expected 303, got $rev_code"
curl -sf "$BASE$PR_LOC" | grep -q "feat.c:1" || fail "PR line review reference missing"

# Non-writer dev must be denied merge (403)
deny_merge="$(curl -s -o /dev/null -w '%{http_code}' -b "$DEV_COOKIE" -X POST \
	"$BASE$PR_LOC/merge" \
	--data-urlencode "csrf_token=$CSRF_DEV" \
	--data-urlencode "mode=merge")"
[ "$deny_merge" = "403" ] || fail "non-writer PR merge expected 403, got $deny_merge"

# Owner merges bare-repo PR via in-memory merge-tree + commit-tree + update-ref
pr_own_html="$(curl -sf -b "$OWN_COOKIE" -c "$OWN_COOKIE" "$BASE$PR_LOC")"
CSRF_OWN="$(extract_csrf "$pr_own_html")"
merge_code="$(curl -s -o /dev/null -w '%{http_code}' -b "$OWN_COOKIE" -X POST \
	"$BASE$PR_LOC/merge" \
	--data-urlencode "csrf_token=$CSRF_OWN" \
	--data-urlencode "mode=merge")"
[ "$merge_code" = "303" ] || fail "owner PR merge expected 303, got $merge_code"
curl -sf "$BASE$PR_LOC" | grep -q "forge-badge-merged" || fail "merged PR missing merged badge"
curl -sf "$BASE/git/tty-pt/collab/raw/main/feat.c" | grep -q "return 42;" || fail "merged feat.c not live on main"
pass "Phase 3 cross-fork PR, merge-tree check, line review, ACL gate & bare-repo merge verified"

# 12d. Direct git format-patch PR (no fork required)
patch_txt="From 0000000000000000000000000000000000000000 Mon Sep 17 00:00:00 2001
Subject: [PATCH] docs tweak

diff --git a/README.md b/README.md
--- a/README.md
+++ b/README.md
@@ -1 +1,2 @@
 # Initial collab
+Patch-based contribution without fork!
"
patch_hdr="$TMP/patch.hdr"
patch_code="$(curl -s -D "$patch_hdr" -o /dev/null -w '%{http_code}' -b "$DEV_COOKIE" -X POST \
	"$BASE/git/tty-pt/collab/pulls/patch" \
	--data-urlencode "csrf_token=$CSRF_DEV" \
	--data-urlencode "title=Docs tweak via format-patch" \
	--data-urlencode "base_ref=main" \
	--data-urlencode "body=Drive-by patch submission." \
	--data-urlencode "patch=$patch_txt")"
[ "$patch_code" = "303" ] || fail "patch PR expected 303, got $patch_code"
PATCH_LOC="$(awk 'BEGIN{IGNORECASE=1}/^Location:/{gsub(/\r/,"",$2); print $2; exit}' "$patch_hdr")"
patch_html="$(curl -sf "$BASE$PATCH_LOC")"
printf '%s' "$patch_html" | grep -q "format-patch" || fail "patch PR missing format-patch indicator"
printf '%s' "$patch_html" | grep -q "Patch-based contribution without fork!" || fail "patch PR missing diff text"
pass "Phase 3 direct git format-patch PR verified"

# ── 13. Optional check against ambient server (make test-mod MOD=forge)
if [ -n "${PORT:-}" ]; then
	if curl -sf --max-time 1 "http://localhost:${PORT}/git" | grep -q "forge-container"; then
		pass "ambient axil on port ${PORT} loaded mods/forge via mods.load"
	else
		fail "ambient axil on port ${PORT} did not serve /git"
	fi
fi

echo "All forge Phase 1 + Phase 2 + Phase 3 E2E tests passed."
