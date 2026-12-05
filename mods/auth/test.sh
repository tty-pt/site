#!/bin/sh
set -e

BASE="http://localhost:${PORT:-8080}"
COOKIE="/tmp/auth_test_cookie_$$"
USER="testuser_$$"

fail() { echo "FAIL: $1"; exit 1; }
pass() { echo "PASS: $1"; }

# 1. Empty session
echo -n "1. Empty session... "
out=$(curl -sb "$COOKIE" "$BASE/auth/api/session")
[ -z "$out" ] && pass "empty session" || fail "expected empty, got: $out"

# 2. Register valid user (saves cookie from redirect)
echo -n "2. Register valid user... "
code=$(curl -sw "%{http_code}" -o /dev/null -c "$COOKIE" -X POST "$BASE/auth/register" \
	-d "username=$USER&password=pass1234&password2=pass1234&email=test@test.com")
[ "$code" = "303" ] && pass "register redirects" || fail "expected 303, got $code"

# 3. Session set immediately after register (auto-login)
echo -n "3. Session set after register... "
out=$(curl -sb "$COOKIE" "$BASE/auth/api/session")
[ "$out" = "$USER" ] && pass "session returns user" || fail "expected '$USER', got: $out"

# 4. Logout
echo -n "4. Logout... "
code=$(curl -sw "%{http_code}" -o /dev/null -b "$COOKIE" -c "$COOKIE" "$BASE/auth/logout")
[ "$code" = "303" ] && pass "logout redirects" || fail "expected 303, got $code"

# 5. Session empty after logout
echo -n "5. Session empty after logout... "
out=$(curl -sb "$COOKIE" "$BASE/auth/api/session")
[ -z "$out" ] && pass "session empty" || fail "expected empty, got: $out"

# 6. Login after register
echo -n "6. Login after register... "
code=$(curl -sw "%{http_code}" -o /dev/null -c "$COOKIE" -X POST "$BASE/auth/login" \
	-d "username=$USER&password=pass1234")
[ "$code" = "303" ] && pass "login redirects" || fail "expected 303, got $code"

# 7. Session with cookie after login
echo -n "7. Session with cookie after login... "
out=$(curl -sb "$COOKIE" "$BASE/auth/api/session")
[ "$out" = "$USER" ] && pass "session returns user" || fail "expected '$USER', got: $out"

# 8. Logout
echo -n "8. Logout... "
code=$(curl -sw "%{http_code}" -o /dev/null -b "$COOKIE" -c "$COOKIE" "$BASE/auth/logout")
[ "$code" = "303" ] && pass "logout redirects" || fail "expected 303, got $code"

# 9. Session empty after logout
echo -n "9. Session empty after logout... "
out=$(curl -sb "$COOKIE" "$BASE/auth/api/session")
[ -z "$out" ] && pass "session empty" || fail "expected empty, got: $out"

# 10. Register duplicate
echo -n "10. Register duplicate... "
out=$(curl -s -X POST "$BASE/auth/register" \
	-d "username=$USER&password=pass1234&password2=pass1234&email=test2@test.com")
echo "$out" | grep -qi "exists" && pass "duplicate rejected" || fail "expected 'exists', got: $out"

# 11. Login wrong password
echo -n "11. Login wrong password... "
out=$(curl -s -X POST "$BASE/auth/login" -d "username=$USER&password=wrongpass")
echo "$out" | grep -q "Invalid" && pass "wrong password rejected" || fail "expected 'Invalid', got: $out"

# 12. Login nonexistent user
echo -n "12. Login nonexistent user... "
status=$(curl -s -o /dev/null -w "%{http_code}" -X POST "$BASE/auth/login" -d "username=nobody_$$&password=pass1234")
[ "$status" = "401" ] && pass "nonexistent rejected" || fail "expected 401, got: $status"

# 13. Unauthenticated /auth/keys & /auth/tokens redirect to login
echo -n "13. Unauthenticated /auth/keys redirects... "
code=$(curl -s -o /dev/null -w "%{http_code}" "$BASE/auth/keys")
[ "$code" = "303" ] && pass "keys redirects" || fail "expected 303, got: $code"

echo -n "14. Unauthenticated /auth/tokens redirects... "
code=$(curl -s -o /dev/null -w "%{http_code}" "$BASE/auth/tokens")
[ "$code" = "303" ] && pass "tokens redirects" || fail "expected 303, got: $code"

# Log back in for credential management tests
curl -s -o /dev/null -c "$COOKIE" -X POST "$BASE/auth/login" \
	-d "username=$USER&password=pass1234"

# 15. Authenticated GET /auth/keys sets CSRF cookie
echo -n "15. Authenticated GET /auth/keys... "
html=$(curl -s -b "$COOKIE" -c "$COOKIE" "$BASE/auth/keys")
csrf=$(awk '$6 == "csrf_token" { print $7 }' "$COOKIE" | tail -n 1)
[ -n "$csrf" ] && echo "$html" | grep -q "/auth/keys/add" && pass "keys page rendered with csrf" || fail "keys page missing form or csrf"

# 16. POST /auth/keys/add rejects bad CSRF
echo -n "16. POST /auth/keys/add bad CSRF... "
code=$(curl -s -o /dev/null -w "%{http_code}" -b "$COOKIE" -X POST "$BASE/auth/keys/add" \
	--data-urlencode "csrf_token=badtoken" \
	--data-urlencode "label=laptop" \
	--data-urlencode "pubkey=ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIOMqqnkVzrm0SdG6UOoqKLsabgH5C9okWi0dh2l9GKJl test@host")
[ "$code" = "403" ] && pass "bad csrf rejected" || fail "expected 403, got: $code"

# 17. POST /auth/keys/add registers key and lists it
echo -n "17. POST /auth/keys/add valid... "
code=$(curl -s -o /dev/null -w "%{http_code}" -b "$COOKIE" -c "$COOKIE" -X POST "$BASE/auth/keys/add" \
	--data-urlencode "csrf_token=$csrf" \
	--data-urlencode "label=laptop" \
	--data-urlencode "pubkey=ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIOMqqnkVzrm0SdG6UOoqKLsabgH5C9okWi0dh2l9GKJl test@host")
[ "$code" = "303" ] || fail "expected 303 on key add, got: $code"
html=$(curl -s -b "$COOKIE" -c "$COOKIE" "$BASE/auth/keys")
csrf=$(awk '$6 == "csrf_token" { print $7 }' "$COOKIE" | tail -n 1)
key_id=$(printf '%s\n' "$html" | sed -n 's/.*name="id" value="\([^"]*\)".*/\1/p' | head -n 1)
echo "$html" | grep -q "laptop" && [ -n "$key_id" ] && pass "key added ($key_id)" || fail "added key not listed"

# 18. POST /auth/keys/delete removes key
echo -n "18. POST /auth/keys/delete... "
code=$(curl -s -o /dev/null -w "%{http_code}" -b "$COOKIE" -c "$COOKIE" -X POST "$BASE/auth/keys/delete" \
	--data-urlencode "csrf_token=$csrf" \
	--data-urlencode "id=$key_id")
[ "$code" = "303" ] || fail "expected 303 on key delete, got: $code"
html=$(curl -s -b "$COOKIE" -c "$COOKIE" "$BASE/auth/keys")
echo "$html" | grep -q "laptop" && fail "deleted key still listed" || pass "key deleted"

# 19. Authenticated GET /auth/tokens and POST /auth/tokens/create (bad CSRF + valid)
echo -n "19. POST /auth/tokens/create bad CSRF... "
html=$(curl -s -b "$COOKIE" -c "$COOKIE" "$BASE/auth/tokens")
csrf=$(awk '$6 == "csrf_token" { print $7 }' "$COOKIE" | tail -n 1)
code=$(curl -s -o /dev/null -w "%{http_code}" -b "$COOKIE" -X POST "$BASE/auth/tokens/create" \
	--data-urlencode "csrf_token=wrong" \
	--data-urlencode "label=ci-bot" \
	--data-urlencode "scope_read=1")
[ "$code" = "403" ] && pass "bad csrf rejected" || fail "expected 403, got: $code"

echo -n "20. POST /auth/tokens/create valid (shown once)... "
body=$(curl -s -w "\n%{http_code}" -b "$COOKIE" -c "$COOKIE" -X POST "$BASE/auth/tokens/create" \
	--data-urlencode "csrf_token=$csrf" \
	--data-urlencode "label=ci-bot" \
	--data-urlencode "scope_read=1" \
	--data-urlencode "scope_write=1")
code=$(printf '%s\n' "$body" | tail -n 1)
[ "$code" = "201" ] || fail "expected 201 on token create, got: $code"
pat=$(printf '%s\n' "$body" | grep -Eo 'tty_pat_[0-9a-f]{48}' | head -n 1 || true)
[ -n "$pat" ] || fail "plaintext PAT not shown on create"
html=$(curl -s -b "$COOKIE" -c "$COOKIE" "$BASE/auth/tokens")
csrf=$(awk '$6 == "csrf_token" { print $7 }' "$COOKIE" | tail -n 1)
pat_id=$(printf '%s\n' "$html" | sed -n 's/.*name="id" value="\([^"]*\)".*/\1/p' | head -n 1)
echo "$html" | grep -q "$pat" && fail "plaintext PAT leaked on subsequent GET"
echo "$html" | grep -q "ci-bot" && [ -n "$pat_id" ] && pass "PAT created once ($pat_id)" || fail "PAT metadata not listed"

# 21. POST /auth/tokens/revoke marks token revoked and removes revoke button
echo -n "21. POST /auth/tokens/revoke... "
code=$(curl -s -o /dev/null -w "%{http_code}" -b "$COOKIE" -c "$COOKIE" -X POST "$BASE/auth/tokens/revoke" \
	--data-urlencode "csrf_token=$csrf" \
	--data-urlencode "id=$pat_id")
[ "$code" = "303" ] || fail "expected 303 on token revoke, got: $code"
html=$(curl -s -b "$COOKIE" -c "$COOKIE" "$BASE/auth/tokens")
echo "$html" | grep -q "revoked" || fail "revoked status not shown"
echo "$html" | grep -q "value=\"$pat_id\"" && fail "revoke form still present for revoked PAT" || pass "PAT revoked"

rm -f "$COOKIE"
rm -rf "../../var/auth/keys/$USER" "../../var/auth/tokens/$USER" 2>/dev/null || true
echo "All auth tests passed."
