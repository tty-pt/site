#!/bin/sh
# Publish all real tty-pt libraries & Axil modules from this workspace into var/software/.
# Every entry maps 1:1 to a real repository — zero combined or made-up showcase entries.
# Metadata is read from each repo's .ttypt-docs when present, with fallback categories
# for sub-repos that have not yet committed a .ttypt-docs manifest.
set -eu

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SOFTWARE_DIR="${SOFTWARE_DIR:-$REPO_ROOT/var/software}"
PUBLISH="$REPO_ROOT/scripts/publish-software-docs.sh"

count=0

publish_repo() {
	id="$1"
	src="$2"
	fallback_category="$3"
	fallback_doxy="$4"

	[ -d "$src" ] || return 0

	if [ -f "$src/.ttypt-docs" ]; then
		sh "$PUBLISH" \
			--src "$src" \
			--dest "$SOFTWARE_DIR" \
			--no-reload >/dev/null
	else
		set -- \
			--id "$id" \
			--title "$id" \
			--category "$fallback_category" \
			--src "$src" \
			--dest "$SOFTWARE_DIR" \
			--no-reload
		if [ "$fallback_doxy" -eq 1 ]; then
			set -- "$@" --run-doxygen
		else
			set -- "$@" --no-doxygen
		fi
		sh "$PUBLISH" "$@" >/dev/null
	fi
	count=$((count + 1))
}

# Start clean so no stale or made-up entries remain
rm -rf "$SOFTWARE_DIR"
mkdir -p "$SOFTWARE_DIR"

# ── Pure-C Libraries (external/lib*) ───────────────────────────────
publish_repo "libareole"      "$REPO_ROOT/external/libareole"      "Spatial LOD"      1
publish_repo "libbud"         "$REPO_ROOT/external/libbud"         "UI Framework"     1
publish_repo "libchaff"       "$REPO_ROOT/external/libchaff"       "Procedural Noise" 1
publish_repo "libcorm"        "$REPO_ROOT/external/libcorm"        "Storage Engine"   1
publish_repo "libcorolla"     "$REPO_ROOT/external/libcorolla"     "Planetary Math"   1
publish_repo "libhyle"        "$REPO_ROOT/external/libhyle"        "Data Engine"      1
publish_repo "libhyle-bud"    "$REPO_ROOT/external/libhyle-bud"    "UI Bridge"        1
publish_repo "libhyle-react"  "$REPO_ROOT/external/libhyle-react"  "React Bindings"   0
publish_repo "libhyle-source" "$REPO_ROOT/external/libhyle-source" "Persistence"      1
publish_repo "libislet"       "$REPO_ROOT/external/libislet"       "Spatial Index"    1
publish_repo "libjoint"       "$REPO_ROOT/external/libjoint"       "Temporal Engine"  1
publish_repo "liblamina"      "$REPO_ROOT/external/liblamina"      "Graphics & UI"    1
publish_repo "liblemma"       "$REPO_ROOT/external/liblemma"       "Lexical Search"   1
publish_repo "libpitch"       "$REPO_ROOT/external/libpitch"       "Music Theory"     1
publish_repo "libsepal"       "$REPO_ROOT/external/libsepal"       "Vector Search"    1
publish_repo "libstele"       "$REPO_ROOT/external/libstele"       "System Substrate" 1
publish_repo "libxylem"       "$REPO_ROOT/external/libxylem"       "Module System"    1

# ── Axil Server & Modules (external/axil*) ─────────────────────────
publish_repo "axil"        "$REPO_ROOT/external/axil"        "Web Server"     1
publish_repo "axil-auth"   "$REPO_ROOT/external/axil-auth"   "Authentication" 1
publish_repo "axil-hyle"   "$REPO_ROOT/external/axil-hyle"   "HTTP Connector" 1
publish_repo "axil-nd"     "$REPO_ROOT/external/axil-nd"     "Virtual World"  0
publish_repo "axil-tty"    "$REPO_ROOT/external/axil-tty"    "Web Terminal"   1

# ── NeverDark Game Modules (external/nd-*) ─────────────────────────
for nd_dir in "$REPO_ROOT"/external/nd-*; do
	[ -d "$nd_dir" ] || continue
	nd_id="$(basename "$nd_dir")"
	publish_repo "$nd_id" "$nd_dir" "NeverDark Module" 1
done

# ── Agent Extensions ───────────────────────────────────────────────
publish_repo "pi-mm"       "$REPO_ROOT/.pi/extensions/pi-mm"  "Agent Extension" 0

# ── Optional Private Extensions (generic hook, zero private names) ─
if [ "${PUBLIC_ONLY:-0}" != "1" ] && [ -f "$REPO_ROOT/.business/scripts/seed-software.sh" ]; then
	SOFTWARE_DIR="$SOFTWARE_DIR" PUBLISH="$PUBLISH" sh "$REPO_ROOT/.business/scripts/seed-software.sh"
fi

total="$(find "$SOFTWARE_DIR" -mindepth 1 -maxdepth 1 -type d | wc -l | tr -d ' ')"
echo "Published $total real software entries into $SOFTWARE_DIR"
