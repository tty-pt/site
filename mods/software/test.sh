#!/bin/sh
set -e

BASE="http://localhost:${PORT:-8080}"
REPO_ROOT="$(cd ../.. && pwd)"
SOFTWARE_DIR="$REPO_ROOT/var/software"
COOKIE="/tmp/software_test_cookie_$$"
USER="softtest$$"

fail() { echo "FAIL: $1"; exit 1; }
pass() { echo "PASS: $1"; }

cleanup() {
	rm -f "$COOKIE" "/tmp/software_test_cookie_$$"* "/tmp/soft_test_$$"*
	rm -rf "$SOFTWARE_DIR/$USER" "/tmp/soft_prop_src_$$" "$SOFTWARE_DIR/proplib$$" "/tmp/soft_live_src_$$" "$SOFTWARE_DIR/livereload$$" "$SOFTWARE_DIR/privdoc$$" "$REPO_ROOT/var/grp/privgrp$$"
}
trap cleanup EXIT INT TERM

TMPFILE="/tmp/soft_test_$$"

# Extract csrf_token value from cookie jar
csrf_for() {
	grep csrf_token "$1" 2>/dev/null | awk '{print $NF}' | head -1
}

echo "=== Testing mods/software ==="

# 1. Listing GET /software/
echo -n "1. GET /software/... "
res=$(curl -s "$BASE/software/")
echo "$res" | grep -qi "Software" && pass "listing loaded" || fail "listing missing 'Software'"

# 2. Check real library & nd-* entries exist and dropped/made-up entries do not
echo -n "2. Verify catalog scope (real libs + nd-*, no bud-hyle/mk/axil-resume-search)... "
for slug in libcorm libbud libhyle nd-core nd-plant pi-mm; do
	c=$(curl -s -w "%{http_code}" -o /dev/null "$BASE/software/$slug")
	[ "$c" = "200" ] || fail "expected 200 for /software/$slug, got $c"
done
for removed in bud-hyle mk axil-resume-search; do
	c=$(curl -s -w "%{http_code}" -o /dev/null "$BASE/software/$removed")
	[ "$c" = "404" ] || fail "expected 404 for removed /software/$removed, got $c"
done
pass "catalog scope verified (real libs + nd-* present; bud-hyle/mk/axil-resume-search absent)"

# 3. Detail page GET /software/libcorm
echo -n "3. GET /software/libcorm detail page... "
corm_html=$(curl -s "$BASE/software/libcorm")
echo "$corm_html" | grep -q "libcorm" || fail "detail page missing libcorm"
echo "$corm_html" | grep -q "https://tty.pt/git/tty-pt/libcorm" || fail "missing forge repo link"
echo "$corm_html" | grep -q "BSD-2-Clause" || fail "missing license badge"
echo "$corm_html" | grep -q "<h1" || fail "missing markdown rendered h1"
echo "$corm_html" | grep -q "<h2" || fail "missing markdown rendered h2"
echo "$corm_html" | grep -q "<code" || fail "missing markdown rendered code"
pass "libcorm detail page rendered with parsed markdown and repo link"

# 4. Detail page GET /software/pi-mm (must NOT show unrelated C man pages)
echo -n "4. GET /software/pi-mm detail page... "
pimm_html=$(curl -s "$BASE/software/pi-mm")
echo "$pimm_html" | grep -q "pi-mm" || fail "detail page missing pi-mm"
echo "$pimm_html" | grep -q "https://tty.pt/git/tty-pt/pi-mm" || fail "missing forge repo link"
echo "$pimm_html" | grep -q "/software/pi-mm/man/" && fail "pi-mm must not contain C man pages" || true
pass "pi-mm detail page rendered accurately without unrelated C man pages"

# 5. Register and login as test user
echo -n "5. Register test user... "
code=$(curl -sw "%{http_code}" -o /dev/null -c "$COOKIE" -X POST "$BASE/auth/register" \
	-d "username=$USER&password=pass1234&password2=pass1234&email=test@test.com")
[ "$code" = "303" ] && pass "registered" || fail "expected 303, got $code"

# Seed cookie jar with a csrf_token
curl -s -b "$COOKIE" -c "$COOKIE" "$BASE/software/add" > /dev/null

# 6. Add a new software entry via POST /software/add
echo -n "6. POST /software/add... "
echo "# Custom Soft\n\nThis is a **custom** test project with [docs](https://github.com/tty-pt/custom)." > "$TMPFILE"
csrf=$(csrf_for "$COOKIE")
code=$(curl -sw "%{http_code}" -o /dev/null -b "$COOKIE" \
	-X POST "$BASE/software/add" \
	-F "title=$USER" \
	-F "repo_url=https://github.com/tty-pt/$USER" \
	-F "summary=A dynamic test module" \
	-F "version=1.0.0" \
	-F "license=MIT" \
	-F "category=Test" \
	-F "body_content=@$TMPFILE" \
	-F "csrf_token=$csrf")
[ "$code" = "303" ] && pass "add redirects" || fail "expected 303, got $code"

# 7. Verify newly created software detail page
echo -n "7. Verify detail of added software... "
new_html=$(curl -s "$BASE/software/$USER")
echo "$new_html" | grep -q "$USER" || fail "missing title in detail"
echo "$new_html" | grep -q "https://github.com/tty-pt/$USER" || fail "missing repo link"
echo "$new_html" | grep -q "<strong>custom</strong>" || fail "missing markdown bold"
echo "$new_html" | grep -q "https://github.com/tty-pt/custom" || fail "missing markdown parsed link"
pass "added software detail page verified"

# 8. Delete newly added software
echo -n "8. Delete added software... "
csrf=$(csrf_for "$COOKIE")
code=$(curl -sw "%{http_code}" -o /dev/null -b "$COOKIE" \
	-X POST "$BASE/software/$USER/delete" \
	-F "csrf_token=$csrf")
[ "$code" = "303" ] && pass "delete redirects" || fail "expected 303, got $code"

# 9. Seeded man pages: axil-nd hand-written man(10) + cross-links + ?raw=1
if [ -f "$SOFTWARE_DIR/axil-nd/man/ban.10" ]; then
	echo -n "9. GET /software/axil-nd shows Manual Pages index... "
	nd_html=$(curl -s "$BASE/software/axil-nd")
	echo "$nd_html" | grep -q "/software/axil-nd/man/ban.10" || fail "axil-nd detail missing ban.10 link"
	pass "axil-nd manual page index rendered"

	echo -n "10. GET /software/axil-nd/man/ban.10 renders man(7) with cross-links... "
	man_html=$(curl -s "$BASE/software/axil-nd/man/ban.10")
	echo "$man_html" | grep -q 'class="man-page"' || fail "missing .man-page wrapper"
	echo "$man_html" | grep -q "BAN(10)" || fail "missing .TH header"
	echo "$man_html" | grep -q "<h2>NAME</h2>" || fail "missing NAME heading"
	echo "$man_html" | grep -q 'href="/software/axil-nd/man/target.10"' || fail "missing target(10) cross-link"
	echo "$man_html" | grep -q 'href="/software/axil-nd/man/unban.10"' || fail "missing unban(10) cross-link"
	pass "axil-nd man(10) rendered with cross-links"

	echo -n "11. GET /software/axil-nd/man/ban.10?raw=1 serves raw roff... "
	raw_roff=$(curl -s "$BASE/software/axil-nd/man/ban.10?raw=1")
	echo "$raw_roff" | grep -q '^\.TH BAN 10' || fail "raw roff missing .TH BAN 10"
	pass "raw roff served cleanly"
fi

# 12. Seeded Doxygen man(3) pages: libbud/bud.h.3
if [ -f "$SOFTWARE_DIR/libbud/man/bud.h.3" ]; then
	echo -n "12. GET /software/libbud/man/bud.h.3 renders Doxygen man(3)... "
	bud_html=$(curl -s "$BASE/software/libbud/man/bud.h.3")
	echo "$bud_html" | grep -q 'class="man-page"' || fail "missing .man-page wrapper on bud.h.3"
	echo "$bud_html" | grep -q "bud/bud.h(3)" || fail "missing bud/bud.h(3) header"
	echo "$bud_html" | grep -q "bud_field_desc" || fail "missing struct doc in bud.h.3"
	echo "$bud_html" | grep -q "BUD_NODE_ELEMENT" || fail "missing enumerator in bud.h.3"
	pass "libbud Doxygen man(3) rendered cleanly"
fi

# 13. Proprietary library publish parity (empty repo_url + README.md + docs/*.md + man/*.3)
PROP_ID="proplib$$"
PROP_SRC="/tmp/soft_prop_src_$$"
mkdir -p "$PROP_SRC/docs" "$PROP_SRC/man"
printf '# Proprietary SDK\n\nOverview of our closed-source library.\n' > "$PROP_SRC/README.md"
printf '# Architecture Guide\n\nNormal **prose** guide.\n' > "$PROP_SRC/docs/guide.md"
cat > "$PROP_SRC/man/prop.3" <<'EOF'
.TH "prop.h" 3 "2026" "prop 1.0" "Proprietary API"
.SH NAME
prop.h \- Closed-source API
.SH SYNOPSIS
.B int prop_init(void);
.SH DESCRIPTION
.PP
Safe <script>alert(1)</script> escaping check.
EOF

sh "$REPO_ROOT/scripts/publish-software-docs.sh" \
	--id "$PROP_ID" \
	--title "Proprietary SDK" \
	--summary "Closed-source commercial library" \
	--version "1.0.0" \
	--license "Proprietary" \
	--category "SDK" \
	--owner "tty-pt" \
	--src "$PROP_SRC" \
	--dest "$SOFTWARE_DIR" > /dev/null

echo -n "13. Proprietary entry detail hides GitHub/clone and lists docs/ + man/... "
prop_html=$(curl -s "$BASE/software/$PROP_ID")
echo "$prop_html" | grep -q "Proprietary SDK" || fail "missing proprietary title"
echo "$prop_html" | grep -q "git clone" && fail "proprietary lib should not show git clone" || true
echo "$prop_html" | grep -q "/software/$PROP_ID/docs/guide" || fail "missing docs/guide link"
echo "$prop_html" | grep -q "/software/$PROP_ID/man/prop.3" || fail "missing man/prop.3 link"
pass "proprietary entry rendered without repo link and with docs/man links"

echo -n "14. GET /software/$PROP_ID/docs/guide renders normal Markdown prose... "
doc_html=$(curl -s "$BASE/software/$PROP_ID/docs/guide")
echo "$doc_html" | grep -q 'class="software-readme"' || fail "doc page missing .software-readme"
echo "$doc_html" | grep -q 'class="man-page"' && fail "doc page should NOT use .man-page styling" || true
echo "$doc_html" | grep -q "<strong>prose</strong>" || fail "doc page missing rendered markdown"
pass "docs/ markdown page rendered with prose styling"

echo -n "15. GET /software/$PROP_ID/man/prop.3 renders man page with XSS escaped... "
pman_html=$(curl -s "$BASE/software/$PROP_ID/man/prop.3")
echo "$pman_html" | grep -q 'class="man-page"' || fail "prop man page missing .man-page"
echo "$pman_html" | grep -q "prop_init" || fail "prop man page missing synopsis"
echo "$pman_html" | grep -q "<script>" && fail "XSS script tag leaked in man page" || true
echo "$pman_html" | grep -q "&lt;script&gt;" || fail "missing escaped script tag"
pass "proprietary man(3) rendered safely"

echo -n "16. Path traversal and invalid doc names rejected on man/ and docs/ routes... "
tcode1=$(curl -s -w "%{http_code}" -o /dev/null --path-as-is "$BASE/software/$PROP_ID/man/..%2FREADME.md" 2>/dev/null || true)
tcode2=$(curl -s -w "%{http_code}" -o /dev/null --path-as-is "$BASE/software/$PROP_ID/docs/..%2FREADME" 2>/dev/null || true)
case "$tcode1" in 2*|3*) fail "man traversal was not rejected ($tcode1)" ;; esac
case "$tcode2" in 2*|3*) fail "docs traversal was not rejected ($tcode2)" ;; esac
bcode1=$(curl -s -w "%{http_code}" -o /dev/null "$BASE/software/$PROP_ID/man/.hidden")
bcode2=$(curl -s -w "%{http_code}" -o /dev/null "$BASE/software/$PROP_ID/man/foo..bar")
ncode1=$(curl -s -w "%{http_code}" -o /dev/null "$BASE/software/$PROP_ID/man/nonexistent.3")
ncode2=$(curl -s -w "%{http_code}" -o /dev/null "$BASE/software/$PROP_ID/docs/nonexistent")
alive=$(curl -s -w "%{http_code}" -o /dev/null "$BASE/software/$PROP_ID")
[ "$bcode1" = "400" ] || fail "expected 400 for dotfile man name, got $bcode1"
[ "$bcode2" = "400" ] || fail "expected 400 for '..' man name, got $bcode2"
[ "$ncode1" = "404" ] || fail "expected 404 for missing man page, got $ncode1"
[ "$ncode2" = "404" ] || fail "expected 404 for missing doc page, got $ncode2"
[ "$alive" = "200" ] || fail "server health check after traversal failed ($alive)"
pass "traversal & invalid names rejected (enc=$tcode1/$tcode2 bad=$bcode1/$bcode2 miss=$ncode1/$ncode2 alive=$alive)"

rm -rf "$PROP_SRC" "$SOFTWARE_DIR/$PROP_ID"

# 17. Verbatim GitHub README rendering on libcorm (logo, badges, GFM table, secondary README links)
echo -n "17. GET /software/libcorm renders GitHub README logo, table, and npm/README link... "
corm_full=$(curl -s "$BASE/software/libcorm")
echo "$corm_full" | grep -q 'src="/software/libcorm/files/assets/logo.png"' || fail "libcorm README missing rewritten logo src"
echo "$corm_full" | grep -q '<table>' || fail "libcorm README missing GFM table"
echo "$corm_full" | grep -q '/software/libcorm/docs/npm/README' || fail "libcorm missing npm/README link"
echo "$corm_full" | grep -q '/software/libcorm/docs/CHANGELOG' || fail "libcorm missing CHANGELOG link"
pass "verbatim GitHub README rendered with logo, table, and secondary READMEs"

# 18. Serve repo image asset + nested secondary READMEs
echo -n "18. GET /software/libcorm/files/assets/logo.png & /docs/npm/README.md... "
img_code=$(curl -s -w "%{http_code}" -o /dev/null "$BASE/software/libcorm/files/assets/logo.png")
[ "$img_code" = "200" ] || fail "expected 200 for libcorm logo.png, got $img_code"
npm_md_html=$(curl -s "$BASE/software/libcorm/docs/npm/README.md")
echo "$npm_md_html" | grep -q 'class="software-readme"' || fail "nested npm/README.md missing .software-readme"
echo "$npm_md_html" | grep -q 'npm/README' || fail "nested npm/README.md missing breadcrumb label"
chg_code=$(curl -s -w "%{http_code}" -o /dev/null "$BASE/software/libcorm/docs/CHANGELOG")
[ "$chg_code" = "200" ] || fail "expected 200 for libcorm CHANGELOG, got $chg_code"
pass "repo image asset and nested READMEs served cleanly"

# 19. Traversal and invalid path rejection on /files/*
echo -n "19. Reject traversal & disallowed extensions on /software/libcorm/files/*... "
fbad1=$(curl -s -w "%{http_code}" -o /dev/null --path-as-is "$BASE/software/libcorm/files/..%2FREADME.md" 2>/dev/null || true)
fbad2=$(curl -s -w "%{http_code}" -o /dev/null "$BASE/software/libcorm/files/.hidden.png")
fbad3=$(curl -s -w "%{http_code}" -o /dev/null "$BASE/software/libcorm/files/assets/foo..bar.png")
case "$fbad1" in 2*|3*) fail "files traversal not rejected ($fbad1)" ;; esac
[ "$fbad2" = "400" ] || fail "expected 400 for dotfile asset, got $fbad2"
[ "$fbad3" = "400" ] || fail "expected 400 for '..' asset, got $fbad3"
pass "files/* traversal and invalid names rejected (enc=$fbad1 bad=$fbad2/$fbad3)"

# 20. Internal dev docs excluded; user-facing nested docs included
echo -n "20. Verify dev docs excluded (BUGS/PLAN/ROADMAP/TODO/AGENTS) and nd-plant docs served... "
for devdoc in \
	libcorm/docs/BUGS \
	libbud/docs/PLAN \
	axil/docs/TODO \
	pi-mm/docs/AGENTS \
	pi-mm/docs/MASTER_PLAN; do
	dc=$(curl -s -w "%{http_code}" -o /dev/null "$BASE/software/$devdoc")
	[ "$dc" = "404" ] || fail "internal dev doc $devdoc should be 404, got $dc"
done
ndp_code=$(curl -s -w "%{http_code}" -o /dev/null "$BASE/software/nd-plant/docs/species/quercus_robur")
[ "$ndp_code" = "200" ] || fail "expected 200 for nd-plant species doc, got $ndp_code"
pass "dev docs excluded and user-facing nested docs served"

# 21. Repo-own GitHub raw/blob image URLs rewritten to 'self' and served (including .gif)
echo -n "21. Verify axil-tty usage.gif & pi-mm cover.png rewritten to 'self' and served... "
tty_html=$(curl -s "$BASE/software/axil-tty")
echo "$tty_html" | grep -q 'src="/software/axil-tty/files/usage.gif"' || fail "axil-tty usage.gif not rewritten to self"
gif_code=$(curl -s -w "%{http_code}" -o /dev/null "$BASE/software/axil-tty/files/usage.gif")
[ "$gif_code" = "200" ] || fail "expected 200 for axil-tty usage.gif, got $gif_code"
pimm_full=$(curl -s "$BASE/software/pi-mm")
echo "$pimm_full" | grep -q 'src="/software/pi-mm/files/cover.png"' || fail "pi-mm cover.png not rewritten to self"
echo "$pimm_full" | grep -q 'raw.githubusercontent.com' && fail "pi-mm should not leak raw.githubusercontent.com img" || true
cov_code=$(curl -s -w "%{http_code}" -o /dev/null "$BASE/software/pi-mm/files/cover.png")
[ "$cov_code" = "200" ] || fail "expected 200 for pi-mm cover.png, got $cov_code"
pass "repo-own GitHub images rewritten to 'self' and served (gif=$gif_code cover=$cov_code)"

# 22. Strict per-route CSP: img.shields.io ONLY on /software/* detail/doc routes, never on global routes
echo -n "22. Verify CSP allows img.shields.io on /software/libcorm and stays 'self' data: on /... "
soft_csp=$(curl -sI "$BASE/software/libcorm" | grep -i '^content-security-policy:' | tr -d '\r')
home_csp=$(curl -sI "$BASE/" | grep -i '^content-security-policy:' | tr -d '\r')
echo "$soft_csp" | grep -q "img-src 'self' data: https://img.shields.io;" || fail "software CSP missing explicit img.shields.io allowlist: $soft_csp"
echo "$home_csp" | grep -q "img-src 'self' data:;" || fail "home CSP must remain strictly 'self' data:: $home_csp"
echo "$home_csp" | grep -q "shields.io" && fail "home CSP leaked shields.io: $home_csp" || true
pass "CSP isolation verified (software explicit allowlist; global strictly 'self' data:)"

# 23. Authenticated POST /software/:id/reload endpoint
if [ -z "${SOFTWARE_RELOAD_TOKEN:-}" ]; then
	echo -n "23. POST /software/libcorm/reload fails closed (503) when token unset... "
	rc_dis=$(curl -s -w "%{http_code}" -o /dev/null -X POST "$BASE/software/libcorm/reload")
	[ "$rc_dis" = "503" ] || fail "expected 503 when SOFTWARE_RELOAD_TOKEN unset, got $rc_dis"
	pass "reload endpoint fails closed (503)"
else
	echo -n "23. POST /software/:id/reload auth & input validation... "
	rc_noauth=$(curl -s -w "%{http_code}" -o /dev/null -X POST "$BASE/software/libcorm/reload")
	rc_badtok=$(curl -s -w "%{http_code}" -o /dev/null -X POST -H "Authorization: Bearer wrong-token" "$BASE/software/libcorm/reload")
	rc_badid=$(curl -s -w "%{http_code}" -o /dev/null -X POST -H "Authorization: Bearer $SOFTWARE_RELOAD_TOKEN" "$BASE/software/.hidden/reload")
	rc_miss=$(curl -s -w "%{http_code}" -o /dev/null -X POST -H "Authorization: Bearer $SOFTWARE_RELOAD_TOKEN" "$BASE/software/no-such-software-$$/reload")
	[ "$rc_noauth" = "401" ] || fail "expected 401 without auth header, got $rc_noauth"
	[ "$rc_badtok" = "401" ] || fail "expected 401 with wrong token, got $rc_badtok"
	[ "$rc_badid" = "400" ] || fail "expected 400 with dotfile id, got $rc_badid"
	[ "$rc_miss" = "404" ] || fail "expected 404 for nonexistent software, got $rc_miss"
	pass "auth & validation enforced (noauth=$rc_noauth badtok=$rc_badtok badid=$rc_badid miss=$rc_miss)"

	echo -n "24. Publish + live reload updates /software catalog, FTS, and preserves comments.txt... "
	LIVE_ID="livereload$$"
	LIVE_SRC="/tmp/soft_live_src_$$"
	mkdir -p "$LIVE_SRC"
	cat > "$LIVE_SRC/.ttypt-docs" <<EOF
id=$LIVE_ID
title=LiveReloadTest
category=ReloadCat
version=1.0.0
doxygen=0
EOF
	printf '# LiveReloadTest\n\n> UniqueLiveToken%s initial summary.\n' "$$" > "$LIVE_SRC/README.md"

	sh "$REPO_ROOT/scripts/publish-software-docs.sh" \
		--src "$LIVE_SRC" \
		--dest "$SOFTWARE_DIR" \
		--no-reload >/dev/null

	pre_fts=$(curl -s "$BASE/software/?q=UniqueLiveToken$$")
	echo "$pre_fts" | grep -q "LiveReloadTest" && fail "unreloaded item unexpectedly present before reload" || true

	rc_ok=$(curl -s -w "%{http_code}" -o /dev/null -X POST \
		-H "Authorization: Bearer $SOFTWARE_RELOAD_TOKEN" \
		"$BASE/software/$LIVE_ID/reload")
	[ "$rc_ok" = "200" ] || fail "expected 200 on reload, got $rc_ok"

	fts_v1=$(curl -s "$BASE/software/?q=UniqueLiveToken$$")
	echo "$fts_v1" | grep -q "LiveReloadTest" || fail "live-reloaded item missing from FTS search"
	echo "$fts_v1" | grep -q "1.0.0" || fail "live-reloaded version 1.0.0 missing from /software/ catalog"

	printf 'bob: Persistent live comment\n' > "$SOFTWARE_DIR/$LIVE_ID/comments.txt"
	sed -i 's/version=1.0.0/version=2.5.0/' "$LIVE_SRC/.ttypt-docs"
	printf '# LiveReloadTest\n\n> UpdatedLiveToken%s second release.\n' "$$" > "$LIVE_SRC/README.md"

	sh "$REPO_ROOT/scripts/publish-software-docs.sh" \
		--src "$LIVE_SRC" \
		--dest "$SOFTWARE_DIR" \
		--reload-url "$BASE/software/$LIVE_ID/reload" \
		--reload-token "$SOFTWARE_RELOAD_TOKEN" >/dev/null

	grep -q "Persistent live comment" "$SOFTWARE_DIR/$LIVE_ID/comments.txt" || fail "comments.txt was clobbered on republish"
	fts_v2=$(curl -s "$BASE/software/?q=UpdatedLiveToken$$")
	echo "$fts_v2" | grep -q "2.5.0" || fail "reloaded v2.5.0 not reflected in FTS search"

	rm -rf "$LIVE_SRC" "$SOFTWARE_DIR/$LIVE_ID"
	pass "live reload updated catalog & FTS (absent -> 1.0.0 -> 2.5.0) and preserved comments.txt"
fi

# 25-31. Comprehensive gated software access-control matrix (anon / unauth / users ACL / group ACL / owner)
PRIV_ID="privdoc$$"
PRIV_SECRET="GatedSecretToken$$"
PRIV_GRP="privgrp$$"
U_UNAUTH="softunauth$$"
U_ACL="softacl$$"
U_GRP="softgrp$$"
C_UNAUTH="/tmp/software_test_cookie_$$_unauth"
C_ACL="/tmp/software_test_cookie_$$_acl"
C_GRP="/tmp/software_test_cookie_$$_grp"

echo -n "25. Provision private software fixture + users/group ACLs... "
# Register additional test users
for pair in "$U_UNAUTH:$C_UNAUTH" "$U_ACL:$C_ACL" "$U_GRP:$C_GRP"; do
	u="${pair%%:*}"
	cj="${pair#*:}"
	rc=$(curl -sw "%{http_code}" -o /dev/null -c "$cj" -X POST "$BASE/auth/register" \
		-d "username=$u&password=pass1234&password2=pass1234&email=${u}@test.com")
	[ "$rc" = "303" ] || fail "failed to register $u ($rc)"
done

# Have U_GRP create group $PRIV_GRP so U_GRP is an axil-auth member of $PRIV_GRP
curl -s -b "$C_GRP" -c "$C_GRP" "$BASE/grp/add" > /dev/null
csrf_grp=$(csrf_for "$C_GRP")
rc=$(curl -sw "%{http_code}" -o /dev/null -b "$C_GRP" \
	-X POST "$BASE/grp/add" \
	-F "title=$PRIV_GRP" \
	-F "csrf_token=$csrf_grp")
[ "$rc" = "303" ] || fail "failed to create group $PRIV_GRP ($rc)"

# Owner ($USER) creates private software entry via POST /software/add so it is indexed in FTS + dataset
printf '# Private Fixture\n\nConfidential docs containing %s token.\n' "$PRIV_SECRET" > "$TMPFILE"
curl -s -b "$COOKIE" -c "$COOKIE" "$BASE/software/add" > /dev/null
csrf=$(csrf_for "$COOKIE")
rc=$(curl -sw "%{http_code}" -o /dev/null -b "$COOKIE" \
	-X POST "$BASE/software/add" \
	-F "title=$PRIV_ID" \
	-F "repo_url=" \
	-F "summary=Restricted test fixture $PRIV_SECRET" \
	-F "version=1.0.0" \
	-F "license=Proprietary" \
	-F "category=Gated" \
	-F "body_content=@$TMPFILE" \
	-F "csrf_token=$csrf")
[ "$rc" = "303" ] || fail "failed to add private fixture $PRIV_ID ($rc)"

# Attach docs, man, files, and ACL metadata (private + users + group) with 0750/0640 permissions
mkdir -p "$SOFTWARE_DIR/$PRIV_ID/docs" "$SOFTWARE_DIR/$PRIV_ID/man" "$SOFTWARE_DIR/$PRIV_ID/files"
printf '# Secret Guide\n\nGated guide %s.\n' "$PRIV_SECRET" > "$SOFTWARE_DIR/$PRIV_ID/docs/secret-guide.md"
cat > "$SOFTWARE_DIR/$PRIV_ID/man/secret.3" <<EOF
.TH "secret.h" 3 "2026" "secret 1.0" "Gated API"
.SH NAME
secret.h \\- Gated API ($PRIV_SECRET)
EOF
# Minimal 1x1 PNG
printf '\211PNG\r\n\032\n\000\000\000\rIHDR\000\000\000\001\000\000\000\001\010\006\000\000\000\037\025\304\211\000\000\000\nIDATx\234c\000\001\000\000\005\000\001\r\n-\264\000\000\000\000IEND\256B\140\202' > "$SOFTWARE_DIR/$PRIV_ID/files/secret.png"
: > "$SOFTWARE_DIR/$PRIV_ID/private"
printf '# Per-user ACL fixture\n\n  %s  \n' "$U_ACL" > "$SOFTWARE_DIR/$PRIV_ID/users"
printf '%s\n' "$PRIV_GRP" > "$SOFTWARE_DIR/$PRIV_ID/group"
chmod -R u+rwX,g=rX,o= "$SOFTWARE_DIR/$PRIV_ID"
pass "private fixture provisioned (0750/0640, private, users=$U_ACL, group=$PRIV_GRP)"

# Helper to extract JSON "total":N
json_total() {
	printf '%s' "$1" | sed -nE 's/.*"total"[[:space:]]*:[[:space:]]*([0-9]+).*/\1/p' | head -n 1
}

echo -n "26. Anonymous cannot see private fixture in list/search/json/bin/dataset/direct routes... "
anon_list=$(curl -s "$BASE/software/")
echo "$anon_list" | grep -q "$PRIV_ID" && fail "anon /software/ leaked $PRIV_ID" || true
anon_q=$(curl -s "$BASE/software/?q=$PRIV_SECRET")
echo "$anon_q" | grep -q "$PRIV_ID" && fail "anon FTS search leaked $PRIV_ID" || true
anon_json=$(curl -s "$BASE/software/?format=json&per_page=200")
echo "$anon_json" | grep -q "$PRIV_ID" && fail "anon ?format=json leaked $PRIV_ID" || true
anon_bin=$(curl -s "$BASE/software/?format=bin&per_page=200" | tr -cd '[:print:]')
echo "$anon_bin" | grep -q "$PRIV_ID" && fail "anon ?format=bin leaked $PRIV_ID" || true
anon_total=$(json_total "$anon_json")
[ "${anon_total:-0}" -gt 0 ] || fail "expected anon_total > 0, got '$anon_total'"

for sub in "" "/man/secret.3" "/docs/secret-guide" "/files/secret.png"; do
	c=$(curl -s -w "%{http_code}" -o /dev/null "$BASE/software/$PRIV_ID$sub")
	case "$c" in
		303|401) ;;
		*) fail "anon GET /software/$PRIV_ID$sub expected 303/401, got $c" ;;
	esac
done
c_ds=$(curl -s -w "%{http_code}" -o /dev/null "$BASE/api/dataset/software.items")
c_dsi=$(curl -s -w "%{http_code}" -o /dev/null "$BASE/api/dataset/software.items/$PRIV_ID")
[ "$c_ds" = "401" ] || fail "anon GET /api/dataset/software.items expected 401, got $c_ds"
[ "$c_dsi" = "401" ] || fail "anon GET /api/dataset/software.items/$PRIV_ID expected 401, got $c_dsi"
pass "anonymous denied everywhere (total=$anon_total, ds=$c_ds/$c_dsi)"

echo -n "27. Logged-in unauthorized user denied everywhere (403 + omitted from list/dataset/pick)... "
un_list=$(curl -s -b "$C_UNAUTH" "$BASE/software/")
echo "$un_list" | grep -q "$PRIV_ID" && fail "unauth /software/ leaked $PRIV_ID" || true
un_q=$(curl -s -b "$C_UNAUTH" "$BASE/software/?q=$PRIV_SECRET")
echo "$un_q" | grep -q "$PRIV_ID" && fail "unauth FTS search leaked $PRIV_ID" || true
un_json=$(curl -s -b "$C_UNAUTH" "$BASE/software/?format=json&per_page=200")
echo "$un_json" | grep -q "$PRIV_ID" && fail "unauth ?format=json leaked $PRIV_ID" || true
un_total=$(json_total "$un_json")
[ "$un_total" = "$anon_total" ] || fail "unauth total ($un_total) should equal anon total ($anon_total)"

for sub in "" "/man/secret.3" "/docs/secret-guide" "/files/secret.png"; do
	c=$(curl -s -w "%{http_code}" -o /dev/null -b "$C_UNAUTH" "$BASE/software/$PRIV_ID$sub")
	[ "$c" = "403" ] || fail "unauth GET /software/$PRIV_ID$sub expected 403, got $c"
done

un_ds=$(curl -s -b "$C_UNAUTH" "$BASE/api/dataset/software.items?limit=200")
echo "$un_ds" | grep -q "$PRIV_ID" && fail "unauth /api/dataset/software.items leaked $PRIV_ID" || true
echo "$un_ds" | grep -q "$PRIV_SECRET" && fail "unauth /api/dataset/software.items leaked secret body" || true
un_dsi_c=$(curl -s -w "%{http_code}" -o /dev/null -b "$C_UNAUTH" "$BASE/api/dataset/software.items/$PRIV_ID")
[ "$un_dsi_c" = "403" ] || fail "unauth GET /api/dataset/software.items/$PRIV_ID expected 403, got $un_dsi_c"
un_pick=$(curl -s -b "$C_UNAUTH" "$BASE/pick/software.items/options?q=$PRIV_ID")
echo "$un_pick" | grep -q "$PRIV_ID" && fail "unauth /pick/software.items/options leaked $PRIV_ID" || true
pass "unauthorized user blocked (403 on detail/man/docs/files/dataset-item, omitted from list/dataset/pick)"

echo -n "28. Per-user ACL (<item>/users) grants full access... "
acl_q=$(curl -s -b "$C_ACL" "$BASE/software/?q=$PRIV_SECRET")
echo "$acl_q" | grep -q "$PRIV_ID" || fail "ACL user missing $PRIV_ID in FTS search"
for sub in "" "/man/secret.3" "/docs/secret-guide" "/files/secret.png"; do
	c=$(curl -s -w "%{http_code}" -o /dev/null -b "$C_ACL" "$BASE/software/$PRIV_ID$sub")
	[ "$c" = "200" ] || fail "ACL user GET /software/$PRIV_ID$sub expected 200, got $c"
done
acl_ds=$(curl -s -b "$C_ACL" "$BASE/api/dataset/software.items?q=$PRIV_SECRET")
echo "$acl_ds" | grep -q "$PRIV_ID" || fail "ACL user missing $PRIV_ID in /api/dataset/software.items"
acl_dsi_c=$(curl -s -w "%{http_code}" -o /dev/null -b "$C_ACL" "$BASE/api/dataset/software.items/$PRIV_ID")
[ "$acl_dsi_c" = "200" ] || fail "ACL user GET /api/dataset/software.items/$PRIV_ID expected 200, got $acl_dsi_c"
pass "users ACL member granted 200 across search, detail, man, docs, files, and dataset API"

echo -n "29. Group ACL (<item>/group) grants full access... "
grp_q=$(curl -s -b "$C_GRP" "$BASE/software/?q=$PRIV_SECRET")
echo "$grp_q" | grep -q "$PRIV_ID" || fail "group user missing $PRIV_ID in FTS search"
for sub in "" "/man/secret.3" "/docs/secret-guide" "/files/secret.png"; do
	c=$(curl -s -w "%{http_code}" -o /dev/null -b "$C_GRP" "$BASE/software/$PRIV_ID$sub")
	[ "$c" = "200" ] || fail "group user GET /software/$PRIV_ID$sub expected 200, got $c"
done
grp_dsi_c=$(curl -s -w "%{http_code}" -o /dev/null -b "$C_GRP" "$BASE/api/dataset/software.items/$PRIV_ID")
[ "$grp_dsi_c" = "200" ] || fail "group user GET /api/dataset/software.items/$PRIV_ID expected 200, got $grp_dsi_c"
pass "group member granted 200 across search, detail, man, docs, files, and dataset API"

echo -n "30. Owner has full access and sees total = anon_total + 1... "
own_json=$(curl -s -b "$COOKIE" "$BASE/software/?format=json&per_page=200")
echo "$own_json" | grep -q "$PRIV_ID" || fail "owner missing $PRIV_ID in ?format=json"
own_total=$(json_total "$own_json")
want_own_total=$((anon_total + 1))
[ "$own_total" = "$want_own_total" ] || fail "owner total ($own_total) != anon_total + 1 ($want_own_total)"
for sub in "" "/man/secret.3" "/docs/secret-guide" "/files/secret.png"; do
	c=$(curl -s -w "%{http_code}" -o /dev/null -b "$COOKIE" "$BASE/software/$PRIV_ID$sub")
	[ "$c" = "200" ] || fail "owner GET /software/$PRIV_ID$sub expected 200, got $c"
done
own_dsi_c=$(curl -s -w "%{http_code}" -o /dev/null -b "$COOKIE" "$BASE/api/dataset/software.items/$PRIV_ID")
[ "$own_dsi_c" = "200" ] || fail "owner GET /api/dataset/software.items/$PRIV_ID expected 200, got $own_dsi_c"
pass "owner granted 200 everywhere and total count accurate ($anon_total -> $own_total)"

echo -n "31. Clean up private fixture via owner delete... "
curl -s -b "$COOKIE" -c "$COOKIE" "$BASE/software/$PRIV_ID" > /dev/null
csrf=$(csrf_for "$COOKIE")
rc=$(curl -sw "%{http_code}" -o /dev/null -b "$COOKIE" \
	-X POST "$BASE/software/$PRIV_ID/delete" \
	-F "csrf_token=$csrf")
[ "$rc" = "303" ] || fail "failed to delete private fixture ($rc)"
pass "private fixture deleted cleanly"

echo "=== All mods/software tests PASS ==="
