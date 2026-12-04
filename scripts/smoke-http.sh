#!/bin/sh
# scripts/smoke-http.sh — Generic TSV-driven HTTP smoke tester.
#
# Manifest TSV columns (tab-separated, '#' comments and blank lines ignored):
#   METHOD  PATH  EXPECTED_STATUS  BODY_REGEX
#
# Usage:
#   sh scripts/smoke-http.sh [--base-url URL] [--resolve HOST:PORT:ADDR]
#                            [--timeout SEC] [--insecure] <manifest.tsv> [...]
set -eu

BASE_URL="http://127.0.0.1:8080"
RESOLVE=""
TIMEOUT=10
INSECURE=0
MANIFESTS=""

while [ $# -gt 0 ]; do
	case "$1" in
		--base-url) BASE_URL="$2"; shift 2 ;;
		--resolve)  RESOLVE="$2"; shift 2 ;;
		--timeout)  TIMEOUT="$2"; shift 2 ;;
		--insecure|-k) INSECURE=1; shift ;;
		-h|--help)
			sed -n '2,10p' "$0"
			exit 0
			;;
		-*)
			echo "Unknown option: $1" >&2
			exit 2
			;;
		*)
			MANIFESTS="$MANIFESTS $1"
			shift
			;;
	esac
done

if [ -z "$MANIFESTS" ]; then
	echo "Usage: $0 [--base-url URL] [--resolve HOST:PORT:ADDR] <manifest.tsv> [...]" >&2
	exit 2
fi

BASE_URL="${BASE_URL%/}"
TMP_BODY=$(mktemp "${TMPDIR:-/tmp}/smoke-http.XXXXXX")
trap 'rm -f "$TMP_BODY"' EXIT

PASS=0
FAIL=0

for manifest in $MANIFESTS; do
	if [ ! -f "$manifest" ]; then
		echo "ERROR: smoke manifest not found: $manifest" >&2
		exit 2
	fi
	while IFS='	' read -r method path expected regex; do
		case "$method" in
			""|\#*) continue ;;
		esac
		url="${BASE_URL}${path}"
		set -- curl -sS --max-time "$TIMEOUT" -X "$method" -o "$TMP_BODY" -w '%{http_code}'
		[ "$INSECURE" -eq 1 ] && set -- "$@" -k
		[ -n "$RESOLVE" ] && set -- "$@" --resolve "$RESOLVE"
		set -- "$@" "$url"

		code=$("$@" 2>/dev/null || printf '000')
		status_ok=0
		for exp in $(printf '%s' "$expected" | tr ',' ' '); do
			if [ "$code" = "$exp" ]; then
				status_ok=1
				break
			fi
		done

		body_ok=1
		if [ -n "${regex:-}" ] && [ "$regex" != "-" ] && [ "$regex" != "." ]; then
			if ! grep -Eq -- "$regex" "$TMP_BODY"; then
				body_ok=0
			fi
		fi

		if [ "$status_ok" -eq 1 ] && [ "$body_ok" -eq 1 ]; then
			printf '  PASS  %-4s %-30s -> %s (expected: %s)\n' "$method" "$path" "$code" "$expected"
			PASS=$((PASS + 1))
		else
			printf '  FAIL  %-4s %-30s -> %s (expected: %s, body_ok=%s)\n' "$method" "$path" "$code" "$expected" "$body_ok" >&2
			if [ "$body_ok" -eq 0 ]; then
				printf '        expected regex: %s\n' "$regex" >&2
				printf '        body head: %s\n' "$(head -c 160 "$TMP_BODY" | tr '\r\n' '  ')" >&2
			fi
			FAIL=$((FAIL + 1))
		fi
	done < "$manifest"
done

printf 'smoke-http summary: %d passed, %d failed (%s)\n' "$PASS" "$FAIL" "$BASE_URL"
[ "$FAIL" -eq 0 ]
