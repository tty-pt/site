#!/bin/sh
# Publish software documentation (README.md, optional docs/*.md, optional man/*)
# into a site's var/software/<id>/ directory (local or remote via SSH) and
# optionally trigger a live index reload via POST /software/<id>/reload.
#
# Identical pipeline for proprietary and open-source libraries:
# ONLY generated/public documentation artifacts and metadata are staged and sent.
# Source files (.c, .h, .git, etc.) are never copied or transmitted.
#
# Metadata precedence: CLI flags > <src>/.ttypt-docs > auto-detection.

set -eu

usage() {
	cat <<'EOF'
Usage: publish-software-docs.sh [options]

Metadata options (override .ttypt-docs and auto-detection):
  --id <slug>             Software entry ID (default: .ttypt-docs id or basename of --src)
  --title <name>          Display title (default: id)
  --summary <text>        Short summary (default: extracted from README.md)
  --version <ver>         Version string (default: GITHUB_REF_NAME tag, package.json, or git tag)
  --license <lic>         License (default: detected from LICENSE, fallback BSD-2-Clause)
  --category <cat>        Category label (default: .ttypt-docs category or "Library")
  --owner <user>          Maintainer handle (default: tty-pt)
  --repo-url <url|none>   Public repository URL ("none" omits link for proprietary libs)
  --private               Mark entry as private (0750/0640, requires auth/ACL/group/Bark lease)
  --public                Explicitly mark entry as public
  --group <name>          Allow access to members of group <name> (writes <id>/group)
  --users <u1,u2,...>     Seed per-user allowlist (writes <id>/users; preserved unless --overwrite-acl)
  --bark-app <slug>       Allow access to active Bark lease holders for <slug> (writes <id>/bark_app)
  --overwrite-acl         Replace existing destination ACL files (users/private/group/bark_app)

Source options (all optional; only doc artifacts are copied):
  --src <repo-dir>        Source repo root (reads .ttypt-docs; auto-detects README/docs/man)
  --readme <file>         Explicit README.md path
  --docs-dir <dir>        Explicit directory of extra *.md guides (disables whole-repo .md scan)
  --man-dir <dir>         Directory of man(7) files (*.1, *.3, *.7, *.10, ...)
  --run-doxygen           Force Doxygen man-page generation
  --no-doxygen            Disable Doxygen man-page generation
  --force                 Publish even if .ttypt-docs sets publish=0

Destination & Live Reload:
  --dest <path|user@host:path>  Target var/software directory (default: <repo-root>/var/software)
  --host <hostname>             Remote SSH host (or env HOST)
  --user <username>             Remote SSH user (or env USER)
  --remote-root <path>          Remote var/software root (default: /var/www/var/software)
  --reload-url <url>            Live reload endpoint (default: https://<host>/software/<id>/reload)
  --reload-token <token>        Bearer token for POST /software/<id>/reload (or env SOFTWARE_RELOAD_TOKEN)
  --no-reload                   Skip HTTP reload even if reload token is set
EOF
}

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
REPO_ROOT="$(CDPATH= cd -- "$SCRIPT_DIR/.." && pwd)"

# CLI-specified overrides (empty = unset; sentinel flags track explicit overrides)
CLI_ID=""
CLI_TITLE=""
CLI_SUMMARY=""
CLI_VERSION=""
CLI_LICENSE=""
CLI_CATEGORY=""
CLI_OWNER=""
CLI_REPO_URL=""
CLI_REPO_URL_SET=0
CLI_PRIVATE=""
CLI_GROUP=""
CLI_USERS=""
CLI_BARK_APP=""
OVERWRITE_ACL=0
SRC_DIR=""
CLI_README=""
CLI_DOCS_DIR=""
CLI_MAN_DIR=""
CLI_DOXYGEN=""
FORCE_PUBLISH=0

DEST=""
REMOTE_HOST="${HOST:-}"
REMOTE_USER="${USER:-}"
REMOTE_ROOT="${REMOTE_ROOT:-/var/www/var/software}"
RELOAD_URL="${SOFTWARE_RELOAD_URL:-}"
RELOAD_TOKEN="${SOFTWARE_RELOAD_TOKEN:-}"
NO_RELOAD=0

while [ $# -gt 0 ]; do
	case "$1" in
		--id)            CLI_ID="$2"; shift 2 ;;
		--title)         CLI_TITLE="$2"; shift 2 ;;
		--summary)       CLI_SUMMARY="$2"; shift 2 ;;
		--version)       CLI_VERSION="$2"; shift 2 ;;
		--license)       CLI_LICENSE="$2"; shift 2 ;;
		--category)      CLI_CATEGORY="$2"; shift 2 ;;
		--owner)         CLI_OWNER="$2"; shift 2 ;;
		--repo-url)      CLI_REPO_URL="$2"; CLI_REPO_URL_SET=1; shift 2 ;;
		--private)       CLI_PRIVATE="1"; shift 1 ;;
		--public)        CLI_PRIVATE="0"; shift 1 ;;
		--group)         CLI_GROUP="$2"; shift 2 ;;
		--users)         CLI_USERS="$2"; shift 2 ;;
		--bark-app)      CLI_BARK_APP="$2"; shift 2 ;;
		--overwrite-acl) OVERWRITE_ACL=1; shift 1 ;;
		--src)           SRC_DIR="$2"; shift 2 ;;
		--readme)        CLI_README="$2"; shift 2 ;;
		--docs-dir)      CLI_DOCS_DIR="$2"; shift 2 ;;
		--man-dir)       CLI_MAN_DIR="$2"; shift 2 ;;
		--run-doxygen)   CLI_DOXYGEN="1"; shift 1 ;;
		--no-doxygen)    CLI_DOXYGEN="0"; shift 1 ;;
		--force)         FORCE_PUBLISH=1; shift 1 ;;
		--dest)          DEST="$2"; shift 2 ;;
		--host)          REMOTE_HOST="$2"; shift 2 ;;
		--user)          REMOTE_USER="$2"; shift 2 ;;
		--remote-root)   REMOTE_ROOT="$2"; shift 2 ;;
		--reload-url)    RELOAD_URL="$2"; shift 2 ;;
		--reload-token)  RELOAD_TOKEN="$2"; shift 2 ;;
		--no-reload)     NO_RELOAD=1; shift 1 ;;
		-h|--help)       usage; exit 0 ;;
		*)               echo "Unknown option: $1" >&2; usage >&2; exit 1 ;;
	esac
done

# Manifest values read from <src>/.ttypt-docs (never eval'd)
DOC_ID=""
DOC_TITLE=""
DOC_SUMMARY=""
DOC_VERSION=""
DOC_LICENSE=""
DOC_CATEGORY=""
DOC_OWNER=""
DOC_REPO_URL=""
DOC_REPO_URL_SET=0
DOC_PRIVATE=""
DOC_GROUP=""
DOC_USERS=""
DOC_BARK_APP=""
DOC_README=""
DOC_DOCS_DIR=""
DOC_MAN_DIR=""
DOC_DOXYGEN=""
DOC_PUBLISH="1"

trim_ws() {
	printf '%s' "$1" | sed 's/^[[:space:]]*//; s/[[:space:]]*$//'
}

strip_quotes() {
	v="$1"
	case "$v" in
		\"*\")
			v="${v#\"}"
			v="${v%\"}"
			;;
		\'*\')
			v="${v#\'}"
			v="${v%\'}"
			;;
	esac
	printf '%s' "$v"
}

resolve_rel() {
	base="$1"
	p="$2"
	case "$p" in
		""|/*) printf '%s' "$p" ;;
		*)     printf '%s/%s' "$base" "$p" ;;
	esac
}

load_manifest() {
	mfile="$1"
	[ -f "$mfile" ] || return 0
	while IFS= read -r raw_line || [ -n "$raw_line" ]; do
		line="$(printf '%s' "$raw_line" | tr -d '\r')"
		line="$(trim_ws "$line")"
		case "$line" in
			""|\#*) continue ;;
			*=*) ;;
			*) continue ;;
		esac
		key="$(trim_ws "${line%%=*}")"
		val="$(strip_quotes "$(trim_ws "${line#*=}")")"
		case "$key" in
			id)       DOC_ID="$val" ;;
			title)    DOC_TITLE="$val" ;;
			summary)  DOC_SUMMARY="$val" ;;
			version)  DOC_VERSION="$val" ;;
			license)  DOC_LICENSE="$val" ;;
			category) DOC_CATEGORY="$val" ;;
			owner)    DOC_OWNER="$val" ;;
			repo_url) DOC_REPO_URL="$val"; DOC_REPO_URL_SET=1 ;;
			private)  DOC_PRIVATE="$val" ;;
			group)    DOC_GROUP="$val" ;;
			users)    DOC_USERS="$val" ;;
			bark_app) DOC_BARK_APP="$val" ;;
			readme)   DOC_README="$val" ;;
			docs_dir) DOC_DOCS_DIR="$val" ;;
			man_dir)  DOC_MAN_DIR="$val" ;;
			doxygen)  DOC_DOXYGEN="$val" ;;
			publish)  DOC_PUBLISH="$val" ;;
		esac
	done < "$mfile"
}

detect_repo_url() {
	src="$1"
	id="$2"
	git -C "$src" rev-parse --is-inside-work-tree >/dev/null 2>&1 || return 0
	url="$(git -C "$src" remote get-url origin 2>/dev/null || true)"
	case "$url" in
		git@tty.pt:*)
			url="https://tty.pt/git/${url#git@tty.pt:}"
			;;
		ssh://git@tty.pt/*)
			url="https://tty.pt/git/${url#ssh://git@tty.pt/}"
			;;
		git@github.com:*)
			url="https://github.com/${url#git@github.com:}"
			;;
	esac
	url="${url%.git}"
	case "$url" in
		*/site)
			top="$(git -C "$src" rev-parse --show-toplevel 2>/dev/null || true)"
			abs_src="$(CDPATH= cd -- "$src" && pwd)"
			if [ -n "$top" ] && [ "$abs_src" != "$top" ]; then
				rel="${abs_src#$top/}"
				url="$url/tree/main/$rel"
			fi
			;;
	esac
	printf '%s' "$url"
}

detect_version() {
	src="$1"
	ver=""
	# Prefer CI tag ref when publishing the workspace root itself (e.g. refs/tags/v1.2.3)
	if [ -z "${GITHUB_WORKSPACE:-}" ] || [ -z "$src" ] || [ "$src" = "$GITHUB_WORKSPACE" ]; then
		case "${GITHUB_REF:-}" in
			refs/tags/v*)
				ver="${GITHUB_REF#refs/tags/v}"
				;;
			refs/tags/*)
				ver="${GITHUB_REF#refs/tags/}"
				;;
		esac
	fi
	if [ -z "$ver" ] && [ -n "$src" ] && [ -f "$src/package.json" ]; then
		ver="$(sed -nE 's/.*"version"[[:space:]]*:[[:space:]]*"([^"]+)".*/\1/p' "$src/package.json" | head -n 1)"
	fi
	if [ -z "$ver" ] && [ -n "$src" ] && [ -f "$src/npm/package.json" ]; then
		ver="$(sed -nE 's/.*"version"[[:space:]]*:[[:space:]]*"([^"]+)".*/\1/p' "$src/npm/package.json" | head -n 1)"
	fi
	if [ -z "$ver" ] && [ -n "$src" ] && git -C "$src" rev-parse --is-inside-work-tree >/dev/null 2>&1; then
		tag="$(git -C "$src" describe --tags --abbrev=0 2>/dev/null || true)"
		tag="${tag#v}"
		case "$tag" in
			""|2026.*|rust-*) ver="" ;;
			*) ver="$tag" ;;
		esac
	fi
	printf '%s' "$ver"
}

detect_license() {
	src="$1"
	if [ -n "$src" ] && [ -f "$src/LICENSE" ]; then
		has_bsd2=0
		has_apache=0
		grep -qi 'BSD 2-Clause' "$src/LICENSE" && has_bsd2=1 || true
		grep -qi 'Apache License' "$src/LICENSE" && has_apache=1 || true
		if [ "$has_bsd2" -eq 1 ] && [ "$has_apache" -eq 1 ]; then
			printf 'BSD-2-Clause / Apache-2.0'
			return
		elif [ "$has_bsd2" -eq 1 ]; then
			printf 'BSD-2-Clause'
			return
		elif grep -qi 'BSD 3-Clause' "$src/LICENSE"; then
			printf 'BSD-3-Clause'
			return
		elif grep -qi 'MIT License' "$src/LICENSE"; then
			printf 'MIT'
			return
		elif [ "$has_apache" -eq 1 ]; then
			printf 'Apache-2.0'
			return
		elif grep -qi 'Proprietary' "$src/LICENSE"; then
			printf 'Proprietary'
			return
		fi
	fi
	printf 'BSD-2-Clause'
}

detect_summary() {
	readme_file="$1"
	[ -n "$readme_file" ] && [ -f "$readme_file" ] || return 0
	line="$(awk '
		BEGIN { in_banner = 0 }
		/^[[:space:]]*##[[:space:]]/ { exit }
		/^[[:space:]]*<p[[:space:]]+align="center"/ { in_banner = 1; next }
		in_banner { if ($0 ~ /<\/p>/) in_banner = 0; next }
		/^[[:space:]]*>/ {
			sub(/^[[:space:]]*>[[:space:]]*/, "")
			if (length($0) > 0) { print; exit }
		}
	' "$readme_file")"
	if [ -z "$line" ]; then
		line="$(awk '
			BEGIN { in_banner = 0 }
			/^[[:space:]]*##[[:space:]]/ { exit }
			/^[[:space:]]*<p[[:space:]]+align="center"/ { in_banner = 1; next }
			in_banner { if ($0 ~ /<\/p>/) in_banner = 0; next }
			/^[[:space:]]*$/ || /^[[:space:]]*#/ || /^[[:space:]]*---/ || /^[[:space:]]*\[?!\[/ || /^[[:space:]]*</ { next }
			{ print; exit }
		' "$readme_file")"
	fi
	line="$(printf '%s' "$line" | sed -E 's/\[([^]]+)\]\([^)]*\)/\1/g; s/`//g; s/\*\*//g' | cut -c1-240)"
	printf '%s' "$line"
}

if [ -n "$SRC_DIR" ]; then
	if [ ! -d "$SRC_DIR" ]; then
		echo "Error: --src directory not found: $SRC_DIR" >&2
		exit 1
	fi
	SRC_DIR="$(CDPATH= cd -- "$SRC_DIR" && pwd)"
	load_manifest "$SRC_DIR/.ttypt-docs"
fi

# Respect publish=0 opt-out unless --force was given
if [ "$DOC_PUBLISH" = "0" ] && [ "$FORCE_PUBLISH" -eq 0 ]; then
	skip_name="${CLI_ID:-${DOC_ID:-$(basename "${SRC_DIR:-unknown}")}}"
	echo "Skipping software docs for '$skip_name' (publish=0 in .ttypt-docs)"
	exit 0
fi

# Resolve 3-tier precedence: CLI > .ttypt-docs > auto-detect
ID="${CLI_ID:-$DOC_ID}"
if [ -z "$ID" ] && [ -n "$SRC_DIR" ]; then
	ID="$(basename "$SRC_DIR")"
fi

TITLE="${CLI_TITLE:-${DOC_TITLE:-$ID}}"

if [ -z "$ID" ] || [ -z "$TITLE" ]; then
	echo "Error: --id (or --src) and --title are required." >&2
	usage >&2
	exit 1
fi

case "$ID" in
	*[!A-Za-z0-9._-]*|.*|*..*)
		echo "Error: invalid --id '$ID'" >&2
		exit 1
		;;
esac

README_PATH=""
if [ -n "$CLI_README" ]; then
	README_PATH="$CLI_README"
elif [ -n "$DOC_README" ]; then
	README_PATH="$(resolve_rel "$SRC_DIR" "$DOC_README")"
elif [ -n "$SRC_DIR" ] && [ -f "$SRC_DIR/README.md" ]; then
	README_PATH="$SRC_DIR/README.md"
fi

EXPLICIT_DOCS_DIR=0
DOCS_DIR=""
if [ -n "$CLI_DOCS_DIR" ]; then
	DOCS_DIR="$CLI_DOCS_DIR"
	EXPLICIT_DOCS_DIR=1
elif [ -n "$DOC_DOCS_DIR" ]; then
	DOCS_DIR="$(resolve_rel "$SRC_DIR" "$DOC_DOCS_DIR")"
	EXPLICIT_DOCS_DIR=1
elif [ -n "$SRC_DIR" ] && [ -d "$SRC_DIR/docs" ]; then
	DOCS_DIR="$SRC_DIR/docs"
fi

MAN_DIR=""
if [ -n "$CLI_MAN_DIR" ]; then
	MAN_DIR="$CLI_MAN_DIR"
elif [ -n "$DOC_MAN_DIR" ]; then
	MAN_DIR="$(resolve_rel "$SRC_DIR" "$DOC_MAN_DIR")"
elif [ -n "$SRC_DIR" ] && [ -d "$SRC_DIR/man" ]; then
	MAN_DIR="$SRC_DIR/man"
fi

LICENSE="${CLI_LICENSE:-$DOC_LICENSE}"
if [ -z "$LICENSE" ]; then
	LICENSE="$(detect_license "$SRC_DIR")"
fi

VERSION="${CLI_VERSION:-$DOC_VERSION}"
if [ -z "$VERSION" ]; then
	VERSION="$(detect_version "$SRC_DIR")"
fi

CATEGORY="${CLI_CATEGORY:-${DOC_CATEGORY:-Library}}"
OWNER="${CLI_OWNER:-${DOC_OWNER:-tty-pt}}"

PRIVATE_RAW="${CLI_PRIVATE:-$DOC_PRIVATE}"
PRIVATE=""
case "$PRIVATE_RAW" in
	1|true|TRUE|yes|YES) PRIVATE="1" ;;
	0|false|FALSE|no|NO) PRIVATE="0" ;;
esac
GROUP="${CLI_GROUP:-$DOC_GROUP}"
USERS="${CLI_USERS:-$DOC_USERS}"
BARK_APP="${CLI_BARK_APP:-$DOC_BARK_APP}"

if [ "$CLI_REPO_URL_SET" -eq 1 ]; then
	REPO_URL="$CLI_REPO_URL"
elif [ "$DOC_REPO_URL_SET" -eq 1 ]; then
	REPO_URL="$DOC_REPO_URL"
elif [ "$LICENSE" = "Proprietary" ]; then
	REPO_URL=""
elif [ -n "$SRC_DIR" ]; then
	REPO_URL="$(detect_repo_url "$SRC_DIR" "$ID")"
else
	REPO_URL=""
fi
[ "$REPO_URL" = "none" ] && REPO_URL=""

SUMMARY="${CLI_SUMMARY:-$DOC_SUMMARY}"
if [ -z "$SUMMARY" ]; then
	SUMMARY="$(detect_summary "$README_PATH")"
fi

RUN_DOXYGEN=0
if [ -n "$CLI_DOXYGEN" ]; then
	RUN_DOXYGEN="$CLI_DOXYGEN"
elif [ -n "$DOC_DOXYGEN" ]; then
	RUN_DOXYGEN="$DOC_DOXYGEN"
elif [ -n "$SRC_DIR" ] && { [ -f "$SRC_DIR/Doxyfile" ] || [ -d "$SRC_DIR/include/ttypt" ] || [ -d "$SRC_DIR/include" ]; }; then
	RUN_DOXYGEN=1
fi

# Determine destination mode: local vs remote
MODE="local"
if [ -n "$DEST" ]; then
	case "$DEST" in
		*:*)
			MODE="remote"
			host_part="${DEST%%:*}"
			REMOTE_ROOT="${DEST#*:}"
			case "$host_part" in
				*@*)
					REMOTE_USER="${host_part%@*}"
					REMOTE_HOST="${host_part#*@}"
					;;
				*)
					REMOTE_HOST="$host_part"
					;;
			esac
			;;
		*)
			MODE="local"
			;;
	esac
elif [ -n "$REMOTE_HOST" ] && [ -n "$REMOTE_USER" ]; then
	MODE="remote"
else
	DEST="$REPO_ROOT/var/software"
	MODE="local"
fi

# Prepare staging workspace & remote lock cleanup trap
STAGE="$(mktemp -d /tmp/publish-software-XXXXXX)"
LOCK_ACQUIRED=0
LOCK_TOKEN="${GITHUB_RUN_ID:-local}-${GITHUB_RUN_ATTEMPT:-0}-$$"
SSH_CFG="$STAGE/ssh_config"

SSH_RETRY=""
if [ -f "$SCRIPT_DIR/ssh-retry.sh" ]; then
	SSH_RETRY="$SCRIPT_DIR/ssh-retry.sh"
fi

run_ssh() {
	if [ -n "$SSH_RETRY" ]; then
		sh "$SSH_RETRY" "$@"
	else
		if [ "${1:-}" = "--stdin" ]; then
			shift
		fi
		"$@"
	fi
}

cleanup() {
	rc=$?
	if [ "$LOCK_ACQUIRED" -eq 1 ] && [ -f "$SSH_CFG" ]; then
		run_ssh --stdin ssh -F "$SSH_CFG" "$REMOTE_HOST" sh -s -- "$REMOTE_ROOT" "$LOCK_TOKEN" <<'EOF_UNLOCK' || true
			set -eu
			root="$1"
			tok="$2"
			cd "$root" || exit 0
			cur="$(cat publish.lock/token 2>/dev/null || echo none)"
			if [ "$cur" = "$tok" ]; then
				rm -rf publish.lock
			fi
EOF_UNLOCK
	fi
	rm -rf "$STAGE"
	exit "$rc"
}
trap cleanup EXIT INT TERM

ITEM="$STAGE/$ID"
mkdir -p "$ITEM"

printf '%s' "$ID" > "$ITEM/id"
printf '%s' "$TITLE" > "$ITEM/title"
printf '%s' "$REPO_URL" > "$ITEM/repo_url"
printf '%s' "$SUMMARY" > "$ITEM/summary"
printf '%s' "$VERSION" > "$ITEM/version"
printf '%s' "$LICENSE" > "$ITEM/license"
printf '%s' "$CATEGORY" > "$ITEM/category"
printf '%s' "$OWNER" > "$ITEM/owner"

if [ "$PRIVATE" = "1" ]; then
	: > "$ITEM/private"
fi
if [ -n "$GROUP" ]; then
	printf '%s\n' "$GROUP" > "$ITEM/group"
fi
if [ -n "$BARK_APP" ]; then
	printf '%s\n' "$BARK_APP" > "$ITEM/bark_app"
fi
if [ -n "$USERS" ]; then
	printf '%s\n' "$USERS" | tr ',' '\n' | sed 's/^[[:space:]]*//; s/[[:space:]]*$//' | grep -v '^$' > "$ITEM/users" || true
	[ -s "$ITEM/users" ] || rm -f "$ITEM/users"
fi

if [ -n "$README_PATH" ] && [ -f "$README_PATH" ]; then
	cp "$README_PATH" "$ITEM/README.md"
else
	printf '# %s\n\n%s\n' "$TITLE" "$SUMMARY" > "$ITEM/README.md"
fi

is_user_facing_md() {
	rel_path="$1"
	case "$rel_path" in
		tests/*|test/*|*/tests/*|*/test/*) return 1 ;;
	esac
	base_lc="$(basename "$rel_path" | tr '[:upper:]' '[:lower:]')"
	case "$base_lc" in
		roadmap*.md|*plan*.md|*todo*.md|bugs.md|bug*.md|idea.md|ideas.md|\
		*refactor*.md|agents.md|publish.md|releasing.md|testing*.md|\
		test_coverage*.md|prompt_template.md|handoff*.md|audit*.md|\
		notes*.md|scratch*.md)
			return 1
			;;
	esac
	return 0
}

copy_md_rel() {
	src_file="$1"
	rel_dst="$2"
	case "$rel_dst" in
		""|/*|*..*|*/.*|.*) return 0 ;;
	esac
	is_user_facing_md "$rel_dst" || return 0
	mkdir -p "$ITEM/docs/$(dirname "$rel_dst")"
	cp "$src_file" "$ITEM/docs/$rel_dst"
}

# Copy secondary Markdown docs and static image assets
if [ -n "$SRC_DIR" ] && [ -d "$SRC_DIR" ] && [ "$EXPLICIT_DOCS_DIR" -eq 0 ]; then
	find "$SRC_DIR" -maxdepth 3 \
		\( -name .git -o -name node_modules -o -name target -o -name submodules -o -name vendor -o -name third_party -o -name build -o -name dist \) -prune -o \
		-type f -name '*.md' -print | while IFS= read -r f; do
		rel="${f#$SRC_DIR/}"
		[ "$rel" = "README.md" ] && continue
		is_user_facing_md "$rel" || continue
		case "$rel" in
			docs/*) rel="${rel#docs/}" ;;
		esac
		copy_md_rel "$f" "$rel"
	done

	find "$SRC_DIR" -maxdepth 3 \
		\( -name .git -o -name node_modules -o -name target -o -name submodules -o -name vendor -o -name third_party -o -name build -o -name dist \) -prune -o \
		-type f \( -name '*.png' -o -name '*.svg' -o -name '*.jpg' -o -name '*.jpeg' -o -name '*.webp' -o -name '*.gif' \) -print | while IFS= read -r f; do
		rel="${f#$SRC_DIR/}"
		case "$rel" in
			""|/*|*..*|*/.*|.*) continue ;;
		esac
		mkdir -p "$ITEM/files/$(dirname "$rel")"
		cp "$f" "$ITEM/files/$rel"
	done
fi

if [ -n "$DOCS_DIR" ] && [ -d "$DOCS_DIR" ]; then
	find "$DOCS_DIR" -maxdepth 3 -type f -name '*.md' -print | while IFS= read -r f; do
		rel="${f#$DOCS_DIR/}"
		copy_md_rel "$f" "$rel"
	done
	if [ "$EXPLICIT_DOCS_DIR" -eq 1 ]; then
		find "$DOCS_DIR" -maxdepth 3 \
			-type f \( -name '*.png' -o -name '*.svg' -o -name '*.jpg' -o -name '*.jpeg' -o -name '*.webp' -o -name '*.gif' \) -print | while IFS= read -r f; do
			rel="${f#$DOCS_DIR/}"
			case "$rel" in
				""|/*|*..*|*/.*|.*) continue ;;
			esac
			mkdir -p "$ITEM/files/$(dirname "$rel")"
			cp "$f" "$ITEM/files/$rel"
		done
	fi
fi

copy_man_dir() {
	src_dir="$1"
	[ -d "$src_dir" ] || return 0
	for f in "$src_dir"/*.[0-9]*; do
		[ -f "$f" ] || continue
		base="$(basename "$f")"
		case "$base" in .*|*[!A-Za-z0-9._+-]*) continue ;; esac
		mkdir -p "$ITEM/man"
		cp "$f" "$ITEM/man/$base"
	done
}

find_doxyfile() {
	fname="$1"
	for cand in \
		"$SCRIPT_DIR/../config/$fname" \
		"$REPO_ROOT/external/libstele/mk/$fname" \
		"/usr/share/ttypt/mk/$fname" \
		"${HOME:-}/share/ttypt/mk/$fname" \
		"${HOME:-}/.local/share/ttypt/mk/$fname"; do
		if [ -f "$cand" ]; then
			printf '%s' "$cand"
			return 0
		fi
	done
	return 0
}

# Generate Doxygen man pages into a temporary directory (never mutates SRC_DIR)
if [ "$RUN_DOXYGEN" = "1" ] && [ -n "$SRC_DIR" ] && command -v doxygen >/dev/null 2>&1; then
	MK_DOXYFILE="$(find_doxyfile Doxyfile)"
	MK_DOXYFILE_BIN="$(find_doxyfile Doxyfile-bin)"
	DOXY_OUT="$STAGE/doxy-man"
	mkdir -p "$DOXY_OUT"
	if [ -f "$SRC_DIR/Doxyfile" ]; then
		(cd "$SRC_DIR" && {
			if [ -n "$MK_DOXYFILE" ]; then
				cat "$MK_DOXYFILE"
				echo
				grep -vE '^[[:space:]]*@INCLUDE[[:space:]]*=.*mk/Doxyfile' Doxyfile
			else
				cat Doxyfile
			fi
			printf '\nMAN_OUTPUT = %s\nMAN_SUBDIR = .\nQUIET = YES\nWARNINGS = NO\nWARN_IF_UNDOCUMENTED = NO\n' "$DOXY_OUT"
		} | doxygen - >/dev/null 2>&1 || true)
	elif [ -d "$SRC_DIR/include/ttypt" ] && [ -n "$MK_DOXYFILE" ]; then
		(cd "$SRC_DIR" && {
			cat "$MK_DOXYFILE"
			printf '\nPROJECT_NAME = "%s"\nMAN_OUTPUT = %s\nMAN_SUBDIR = .\nQUIET = YES\nWARNINGS = NO\nWARN_IF_UNDOCUMENTED = NO\n' "$TITLE" "$DOXY_OUT"
		} | doxygen - >/dev/null 2>&1 || true)
	elif [ -d "$SRC_DIR/include" ] && [ -n "$MK_DOXYFILE" ]; then
		(cd "$SRC_DIR" && {
			cat "$MK_DOXYFILE"
			printf '\nPROJECT_NAME = "%s"\nINPUT = include/\nRECURSIVE = YES\nMAN_OUTPUT = %s\nMAN_SUBDIR = .\nQUIET = YES\nWARNINGS = NO\nWARN_IF_UNDOCUMENTED = NO\n' "$TITLE" "$DOXY_OUT"
		} | doxygen - >/dev/null 2>&1 || true)
	fi
	copy_man_dir "$DOXY_OUT"

	# Also generate man(1) CLI pages for declared INSTALL_BIN executables
	if [ -f "$SRC_DIR/Makefile" ] && [ -d "$SRC_DIR/src" ] && [ -n "$MK_DOXYFILE_BIN" ]; then
		install_bins="$(awk -F':?=' '/^INSTALL_BIN[[:space:]]*[:?]?=/{print $2}' "$SRC_DIR/Makefile" | tr '\t' ' ' | sed 's/\${[^}]*}//g; s/\$([^)]*)//g')"
		if [ -n "$(printf '%s' "$install_bins" | tr -d '[:space:]')" ]; then
			DOXY_BIN_OUT="$STAGE/doxy-bin"
			mkdir -p "$DOXY_BIN_OUT"
			(cd "$SRC_DIR" && {
				if [ -n "$MK_DOXYFILE" ] && [ -f "$SRC_DIR/Doxyfile" ]; then
					cat "$MK_DOXYFILE"
					echo
					grep -vE '^[[:space:]]*@INCLUDE[[:space:]]*=.*mk/Doxyfile' Doxyfile
					echo
					grep -vE '^[[:space:]]*@INCLUDE[[:space:]]*=[[:space:]]*Doxyfile' "$MK_DOXYFILE_BIN"
				else
					cat "$MK_DOXYFILE_BIN"
				fi
				printf '\nMAN_OUTPUT = %s\nMAN_SUBDIR = .\nQUIET = YES\nWARNINGS = NO\nWARN_IF_UNDOCUMENTED = NO\n' "$DOXY_BIN_OUT"
			} | doxygen - >/dev/null 2>&1 || true)
			for bin in $install_bins; do
				if [ -f "$DOXY_BIN_OUT/$bin.1" ]; then
					mkdir -p "$ITEM/man"
					cp "$DOXY_BIN_OUT/$bin.1" "$ITEM/man/$bin.1"
				fi
			done
		fi
	fi
fi

# Copy hand-written / pre-existing man(7) files (*.1, *.3, *.5, *.7, *.8, *.10, etc.)
if [ -n "$MAN_DIR" ] && [ -d "$MAN_DIR" ]; then
	copy_man_dir "$MAN_DIR"
fi

if [ "$MODE" = "remote" ]; then
	if [ -z "$REMOTE_HOST" ] || [ -z "$REMOTE_USER" ]; then
		echo "Error: remote publish requires host and user (--dest user@host:path or --host/--user)." >&2
		exit 1
	fi

	umask 077
	if [ -n "${SSH_KEY:-}" ]; then
		printf '%s\n' "$SSH_KEY" > "$STAGE/id_ed25519"
		chmod 600 "$STAGE/id_ed25519"
		cat > "$SSH_CFG" <<EOF
Host $REMOTE_HOST
  HostName $REMOTE_HOST
  User $REMOTE_USER
  IdentityFile $STAGE/id_ed25519
  IdentitiesOnly yes
  UserKnownHostsFile /dev/null
  StrictHostKeyChecking no
  LogLevel ERROR
  BatchMode yes
  ConnectTimeout 15
  ConnectionAttempts 3
  ServerAliveInterval 15
  ServerAliveCountMax 4
EOF
	else
		cat > "$SSH_CFG" <<EOF
Host $REMOTE_HOST
  HostName $REMOTE_HOST
  User $REMOTE_USER
  UserKnownHostsFile /dev/null
  StrictHostKeyChecking no
  LogLevel ERROR
  BatchMode yes
  ConnectTimeout 15
  ConnectionAttempts 3
  ServerAliveInterval 15
  ServerAliveCountMax 4
EOF
	fi
	chmod 600 "$SSH_CFG"
	umask 022

	# Check if remote var/software root is provisioned and writable by CI user
	if ! run_ssh --stdin ssh -F "$SSH_CFG" "$REMOTE_HOST" sh -s -- "$REMOTE_ROOT" <<'EOF_PROBE'
		root="$1"
		mkdir -p "$root" 2>/dev/null && [ -w "$root" ]
EOF_PROBE
	then
		if [ "${SOFTWARE_DOCS_REQUIRED:-0}" = "1" ]; then
			echo "Error: remote software docs root $REMOTE_ROOT is not writable on $REMOTE_HOST" >&2
			exit 1
		fi
		echo "::warning::Remote software docs root $REMOTE_ROOT is not writable on $REMOTE_HOST; skipping remote docs publish (provision directory or set SOFTWARE_DOCS_REQUIRED=1)." >&2
		exit 0
	fi

	# Acquire atomic publish.lock on remote var/software root
	run_ssh --stdin ssh -F "$SSH_CFG" "$REMOTE_HOST" sh -s -- "$REMOTE_ROOT" "$LOCK_TOKEN" <<'EOF_LOCK'
		set -eu
		root="$1"
		tok="$2"
		mkdir -p "$root"
		cd "$root"
		if [ "$(cat publish.lock/token 2>/dev/null || echo none)" = "$tok" ]; then
			exit 0
		fi
		tries=0
		while ! mkdir publish.lock 2>/dev/null; do
			tries=$((tries + 1))
			if [ "$tries" -gt 300 ]; then
				echo "Error: timed out waiting for $root/publish.lock" >&2
				exit 1
			fi
			if [ -d publish.lock ] && [ -n "$(find publish.lock -mmin +30 2>/dev/null)" ]; then
				rm -rf publish.lock
				continue
			fi
			sleep 2
		done
		printf '%s\n' "$$" > publish.lock/pid
		printf '%s\n' "$tok" > publish.lock/token
EOF_LOCK
	LOCK_ACQUIRED=1

	# Stream tarball to remote staging dir and atomically swap, preserving comments.txt & ACLs
	TARBALL="$STAGE/$ID.tar"
	tar -cf "$TARBALL" -C "$STAGE" "$ID"
	run_ssh scp -F "$SSH_CFG" "$TARBALL" "${REMOTE_HOST}:${REMOTE_ROOT}/.upload-${ID}-${LOCK_TOKEN}.tar"

	run_ssh --stdin ssh -F "$SSH_CFG" "$REMOTE_HOST" sh -s -- "$REMOTE_ROOT" "$ID" "$LOCK_TOKEN" "$OVERWRITE_ACL" "${PRIVATE:-unset}" <<'EOF_SWAP'
		set -eu
		root="$1"
		id="$2"
		tok="$3"
		overwrite_acl="$4"
		priv_mode="$5"
		tarfile="$root/.upload-${id}-${tok}.tar"
		stage="$root/.stage-${id}-${tok}"
		old="$root/.old-${id}-${tok}"
		rm -rf "$stage" "$old"
		mkdir -p "$stage"
		tar -xf "$tarfile" -C "$stage"
		rm -f "$tarfile"
		if [ -f "$root/$id/comments.txt" ]; then
			cp -p "$root/$id/comments.txt" "$stage/$id/comments.txt"
		else
			: > "$stage/$id/comments.txt"
		fi
		if [ "$overwrite_acl" -eq 0 ] && [ -d "$root/$id" ]; then
			if [ -f "$root/$id/users" ]; then
				cp -p "$root/$id/users" "$stage/$id/users"
			fi
			if [ "$priv_mode" != "0" ] && [ ! -f "$stage/$id/private" ] && [ -f "$root/$id/private" ]; then
				cp -p "$root/$id/private" "$stage/$id/private"
			fi
			for acl_f in group bark_app; do
				if [ ! -f "$stage/$id/$acl_f" ] && [ -f "$root/$id/$acl_f" ]; then
					cp -p "$root/$id/$acl_f" "$stage/$id/$acl_f"
				fi
			done
		fi
		if [ -f "$stage/$id/private" ]; then
			chmod -R u+rwX,g=rX,o= "$stage/$id"
		else
			chmod -R a+rX "$stage/$id"
		fi
		if [ -d "$root/$id" ]; then
			mv "$root/$id" "$old"
		fi
		mv "$stage/$id" "$root/$id"
		rm -rf "$old" "$stage"
EOF_SWAP

	echo "Published software docs for '$ID' -> ${REMOTE_USER}@${REMOTE_HOST}:${REMOTE_ROOT}/${ID}"

	if [ "$NO_RELOAD" -eq 0 ]; then
		if [ -z "$RELOAD_URL" ]; then
			RELOAD_URL="https://${REMOTE_HOST}/software/${ID}/reload"
		fi
		if [ -n "$RELOAD_TOKEN" ]; then
			curl -fsS --retry 3 --retry-delay 2 --max-time 15 \
				-X POST \
				-H "Authorization: Bearer $RELOAD_TOKEN" \
				"$RELOAD_URL" >/dev/null
			echo "Reloaded live index for '$ID' via $RELOAD_URL"
		else
			echo "Warning: SOFTWARE_RELOAD_TOKEN not set; skipping live reload for '$ID'" >&2
		fi
	fi
else
	mkdir -p "$DEST"
	if [ -f "$DEST/$ID/comments.txt" ]; then
		cp -p "$DEST/$ID/comments.txt" "$ITEM/comments.txt"
	else
		: > "$ITEM/comments.txt"
	fi
	if [ "$OVERWRITE_ACL" -eq 0 ] && [ -d "$DEST/$ID" ]; then
		if [ -f "$DEST/$ID/users" ]; then
			cp -p "$DEST/$ID/users" "$ITEM/users"
		fi
		if [ "$PRIVATE" != "0" ] && [ ! -f "$ITEM/private" ] && [ -f "$DEST/$ID/private" ]; then
			cp -p "$DEST/$ID/private" "$ITEM/private"
		fi
		for acl_f in group bark_app; do
			if [ ! -f "$ITEM/$acl_f" ] && [ -f "$DEST/$ID/$acl_f" ]; then
				cp -p "$DEST/$ID/$acl_f" "$ITEM/$acl_f"
			fi
		done
	fi
	LOCAL_STAGE="$DEST/.stage-${ID}-$$"
	LOCAL_OLD="$DEST/.old-${ID}-$$"
	rm -rf "$LOCAL_STAGE" "$LOCAL_OLD"
	cp -R "$ITEM" "$LOCAL_STAGE"
	if [ -f "$LOCAL_STAGE/private" ]; then
		chmod -R u+rwX,g=rX,o= "$LOCAL_STAGE"
	else
		chmod -R a+rX "$LOCAL_STAGE"
	fi
	if [ -d "$DEST/$ID" ]; then
		mv "$DEST/$ID" "$LOCAL_OLD"
	fi
	mv "$LOCAL_STAGE" "$DEST/$ID"
	rm -rf "$LOCAL_OLD"

	echo "Published software docs for '$ID' -> $DEST/$ID"

	if [ "$NO_RELOAD" -eq 0 ] && [ -n "$RELOAD_URL" ] && [ -n "$RELOAD_TOKEN" ]; then
		curl -fsS --retry 3 --retry-delay 2 --max-time 15 \
			-X POST \
			-H "Authorization: Bearer $RELOAD_TOKEN" \
			"$RELOAD_URL" >/dev/null
		echo "Reloaded live index for '$ID' via $RELOAD_URL"
	fi
fi
