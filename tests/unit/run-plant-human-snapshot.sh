#!/bin/sh
set -eu

REPO_ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT_DIR="${1:-/tmp/plant_human_snap}"
mkdir -p "$OUT_DIR"

BIN="$OUT_DIR/plant_human_snapshot"

cc -O2 -Wall -Wextra -Werror -Wno-unused-parameter -DLAM_WEBGL_NATIVE \
	-I"$REPO_ROOT/external/nd-plant/include" \
	-I"$REPO_ROOT/external/nd-mob-gl/include" \
	-I"$REPO_ROOT/external/nd-mob/include" \
	-I"$REPO_ROOT/external/liblamina/include" \
	-I"$REPO_ROOT/external/libxylem/include" \
	-I"$REPO_ROOT/external/libstele/include" \
	"$REPO_ROOT/tests/unit/plant_human_snapshot.c" \
	"$REPO_ROOT/external/nd-mob-gl/src/libnd-mob-gl.c" \
	-L"$REPO_ROOT/external/liblamina/lib" \
	-L"$REPO_ROOT/external/libxylem/lib" \
	-L"$REPO_ROOT/external/libstele/lib" \
	-Wl,-rpath,"$REPO_ROOT/external/liblamina/lib" \
	-Wl,-rpath,"$REPO_ROOT/external/libxylem/lib" \
	-Wl,-rpath,"$REPO_ROOT/external/libstele/lib" \
	-llamina -lxylem -lstele -lEGL -lGL -lGLEW -lpng -lm \
	-o "$BIN"

"$BIN" "$OUT_DIR"
ls -lh "$OUT_DIR"/contact_*.png
