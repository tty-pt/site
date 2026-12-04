#!/bin/sh
# Permanent architectural guard for mods/nd/seven/ (Phase 5F).
# Enforces Layer 1 -> Layer 3 separation, async shader compilation, dead-code
# prevention, typed 3D mesh submission, and the 1,600-line god-file ceiling.
set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
SEVEN="$ROOT/mods/nd/seven"
FAIL=0

fail() {
	printf 'FAIL [check-seven-architecture]: %s\n' "$1" >&2
	FAIL=1
}

# 1. Layer 1 -> Layer 3 boundary: GPU renderer units must not call world/ecology/room generators.
BAD_WORLD=$(grep -rnE '\b(nd_field_sample|nd_cover_eval|ndw_tile_objects)\s*\(' "$SEVEN"/nd_seven_gl*.c 2>/dev/null || true)
if [ -n "$BAD_WORLD" ]; then
	printf '%s\n' "$BAD_WORLD" >&2
	fail "GPU renderer unit (nd_seven_gl*.c) calls world/ecology/room generator directly"
fi

# 2. Async shader compilation invariant: no synchronous GL_LINK_STATUS outside KHR_parallel_shader_compile flow.
if ! grep -q 'GL_COMPLETION_STATUS_KHR' "$SEVEN/nd_seven_gl_pipes.c"; then
	fail "nd_seven_gl_pipes.c missing GL_COMPLETION_STATUS_KHR async link gate"
fi
if ! grep -q 'GL_COMPLETION_STATUS_KHR' "$SEVEN/nd_seven_gl_occ.c"; then
	fail "nd_seven_gl_occ.c missing GL_COMPLETION_STATUS_KHR async link gate"
fi
# Ensure every GL_LINK_STATUS call in mods/nd/seven/*.c is inside an async-finalizer function
# (gl_link_*, gl_init_mesh3d*, nd_seven_gl_link_*) or immediately preceded by GL_COMPLETION_STATUS_KHR.
BAD_LINK=$(python3 - "$SEVEN" <<'PY'
import glob, os, re, sys

seven = sys.argv[1]
bad = []
for path in sorted(glob.glob(os.path.join(seven, "*.c"))):
    with open(path) as f:
        lines = f.readlines()
    cur_fn = "<top>"
    for idx, line in enumerate(lines, 1):
        m = re.match(r"^(?:static\s+)?(?:inline\s+)?[A-Za-z0-9_ *]+\b([A-Za-z_][A-Za-z0-9_]*)\s*\(", line)
        if m and not line[0].isspace() and not line.strip().endswith(";"):
            cur_fn = m.group(1)
        if "GL_LINK_STATUS" in line and "glGetProgramParameter" in line:
            window = "".join(lines[max(0, idx - 4):idx])
            allowed_fn = (
                cur_fn.startswith("gl_link_")
                or cur_fn.startswith("gl_init_mesh3d")
                or cur_fn.startswith("nd_seven_gl_link_")
            )
            if not allowed_fn and "GL_COMPLETION_STATUS_KHR" not in window:
                bad.append(f"{os.path.relpath(path, seven)}:{idx} in {cur_fn}: {line.strip()}")
if bad:
    print("\n".join(bad))
PY
)
if [ -n "$BAD_LINK" ]; then
	printf '%s\n' "$BAD_LINK" >&2
	fail "synchronous glGetProgramParameter(..., GL_LINK_STATUS) without GL_COMPLETION_STATUS_KHR guard"
fi

# 3. Dead legacy files & symbols must never return.
for old_file in nd_seven_gl.c nd_seven_gl_billboard.c nd_seven_gl_math.c; do
	if [ -e "$SEVEN/$old_file" ]; then
		fail "deleted monolithic file reappeared: mods/nd/seven/$old_file"
	fi
done
BAD_LEGACY=$(grep -rnE 'plant_build_lod2\.h|far_tree_pipe|nd_seven_plant_cache_acquire|s_block_bb_cache|seven_emit_homogeneous_scenery|gl_far_tree_get_or_build_chunk|gl_grass_get_or_build_chunk' "$SEVEN" 2>/dev/null || true)
if [ -n "$BAD_LEGACY" ]; then
	printf '%s\n' "$BAD_LEGACY" >&2
	fail "reference to deleted legacy symbol/file found in mods/nd/seven/"
fi

# 4. Typed 3D mesh renderer purity: zero lam_billboard_gpu_t or pad0 in nd_seven_gl_mesh3d.c.
BAD_MESH3D=$(grep -nE 'lam_billboard_gpu_t|pad0' "$SEVEN/nd_seven_gl_mesh3d.c" 2>/dev/null || true)
if [ -n "$BAD_MESH3D" ]; then
	printf '%s\n' "$BAD_MESH3D" >&2
	fail "legacy billboard multiplexing (lam_billboard_gpu_t / pad0) found in nd_seven_gl_mesh3d.c"
fi

# 5. God-file line-count ceiling: every non-shader .c file in mods/nd/seven/ <= 1600 lines.
MAX_LINES=1600
for f in "$SEVEN"/*.c; do
	base=$(basename "$f")
	case "$base" in
		*_shaders*.c) continue ;;
	esac
	lines=$(wc -l < "$f" | tr -d ' ')
	if [ "$lines" -gt "$MAX_LINES" ]; then
		fail "mods/nd/seven/$base is $lines lines (ceiling is $MAX_LINES)"
	fi
done

if [ "$FAIL" -ne 0 ]; then
	exit 1
fi
printf 'check-seven-architecture: PASS (0 boundary violations, async link OK, 0 legacy refs, mesh3d pure, all non-shader .c <= %d L)\n' "$MAX_LINES"
