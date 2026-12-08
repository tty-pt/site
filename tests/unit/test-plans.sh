#!/bin/sh
# tests/unit/test-plans.sh — Unit tests for scripts/plans.sh
set -eu

REPO_ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
PLANS="$REPO_ROOT/scripts/plans.sh"
PASS=0
FAIL=0

assert_eq() {
    desc="$1"; got="$2"; want="$3"
    if [ "$got" = "$want" ]; then
        PASS=$((PASS + 1))
    else
        printf 'FAIL [%s]: got=%s want=%s\n' "$desc" "$got" "$want" >&2
        FAIL=$((FAIL + 1))
    fi
}

assert_contains() {
    desc="$1"; hay="$2"; needle="$3"
    case "$hay" in
        *"$needle"*) PASS=$((PASS + 1)) ;;
        *)
            printf 'FAIL [%s]: expected substring "%s"\n' "$desc" "$needle" >&2
            FAIL=$((FAIL + 1))
            ;;
    esac
}

assert_not_contains() {
    desc="$1"; hay="$2"; needle="$3"
    case "$hay" in
        *"$needle"*)
            printf 'FAIL [%s]: unexpected substring "%s"\n' "$desc" "$needle" >&2
            FAIL=$((FAIL + 1))
            ;;
        *) PASS=$((PASS + 1)) ;;
    esac
}

# 1. Real repository check
out=$("$PLANS" check)
assert_contains "real repo check" "$out" "OK:"
out_pub=$("$PLANS" check --public)
assert_contains "real repo public check" "$out_pub" "0 private"

# 2. Isolated fixture tests
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
mkdir -p "$TMP/docs" "$TMP/.business/docs"
printf '# pub spec\n' > "$TMP/docs/SPEC_A.md"
printf '# priv spec\n' > "$TMP/.business/docs/SPEC_B.md"

cat > "$TMP/docs/plans.tsv" <<'EOF'
id	bucket	prio	area	title	spec
pub-one	code	P2	core	Build public feature	docs/SPEC_A.md
EOF

cat > "$TMP/.business/plans.tsv" <<'EOF'
id	bucket	prio	area	title	spec
priv-one	ops	P1	release	Deploy "prod" release	.business/docs/SPEC_B.md
priv-two	qa	P3	release	Field QA check	.business/docs/SPEC_B.md
EOF

# check passes on clean fixture
out=$(PLANS_ROOT="$TMP" "$PLANS" check)
assert_eq "fixture check" "$out" "OK: 3 plans verified (1 public, 2 private)"

# filters
out_code=$(PLANS_ROOT="$TMP" "$PLANS" code)
assert_contains "filter code has pub-one" "$out_code" "pub-one"
assert_not_contains "filter code hides priv-one" "$out_code" "priv-one"

out_p1=$(PLANS_ROOT="$TMP" "$PLANS" p1)
assert_contains "filter p1 has priv-one" "$out_p1" "priv-one"
assert_not_contains "filter p1 hides pub-one" "$out_p1" "pub-one"

out_pub=$(PLANS_ROOT="$TMP" "$PLANS" --public)
assert_contains "public flag has pub-one" "$out_pub" "pub-one"
assert_not_contains "public flag hides priv-one" "$out_pub" "priv-one"

# JSON validity (including escaped quotes in title)
json=$(PLANS_ROOT="$TMP" "$PLANS" --json)
assert_contains "json escaped quotes" "$json" 'Deploy \"prod\" release'
if command -v python3 >/dev/null 2>&1; then
    cnt=$(printf '%s' "$json" | python3 -c 'import json,sys; d=json.load(sys.stdin); print(len(d))')
    assert_eq "json parse count" "$cnt" "3"
fi

# done: first removal still has 1 ref to SPEC_B -> no zombie warning
err=$(PLANS_ROOT="$TMP" "$PLANS" done priv-one 2>&1 >/dev/null)
assert_eq "done non-last no warning" "$err" ""

# done: second removal leaves 0 refs to SPEC_B -> zombie warning
err2=$(PLANS_ROOT="$TMP" "$PLANS" done priv-two 2>&1 >/dev/null)
assert_contains "done last emits zombie warning" "$err2" "WARNING: 0 remaining plans reference .business/docs/SPEC_B.md"

# done unknown id fails
if PLANS_ROOT="$TMP" "$PLANS" done does-not-exist >/dev/null 2>&1; then
    printf 'FAIL [done unknown id]: expected non-zero\n' >&2
    FAIL=$((FAIL + 1))
else
    PASS=$((PASS + 1))
fi

# check fails on missing spec
cat > "$TMP/docs/plans.tsv" <<'EOF'
id	bucket	prio	area	title	spec
bad-spec	code	P1	core	Broken path	docs/MISSING.md
EOF
if PLANS_ROOT="$TMP" "$PLANS" check --public >/dev/null 2>&1; then
    printf 'FAIL [missing spec]: expected non-zero\n' >&2
    FAIL=$((FAIL + 1))
else
    PASS=$((PASS + 1))
fi

# check fails on .business/ leak in public plans.tsv
cat > "$TMP/docs/plans.tsv" <<'EOF'
id	bucket	prio	area	title	spec
leak-one	code	P1	core	Leaked private ref	.business/docs/SPEC_B.md
EOF
if PLANS_ROOT="$TMP" "$PLANS" check --public >/dev/null 2>&1; then
    printf 'FAIL [public leak]: expected non-zero\n' >&2
    FAIL=$((FAIL + 1))
else
    PASS=$((PASS + 1))
fi

# check fails on duplicate id across public & private
cat > "$TMP/docs/plans.tsv" <<'EOF'
id	bucket	prio	area	title	spec
dup-id	code	P1	core	Public item	docs/SPEC_A.md
EOF
cat > "$TMP/.business/plans.tsv" <<'EOF'
id	bucket	prio	area	title	spec
dup-id	ops	P1	core	Private dup	.business/docs/SPEC_B.md
EOF
if PLANS_ROOT="$TMP" "$PLANS" check >/dev/null 2>&1; then
    printf 'FAIL [duplicate id]: expected non-zero\n' >&2
    FAIL=$((FAIL + 1))
else
    PASS=$((PASS + 1))
fi

printf 'test-plans.sh: %d passed, %d failed\n' "$PASS" "$FAIL"
[ "$FAIL" -eq 0 ]
