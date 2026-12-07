#!/bin/sh
# scripts/release-wave.sh — Data-driven multi-repo wave orchestrator consuming
# scripts/release-dag.tsv. Dry-run by default for push/advance; pass --apply to push.
#
# Usage:
#   sh scripts/release-wave.sh status [--wave N] [--from N] [--to M] [--no-gh]
#   sh scripts/release-wave.sh plan [--wave N] [--from N] [--to M] [--all] [--cascade] [--allow-dirty] [--allow-undocumented-api] [--porcelain]
#   sh scripts/release-wave.sh check-docs [--wave N] [--from N] [--to M] [--allow-undocumented-api]
#   sh scripts/release-wave.sh bump [--wave N] [--from N] [--to M] [--all] [--cascade] [--apply] [--allow-dirty] [--allow-undocumented-api]
#   sh scripts/release-wave.sh push --wave N [--apply] [--republish] [--jobs N] [--no-batch] [--no-wait] [--trigger-mac] [--no-mac] [--no-sign] [--poll SEC] [--timeout SEC]
#   sh scripts/release-wave.sh advance [--from N] [--to M] [--apply] [--republish] [--jobs N] [--no-batch] [--trigger-mac] [--sync-mac] [--no-mac] [--no-sign] [--poll SEC] [--timeout SEC]
#   sh scripts/release-wave.sh ledger [--no-gh]
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
DAG="${RELEASE_DAG:-$ROOT/scripts/release-dag.tsv}"
GH_CMD="${GH_CMD:-gh}"
GH_ORG="${GH_ORG:-tty-pt}"
TTYPT_HOST="${TTYPT_HOST:-tty.pt}"
TTYPT_PUBLISH_USER="${TTYPT_PUBLISH_USER:-githubci}"
TTYPT_MAC_HOST="${TTYPT_MAC_HOST:-}"

CMD="${1:-}"
[ -n "$CMD" ] || { sed -n '2,13p' "$0" >&2; exit 2; }
shift

WAVE_FILTER=""
FROM_WAVE=0
TO_WAVE=999
APPLY=0
NO_WAIT=0
NO_GH=0
NO_MAC=1
SYNC_MAC=0
NO_BATCH=0
NO_SIGN="${RELEASE_NO_SIGN:-0}"
REPUBLISH=0
BUMP_ALL=0
CASCADE=0
ALLOW_DIRTY=0
ALLOW_UNDOC_API=0
PORCELAIN=0
POLL_SEC=20
TIMEOUT_SEC=1800
WAVE_JOBS="${RELEASE_WAVE_JOBS:-4}"

WAVE_SSH_WORK=""
OWN_WAVE_SSH_CTL=0
MAC_ASYNC_DIR=""

cleanup_wave_runtime() {
	_rc=$?
	if [ "$OWN_WAVE_SSH_CTL" -eq 1 ] && [ -n "${TTYPT_SSH_CONTROL_PATH:-}" ] && [ -S "$TTYPT_SSH_CONTROL_PATH" ]; then
		ssh -o "ControlPath=$TTYPT_SSH_CONTROL_PATH" -O exit "${TTYPT_PUBLISH_USER:+${TTYPT_PUBLISH_USER}@}${TTYPT_HOST}" >/dev/null 2>&1 || true
		rm -f "$TTYPT_SSH_CONTROL_PATH" 2>/dev/null || true
	fi
	[ -n "$WAVE_SSH_WORK" ] && rm -rf "$WAVE_SSH_WORK" 2>/dev/null || true
	[ -n "$MAC_ASYNC_DIR" ] && rm -rf "$MAC_ASYNC_DIR" 2>/dev/null || true
	exit "$_rc"
}
trap cleanup_wave_runtime EXIT INT TERM

while [ $# -gt 0 ]; do
	case "$1" in
		--wave)                   WAVE_FILTER="$2"; shift 2 ;;
		--from)                   FROM_WAVE="$2"; shift 2 ;;
		--to)                     TO_WAVE="$2"; shift 2 ;;
		--apply)                  APPLY=1; shift ;;
		--jobs)                   WAVE_JOBS="$2"; shift 2 ;;
		--no-wait)                NO_WAIT=1; shift ;;
		--no-gh)                  NO_GH=1; shift ;;
		--trigger-mac)            NO_MAC=0; shift ;;
		--no-mac)                 NO_MAC=1; shift ;;
		--sync-mac)               SYNC_MAC=1; shift ;;
		--no-batch)               NO_BATCH=1; shift ;;
		--no-sign)                NO_SIGN=1; shift ;;
		--republish)              REPUBLISH=1; shift ;;
		--all)                    BUMP_ALL=1; shift ;;
		--cascade)                CASCADE=1; shift ;;
		--allow-dirty)            ALLOW_DIRTY=1; shift ;;
		--allow-undocumented-api) ALLOW_UNDOC_API=1; shift ;;
		--porcelain)              PORCELAIN=1; shift ;;
		--poll)                   POLL_SEC="$2"; shift 2 ;;
		--timeout)                TIMEOUT_SEC="$2"; shift 2 ;;
		-h|--help)                sed -n '2,13p' "$0"; exit 0 ;;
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
		.ttypt-pkg.env|.ttypt-docs|.github/*|\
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

CASCADE_MAP=""

wave_in_scope() {
	_w="$1"
	if [ -n "$WAVE_FILTER" ]; then
		[ "$_w" = "$WAVE_FILTER" ]
		return $?
	fi
	[ "$_w" -ge "$FROM_WAVE" ] && [ "$_w" -le "$TO_WAVE" ]
}

# Build transitive downstream trigger map (repo<TAB>trigger_dep) for --cascade.
# Seeds are all active non-root repos currently classified as needs-bump or needs-push.
build_cascade_map() {
	CASCADE_MAP=""
	[ "$CASCADE" -eq 1 ] && [ "$BUMP_ALL" -eq 0 ] || return 0
	_seeds=""
	while IFS='	' read -r _cw _cr _cp _cf; do
		case "$_cw" in ""|\#*|-*) continue ;; esac
		case ",$_cf," in *,archived,*|*,root,*) continue ;; esac
		_cd="$ROOT/$_cp"
		[ -e "$_cd/.git" ] || continue
		_ccls=$(classify_repo "$_cd")
		IFS='	' read -r _cact _ccur _cnxt _crsn <<EOF
$_ccls
EOF
		case "$_cact" in
			needs-bump|needs-push)
				_seeds="${_seeds}${_cr}
"
				;;
		esac
	done < "$DAG"
	[ -n "$_seeds" ] || return 0
	CASCADE_MAP=$(python3 - "$ROOT" "$DAG" "$_seeds" <<'PY'
import glob, json, os, re, sys

root, dag_path, seeds_raw = sys.argv[1], sys.argv[2], sys.argv[3]
seeds = {s.strip() for s in seeds_raw.splitlines() if s.strip()}

by_repo = {}
with open(dag_path, encoding="utf-8") as f:
    for raw in f:
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        parts = line.split("\t")
        if len(parts) != 4:
            continue
        w_str, repo, path, flags_str = parts
        flags = set(t for t in flags_str.split(",") if t)
        if w_str == "-" or "archived" in flags or "root" in flags or path == ".":
            continue
        try:
            wave = int(w_str)
        except ValueError:
            continue
        by_repo[repo] = (wave, path)

lib_to_repo = {}
for repo in by_repo:
    lib_to_repo[repo] = repo
    if repo.startswith("lib"):
        lib_to_repo[repo[3:]] = repo

direct_deps = {}
for repo, (wave, path) in by_repo.items():
    d = os.path.join(root, path)
    deps = set()
    if os.path.isdir(d):
        for wf in glob.glob(os.path.join(d, ".github", "workflows", "*.yml")):
            try:
                txt = open(wf, encoding="utf-8").read()
            except Exception:
                continue
            for m in re.finditer(r"^\s*deps:\s*['\"]?([^'\"\n#]+)", txt, re.M):
                for tok in re.split(r"[,\s]+", m.group(1).strip()):
                    if tok in by_repo:
                        deps.add(tok)
        pkg_env = os.path.join(d, ".ttypt-pkg.env")
        if os.path.isfile(pkg_env):
            txt = open(pkg_env, encoding="utf-8").read()
            for m in re.finditer(r"^\s*(?:PKG_)?deps(?:_[a-z]+)?\s*=\s*['\"]?([^'\"\n#]+)", txt, re.M | re.I):
                for tok in re.split(r"[,\s]+", m.group(1).strip()):
                    if tok in by_repo:
                        deps.add(tok)
        for pj in (os.path.join(d, "package.json"), os.path.join(d, "npm", "package.json")):
            if os.path.isfile(pj):
                try:
                    pdata = json.load(open(pj, encoding="utf-8"))
                    bark = pdata.get("bark")
                    if isinstance(bark, dict):
                        bdeps = bark.get("deps") or bark.get("depends") or []
                        if isinstance(bdeps, str):
                            bdeps = re.split(r"[,\s]+", bdeps.strip())
                        for tok in bdeps:
                            if tok in by_repo:
                                deps.add(tok)
                    for dep_key in pdata.get("dependencies", {}) or {}:
                        if dep_key.startswith("@tty-pt/"):
                            short = dep_key[len("@tty-pt/"):]
                            if short in lib_to_repo:
                                deps.add(lib_to_repo[short])
                except Exception:
                    pass
        mk = os.path.join(d, "Makefile")
        if os.path.isfile(mk):
            txt = open(mk, encoding="utf-8").read()
            for m in re.finditer(r"^LDLIBS-[^:=\n]+[:?]?=\s*(.*)$", txt, re.M):
                for tok in m.group(1).split():
                    if tok.startswith("-l"):
                        name = tok[2:]
                        if name in lib_to_repo:
                            deps.add(lib_to_repo[name])
            for m in re.finditer(r"^ND_DEPS\s*[:?+]?=\s*(.*)$", txt, re.M):
                for tok in m.group(1).split():
                    if tok in lib_to_repo:
                        deps.add(lib_to_repo[tok])
    deps.discard(repo)
    direct_deps[repo] = deps

affected = set(seeds)
triggers = {}
# Propagate strictly in ascending wave order (guaranteed acyclic by check-release-dag.sh)
ordered = sorted(by_repo.items(), key=lambda kv: (kv[1][0], kv[0]))
for repo, (wave, _) in ordered:
    if repo in affected:
        continue
    hit = [dep for dep in direct_deps.get(repo, ()) if dep in affected]
    if hit:
        # Prefer direct seed dep if present, else lowest-wave/lexicographically first dep
        hit.sort(key=lambda dep: (0 if dep in seeds else 1, by_repo[dep][0], dep))
        affected.add(repo)
        triggers[repo] = hit[0]

for repo, (wave, _) in ordered:
    if repo in triggers:
        print(f"{repo}\t{triggers[repo]}")
PY
	)
}

cascade_trigger_for() {
	_target="$1"
	[ -n "$CASCADE_MAP" ] || return 0
	printf '%s\n' "$CASCADE_MAP" | awk -F'\t' -v r="$_target" '$1 == r {print $2; exit}'
}

effective_classify_repo() {
	_dir="$1"
	_repo="$2"
	_cls=$(classify_repo "$_dir")
	IFS='	' read -r _act _cur _nxt _rsn <<EOF
$_cls
EOF
	case "$_act" in
		clean|docs-only)
			if [ "$BUMP_ALL" -eq 1 ]; then
				_nxt=$(next_semver_tag "$_cur" patch)
				echo "needs-bump	$_cur	$_nxt	forced (--all)"
				return 0
			elif [ "$CASCADE" -eq 1 ]; then
				_trig=$(cascade_trigger_for "$_repo")
				if [ -n "$_trig" ]; then
					_nxt=$(next_semver_tag "$_cur" patch)
					echo "needs-bump	$_cur	$_nxt	cascade ($_trig)"
					return 0
				fi
			fi
			;;
	esac
	printf '%s\n' "$_cls"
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

# 2. Update npm/package.json (and root package.json when non-private or bark-managed)
pkg_candidates = [os.path.join(repo_dir, "npm", "package.json")]
root_pkg = os.path.join(repo_dir, "package.json")
if os.path.isfile(root_pkg):
    try:
        with open(root_pkg, encoding="utf-8") as f:
            data = json.load(f)
        if not data.get("private", False) or isinstance(data.get("bark"), dict):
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
		if git -C "$dir" check-ignore -q -- "$rel" 2>/dev/null; then
			if git -C "$dir" ls-files --error-unmatch -- "$rel" >/dev/null 2>&1; then
				git -C "$dir" add -u -- "$rel"
			fi
			continue
		fi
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

# Extract sovereign publish profile for a repo dir:
# prints "<has_apple>\t<is_addon>\t<has_bark_open>\t<npm_pkg_name>"
repo_release_profile() {
	dir="$1"
	python3 - "$dir" <<'PY'
import glob, json, os, sys

d = sys.argv[1]
env = {}
env_path = os.path.join(d, ".ttypt-pkg.env")
if os.path.isfile(env_path):
    with open(env_path, encoding="utf-8") as f:
        for raw in f:
            line = raw.strip()
            if not line or line.startswith("#") or "=" not in line:
                continue
            k, v = line.split("=", 1)
            k, v = k.strip(), v.strip()
            if (v.startswith('"') and v.endswith('"')) or (v.startswith("'") and v.endswith("'")):
                v = v[1:-1]
            env[k] = v

pj_path = os.path.join(d, "package.json")
pj_bark = {}
if os.path.isfile(pj_path):
    try:
        pj_data = json.load(open(pj_path, encoding="utf-8"))
        if isinstance(pj_data.get("bark"), dict):
            pj_bark = pj_data["bark"]
    except Exception:
        pass

if "formats" in pj_bark:
    bf = pj_bark["formats"]
    if isinstance(bf, list):
        fmts = ",".join(str(x) for x in bf if str(x) != "npm")
    else:
        fmts = ",".join(x.strip() for x in str(bf).split(",") if x.strip() and x.strip() != "npm")
else:
    fmts = env.get("publish_to", env.get("PKG_FORMATS", env.get("formats", "")))
    if not os.path.isfile(env_path) and os.path.isfile(os.path.join(d, "Makefile")):
        fmts = "deb,apk,rpm,pacman,brew,openbsd,winget,android-lib,ios-lib"
if "open" in pj_bark:
    env["bark_open"] = "true" if pj_bark["open"] else "false"
if isinstance(pj_bark.get("npm"), dict) and "node" in pj_bark["npm"]:
    env["node_addon"] = "true" if pj_bark["npm"]["node"] else "false"
fmt_set = {x.strip() for x in fmts.split(",") if x.strip()}
has_apple = 1 if ("brew" in fmt_set or "ios-lib" in fmt_set) else 0

bo = env.get("bark_open", env.get("PKG_BARK_OPEN", ""))
has_bark_open = 1 if bo in ("true", "1") else 0

na = env.get("node_addon", env.get("PKG_NODE_ADDON", ""))
if na in ("true", "1"):
    is_addon = 1
elif na in ("false", "0"):
    is_addon = 0
else:
    is_addon = 1 if glob.glob(os.path.join(d, "npm", "native", "*_napi.c")) else 0

npm_name = "-"
for cand in (os.path.join(d, "npm", "package.json"), os.path.join(d, "package.json")):
    if os.path.isfile(cand):
        try:
            data = json.load(open(cand, encoding="utf-8"))
            if data.get("name") and not data.get("private", False):
                npm_name = data["name"]
                break
        except Exception:
            pass

has_pkgs = 1 if (fmt_set or has_bark_open or npm_name != "-") else 0
apple_list = [f for f in ("brew", "ios-lib") if f in fmt_set]
apple_fmts = ",".join(apple_list) if apple_list else "-"
print(f"{has_apple}\t{is_addon}\t{has_bark_open}\t{npm_name}\t{has_pkgs}\t{apple_fmts}")
PY
}

# Run sovereign `bark publish --open` (with fallback to repo bark-publish or ~/ci/bin/ttypt-release)
run_open_publish() {
	if command -v bark >/dev/null 2>&1; then
		bark publish --open "$@"
	elif [ -x "$HOME/.local/bin/bark" ]; then
		"$HOME/.local/bin/bark" publish --open "$@"
	elif [ -x "$ROOT/.business/bark/build/bark-rea" ]; then
		"$ROOT/.business/bark/build/bark-rea" publish --open "$@"
	elif [ -x "${BARK_CI_DIR:-$HOME/ci}/bin/ttypt-release" ]; then
		sh "${BARK_CI_DIR:-$HOME/ci}/bin/ttypt-release" --bark-open-auto "$@"
	else
		echo "ERROR: bark (or ~/ci/bin/ttypt-release) not found; cannot publish open-source package" >&2
		return 127
	fi
}

# Check live sovereign release state on https://$TTYPT_HOST (never polls archived GitHub repos)
ttypt_release_state() {
	repo="$1"
	tag="$2"
	dir="$3"
	flags="$4"
	case ",$flags," in
		*,root,*) echo "root"; return ;;
	esac
	if [ "$tag" = "-" ]; then
		echo "untagged"
		return
	fi
	if [ "$NO_GH" -eq 1 ] || ! command -v curl >/dev/null 2>&1; then
		echo "n/a"
		return
	fi
	prof=$(repo_release_profile "$dir")
	IFS='	' read -r _p_apple _p_addon _p_bo _p_npm _p_pkgs _p_afmts <<EOF
$prof
EOF
	ver="${tag#v}"
	if curl -fsI --max-time 4 "https://${TTYPT_HOST}/releases/${repo}/${tag}/SHA256SUMS" >/dev/null 2>&1; then
		echo "released:${tag}"
		return
	fi
	if [ "$_p_bo" = "1" ]; then
		bo_json=$(curl -fsS --max-time 4 "https://${TTYPT_HOST}/bark/open/${repo}/manifest.json" 2>/dev/null || true)
		if printf '%s' "$bo_json" | grep -q "\"version\"[[:space:]]*:[[:space:]]*\"${ver}\""; then
			echo "open:${tag}"
			return
		fi
	fi
	if [ "$_p_npm" != "-" ]; then
		npm_json=$(curl -fsS --max-time 4 "https://${TTYPT_HOST}/npm/${_p_npm}" 2>/dev/null || true)
		if printf '%s' "$npm_json" | grep -q "\"${ver}\""; then
			echo "npm:${tag}"
			return
		fi
	fi
	if curl -fsI --max-time 4 "https://${TTYPT_HOST}/software/${repo}" >/dev/null 2>&1; then
		echo "docs:live"
		return
	fi
	echo "unpublished"
}

# Poll central private ${GH_ORG}/ci macos-sign.yml run for a specific repo + tag
mac_run_state() {
	repo="$1"
	tag="$2"
	since_iso="$3"
	if [ "$NO_GH" -eq 1 ] || [ "$NO_MAC" -eq 1 ] || ! command -v "$GH_CMD" >/dev/null 2>&1; then
		echo "n/a"
		return
	fi
	out=$("$GH_CMD" run list --repo "$GH_ORG/ci" --workflow macos-sign.yml --limit 30 \
		--json status,conclusion,databaseId,displayTitle,createdAt 2>/dev/null || echo "[]")
	python3 - "$repo" "$tag" "$since_iso" <<'PY' "$out"
import datetime, json, sys

repo, tag, since_iso, raw = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4]
runs = json.loads(raw or "[]")
want_title = f"macos-sign {repo} {tag}"

def parse_ts(s):
    return datetime.datetime.fromisoformat(s.replace("Z", "+00:00"))

since_dt = parse_ts(since_iso) - datetime.timedelta(seconds=10) if since_iso else None
matched = []
for r in runs:
    if r.get("displayTitle") != want_title:
        continue
    if since_dt and r.get("createdAt"):
        if parse_ts(r["createdAt"]) < since_dt:
            continue
    matched.append(r)

if not matched:
    print("none")
    sys.exit(0)
r = matched[0]
rid = str(r.get("databaseId", ""))
if r.get("status") != "completed":
    print("running:" + rid)
    sys.exit(0)
conc = r.get("conclusion", "")
if conc not in ("success", "skipped", "neutral"):
    print(f"failed:{conc}:{rid}")
    sys.exit(0)
print("green:" + rid)
PY
}

list_waves() {
	awk -F'\t' '$0 !~ /^[[:space:]]*(#|$)/ && $1 != "-" {print $1}' "$DAG" | sort -nu
}

wave_repos() {
	w="$1"
	awk -F'\t' -v w="$w" '$0 !~ /^[[:space:]]*(#|$)/ && $1 == w {print $2 "\t" $3 "\t" $4}' "$DAG"
}

cmd_status() {
	printf '%-4s %-18s %-10s %-10s %-14s %s\n' "WAVE" "REPO" "HEAD" "TAG" "TAG_AT_HEAD" "TTYPT_LIVE"
	while IFS='	' read -r wave repo path flags; do
		case "$wave" in ""|\#*|-*) continue ;; esac
		wave_in_scope "$wave" || continue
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
		live=$(ttypt_release_state "$repo" "$tag" "$dir" "$flags")
		printf '%-4s %-18s %-10s %-10s %-14s %s\n' "$wave" "$repo" "$head_short" "$tag" "$at_head" "$live"
	done < "$DAG"
}

cmd_ledger() {
	printf '| Wave | Repo | Tag | Commit | Live (`%s`) |\n' "$TTYPT_HOST"
	printf '|:---:|:---|:---:|:---|:---|\n'
	while IFS='	' read -r wave repo path flags; do
		case "$wave" in ""|\#*|-*) continue ;; esac
		dir="$ROOT/$path"
		[ -e "$dir/.git" ] || continue
		head_full=$(git -C "$dir" rev-parse HEAD)
		head_short=$(git -C "$dir" rev-parse --short=7 HEAD)
		tag=$(latest_local_tag "$dir")
		live=$(ttypt_release_state "$repo" "$tag" "$dir" "$flags")
		printf '| W%s | `%s` | `%s` | `%s` | %s |\n' "$wave" "$repo" "$tag" "$head_short" "$live"
	done < "$DAG"
}

# Unlock GPG once upfront before multi-repo wave pushes so gpg-agent caches the key
# and parallel `bark publish --open` workers never prompt or fail mid-wave.
ensure_wave_gpg_ready() {
	[ "$APPLY" -eq 1 ] && [ "$NO_SIGN" -eq 0 ] || return 0
	_common="${BARK_CI_DIR:-$HOME/ci}/bin/ttypt-pkg-common.sh"
	[ -f "$_common" ] || return 0
	(
		trap - EXIT INT TERM
		# shellcheck disable=SC1090
		. "$_common"
		_kid="$(ttypt_detect_gpg_keyid "$TTYPT_HOST")"
		[ -n "$_kid" ] && ttypt_ensure_gpg_ready "$_kid"
	)
}

# Open ONE shared SSH ControlMaster for the entire wave/advance run so every child
# ttypt-release / ttypt-pkg-publish / publish-software-docs multiplexes over it.
init_wave_ssh_ctl() {
	[ "$APPLY" -eq 1 ] && [ "$NO_GH" -eq 0 ] && [ "${RELEASE_SSH_CTL:-1}" = "1" ] || return 0
	[ -z "${TTYPT_SSH_CONTROL_PATH:-}" ] || return 0
	_ci_dir="${BARK_CI_DIR:-$HOME/ci}"
	_common="$_ci_dir/bin/ttypt-pkg-common.sh"
	[ -f "$_common" ] || return 0
	WAVE_SSH_WORK="$(mktemp -d "/tmp/release-wave-ssh-$$-XXXXXX")"
	_sock="/tmp/release-wave-ssh-$$.sock"
	TTYPT_SSH_CONTROL_PATH="$_sock"
	export TTYPT_SSH_CONTROL_PATH
	OWN_WAVE_SSH_CTL=1
	(
		trap - EXIT INT TERM
		# shellcheck disable=SC1090
		. "$_common"
		_ssh_cfg="$(ttypt_prepare_ssh_config "$WAVE_SSH_WORK" "$TTYPT_HOST" "$TTYPT_PUBLISH_USER")"
		_target="${TTYPT_PUBLISH_USER:+${TTYPT_PUBLISH_USER}@}${TTYPT_HOST}"
		ssh -F "$_ssh_cfg" -o ConnectTimeout=5 -o BatchMode=yes "$_target" true >/dev/null 2>&1 || true
	)
	if [ ! -S "$_sock" ]; then
		unset TTYPT_SSH_CONTROL_PATH
		OWN_WAVE_SSH_CTL=0
	fi
}

# Publish all wave-deferred indexed formats (deb, apk, rpm, pacman, openbsd, winget,
# bark-open) in ONE batched lock+index+sign+rsync per format, running all formats in parallel.
run_wave_batch_publish() {
	_wdist="$1"
	_wlog="$2"
	_wave="$3"
	_pkg_pub="${BARK_CI_DIR:-$HOME/ci}/bin/ttypt-pkg-publish"
	[ -x "$_pkg_pub" ] || { echo "ERROR: ttypt-pkg-publish not found at $_pkg_pub" >&2; return 1; }

	_bfmts=""
	for _bf in deb apk rpm pacman openbsd winget bark-open; do
		_found=""
		case "$_bf" in
			deb|apk|rpm|pacman)
				_found=$(find "$_wdist" -maxdepth 2 -type d -name "*-${_bf}-*" -print -quit 2>/dev/null || true)
				;;
			openbsd)
				_found=$(find "$_wdist" -maxdepth 3 -path "*-openbsd-*/*.tgz" -type f -print -quit 2>/dev/null || true)
				;;
			winget)
				_found=$(find "$_wdist" -maxdepth 3 -path "*-winget-*/*.msix" -type f -print -quit 2>/dev/null || true)
				;;
			bark-open)
				_found=$(find "$_wdist" -maxdepth 4 -path "*/bark-open/*/manifest.json" -type f -print -quit 2>/dev/null || true)
				;;
		esac
		[ -n "$_found" ] && _bfmts="${_bfmts:+$_bfmts }$_bf"
	done
	[ -n "$_bfmts" ] || return 0

	echo "  BATCH-PUBLISH Wave $_wave indexed formats in parallel ($_bfmts)..."
	_bpids=""
	for _bf in $_bfmts; do
		(
			trap - EXIT INT TERM
			_t0="$(date +%s)"
			_rc=0
			set -- --batch --dist "$_wdist" --format "$_bf" \
				--host "$TTYPT_HOST" --user "$TTYPT_PUBLISH_USER" --org "$GH_ORG"
			[ "$NO_SIGN" -eq 1 ] && set -- "$@" --no-sign
			sh "$_pkg_pub" "$@" > "$_wlog/batch-${_bf}.log" 2>&1 || _rc=$?
			printf '%s\n' "$(($(date +%s) - _t0))" > "$_wlog/batch-${_bf}.sec"
			printf '%s\n' "$_rc" > "$_wlog/batch-${_bf}.rc"
			exit "$_rc"
		) &
		_bpids="${_bpids:+$_bpids }$!:${_bf}"
	done

	_bfail=""
	for _be in $_bpids; do
		_pid="${_be%%:*}"
		_bf="${_be#*:}"
		wait "$_pid" 2>/dev/null || true
		_rc="$(cat "$_wlog/batch-${_bf}.rc" 2>/dev/null || echo 1)"
		_dt="$(cat "$_wlog/batch-${_bf}.sec" 2>/dev/null || echo 0)"
		if [ "$_rc" -eq 0 ]; then
			echo "  OK   batch-publish $_bf (${_dt}s)"
		else
			echo "  FAIL batch-publish $_bf (rc=$_rc, ${_dt}s)" >&2
			_bfail="${_bfail:+$_bfail }$_bf"
		fi
	done
	if [ -n "$_bfail" ]; then
		for _bf in $_bfail; do
			echo "──── Failed batch-publish log: $_bf ────" >&2
			tail -n 60 "$_wlog/batch-${_bf}.log" >&2 || true
		done
		return 1
	fi
	return 0
}

wait_mac_runs_green() {
	_mw="$1"
	_mlist="$2"
	[ -n "$_mlist" ] || return 0
	echo "  Waiting for Wave $_mw Apple signing ($GH_ORG/ci macos-sign.yml, poll=${POLL_SEC}s timeout=${TIMEOUT_SEC}s)..."
	elapsed=0
	while :; do
		pending=0
		failed=0
		for item in $_mlist; do
			IFS='|' read -r repo tag path is_addon dispatch_ts <<EOF
$item
EOF
			st=$(mac_run_state "$repo" "$tag" "$dispatch_ts")
			case "$st" in
				green:*)
					echo "  GREEN $repo $tag ($GH_ORG/ci macos-sign.yml $st)"
					;;
				failed:*)
					run_id="${st##*:}"
					echo "  FAIL  $repo $tag ($GH_ORG/ci macos-sign.yml $st)" >&2
					if [ -n "$run_id" ] && command -v "$GH_CMD" >/dev/null 2>&1; then
						"$GH_CMD" run view "$run_id" --repo "$GH_ORG/ci" --log-failed 2>&1 | tail -n 30 >&2 || true
					fi
					failed=1
					;;
				*)
					pending=$((pending + 1))
					;;
			esac
		done
		[ "$failed" -eq 0 ] || return 1
		if [ "$pending" -eq 0 ]; then
			return 0
		fi
		if [ "$elapsed" -ge "$TIMEOUT_SEC" ]; then
			echo "ERROR: Wave $_mw Apple signing timed out after ${TIMEOUT_SEC}s ($pending pending)" >&2
			return 1
		fi
		sleep "$POLL_SEC"
		elapsed=$((elapsed + POLL_SEC))
	done
}

# Batch-commit Wave W's Homebrew formulas (<repo>.rb uploaded by macos-sign.yml to
# https://<host>/releases/<repo>/<tag>/<repo>.rb) into git@<host>:<org>/tap.git
# in ONE atomic commit from the local workstation before Wave W+1 dispatches.
sync_mac_tap_wave() {
	_mw="$1"
	_mlist="$2"
	[ -n "$_mlist" ] || return 0
	[ "${RELEASE_SYNC_TAP:-1}" = "1" ] || return 0
	_tap_repo="${RELEASE_TAP_REPO:-git@${TTYPT_HOST}:${GH_ORG}/tap.git}"
	_tdir="$(mktemp -d "/tmp/release-wave-tap-w${_mw}-XXXXXX")"
	_names=""
	_count=0
	for item in $_mlist; do
		IFS='|' read -r repo tag path is_addon dispatch_ts <<EOF
$item
EOF
		_f_url="https://${TTYPT_HOST}/releases/${repo}/${tag}/${repo}.rb"
		if curl -fsSL --retry 3 "$_f_url" -o "$_tdir/${repo}.rb"; then
			_names="${_names:+$_names, }${repo}@${tag}"
			_count=$((_count + 1))
		else
			echo "  FAIL tap-sync: could not fetch $_f_url" >&2
			rm -rf "$_tdir"
			return 1
		fi
	done
	if [ "$_count" -eq 0 ]; then
		rm -rf "$_tdir"
		return 0
	fi
	echo "  TAP-SYNC Wave $_mw: committing $_count formula(s) to $_tap_repo ($_names)..."
	if ! git clone -q --depth 1 "$_tap_repo" "$_tdir/tap"; then
		echo "  FAIL tap-sync: git clone $_tap_repo failed" >&2
		rm -rf "$_tdir"
		return 1
	fi
	mkdir -p "$_tdir/tap/Formula"
	for _rb in "$_tdir"/*.rb; do
		[ -f "$_rb" ] || continue
		cp "$_rb" "$_tdir/tap/Formula/"
	done
	(
		trap - EXIT INT TERM
		cd "$_tdir/tap"
		git config user.name "tty.pt release"
		git config user.email "repo@${TTYPT_HOST}"
		git add Formula/*.rb
		if [ -z "$(git diff --cached --name-only)" ]; then
			exit 0
		fi
		git commit -q -m "Update Wave $_mw formulas: $_names"
		_pushed=0
		for _try in 1 2 3 4 5; do
			if git push -q origin main; then
				_pushed=1
				break
			fi
			sleep 3
			git pull -q --rebase origin main || { git rebase --abort >/dev/null 2>&1 || true; }
		done
		[ "$_pushed" -eq 1 ]
	) || {
		echo "  FAIL tap-sync: could not push Wave $_mw formulas to $_tap_repo" >&2
		rm -rf "$_tdir"
		return 1
	}
	echo "  OK   tap-sync Wave $_mw ($_count formula(s) pushed)"
	rm -rf "$_tdir"
	return 0
}

finalize_mac_npm_wave() {
	_mw="$1"
	_mlist="$2"
	[ -n "$_mlist" ] || return 0
	_flog="$(mktemp -d "/tmp/release-wave-npm-w${_mw}-XXXXXX")"
	_fpids=""
	for item in $_mlist; do
		IFS='|' read -r repo tag path is_addon dispatch_ts <<EOF
$item
EOF
		[ "$is_addon" = "1" ] || continue
		ver="${tag#v}"
		echo "  FINALIZE-NPM $repo v$ver (6-platform prebuilds -> https://$TTYPT_HOST/npm/)..."
		(
			trap - EXIT INT TERM
			_rc=0
			set -- --repo "$ROOT/$path" --version "$ver" \
				--host "$TTYPT_HOST" --user "$TTYPT_PUBLISH_USER" --org "$GH_ORG" \
				--finalize-npm
			[ "$NO_SIGN" -eq 1 ] && set -- "$@" --no-sign
			run_open_publish "$@" > "$_flog/${repo}.log" 2>&1 || _rc=$?
			printf '%s\n' "$_rc" > "$_flog/${repo}.rc"
			exit "$_rc"
		) &
		_fpids="${_fpids:+$_fpids }$!:${repo}"
	done
	_ffail=0
	for _fe in $_fpids; do
		_pid="${_fe%%:*}"
		_rname="${_fe#*:}"
		wait "$_pid" 2>/dev/null || true
		_rc="$(cat "$_flog/${_rname}.rc" 2>/dev/null || echo 1)"
		if [ "$_rc" -ne 0 ]; then
			echo "  FAIL finalize-npm $_rname (rc=$_rc)" >&2
			tail -n 50 "$_flog/${_rname}.log" >&2 || true
			_ffail=1
		else
			echo "  OK   finalize-npm $_rname"
		fi
	done
	rm -rf "$_flog"
	[ "$_ffail" -eq 0 ] || return 1
	return 0
}

# Track B: Decoupled topological Apple signing + --finalize-npm pipeline.
# Dispatches Wave W's macos-sign.yml only after BOTH:
#   1) Wave W's git tags are pushed (wave-W.pushed sentinel from Track A), AND
#   2) Wave W-1's Apple signing finished cleanly (strict topological order).
# Runs --finalize-npm for Wave W's addons only after BOTH Wave W's Apple signing
# AND Wave W's local Linux/Windows prebuilds (wave-W.local-done) have succeeded.
run_mac_track() {
	_mdir="$1"
	_from="$2"
	_to="$3"
	for _tw in $(list_waves); do
		[ "$_tw" -lt "$_from" ] && continue
		[ "$_tw" -gt "$_to" ] && continue
		while [ ! -f "$_mdir/wave-${_tw}.pushed" ]; do
			[ -f "$_mdir/abort" ] && return 1
			sleep 1
		done
		[ -f "$_mdir/abort" ] && return 1
		[ -s "$_mdir/wave-${_tw}.list" ] || continue

		_mlist=""
		_brew_list=""
		_has_addons=0
		while IFS='|' read -r _r _t _p _ia _af; do
			[ -n "$_r" ] || continue
			[ "$_af" = "-" ] && continue
			_dts=$(date -u +%Y-%m-%dT%H:%M:%SZ)
			echo "  [mac-track] DISPATCH W$_tw $_r $_t (formats=$_af)..."
			if ! "$GH_CMD" workflow run macos-sign.yml -R "$GH_ORG/ci" \
				-f "repo=$_r" -f "tag=$_t" -f "formats=$_af" -f "skip_tap_push=true"; then
				echo "  [mac-track] FAIL dispatch W$_tw $_r $_t" >&2
				return 1
			fi
			_mlist="${_mlist:+$_mlist }$_r|$_t|$_p|$_ia|$_dts"
			case ",$_af," in *,brew,*) _brew_list="${_brew_list:+$_brew_list }$_r|$_t|$_p|$_ia|$_dts" ;; esac
			[ "$_ia" = "1" ] && _has_addons=1
		done < "$_mdir/wave-${_tw}.list"

		[ -n "$_mlist" ] || continue
		wait_mac_runs_green "$_tw" "$_mlist" || return 1
		sync_mac_tap_wave "$_tw" "$_brew_list" || return 1

		if [ "$_has_addons" -eq 1 ]; then
			while [ ! -f "$_mdir/wave-${_tw}.local-done" ]; do
				[ -f "$_mdir/abort" ] && return 1
				sleep 1
			done
			[ -f "$_mdir/abort" ] && return 1
			finalize_mac_npm_wave "$_tw" "$_mlist" || return 1
		fi
		echo "=== Wave $_tw APPLE GREEN ==="
	done
	return 0
}

push_one_wave() {
	w="$1"
	echo "=== Wave $w ==="
	mac_wait_list=""
	pub_queue=""
	pub_count=0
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
		need_pub=0
		tag_at_head=0
		live_state=""
		[ "$head_full" != "$remote_main" ] && need_main=1
		if [ "$tag" != "-" ] && [ "$(tag_commit "$dir" "$tag")" = "$head_full" ]; then
			tag_at_head=1
			remote_tag=$(remote_tag_commit "$dir" "$tag")
			if [ "$remote_tag" != "$head_full" ]; then
				need_tag=1
			fi
		fi

		is_root=0
		case ",$flags," in *,root,*) is_root=1 ;; esac
		has_apple=0
		is_addon=0
		has_pkgs=0
		apple_fmts="-"
		if [ "$is_root" -eq 0 ]; then
			prof=$(repo_release_profile "$dir")
			IFS='	' read -r has_apple is_addon _p_bo _p_npm has_pkgs apple_fmts <<EOF
$prof
EOF
		fi

		if [ "$is_root" -eq 0 ] && [ "$tag_at_head" -eq 1 ]; then
			if [ "$need_tag" -eq 1 ] || [ "$REPUBLISH" -eq 1 ]; then
				need_pub=1
			elif [ "$NO_GH" -eq 0 ]; then
				live_state=$(ttypt_release_state "$repo" "$tag" "$dir" "$flags")
				case "$live_state" in
					"released:$tag"|"open:$tag"|"npm:$tag"|n/a|root)
						;;
					docs:live)
						[ "$has_pkgs" -eq 1 ] && need_pub=1
						;;
					unpublished)
						need_pub=1
						;;
				esac
			fi
		fi

		if [ "$need_main" -eq 0 ] && [ "$need_tag" -eq 0 ] && [ "$need_pub" -eq 0 ]; then
			echo "  OK   $repo (up-to-date: ${head_full%"${head_full#???????}"} tag=$tag)"
			continue
		fi
		ver="${tag#v}"

		if [ "$APPLY" -eq 0 ]; then
			if [ "$need_main" -eq 1 ] || [ "$need_tag" -eq 1 ]; then
				echo "  [dry-run] would push $repo to origin (main=$need_main tag=$tag:$need_tag)"
			elif [ "$need_pub" -eq 1 ]; then
				_why="${live_state:+live=$live_state}"
				[ "$REPUBLISH" -eq 1 ] && _why="republish"
				echo "  [dry-run] would resume publish $repo $tag (${_why:-unpublished})"
			fi
			if [ "$need_pub" -eq 1 ] && [ "$is_root" -eq 0 ]; then
				mac_note=""
				if [ "$has_apple" -eq 1 ]; then
					if [ -n "$TTYPT_MAC_HOST" ]; then
						mac_note=" --mac-host $TTYPT_MAC_HOST"
					elif [ "$NO_GH" -eq 0 ] && [ "$NO_MAC" -eq 0 ]; then
						mac_note=" --trigger-mac (poll $GH_ORG/ci macos-sign.yml$([ "$is_addon" -eq 1 ] && echo ' + --finalize-npm'))"
					fi
				fi
				echo "  [dry-run] would run bark publish --open --repo $path --version $ver --host $TTYPT_HOST --user $TTYPT_PUBLISH_USER$([ "$NO_SIGN" -eq 1 ] && echo ' --no-sign')$mac_note"
			fi
			continue
		fi

		if [ "$need_main" -eq 1 ] || [ "$need_tag" -eq 1 ]; then
			echo "  PUSH $repo (main=$need_main tag=$tag:$need_tag)..."
			[ "$need_main" -eq 1 ] && git -C "$dir" push origin HEAD:main
			[ "$need_tag" -eq 1 ] && git -C "$dir" push origin "refs/tags/$tag"
		elif [ "$need_pub" -eq 1 ]; then
			_why="${live_state:+live=$live_state}"
			[ "$REPUBLISH" -eq 1 ] && _why="republish"
			echo "  RESUME $repo (tag=$tag on origin, ${_why:-unpublished})..."
		fi
		if [ "$need_pub" -eq 1 ] && [ "$is_root" -eq 0 ]; then
			pub_queue="$pub_queue $repo|$tag|$path|$has_apple|$is_addon|$apple_fmts"
			pub_count=$((pub_count + 1))
		fi
	done <<EOF
$(wave_repos "$w")
EOF

	# Signal Track B immediately after git tags are pushed so macos-sign.yml overlaps local builds
	if [ "$APPLY" -eq 1 ] && [ -n "$MAC_ASYNC_DIR" ]; then
		: > "$MAC_ASYNC_DIR/wave-${w}.list"
		for item in $pub_queue; do
			IFS='|' read -r repo tag path has_apple is_addon apple_fmts <<EOF
$item
EOF
			if [ "$has_apple" -eq 1 ] && [ "$apple_fmts" != "-" ]; then
				printf '%s|%s|%s|%s|%s\n' "$repo" "$tag" "$path" "$is_addon" "$apple_fmts" >> "$MAC_ASYNC_DIR/wave-${w}.list"
			fi
		done
		touch "$MAC_ASYNC_DIR/wave-${w}.pushed"
	fi

	if [ "$APPLY" -eq 1 ] && [ "$pub_count" -gt 0 ]; then
		ensure_wave_gpg_ready
		_wlog="$(mktemp -d "/tmp/release-wave-w${w}-XXXXXX")"
		_fmt_jobs="${RELEASE_FMT_JOBS:-4}"
		[ "$pub_count" -eq 1 ] && _fmt_jobs="${RELEASE_FMT_JOBS:-6}"

		batch_mode=0
		_wdist=""
		if [ "$pub_count" -ge 2 ] && [ "$NO_BATCH" -eq 0 ] && [ -x "${BARK_CI_DIR:-$HOME/ci}/bin/ttypt-pkg-publish" ]; then
			batch_mode=1
			_wdist="$(mktemp -d "/tmp/release-wave-dist-w${w}-XXXXXX")"
		fi

		if [ "$pub_count" -eq 1 ] || [ "$WAVE_JOBS" -le 1 ]; then
			for item in $pub_queue; do
				IFS='|' read -r repo tag path has_apple is_addon apple_fmts <<EOF
$item
EOF
				ver="${tag#v}"
				dispatch_ts=$(date -u +%Y-%m-%dT%H:%M:%SZ)
				echo "  PUBLISH $repo v$ver via bark publish --open (jobs=$_fmt_jobs$([ "$batch_mode" -eq 1 ] && echo ', batch=yes'))..."
				set -- --repo "$ROOT/$path" --version "$ver" --jobs "$_fmt_jobs" \
					--host "$TTYPT_HOST" --user "$TTYPT_PUBLISH_USER" --org "$GH_ORG"
				[ "$NO_SIGN" -eq 1 ] && set -- "$@" --no-sign
				[ "$batch_mode" -eq 1 ] && set -- "$@" --defer-indexed --out "$_wdist/$repo"
				triggered_mac=0
				if [ "$has_apple" -eq 1 ]; then
					if [ -n "$TTYPT_MAC_HOST" ]; then
						set -- "$@" --mac-host "$TTYPT_MAC_HOST"
					elif [ -z "$MAC_ASYNC_DIR" ] && [ "$NO_GH" -eq 0 ] && [ "$NO_MAC" -eq 0 ]; then
						set -- "$@" --trigger-mac
						triggered_mac=1
					fi
				fi
				if ! run_open_publish "$@"; then
					[ -n "$_wdist" ] && rm -rf "$_wdist"
					rm -rf "$_wlog"
					return 1
				fi
				if [ "$triggered_mac" -eq 1 ]; then
					mac_wait_list="$mac_wait_list $repo|$tag|$path|$is_addon|$dispatch_ts"
				fi
			done
		else
			echo "  PUBLISH $pub_count repo(s) in Wave $w in parallel (wave_jobs=$WAVE_JOBS, fmt_jobs=$_fmt_jobs, batch=$([ "$batch_mode" -eq 1 ] && echo yes || echo no))..."
			_running=""
			_failed=""
			_reap_wave() {
				_still=""
				for _ent in $_running; do
					_pid="${_ent%%:*}"
					_rname="${_ent#*:}"
					_rcf="$_wlog/${_rname}.rc"
					_z=0
					if [ -r "/proc/$_pid/stat" ]; then
						case "$(awk '{print $3}' "/proc/$_pid/stat" 2>/dev/null || true)" in Z|X) _z=1 ;; esac
					fi
					if [ ! -f "$_rcf" ] && [ "$_z" -eq 0 ] && kill -0 "$_pid" 2>/dev/null; then
						_still="${_still:+$_still }$_ent"
					else
						wait "$_pid" 2>/dev/null || true
						_rc="$(cat "$_rcf" 2>/dev/null || echo 1)"
						_dt="$(cat "$_wlog/${_rname}.sec" 2>/dev/null || echo 0)"
						if [ "$_rc" -eq 0 ]; then
							echo "  OK   publish $_rname (${_dt}s)"
						else
							echo "  FAIL publish $_rname (rc=$_rc, ${_dt}s)" >&2
							_failed="${_failed:+$_failed }$_rname"
						fi
					fi
				done
				_running="$_still"
			}
			_cnt_wave() { _c=0; for _x in $_running; do _c=$((_c + 1)); done; printf '%s' "$_c"; }

			for item in $pub_queue; do
				IFS='|' read -r repo tag path has_apple is_addon apple_fmts <<EOF
$item
EOF
				while [ "$(_cnt_wave)" -ge "$WAVE_JOBS" ]; do
					_reap_wave
					[ "$(_cnt_wave)" -ge "$WAVE_JOBS" ] && sleep 0.3
				done
				ver="${tag#v}"
				dispatch_ts=$(date -u +%Y-%m-%dT%H:%M:%SZ)
				triggered_mac=0
				if [ "$has_apple" -eq 1 ] && [ -z "$TTYPT_MAC_HOST" ] && [ -z "$MAC_ASYNC_DIR" ] && [ "$NO_GH" -eq 0 ] && [ "$NO_MAC" -eq 0 ]; then
					triggered_mac=1
					mac_wait_list="$mac_wait_list $repo|$tag|$path|$is_addon|$dispatch_ts"
				fi
				(
					trap - EXIT INT TERM
					_t0="$(date +%s)"
					_rc=0
					set -- --repo "$ROOT/$path" --version "$ver" --jobs "$_fmt_jobs" \
						--host "$TTYPT_HOST" --user "$TTYPT_PUBLISH_USER" --org "$GH_ORG"
					[ "$NO_SIGN" -eq 1 ] && set -- "$@" --no-sign
					[ "$batch_mode" -eq 1 ] && set -- "$@" --defer-indexed --out "$_wdist/$repo"
					if [ "$has_apple" -eq 1 ]; then
						if [ -n "$TTYPT_MAC_HOST" ]; then
							set -- "$@" --mac-host "$TTYPT_MAC_HOST"
						elif [ -z "$MAC_ASYNC_DIR" ] && [ "$NO_GH" -eq 0 ] && [ "$NO_MAC" -eq 0 ]; then
							set -- "$@" --trigger-mac
						fi
					fi
					run_open_publish "$@" > "$_wlog/${repo}.log" 2>&1 || _rc=$?
					printf '%s\n' "$(($(date +%s) - _t0))" > "$_wlog/${repo}.sec"
					printf '%s\n' "$_rc" > "$_wlog/${repo}.rc.tmp"
					mv -f "$_wlog/${repo}.rc.tmp" "$_wlog/${repo}.rc"
					exit "$_rc"
				) &
				_running="${_running:+$_running }$!:${repo}"
			done
			while [ -n "$_running" ]; do
				_reap_wave
				[ -n "$_running" ] && sleep 0.3
			done
			if [ -n "$_failed" ]; then
				for _fr in $_failed; do
					echo "──── Failed publish log: $_fr ────" >&2
					tail -n 60 "$_wlog/${_fr}.log" >&2 || true
				done
				[ -n "$_wdist" ] && rm -rf "$_wdist"
				rm -rf "$_wlog"
				return 1
			fi
		fi

		if [ "$batch_mode" -eq 1 ]; then
			if ! run_wave_batch_publish "$_wdist" "$_wlog" "$w"; then
				rm -rf "$_wdist" "$_wlog"
				return 1
			fi
			rm -rf "$_wdist"
		fi
		rm -rf "$_wlog"
	fi

	if [ "$APPLY" -eq 1 ] && [ -n "$MAC_ASYNC_DIR" ]; then
		touch "$MAC_ASYNC_DIR/wave-${w}.local-done"
		if [ -s "$MAC_ASYNC_DIR/wave-${w}.list" ]; then
			echo "=== Wave $w LOCAL GREEN (Apple async) ==="
		else
			echo "=== Wave $w GREEN ==="
		fi
		return 0
	fi

	if [ "$APPLY" -eq 0 ] || [ "$NO_WAIT" -eq 1 ] || [ -z "$mac_wait_list" ]; then
		return 0
	fi

	wait_mac_runs_green "$w" "$mac_wait_list" || return 1
	finalize_mac_npm_wave "$w" "$mac_wait_list" || return 1

	echo "=== Wave $w GREEN ==="
	return 0
}

cmd_check_docs() {
	n_fail=0
	n_checked=0
	while IFS='	' read -r wave repo path flags; do
		case "$wave" in ""|\#*|-*) continue ;; esac
		case ",$flags," in *,archived,*|*,root,*) continue ;; esac
		wave_in_scope "$wave" || continue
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
	build_cascade_map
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
		wave_in_scope "$wave" || continue
		dir="$ROOT/$path"
		[ -e "$dir/.git" ] || continue
		cls=$(effective_classify_repo "$dir" "$repo")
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
	build_cascade_map
	# Pre-flight pass: fail closed BEFORE mutating any repo on dirty trees or missing API docs
	dirty=0
	api_doc_miss=0
	while IFS='	' read -r wave repo path flags; do
		case "$wave" in ""|\#*|-*) continue ;; esac
		case ",$flags," in *,archived,*|*,root,*) continue ;; esac
		wave_in_scope "$wave" || continue
		dir="$ROOT/$path"
		[ -e "$dir/.git" ] || continue
		cls=$(effective_classify_repo "$dir" "$repo")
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
		wave_in_scope "$wave" || continue
		dir="$ROOT/$path"
		[ -e "$dir/.git" ] || continue
		cls=$(effective_classify_repo "$dir" "$repo")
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
		init_wave_ssh_ctl
		ensure_wave_gpg_ready
		push_one_wave "$WAVE_FILTER"
		;;
	advance)
		init_wave_ssh_ctl
		ensure_wave_gpg_ready
		_mac_pid=""
		if [ "$APPLY" -eq 1 ] && [ "$NO_MAC" -eq 0 ] && [ "$NO_GH" -eq 0 ] && [ "$NO_WAIT" -eq 0 ] && [ -z "$TTYPT_MAC_HOST" ] && [ "$SYNC_MAC" -eq 0 ]; then
			MAC_ASYNC_DIR="$(mktemp -d "/tmp/release-wave-mac-$$-XXXXXX")"
			(
				trap - EXIT INT TERM
				run_mac_track "$MAC_ASYNC_DIR" "$FROM_WAVE" "$TO_WAVE"
			) &
			_mac_pid=$!
		fi
		for w in $(list_waves); do
			[ "$w" -lt "$FROM_WAVE" ] && continue
			[ "$w" -gt "$TO_WAVE" ] && continue
			if ! push_one_wave "$w"; then
				if [ -n "$MAC_ASYNC_DIR" ]; then
					touch "$MAC_ASYNC_DIR/abort"
				fi
				if [ -n "$_mac_pid" ]; then
					wait "$_mac_pid" 2>/dev/null || true
				fi
				exit 1
			fi
		done
		if [ -n "$_mac_pid" ]; then
			echo "=== Track A complete; waiting for async Apple Track B to finish... ==="
			_mac_rc=0
			wait "$_mac_pid" || _mac_rc=$?
			if [ "$_mac_rc" -ne 0 ]; then
				echo "ERROR: Async Apple Track B failed (rc=$_mac_rc)" >&2
				exit "$_mac_rc"
			fi
			echo "=== All waves GREEN (Track A + Track B Apple) ==="
		fi
		;;
	*)
		echo "Unknown subcommand: $CMD (expected status|plan|check-docs|bump|push|advance|ledger)" >&2
		exit 2
		;;
esac
