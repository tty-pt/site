#!/bin/sh
# scripts/release-wave.sh — Data-driven multi-repo wave orchestrator consuming
# scripts/release-dag.tsv. Dry-run by default for push/advance; pass --apply to push.
#
# Usage:
#   sh scripts/release-wave.sh status [--wave N] [--no-gh]
#   sh scripts/release-wave.sh push --wave N [--apply] [--no-wait] [--poll SEC] [--timeout SEC]
#   sh scripts/release-wave.sh advance [--from N] [--to M] [--apply] [--poll SEC] [--timeout SEC]
#   sh scripts/release-wave.sh ledger [--no-gh]
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
DAG="${RELEASE_DAG:-$ROOT/scripts/release-dag.tsv}"
GH_CMD="${GH_CMD:-gh}"
GH_ORG="${GH_ORG:-tty-pt}"

CMD="${1:-}"
[ -n "$CMD" ] || { sed -n '2,10p' "$0" >&2; exit 2; }
shift

WAVE_FILTER=""
FROM_WAVE=0
TO_WAVE=999
APPLY=0
NO_WAIT=0
NO_GH=0
POLL_SEC=20
TIMEOUT_SEC=1800

while [ $# -gt 0 ]; do
	case "$1" in
		--wave)    WAVE_FILTER="$2"; shift 2 ;;
		--from)    FROM_WAVE="$2"; shift 2 ;;
		--to)      TO_WAVE="$2"; shift 2 ;;
		--apply)   APPLY=1; shift ;;
		--no-wait) NO_WAIT=1; shift ;;
		--no-gh)   NO_GH=1; shift ;;
		--poll)    POLL_SEC="$2"; shift 2 ;;
		--timeout) TIMEOUT_SEC="$2"; shift 2 ;;
		-h|--help) sed -n '2,10p' "$0"; exit 0 ;;
		*) echo "Unknown option: $1" >&2; exit 2 ;;
	esac
done

[ -f "$DAG" ] || { echo "ERROR: DAG manifest not found: $DAG" >&2; exit 1; }

latest_local_tag() {
	git -C "$1" describe --tags --abbrev=0 --match 'v*' 2>/dev/null || echo "-"
}

tag_commit() {
	git -C "$1" rev-list -n 1 "$2" 2>/dev/null || echo ""
}

gh_run_state() {
	repo="$1"
	sha="$2"
	if [ "$NO_GH" -eq 1 ] || ! command -v "$GH_CMD" >/dev/null 2>&1; then
		echo "n/a"
		return
	fi
	out=$("$GH_CMD" run list --repo "$GH_ORG/$repo" --commit "$sha" --limit 5 --json status,conclusion,databaseId 2>/dev/null || echo "[]")
	python3 -c '
import json, sys
runs = json.loads(sys.stdin.read() or "[]")
if not runs:
    print("none")
    sys.exit(0)
for r in runs:
    rid = r.get("databaseId", "")
    if r.get("status") != "completed":
        print("running:" + str(rid))
        sys.exit(0)
for r in runs:
    rid = r.get("databaseId", "")
    conc = r.get("conclusion", "")
    if conc not in ("success", "skipped", "neutral"):
        print("failed:" + str(conc) + ":" + str(rid))
        sys.exit(0)
print("green:" + str(runs[0].get("databaseId", "")))
' <<EOF
$out
EOF
}

list_waves() {
	awk -F'\t' '$0 !~ /^[[:space:]]*(#|$)/ && $1 != "-" {print $1}' "$DAG" | sort -nu
}

wave_repos() {
	w="$1"
	awk -F'\t' -v w="$w" '$0 !~ /^[[:space:]]*(#|$)/ && $1 == w {print $2 "\t" $3 "\t" $4}' "$DAG"
}

cmd_status() {
	printf '%-4s %-18s %-10s %-10s %-14s %s\n' "WAVE" "REPO" "HEAD" "TAG" "TAG_AT_HEAD" "CI"
	while IFS='	' read -r wave repo path flags; do
		case "$wave" in ""|\#*|-*) continue ;; esac
		if [ -n "$WAVE_FILTER" ] && [ "$wave" != "$WAVE_FILTER" ]; then
			continue
		fi
		dir="$ROOT/$path"
		if [ ! -e "$dir/.git" ]; then
			printf '%-4s %-18s %-10s %-10s %-14s %s\n' "$wave" "$repo" "missing" "-" "-" "-"
			continue
		fi
		head_full=$(git -C "$dir" rev-parse HEAD)
		head_short=$(git -C "$dir" rev-parse --short=7 HEAD)
		tag=$(latest_local_tag "$dir")
		at_head="no"
		if [ "$tag" != "-" ] && [ "$(tag_commit "$dir" "$tag")" = "$head_full" ]; then
			at_head="yes"
		fi
		ci=$(gh_run_state "$repo" "$head_full")
		printf '%-4s %-18s %-10s %-10s %-14s %s\n' "$wave" "$repo" "$head_short" "$tag" "$at_head" "$ci"
	done < "$DAG"
}

cmd_ledger() {
	printf '| Wave | Repo | Tag | Commit | CI |\n'
	printf '|:---:|:---|:---:|:---|:---|\n'
	while IFS='	' read -r wave repo path flags; do
		case "$wave" in ""|\#*|-*) continue ;; esac
		dir="$ROOT/$path"
		[ -e "$dir/.git" ] || continue
		head_full=$(git -C "$dir" rev-parse HEAD)
		head_short=$(git -C "$dir" rev-parse --short=7 HEAD)
		tag=$(latest_local_tag "$dir")
		ci=$(gh_run_state "$repo" "$head_full")
		printf '| W%s | `%s` | `%s` | `%s` | %s |\n' "$wave" "$repo" "$tag" "$head_short" "$ci"
	done < "$DAG"
}

push_one_wave() {
	w="$1"
	echo "=== Wave $w ==="
	pushed_list=""
	while IFS='	' read -r repo path flags; do
		[ -n "$repo" ] || continue
		case ",$flags," in *,archived,*) continue ;; esac
		dir="$ROOT/$path"
		if [ ! -e "$dir/.git" ]; then
			echo "  SKIP $repo ($path missing)"
			continue
		fi
		head_full=$(git -C "$dir" rev-parse HEAD)
		tag=$(latest_local_tag "$dir")
		remote_main=$(git -C "$dir" rev-parse origin/main 2>/dev/null || echo "")
		need_main=0
		need_tag=0
		[ "$head_full" != "$remote_main" ] && need_main=1
		if [ "$tag" != "-" ] && [ "$(tag_commit "$dir" "$tag")" = "$head_full" ]; then
			remote_tag=$(git -C "$dir" ls-remote --tags origin "refs/tags/$tag" 2>/dev/null | awk '{print $1}' | head -n1 || true)
			if [ "$remote_tag" != "$head_full" ]; then
				need_tag=1
			fi
		fi
		if [ "$need_main" -eq 0 ] && [ "$need_tag" -eq 0 ]; then
			echo "  OK   $repo (up-to-date: ${head_full%"${head_full#???????}"} tag=$tag)"
			continue
		fi
		if [ "$APPLY" -eq 0 ]; then
			echo "  [dry-run] would push $repo (main=$need_main tag=$tag:$need_tag)"
			continue
		fi
		echo "  PUSH $repo (main=$need_main tag=$tag:$need_tag)..."
		[ "$need_main" -eq 1 ] && git -C "$dir" push origin HEAD:main
		if [ "$need_tag" -eq 1 ]; then
			git -C "$dir" push origin "refs/tags/$tag"
			pushed_list="$pushed_list $repo:$head_full"
		fi
	done <<EOF
$(wave_repos "$w")
EOF

	if [ "$APPLY" -eq 0 ] || [ "$NO_WAIT" -eq 1 ] || [ -z "$pushed_list" ]; then
		return 0
	fi

	echo "  Waiting for Wave $w CI runs (poll=${POLL_SEC}s timeout=${TIMEOUT_SEC}s)..."
	elapsed=0
	while :; do
		pending=0
		failed=0
		for item in $pushed_list; do
			repo="${item%%:*}"
			sha="${item#*:}"
			st=$(gh_run_state "$repo" "$sha")
			case "$st" in
				green:*)
					echo "  GREEN $repo ($st)"
					;;
				failed:*)
					run_id="${st##*:}"
					echo "  FAIL  $repo ($st)" >&2
					if [ -n "$run_id" ] && command -v "$GH_CMD" >/dev/null 2>&1; then
						"$GH_CMD" run view "$run_id" --repo "$GH_ORG/$repo" --log-failed 2>&1 | tail -n 30 >&2 || true
					fi
					failed=1
					;;
				*)
					pending=$((pending + 1))
					;;
			esac
		done
		[ "$failed" -eq 0 ] || return 1
		[ "$pending" -eq 0 ] && { echo "=== Wave $w GREEN ==="; return 0; }
		if [ "$elapsed" -ge "$TIMEOUT_SEC" ]; then
			echo "ERROR: Wave $w timed out after ${TIMEOUT_SEC}s ($pending pending)" >&2
			return 1
		fi
		sleep "$POLL_SEC"
		elapsed=$((elapsed + POLL_SEC))
	done
}

case "$CMD" in
	status) cmd_status ;;
	ledger) cmd_ledger ;;
	push)
		[ -n "$WAVE_FILTER" ] || { echo "ERROR: push requires --wave N" >&2; exit 2; }
		push_one_wave "$WAVE_FILTER"
		;;
	advance)
		for w in $(list_waves); do
			[ "$w" -lt "$FROM_WAVE" ] && continue
			[ "$w" -gt "$TO_WAVE" ] && continue
			push_one_wave "$w"
		done
		;;
	*)
		echo "Unknown subcommand: $CMD (expected status|push|advance|ledger)" >&2
		exit 2
		;;
esac
