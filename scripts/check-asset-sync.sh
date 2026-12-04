#!/bin/sh
set -eu
# check-asset-sync.sh — Ensure staged htdocs/ files match their canonical
# git-tracked sources in external/*/htdocs/ and mods/*/htdocs/ with zero
# silent drift, and forbid static htdocs/index.html shadowing GET /.

root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
cd "$root"

FAIL=0
if [ -e htdocs/index.html ]; then
	echo "FAIL: forbidden static htdocs/index.html present (would shadow GET /)" >&2
	FAIL=1
fi

for d in external/* mods/*; do
	[ -d "$d/htdocs" ] || continue
	list=""
	if [ -e "$d/.git" ]; then
		list=$(git -C "$d" ls-files htdocs | sed 's|^htdocs/||' | sort)
	elif [ -e .git ]; then
		list=$(git ls-files "$d/htdocs" | sed "s|^$d/htdocs/||" | sort)
	else
		list=$(cd "$d/htdocs" && find . -type f | sed 's|^\./||' | sort)
	fi
	for rel in $list; do
		case "$rel" in
			index.html|*.map) continue ;;
		esac
		src="$d/htdocs/$rel"
		dst="htdocs/$rel"
		if [ ! -f "$dst" ]; then
			echo "FAIL: staged asset missing: $dst (source: $src)" >&2
			FAIL=1
		elif ! cmp -s "$src" "$dst"; then
			echo "FAIL: staged asset drift: $dst differs from $src (edit $src and re-run make stage-assets)" >&2
			FAIL=1
		fi
	done
done

if [ "$FAIL" -ne 0 ]; then
	echo "asset-sync check FAILED" >&2
	exit 1
fi
echo "asset-sync check PASS: all staged htdocs assets match canonical tracked sources (no static index.html)"
