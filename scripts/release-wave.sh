#!/bin/sh
# scripts/release-wave.sh — Data-driven multi-repo wave orchestrator consuming
# scripts/release-dag.tsv. Dry-run by default for push/advance; pass --apply to push.
#
# Usage:
#   sh scripts/release-wave.sh status [--wave N] [--no-gh]
#   sh scripts/release-wave.sh plan [--wave N] [--allow-dirty] [--allow-undocumented-api] [--porcelain]
#   sh scripts/release-wave.sh check-docs [--wave N] [--allow-undocumented-api]
#   sh scripts/release-wave.sh bump [--wave N] [--apply] [--allow-dirty] [--allow-undocumented-api]
#   sh scripts/release-wave.sh push --wave N [--apply] [--no-wait] [--poll SEC] [--timeout SEC]
#   sh scripts/release-wave.sh advance [--from N] [--to M] [--apply] [--poll SEC] [--timeout SEC]
#   sh scripts/release-wave.sh ledger [--no-gh]
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
DAG="${RELEASE_DAG:-$ROOT/scripts/release-dag.tsv}"
GH_CMD="${GH_CMD:-gh}"
GH_ORG="${GH_ORG:-tty-pt}"

CMD="${1:-}"
[ -n "$CMD" ] || { sed -n '2,13p' "$0" >&2; exit 2; }
shift

WAVE_FILTER=""
FROM_WAVE=0
TO_WAVE=999
APPLY=0
NO_WAIT=0
NO_GH=0
ALLOW_DIRTY=0
ALLOW_UNDOC_API=0
PORCELAIN=0
POLL_SEC=20
TIMEOUT_SEC=1800

while [ $# -gt 0 ]; do
	case "$1" in
		--wave)                  WAVE_FILTER="$2"; shift 2 ;;
		--from)                  FROM_WAVE="$2"; shift 2 ;;
		--to)                    TO_WAVE="$2"; shift 2 ;;
		--apply)                 APPLY=1; shift ;;
		--no-wait)               NO_WAIT=1; shift ;;
		--no-gh)                 NO_GH=1; shift ;;
		--allow-dirty)           ALLOW_DIRTY=1; shift ;;
		--allow-undocumented-api) ALLOW_UNDOC_API=1; shift ;;
		--porcelain)             PORCELAIN=1; shift ;;
		--poll)                  POLL_SEC="$2"; shift 2 ;;
		--timeout)               TIMEOUT_SEC="$2"; shift 2 ;;
		-h|--help)               sed -n '2,13p' "$0"; exit 0 ;;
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

remote_tag_commit() {
	git -C "$1" ls-remote --tags origin "refs/tags/$2" "refs/tags/$2^{}" 2>/dev/null \
		| awk '$2 ~ /\^\{\}$/ {peeled=$1} {raw=$1} END {print (peeled != "" ? peeled : raw)}' || true
}

is_doc_only_path() {
	case "$1" in
		README|README.*|CHANGELOG|CHANGELOG.*|LICENSE|LICENSE.*|COPYING|\
		docs/*|assets/*|man/*|*.md|*.txt|*.png|*.svg|*.jpg|*.jpeg|*.webp)
			return 0
			;;
		*)
			return 1
			;;
	esac
}

is_api_path() {
	case "$1" in
		include/*|*.d.ts)
			return 0
			;;
		*)
			return 1
			;;
	esac
}

check_repo_api_docs() {
	dir="$1"
	repo="$2"
	path="$3"
	base_ref="$4"
	next_tag="$5"
	require_changelog="${6:-1}"

	[ "$base_ref" != "-" ] || return 0
	changed_files=$(git -C "$dir" diff --name-only "$base_ref..HEAD" 2>/dev/null || true)
	[ -n "$changed_files" ] || return 0

	api_files=""
	touched_readme=0
	touched_changelog=0
	while IFS= read -r f; do
		[ -n "$f" ] || continue
		if is_api_path "$f"; then
			api_files="${api_files:+$api_files }$f"
		fi
		case "$f" in
			README|README.md) touched_readme=1 ;;
			CHANGELOG|CHANGELOG.md) touched_changelog=1 ;;
		esac
	done <<EOF
$changed_files
EOF

	[ -n "$api_files" ] || return 0

	missing=""
	if [ -f "$dir/README.md" ] && [ "$touched_readme" -eq 0 ]; then
		missing="${missing:+$missing, }README.md"
	fi
	if { [ "$require_changelog" -eq 1 ] || [ -f "$dir/CHANGELOG.md" ]; } && [ "$touched_changelog" -eq 0 ]; then
		missing="${missing:+$missing, }CHANGELOG.md"
	fi
	[ -n "$missing" ] || return 0

	next_ver="${next_tag#v}"
	echo "FAIL [api-docs]: $repo ($path) changed public API since $base_ref without updating: $missing" >&2
	echo "  Changed API files: $api_files" >&2
	# shellcheck disable=SC2086
	preview=$(git -C "$dir" diff -U0 "$base_ref..HEAD" -- $api_files 2>/dev/null | grep -E '^[+-]' | grep -vE '^(---|\+\+\+)' | head -n 20 || true)
	if [ -n "$preview" ]; then
		echo "  API diff preview:" >&2
		printf '%s\n' "$preview" | sed 's/^/    /' >&2
	fi
	echo "  ACTION REQUIRED: Update $missing in $path (document API changes in README.md and under ## [$next_ver] or ## [Unreleased] in CHANGELOG.md), commit, and re-run (or pass --allow-undocumented-api if internal-only)." >&2
	return 1
}

next_semver_tag() {
	cur="$1"
	kind="$2"
	python3 - "$cur" "$kind" <<'PY'
import re, sys
cur, kind = sys.argv[1], sys.argv[2]
m = re.match(r"^v?(\d+)\.(\d+)\.(\d+)$", cur)
if not m:
    print("v0.1.0")
    sys.exit(0)
maj, minor, patch = int(m.group(1)), int(m.group(2)), int(m.group(3))
if kind == "minor":
    minor += 1
    patch = 0
else:
    patch += 1
print(f"v{maj}.{minor}.{patch}")
PY
}

classify_repo() {
	dir="$1"
	st=$(git -C "$dir" status --porcelain 2>/dev/null || true)
	if [ -n "$st" ]; then
		echo "dirty	-	-	uncommitted changes"
		return 0
	fi
	head_full=$(git -C "$dir" rev-parse HEAD)
	tag=$(latest_local_tag "$dir")
	remote_main=$(git -C "$dir" rev-parse origin/main 2>/dev/null || echo "")

	if [ "$tag" = "-" ]; then
		echo "needs-bump	-	v0.1.0	initial release (no v* tag)"
		return 0
	fi

	tsha=$(tag_commit "$dir" "$tag")
	if [ "$tsha" = "$head_full" ]; then
		need_push=0
		reason=""
		if [ -n "$remote_main" ] && [ "$head_full" != "$remote_main" ]; then
			need_push=1
			reason="main ahead of origin/main"
		else
			origin_url=$(git -C "$dir" remote get-url origin 2>/dev/null || echo "")
			case "$origin_url" in
				/*|file://*)
					remote_tag=$(remote_tag_commit "$dir" "$tag")
					if [ "$remote_tag" != "$head_full" ]; then
						need_push=1
						reason="tag $tag not on origin"
					fi
					;;
			esac
		fi
		if [ "$need_push" -eq 1 ]; then
			echo "needs-push	$tag	$tag	$reason"
		else
			echo "clean	$tag	$tag	up-to-date"
		fi
		return 0
	fi

	has_code=0
	has_api=0
	sample=""
	changed_files=$(git -C "$dir" diff --name-only "$tag..HEAD" 2>/dev/null || true)
	while IFS= read -r f; do
		[ -n "$f" ] || continue
		if ! is_doc_only_path "$f"; then
			has_code=1
			[ -z "$sample" ] && sample="$f" || sample="$sample, $f"
			if is_api_path "$f"; then
				has_api=1
			fi
		fi
	done <<EOF
$changed_files
EOF

	if [ "$has_code" -eq 0 ]; then
		echo "docs-only	$tag	$tag	docs/metadata only since $tag"
		return 0
	fi

	kind="patch"
	[ "$has_api" -eq 1 ] && kind="minor"
	next_tag=$(next_semver_tag "$tag" "$kind")
	short_sample=$(printf '%s' "$sample" | cut -c1-60)
	echo "needs-bump	$tag	$next_tag	$kind ($short_sample)"
}

apply_repo_bump() {
	dir="$1"
	repo="$2"
	cur_tag="$3"
	next_tag="$4"
	ver="${next_tag#v}"
	today=$(date -u +%Y-%m-%d)

	if [ "$cur_tag" != "-" ]; then
		bullets=$(git -C "$dir" log --no-merges --format='- %s' "$cur_tag..HEAD" 2>/dev/null || true)
	else
		bullets=$(git -C "$dir" log --no-merges -n 20 --format='- %s' HEAD 2>/dev/null || true)
	fi
	[ -n "$bullets" ] || bullets="- Release $next_tag"

	# Sync npm/include/ if canonical include/ and npm/include/ both exist
	if [ -d "$dir/include" ] && [ -d "$dir/npm/include" ]; then
		rm -rf "$dir/npm/include"
		cp -R "$dir/include" "$dir/npm/include"
	fi

	python3 - "$dir" "$ver" "$today" "$bullets" <<'PY'
import glob, json, os, re, sys

repo_dir, ver, today, bullets = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]

# 1. Update *.pc and npm/*.pc Version: line
pc_paths = sorted(set(glob.glob(os.path.join(repo_dir, "*.pc")) + glob.glob(os.path.join(repo_dir, "npm", "*.pc"))))
for pc in pc_paths:
    with open(pc, encoding="utf-8") as f:
        text = f.read()
    new_text, n = re.subn(r"(?m)^(Version:\s*)(\S+)", rf"\g<1>{ver}", text, count=1)
    if n:
        with open(pc, "w", encoding="utf-8") as f:
            f.write(new_text)

# 2. Update npm/package.json (and non-private root package.json)
pkg_candidates = [os.path.join(repo_dir, "npm", "package.json")]
root_pkg = os.path.join(repo_dir, "package.json")
if os.path.isfile(root_pkg):
    try:
        with open(root_pkg, encoding="utf-8") as f:
            data = json.load(f)
        if not data.get("private", False):
            pkg_candidates.append(root_pkg)
    except Exception:
        pass

for pkg in pkg_candidates:
    if not os.path.isfile(pkg):
        continue
    with open(pkg, encoding="utf-8") as f:
        text = f.read()
    new_text, n = re.subn(r'("version"\s*:\s*")[^"]+(")', rf'\g<1>{ver}\g<2>', text, count=1)
    if n:
        with open(pkg, "w", encoding="utf-8") as f:
            f.write(new_text)

# 3. Update CHANGELOG.md in strict descending SemVer order:
#    - If ## [<ver>] already exists (hand-written by agent/operator), preserve verbatim.
#    - Else if ## [Unreleased] has non-empty notes, promote it to ## [<ver>] - <today>.
#    - Else prepend auto-generated ## [<ver>] - <today> above first released version.
cl_path = os.path.join(repo_dir, "CHANGELOG.md")
entry = f"## [{ver}] - {today}\n\n### Changed\n{bullets.strip()}\n\n"
if os.path.isfile(cl_path):
    with open(cl_path, encoding="utf-8", errors="replace") as f:
        lines = f.readlines()
    exact_re = re.compile(rf"^##\s+\[v?{re.escape(ver)}\](?:\s|$)")
    unrel_re = re.compile(r"^##\s+\[unreleased\](?:\s|$)", re.IGNORECASE)
    any_hdr_re = re.compile(r"^##\s+\[")
    ver_hdr = re.compile(r"^##\s+\[v?\d+\.\d+\.\d+")

    already_present = any(exact_re.match(ln.strip()) for ln in lines)
    if already_present:
        out = "".join(lines)
    else:
        unrel_idx = None
        for i, ln in enumerate(lines):
            if unrel_re.match(ln.strip()):
                unrel_idx = i
                break
        promoted = False
        if unrel_idx is not None:
            next_hdr = len(lines)
            for j in range(unrel_idx + 1, len(lines)):
                if any_hdr_re.match(lines[j].strip()):
                    next_hdr = j
                    break
            body_text = "".join(lines[unrel_idx + 1:next_hdr]).strip()
            if body_text:
                lines[unrel_idx] = f"## [{ver}] - {today}\n"
                out = "".join(lines)
                promoted = True
        if not promoted:
            idx = None
            for i, ln in enumerate(lines):
                if ver_hdr.match(ln.strip()):
                    idx = i
                    break
            if idx is not None:
                lines.insert(idx, entry)
                out = "".join(lines)
            else:
                sep = "\n" if lines and not lines[-1].endswith("\n") else ""
                out = "".join(lines) + sep + ("\n" if lines else "") + entry
else:
    out = f"# Changelog\n\n{entry}"

with open(cl_path, "w", encoding="utf-8") as f:
    f.write(out)
PY

	for p in "$dir"/*.pc "$dir"/npm/*.pc "$dir/npm/package.json" "$dir/package.json" "$dir/CHANGELOG.md" "$dir/npm/include"; do
		[ -e "$p" ] || continue
		rel="${p#"$dir"/}"
		git -C "$dir" add -A -- "$rel"
	done
	if [ -n "$(git -C "$dir" diff --cached --name-only)" ]; then
		git -C "$dir" commit -q -m "chore(release): $next_tag"
	fi
	if [ "$ALLOW_DIRTY" -eq 0 ] && [ -n "$(git -C "$dir" status --porcelain --untracked-files=no)" ]; then
		echo "ERROR: $repo ($dir) still has uncommitted tracked changes after bump; refusing to tag $next_tag" >&2
		return 1
	fi
	git -C "$dir" tag -a "$next_tag" -m "Release $next_tag ($repo)"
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
			remote_tag=$(remote_tag_commit "$dir" "$tag")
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

cmd_check_docs() {
	n_fail=0
	n_checked=0
	while IFS='	' read -r wave repo path flags; do
		case "$wave" in ""|\#*|-*) continue ;; esac
		case ",$flags," in *,archived,*|*,root,*) continue ;; esac
		if [ -n "$WAVE_FILTER" ] && [ "$wave" != "$WAVE_FILTER" ]; then
			continue
		fi
		dir="$ROOT/$path"
		[ -e "$dir/.git" ] || continue
		cls=$(classify_repo "$dir")
		IFS='	' read -r action cur_tag next_tag reason <<EOF
$cls
EOF
		[ "$action" = "needs-bump" ] || continue
		n_checked=$((n_checked + 1))
		if ! check_repo_api_docs "$dir" "$repo" "$path" "$cur_tag" "$next_tag" 1; then
			n_fail=$((n_fail + 1))
		fi
	done < "$DAG"
	if [ "$n_fail" -gt 0 ]; then
		if [ "$ALLOW_UNDOC_API" -eq 1 ]; then
			echo "WARN [api-docs]: $n_fail repo(s) have undocumented API changes (bypassed via --allow-undocumented-api)" >&2
			return 0
		fi
		echo "ERROR: $n_fail repo(s) changed public API without updating README.md / CHANGELOG.md (exit 4)" >&2
		return 4
	fi
	echo "PASS [api-docs]: all $n_checked queued release repo(s) have up-to-date API docs"
	return 0
}

cmd_plan() {
	n_bump=0
	n_push=0
	n_docs=0
	n_dirty=0
	n_clean=0
	n_api_doc_miss=0
	if [ "$PORCELAIN" -eq 0 ]; then
		printf '%-4s %-18s %-12s %-10s %-10s %s\n' "WAVE" "REPO" "ACTION" "CURRENT" "NEXT" "REASON"
	fi
	while IFS='	' read -r wave repo path flags; do
		case "$wave" in ""|\#*|-*) continue ;; esac
		case ",$flags," in *,archived,*|*,root,*) continue ;; esac
		if [ -n "$WAVE_FILTER" ] && [ "$wave" != "$WAVE_FILTER" ]; then
			continue
		fi
		dir="$ROOT/$path"
		[ -e "$dir/.git" ] || continue
		cls=$(classify_repo "$dir")
		IFS='	' read -r action cur_tag next_tag reason <<EOF
$cls
EOF
		case "$action" in
			needs-bump) n_bump=$((n_bump + 1)) ;;
			needs-push) n_push=$((n_push + 1)) ;;
			docs-only)  n_docs=$((n_docs + 1)) ;;
			dirty)      n_dirty=$((n_dirty + 1)) ;;
			clean)      n_clean=$((n_clean + 1)) ;;
		esac
		if [ "$PORCELAIN" -eq 1 ]; then
			case "$action" in
				needs-bump|needs-push|dirty)
					printf '%s\t%s\t%s\t%s\t%s\t%s\t%s\n' "$wave" "$repo" "$path" "$action" "$cur_tag" "$next_tag" "$reason"
					;;
			esac
		else
			case "$action" in
				needs-bump|needs-push|dirty|docs-only)
					printf '%-4s %-18s %-12s %-10s %-10s %s\n' "$wave" "$repo" "$action" "$cur_tag" "$next_tag" "$reason"
					;;
			esac
			if [ "$action" = "needs-bump" ]; then
				if ! check_repo_api_docs "$dir" "$repo" "$path" "$cur_tag" "$next_tag" 1; then
					n_api_doc_miss=$((n_api_doc_miss + 1))
				fi
			fi
		fi
	done < "$DAG"
	if [ "$PORCELAIN" -eq 0 ]; then
		echo "Summary: needs_bump=$n_bump needs_push=$n_push docs_only=$n_docs dirty=$n_dirty clean=$n_clean api_doc_missing=$n_api_doc_miss"
	fi
	if [ "$n_dirty" -gt 0 ] && [ "$ALLOW_DIRTY" -eq 0 ]; then
		echo "ERROR: $n_dirty repo(s) in release-dag.tsv have uncommitted changes (commit/stash or pass --allow-dirty)" >&2
		return 3
	fi
	if [ "$PORCELAIN" -eq 0 ] && [ "$n_api_doc_miss" -gt 0 ] && [ "$ALLOW_UNDOC_API" -eq 0 ]; then
		echo "ERROR: $n_api_doc_miss repo(s) changed public API without updating README.md / CHANGELOG.md (update docs or pass --allow-undocumented-api)" >&2
		return 4
	fi
	return 0
}

cmd_bump() {
	# Pre-flight pass: fail closed BEFORE mutating any repo on dirty trees or missing API docs
	dirty=0
	api_doc_miss=0
	while IFS='	' read -r wave repo path flags; do
		case "$wave" in ""|\#*|-*) continue ;; esac
		case ",$flags," in *,archived,*|*,root,*) continue ;; esac
		if [ -n "$WAVE_FILTER" ] && [ "$wave" != "$WAVE_FILTER" ]; then
			continue
		fi
		dir="$ROOT/$path"
		[ -e "$dir/.git" ] || continue
		cls=$(classify_repo "$dir")
		IFS='	' read -r action cur_tag next_tag reason <<EOF
$cls
EOF
		case "$action" in
			dirty)
				echo "  DIRTY W$wave $repo ($path): uncommitted changes" >&2
				dirty=$((dirty + 1))
				;;
			needs-bump)
				if ! check_repo_api_docs "$dir" "$repo" "$path" "$cur_tag" "$next_tag" 1; then
					api_doc_miss=$((api_doc_miss + 1))
				fi
				;;
		esac
	done < "$DAG"
	if [ "$dirty" -gt 0 ] && [ "$ALLOW_DIRTY" -eq 0 ]; then
		echo "ERROR: $dirty dirty repo(s) blocked bump (commit/stash or pass --allow-dirty)" >&2
		return 3
	fi
	if [ "$api_doc_miss" -gt 0 ] && [ "$ALLOW_UNDOC_API" -eq 0 ]; then
		echo "ERROR: $api_doc_miss repo(s) changed public API without updating README.md / CHANGELOG.md — bump aborted before tagging (update docs or pass --allow-undocumented-api)" >&2
		return 4
	fi

	bumped=0
	while IFS='	' read -r wave repo path flags; do
		case "$wave" in ""|\#*|-*) continue ;; esac
		case ",$flags," in *,archived,*|*,root,*) continue ;; esac
		if [ -n "$WAVE_FILTER" ] && [ "$wave" != "$WAVE_FILTER" ]; then
			continue
		fi
		dir="$ROOT/$path"
		[ -e "$dir/.git" ] || continue
		cls=$(classify_repo "$dir")
		IFS='	' read -r action cur_tag next_tag reason <<EOF
$cls
EOF
		if [ "$action" = "needs-bump" ]; then
			if [ "$APPLY" -eq 0 ]; then
				echo "  [dry-run] would bump W$wave $repo: $cur_tag -> $next_tag ($reason)"
			else
				echo "  BUMP W$wave $repo: $cur_tag -> $next_tag ($reason)"
				apply_repo_bump "$dir" "$repo" "$cur_tag" "$next_tag"
			fi
			bumped=$((bumped + 1))
		fi
	done < "$DAG"
	if [ "$bumped" -eq 0 ]; then
		echo "  OK   no subrepos require a version bump"
	fi
	return 0
}

case "$CMD" in
	status)     cmd_status ;;
	plan)       cmd_plan ;;
	check-docs) cmd_check_docs ;;
	bump)       cmd_bump ;;
	ledger)     cmd_ledger ;;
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
		echo "Unknown subcommand: $CMD (expected status|plan|check-docs|bump|push|advance|ledger)" >&2
		exit 2
		;;
esac
