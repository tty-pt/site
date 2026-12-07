#!/bin/sh
# scripts/release-preflight.sh — Run all pre-release invariants across the public
# release DAG (scripts/release-dag.tsv) before pushing Wave 0.
#
# Usage:
#   sh scripts/release-preflight.sh [--allow-dirty] [--no-business] [--changelog-file PATH]
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
DAG="$ROOT/scripts/release-dag.tsv"

ALLOW_DIRTY=0
NO_BUSINESS=0
SINGLE_CHANGELOG=""

while [ $# -gt 0 ]; do
	case "$1" in
		--allow-dirty) ALLOW_DIRTY=1; shift ;;
		--no-business) NO_BUSINESS=1; shift ;;
		--changelog-file) SINGLE_CHANGELOG="$2"; shift 2 ;;
		-h|--help)
			sed -n '2,6p' "$0"
			exit 0
			;;
		*)
			echo "Unknown option: $1" >&2
			exit 2
			;;
	esac
done

check_changelogs() {
	python3 - "$@" <<'PY'
import os, re, sys

hdr_re = re.compile(r"^##\s+\[([^\]]+)\]")
sem_re = re.compile(r"^v?(\d+)\.(\d+)\.(\d+)(?:[-+].*)?$")

errors = []
checked = 0

for path in sys.argv[1:]:
    if not os.path.isfile(path):
        continue
    checked += 1
    seen_versions = []
    seen_release = False
    seen_unreleased = False
    with open(path, encoding="utf-8", errors="replace") as f:
        for lineno, raw in enumerate(f, 1):
            m = hdr_re.match(raw.strip())
            if not m:
                continue
            tag = m.group(1).strip()
            if tag.lower() == "unreleased":
                if seen_unreleased:
                    errors.append(f"{path}:{lineno}: duplicate [Unreleased] section")
                if seen_release:
                    errors.append(f"{path}:{lineno}: [Unreleased] appears below a released version")
                seen_unreleased = True
                continue
            sm = sem_re.match(tag)
            if not sm:
                continue
            ver = (int(sm.group(1)), int(sm.group(2)), int(sm.group(3)))
            if seen_versions and ver >= seen_versions[-1][0]:
                prev_ver, prev_tag, prev_ln = seen_versions[-1]
                errors.append(
                    f"{path}:{lineno}: version [{tag}] is not strictly older than previous [{prev_tag}] (line {prev_ln})"
                )
            seen_versions.append((ver, tag, lineno))
            seen_release = True

if errors:
    for e in errors:
        print(f"FAIL [changelog]: {e}", file=sys.stderr)
    sys.exit(1)

print(f"PASS [changelog]: {checked} CHANGELOG.md file(s) in strict descending SemVer order")
PY
}

if [ -n "$SINGLE_CHANGELOG" ]; then
	check_changelogs "$SINGLE_CHANGELOG"
	exit 0
fi

cd "$ROOT"

echo "==> 1. Release DAG integrity"
sh scripts/check-release-dag.sh

echo "==> 2. Working tree cleanliness"
if [ "$ALLOW_DIRTY" -eq 0 ]; then
	dirty=0
	while IFS='	' read -r wave repo path flags; do
		case "$wave" in ""|\#*|-*) continue ;; esac
		[ -d "$ROOT/$path" ] || continue
		if [ "$path" = "." ]; then
			st=$(git -C "$ROOT" status --porcelain --ignore-submodules=all)
		else
			st=$(git -C "$ROOT/$path" status --porcelain)
		fi
		if [ -n "$st" ]; then
			echo "FAIL [dirty]: $repo ($path) has uncommitted changes" >&2
			dirty=1
		fi
	done < "$DAG"
	if [ "$dirty" -ne 0 ]; then
		echo "Re-run with --allow-dirty to bypass cleanliness check during development." >&2
		exit 1
	fi
	echo "PASS [clean]: all active repos in release-dag.tsv are clean"
else
	echo "SKIP [clean]: bypassed via --allow-dirty"
fi

echo "==> 3. CHANGELOG.md SemVer ordering"
cl_files=""
while IFS='	' read -r wave repo path flags; do
	case "$wave" in ""|\#*) continue ;; esac
	case ",$flags," in
		*,archived,*) continue ;;
	esac
	if [ -f "$ROOT/$path/CHANGELOG.md" ]; then
		cl_files="$cl_files $ROOT/$path/CHANGELOG.md"
	fi
done < "$DAG"
if [ "$NO_BUSINESS" -eq 0 ] && [ -f "$ROOT/.business/release-dag.tsv" ]; then
	while IFS='	' read -r repo path vis sealed notes; do
		case "$repo" in ""|\#*) continue ;; esac
		if [ -f "$ROOT/$path/CHANGELOG.md" ]; then
			cl_files="$cl_files $ROOT/$path/CHANGELOG.md"
		fi
	done < "$ROOT/.business/release-dag.tsv"
fi
# shellcheck disable=SC2086
check_changelogs $cl_files

echo "==> 4. pkg-config & npm/include parity"
sh scripts/check-pkgconfig-versions.sh
if [ "$NO_BUSINESS" -eq 1 ]; then
	sh scripts/check-npm-include-drift.sh --no-business
else
	sh scripts/check-npm-include-drift.sh
fi

echo "==> 5. Asset sync & Makefile portability"
sh scripts/check-asset-sync.sh
if [ "$NO_BUSINESS" -eq 1 ]; then
	sh scripts/check-makefiles.sh --no-business
else
	sh scripts/check-makefiles.sh
fi

echo "==> 6. Optional private boundary gate"
if [ "$NO_BUSINESS" -eq 0 ] && [ -x "$ROOT/.business/scripts/check-no-internal-names.sh" ]; then
	sh "$ROOT/.business/scripts/check-no-internal-names.sh" --all
else
	echo "SKIP [private-gate]: not present or --no-business set"
fi

echo "release-preflight: ALL PASS"
