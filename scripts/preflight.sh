#!/bin/sh
# scripts/preflight.sh — One-command ship preflight for any repo in this workspace.
# Auto-detects repo capabilities (Makefile test, npm/include parity, npm tests,
# Deno lint/tests, CHANGELOG SemVer order, Bark pack/verify, internal-name gate).
#
# Usage:
#   sh scripts/preflight.sh [--skip-test] [--no-bark] [REPO_DIR]

set -eu

SITE_ROOT=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
SKIP_TEST=0
NO_BARK=0
TARGET=""

while [ $# -gt 0 ]; do
    case "$1" in
        --skip-test) SKIP_TEST=1; shift ;;
        --no-bark) NO_BARK=1; shift ;;
        -h|--help)
            sed -n '2,7p' "$0"
            exit 0
            ;;
        *)
            TARGET="$1"
            shift
            ;;
    esac
done

REPO="${TARGET:-$PWD}"
REPO=$(CDPATH= cd -- "$REPO" && pwd)
REL=$(printf '%s' "$REPO" | sed "s|^$SITE_ROOT/||")
[ "$REPO" = "$SITE_ROOT" ] && REL="."

echo "=== Preflight: $REL ==="

# 1. Native / Makefile tests (includes bark-check-slices when wired into test:)
has_make_test=0
if [ "${PREFLIGHT_LINT:-0}" = "1" ] && [ -f "$REPO/Makefile" ] && grep -Eq '^[[:space:]]*lint[[:space:]]*:' "$REPO/Makefile"; then
    echo ">>> 1a. make lint"
    make -C "$REPO" lint
fi
if [ "$REPO" = "$SITE_ROOT" ] && [ -f "$REPO/Makefile" ] && grep -Eq '^[[:space:]]*test-fast[[:space:]]*:' "$REPO/Makefile"; then
    has_make_test=1
    if [ "$SKIP_TEST" -eq 0 ]; then
        echo ">>> 1. make test-fast (root Tier 1)"
        make -C "$REPO" test-fast
    else
        echo ">>> 1. make test-fast (skipped via --skip-test)"
    fi
elif [ -f "$REPO/Makefile" ] && grep -Eq '^[[:space:]]*test[[:space:]]*:' "$REPO/Makefile"; then
    has_make_test=1
    if [ "$SKIP_TEST" -eq 0 ]; then
        echo ">>> 1. make test"
        make -C "$REPO" test
    else
        echo ">>> 1. make test (skipped via --skip-test)"
    fi
fi

# 2. NPM include & pkg-config drift + npm tests
if [ -f "$REPO/npm/package.json" ]; then
    echo ">>> 2. npm/include & *.pc parity"
    sh "$SITE_ROOT/scripts/check-npm-include-drift.sh" --repo "$REPO"
    if [ "$SKIP_TEST" -eq 0 ] && node -e "const p=require(process.argv[1]); process.exit(p.scripts && p.scripts.test ? 0 : 1)" "$REPO/npm/package.json" 2>/dev/null; then
        echo ">>> 2b. npm/ test suite"
        npm --prefix "$REPO/npm" test
    fi
fi

# 3. Root JS/TS/Deno package tests (when not already covered by Makefile test:)
if [ "$has_make_test" -eq 0 ] && [ -f "$REPO/package.json" ]; then
    if [ "${PREFLIGHT_LINT:-0}" = "1" ] && node -e "const p=require(process.argv[1]); process.exit(p.scripts && p.scripts.lint ? 0 : 1)" "$REPO/package.json" 2>/dev/null; then
        echo ">>> 3a. npm run lint"
        npm --prefix "$REPO" run lint
    fi
    if [ "$SKIP_TEST" -eq 0 ] && node -e "const p=require(process.argv[1]); process.exit(p.scripts && p.scripts.test ? 0 : 1)" "$REPO/package.json" 2>/dev/null; then
        echo ">>> 3b. npm test"
        npm --prefix "$REPO" test
    fi
fi

# 4. CHANGELOG.md SemVer ordering
if [ -f "$REPO/CHANGELOG.md" ] && [ -f "$SITE_ROOT/scripts/release-preflight.sh" ]; then
    echo ">>> 4. CHANGELOG.md SemVer ordering"
    sh "$SITE_ROOT/scripts/release-preflight.sh" --changelog-file "$REPO/CHANGELOG.md"
fi

# 5. Bark packaging & verification (for repos with package.json "bark" manifest)
if [ "$NO_BARK" -eq 0 ] && [ -f "$REPO/package.json" ] && \
   node -e "const p=require(process.argv[1]); process.exit(p && typeof p.bark === 'object' ? 0 : 1)" "$REPO/package.json" 2>/dev/null; then
    if command -v bark-pack >/dev/null 2>&1; then
        bark_mode=$(node -e "const p=require(process.argv[1]); console.log((p.bark && p.bark.mode) || '')" "$REPO/package.json" 2>/dev/null || true)
        tmp_out=$(mktemp -d /tmp/preflight-bark-XXXXXX)
        trap 'rm -rf "$tmp_out" "${tmp_out}.vault"' EXIT HUP INT TERM
        echo ">>> 5. bark-pack ($REL, mode=${bark_mode:-auto})"
        if [ "$bark_mode" = "open" ]; then
            bark-pack --repo "$REPO" --dirty --out "$tmp_out"
            if command -v bark-verify >/dev/null 2>&1; then
                echo ">>> 5b. bark-verify --smoke"
                bark-verify --smoke "$tmp_out"
            fi
        else
            bark-pack --repo "$REPO" --out "$tmp_out"
        fi
        rm -rf "$tmp_out" "${tmp_out}.vault"
        trap - EXIT HUP INT TERM
    else
        echo ">>> 5. bark-pack: skipped (bark-pack not on PATH)"
    fi
fi

# 6. Public/private internal-name boundary gate
if [ -x "$SITE_ROOT/.business/scripts/check-no-internal-names.sh" ]; then
    echo ">>> 6. internal-name boundary check"
    sh "$SITE_ROOT/.business/scripts/check-no-internal-names.sh" --all
fi

echo "=== Preflight [$REL]: ALL PASS ==="
