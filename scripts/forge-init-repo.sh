#!/bin/sh
# scripts/forge-init-repo.sh — Provision or import a bare Git repo for tty.pt forge.
#
# Usage:
#   scripts/forge-init-repo.sh --org ORG --repo REPO --owner USER [options]
#
# Options:
#   --git-root DIR        Root directory for bare repos (default: var/git)
#   --org ORG             Organization / namespace (e.g. tty-pt)
#   --repo REPO           Repository name without .git (e.g. libstele)
#   --owner USER          Owner username (must match auth user)
#   --private 0|1         1 = private (0700), 0 = public (0755). Default: 1 (fail-closed)
#   --software-id ID      Optional var/software/<id> target for public doc auto-sync
#   --collaborators LIST  Comma-separated users with push/pull access
#   --readers LIST        Comma-separated users with read-only access (for private repos)
#   --mirror-url URL      Optional one-way mirror push URL (public repos only)
#   --default-branch BR   Default branch name (default: main)
#   --max-pack-bytes N    receive.maxInputSize in bytes (default: 67108864 = 64 MiB)
#   --import SRC_URL      Optional local path or remote URL to --mirror clone from
#   --group GRP           Optional shared Unix group (sets core.sharedRepository=group & setgid)
#   --hook PATH           Override post-receive hook source path
set -eu

SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"
REPO_ROOT="$(CDPATH= cd -- "$SCRIPT_DIR/.." && pwd)"

GIT_ROOT="${TTYPT_GIT_ROOT:-$REPO_ROOT/var/git}"
ORG=""
REPO=""
OWNER=""
PRIVATE="1"
SOFTWARE_ID=""
COLLABORATORS=""
READERS=""
MIRROR_URL=""
DEFAULT_BRANCH="main"
MAX_PACK_BYTES="67108864"
IMPORT_SRC=""
SHARED_GROUP=""
HOOK_SRC="$REPO_ROOT/mods/forge/hooks/post-receive"

usage() {
	sed -n '2,20p' "$0" >&2
	exit 2
}

valid_ident() {
	case "$1" in
		""|.*|*[!A-Za-z0-9._-]*) return 1 ;;
		*) return 0 ;;
	esac
}

while [ $# -gt 0 ]; do
	case "$1" in
		--git-root)       GIT_ROOT="$2"; shift 2 ;;
		--org)            ORG="$2"; shift 2 ;;
		--repo)           REPO="$2"; shift 2 ;;
		--owner)          OWNER="$2"; shift 2 ;;
		--private)        PRIVATE="$2"; shift 2 ;;
		--software-id)    SOFTWARE_ID="$2"; shift 2 ;;
		--collaborators)  COLLABORATORS="$2"; shift 2 ;;
		--readers)        READERS="$2"; shift 2 ;;
		--mirror-url)     MIRROR_URL="$2"; shift 2 ;;
		--default-branch) DEFAULT_BRANCH="$2"; shift 2 ;;
		--max-pack-bytes) MAX_PACK_BYTES="$2"; shift 2 ;;
		--import)         IMPORT_SRC="$2"; shift 2 ;;
		--group)          SHARED_GROUP="$2"; shift 2 ;;
		--hook)           HOOK_SRC="$2"; shift 2 ;;
		-h|--help)        usage ;;
		*) echo "forge-init-repo: unknown option: $1" >&2; usage ;;
	esac
done

valid_ident "$ORG"   || { echo "forge-init-repo: invalid --org '$ORG'" >&2; exit 2; }
valid_ident "$REPO"  || { echo "forge-init-repo: invalid --repo '$REPO'" >&2; exit 2; }
valid_ident "$OWNER" || { echo "forge-init-repo: invalid --owner '$OWNER'" >&2; exit 2; }
case "$PRIVATE" in
	0|1) ;;
	*) echo "forge-init-repo: --private must be 0 or 1" >&2; exit 2 ;;
esac
if [ "$PRIVATE" = "1" ] && [ -n "$MIRROR_URL" ]; then
	echo "forge-init-repo: refusing --mirror-url on a private repository" >&2
	exit 2
fi
if [ -n "$SOFTWARE_ID" ] && ! valid_ident "$SOFTWARE_ID"; then
	echo "forge-init-repo: invalid --software-id '$SOFTWARE_ID'" >&2
	exit 2
fi

REPO_DIR="$GIT_ROOT/$ORG/$REPO.git"
mkdir -p "$GIT_ROOT/$ORG"
chmod 0755 "$GIT_ROOT" "$GIT_ROOT/$ORG"

if [ -d "$REPO_DIR" ]; then
	echo "forge-init-repo: repository already exists at $REPO_DIR" >&2
	exit 1
fi

if [ -n "$IMPORT_SRC" ]; then
	git clone --bare "$IMPORT_SRC" "$REPO_DIR"
	detected_br="$(git --git-dir="$REPO_DIR" symbolic-ref --short HEAD 2>/dev/null || true)"
	if [ -n "$detected_br" ]; then
		DEFAULT_BRANCH="$detected_br"
	fi
else
	git init --bare --initial-branch="$DEFAULT_BRANCH" "$REPO_DIR" >/dev/null 2>&1 || \
		git init --bare "$REPO_DIR" >/dev/null
	git --git-dir="$REPO_DIR" symbolic-ref HEAD "refs/heads/$DEFAULT_BRANCH"
fi

# Configure Smart HTTP receive-pack (auth/ACL is enforced by forge-git-worker)
# and cap inbound pack size.
git --git-dir="$REPO_DIR" config http.receivepack true
git --git-dir="$REPO_DIR" config receive.maxInputSize "$MAX_PACK_BYTES"
git --git-dir="$REPO_DIR" config transfer.fsckObjects true

# Write fail-closed ACL metadata file
{
	printf 'owner=%s\n' "$OWNER"
	printf 'private=%s\n' "$PRIVATE"
	printf 'default_branch=%s\n' "$DEFAULT_BRANCH"
	[ -n "$SOFTWARE_ID" ]   && printf 'software_id=%s\n' "$SOFTWARE_ID"
	[ -n "$COLLABORATORS" ] && printf 'collaborators=%s\n' "$COLLABORATORS"
	[ -n "$READERS" ]       && printf 'readers=%s\n' "$READERS"
	[ -n "$MIRROR_URL" ]    && printf 'mirror_url=%s\n' "$MIRROR_URL"
} > "$REPO_DIR/ttypt-meta"

# Install post-receive hook
if [ -f "$HOOK_SRC" ]; then
	mkdir -p "$REPO_DIR/hooks"
	cp "$HOOK_SRC" "$REPO_DIR/hooks/post-receive"
	chmod 0755 "$REPO_DIR/hooks/post-receive"
fi

# Enforce visibility permissions on bare repo directory
if [ -n "$SHARED_GROUP" ]; then
	git --git-dir="$REPO_DIR" config core.sharedRepository group
	chgrp -R "$SHARED_GROUP" "$REPO_DIR"
	find "$REPO_DIR" -type d -exec chmod g+ws {} +
	find "$REPO_DIR" -type f -exec chmod g+w {} +
	if [ "$PRIVATE" = "1" ]; then
		chmod 2770 "$REPO_DIR"
		chmod 0640 "$REPO_DIR/ttypt-meta"
	else
		chmod 2775 "$REPO_DIR"
		chmod 0644 "$REPO_DIR/ttypt-meta"
	fi
else
	if [ "$PRIVATE" = "1" ]; then
		chmod 0700 "$REPO_DIR"
		chmod 0600 "$REPO_DIR/ttypt-meta"
	else
		chmod 0755 "$REPO_DIR"
		chmod 0644 "$REPO_DIR/ttypt-meta"
	fi
fi

echo "Initialized bare repository: $REPO_DIR (owner=$OWNER private=$PRIVATE)"
