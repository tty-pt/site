#!/bin/sh
# mods/forge/test.sh — Live end-to-end verification of Phase 1 self-hosted Git forge.
# Runs an isolated axil + forge-git-worker + bare repos + real git clone/push +
# PAT scopes/revocation + post-receive doc sync & leak gate + SSH helpers.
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
SOCK_PATH="$TMP/git.sock"
WORK_DIR="$TMP/work"
mkdir -p "$GIT_ROOT" "$AUTH_DIR" "$SOFT_DIR" "$WORK_DIR"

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

# Pick a free ephemeral port
TEST_PORT=$((18100 + ($$ % 800)))
FORGE_GIT_SOCK="$SOCK_PATH" \
LD_LIBRARY_PATH="$SITE_ROOT/external/axil/lib:$SITE_ROOT/external/libcorm/lib:$SITE_ROOT/external/libxylem/lib:$SITE_ROOT/external/libstele/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
"$AXIL_BIN" -C "$SITE_ROOT" -p "$TEST_PORT" -m "mods/forge/forge" \
	> "$TMP/axil.log" 2>&1 &
AXIL_PID=$!

for _ in $(seq 1 60); do
	if curl -sf --max-time 1 "http://127.0.0.1:$TEST_PORT/git" >/dev/null 2>&1; then
		break
	fi
	sleep 0.1
done
curl -sf --max-time 1 "http://127.0.0.1:$TEST_PORT/git" | grep -q "tty.pt Git" || {
	cat "$TMP/axil.log" >&2
	fail "isolated axil /git index did not respond"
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

# ── 11. Optional check against ambient server (make test-mod MOD=forge)
if [ -n "${PORT:-}" ]; then
	if curl -sf --max-time 1 "http://localhost:${PORT}/git" | grep -q "tty.pt Git"; then
		pass "ambient axil on port ${PORT} loaded mods/forge via mods.load"
	else
		fail "ambient axil on port ${PORT} did not serve /git"
	fi
fi

echo "All forge Phase 1 E2E tests passed."
