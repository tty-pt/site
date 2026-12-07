#!/bin/sh
set -eu

# check-npm-include-drift.sh
# Verifies that npm/include/ mirrors canonical include/ and npm/*.pc mirrors
# root *.pc for every external/* (and optional .business/*) npm package that
# ships headers or pkg-config files.
#
# Usage:
#   sh scripts/check-npm-include-drift.sh [--no-business] [--repo <dir>]

root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
NO_BUSINESS=0
SINGLE_REPO=""

while [ $# -gt 0 ]; do
    case "$1" in
        --no-business) NO_BUSINESS=1; shift ;;
        --repo) SINGLE_REPO="$2"; shift 2 ;;
        -h|--help)
            sed -n '4,8p' "$0"
            exit 0
            ;;
        *)
            echo "Unknown option: $1" >&2
            exit 2
            ;;
    esac
done

echo "=== NPM Include & Pkg-config Drift Check ==="

errors=0
checked=0

check_repo() {
    dir="$1"
    [ -d "$dir" ] || return 0
    dir=$(CDPATH= cd -- "$dir" && pwd)
    pkg_json="$dir/npm/package.json"
    [ -f "$pkg_json" ] || return 0

    rel=$(printf '%s' "$dir" | sed "s|^$root/||")
    is_private=0
    case "$rel" in
        .business/*) is_private=1 ;;
    esac

    has_inc_file=$(node -e "const f=require(process.argv[1]).files||[]; process.exit(f.includes('include')?0:1)" "$pkg_json" 2>/dev/null && echo yes || echo no)
    has_pc_file=$(node -e "const f=require(process.argv[1]).files||[]; process.exit(f.some(x=>x.endsWith('.pc'))?0:1)" "$pkg_json" 2>/dev/null && echo yes || echo no)

    if [ -d "$dir/include" ] && { [ -d "$dir/npm/include" ] || [ "$has_inc_file" = "yes" ]; }; then
        checked=$((checked + 1))
        if [ ! -d "$dir/npm/include" ]; then
            echo "FAIL: $rel/npm/include missing (declared in npm/package.json files)" >&2
            errors=$((errors + 1))
        elif [ "$is_private" -eq 1 ]; then
            # Private repos keep internal headers in include/ that are intentionally
            # omitted from npm/include/; verify every exported npm/include/ file is
            # byte-identical to its canonical source in include/.
            drift=0
            while IFS= read -r npm_f; do
                [ -f "$npm_f" ] || continue
                sub=$(printf '%s' "$npm_f" | sed "s|^$dir/npm/include/||")
                src_f="$dir/include/$sub"
                if [ ! -f "$src_f" ]; then
                    echo "FAIL: $rel/npm/include/$sub has no canonical counterpart in $rel/include/" >&2
                    drift=1
                elif ! cmp -s "$src_f" "$npm_f"; then
                    echo "FAIL: $rel/npm/include/$sub drifted from $rel/include/$sub (run make sync-npm-headers)" >&2
                    drift=1
                fi
            done <<EOF
$(find "$dir/npm/include" -type f | sort)
EOF
            if [ "$drift" -ne 0 ]; then
                errors=$((errors + 1))
            else
                echo "PASS: $rel/npm/include matches canonical headers in $rel/include"
            fi
        elif ! diff_out=$(diff -rq "$dir/include" "$dir/npm/include" 2>&1); then
            echo "FAIL: $rel/npm/include drifted from $rel/include:" >&2
            printf '%s\n' "$diff_out" | sed 's/^/  /' >&2
            errors=$((errors + 1))
        else
            echo "PASS: $rel/npm/include matches $rel/include"
        fi
    fi

    if [ "$has_pc_file" = "yes" ]; then
        for pc in "$dir"/*.pc; do
            [ -f "$pc" ] || continue
            base=$(basename "$pc")
            npm_pc="$dir/npm/$base"
            if [ ! -f "$npm_pc" ]; then
                echo "FAIL: $rel/npm/$base missing (declared via '*.pc' in npm/package.json)" >&2
                errors=$((errors + 1))
            elif ! cmp -s "$pc" "$npm_pc"; then
                echo "FAIL: $rel/npm/$base drifted from $rel/$base" >&2
                errors=$((errors + 1))
            else
                echo "PASS: $rel/npm/$base matches $rel/$base"
            fi
        done
    fi
}

if [ -n "$SINGLE_REPO" ]; then
    check_repo "$SINGLE_REPO"
else
    for dir in "$root"/external/lib* "$root"/external/axil*; do
        check_repo "$dir"
    done
    if [ "$NO_BUSINESS" -eq 0 ] && [ -d "$root/.business" ]; then
        for dir in "$root"/.business/lib* "$root"/.business/axil*; do
            check_repo "$dir"
        done
    fi
fi

if [ "$errors" -gt 0 ]; then
    echo "ERROR: $errors npm/include or npm/*.pc drift issue(s) detected!" >&2
    exit 1
fi

echo "OK: all $checked npm/include trees and npm/*.pc files are in sync"
exit 0
