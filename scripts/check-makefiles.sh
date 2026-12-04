#!/bin/sh
# scripts/check-makefiles.sh — Verify BSD make (bmake) and headless portability
# across root Makefile, apps/nd-native, and optional private sub-Makefiles.
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
REQUIRE_BMAKE=0
BUSINESS_OPT="${BUSINESS:-1}"

for arg in "$@"; do
	case "$arg" in
		--require-bmake) REQUIRE_BMAKE=1 ;;
		--no-business) BUSINESS_OPT=0 ;;
		*)
			echo "Usage: $0 [--require-bmake] [--no-business]" >&2
			exit 2
			;;
	esac
done

check_one() {
	mk_cmd="$1"
	label="$2"
	shift 2
	if ! "$@" >/dev/null 2>"$TMP_ERR"; then
		echo "FAIL [$mk_cmd] $label:" >&2
		cat "$TMP_ERR" >&2
		exit 1
	fi
	echo "PASS [$mk_cmd] $label"
}

TMP_ERR=$(mktemp "${TMPDIR:-/tmp}/check-makefiles.XXXXXX")
trap 'rm -f "$TMP_ERR"' EXIT

cd "$ROOT"

check_suite() {
	m="$1"
	check_one "$m" "root Makefile (BUSINESS=0)" "$m" -n BUSINESS=0 all
	check_one "$m" "root Makefile headless (HAVE_LAMINA_GL=0 WASI_CC=)" "$m" -n BUSINESS=0 HAVE_LAMINA_GL=0 WASI_CC= site-wasm lamina-lib nd-native
	check_one "$m" "apps/nd-native/Makefile" "$m" -C apps/nd-native -n all
	if [ "$BUSINESS_OPT" = "1" ] && [ -f .business/Makefile ]; then
		check_one "$m" ".business/Makefile" "$m" -C .business -n all
		if [ -f .business/scripts/check-makefiles.sh ]; then
			sh .business/scripts/check-makefiles.sh "$m"
		fi
	fi
}

check_no_nonsuffix_lt() {
	awk '
		/^\t/ {
			if (in_rule && !is_suffix && index($0, "$<") > 0) {
				printf "FAIL [openbsd-make] %s:%d: $< used in non-suffix rule (%s)\n", FILENAME, FNR, rule > "/dev/stderr"
				bad = 1
			}
			next
		}
		/^[[:space:]]*#/ || /^[[:space:]]*$/ { next }
		/^[[:space:]]*[A-Za-z0-9_.-]+[[:space:]]*(:|\?|\+|!)?=/ {
			in_rule = 0
			next
		}
		index($0, ":") > 0 {
			rule = $0
			in_rule = 1
			split($0, parts, ":")
			tgt = parts[1]
			gsub(/^[[:space:]]+|[[:space:]]+$/, "", tgt)
			is_suffix = (substr(tgt, 1, 1) == "." || index(tgt, "%") > 0)
		}
		END { exit bad }
	' "$@"
}

check_suite make

if command -v bmake >/dev/null 2>&1; then
	check_suite bmake
elif [ "$REQUIRE_BMAKE" -eq 1 ]; then
	echo "FAIL: bmake not found (required by --require-bmake)" >&2
	exit 1
else
	echo "SKIP: bmake not installed (install bmake to test BSD make portability locally)"
fi

check_no_nonsuffix_lt Makefile apps/nd-native/Makefile
echo "PASS [openbsd-make] zero non-suffix \$< idioms (public)"

echo "check-makefiles: ALL PASS"
