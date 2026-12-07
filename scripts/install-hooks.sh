#!/bin/sh
# scripts/install-hooks.sh — Configure core.hooksPath to <root>/.githooks across
# the root repository and all initialized submodules (public + optional .business/*).
#
# Usage:
#   sh scripts/install-hooks.sh [repo_root]

set -eu

ROOT="${1:-$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)}"
ROOT=$(CDPATH= cd -- "$ROOT" && pwd)

# Always resolve the primary checkout's .githooks so submodule shared configs
# never point to an ephemeral .worktrees/<branch> directory.
COMMON_GIT=$(git -C "$ROOT" rev-parse --git-common-dir 2>/dev/null || true)
if [ -n "$COMMON_GIT" ]; then
    case "$COMMON_GIT" in
        /*) PRIMARY_ROOT=$(CDPATH= cd -- "$COMMON_GIT/.." && pwd) ;;
        *)  PRIMARY_ROOT=$(CDPATH= cd -- "$ROOT/$COMMON_GIT/.." && pwd) ;;
    esac
else
    PRIMARY_ROOT="$ROOT"
fi
HOOKS_DIR="$PRIMARY_ROOT/.githooks"

if [ ! -f "$HOOKS_DIR/pre-commit" ]; then
    echo "install-hooks: missing $HOOKS_DIR/pre-commit" >&2
    exit 1
fi
chmod +x "$HOOKS_DIR/pre-commit"

installed=0

wire_repo() {
    repo="$1"
    [ -e "$repo/.git" ] || return 0
    git -C "$repo" config core.hooksPath "$HOOKS_DIR"
    installed=$((installed + 1))
}

wire_repo "$ROOT"

for sub in "$ROOT"/external/* "$ROOT/.pi/extensions/pi-mm" "$ROOT/.business"; do
    wire_repo "$sub"
done

if [ -d "$ROOT/.business" ]; then
    for sub in "$ROOT"/.business/*; do
        [ -d "$sub" ] || continue
        wire_repo "$sub"
    done
fi

echo "install-hooks: configured core.hooksPath=$HOOKS_DIR on $installed repo(s)"
