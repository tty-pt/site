#!/bin/sh
set -eu

# check-npm-include-drift.sh
# Verifies that npm/include/ mirrors canonical include/ and npm/*.pc mirrors
# root *.pc for every external/* npm package that ships headers or pkg-config files.

root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
echo "=== NPM Include & Pkg-config Drift Check ==="

errors=0
checked=0

for dir in "$root"/external/lib* "$root"/external/axil*; do
    [ -d "$dir" ] || continue
    pkg_json="$dir/npm/package.json"
    [ -f "$pkg_json" ] || continue

    rel=$(echo "$dir" | sed "s|^$root/||")
    has_inc_file=$(node -e "const f=require('$pkg_json').files||[]; process.exit(f.includes('include')?0:1)" 2>/dev/null && echo yes || echo no)
    has_pc_file=$(node -e "const f=require('$pkg_json').files||[]; process.exit(f.some(x=>x.endsWith('.pc'))?0:1)" 2>/dev/null && echo yes || echo no)

    if [ -d "$dir/include" ] && { [ -d "$dir/npm/include" ] || [ "$has_inc_file" = "yes" ]; }; then
        checked=$((checked + 1))
        if [ ! -d "$dir/npm/include" ]; then
            echo "FAIL: $rel/npm/include missing (declared in npm/package.json files)" >&2
            errors=$((errors + 1))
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
done

if [ "$errors" -gt 0 ]; then
    echo "ERROR: $errors npm/include or npm/*.pc drift issue(s) detected!" >&2
    exit 1
fi

echo "OK: all $checked npm/include trees and npm/*.pc files are in sync"
exit 0
