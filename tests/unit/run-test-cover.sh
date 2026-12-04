#!/bin/sh
set -eu
. "$(dirname "$0")/common.sh"

unit_tmpdir
BIN="$UNIT_TMPDIR/test_cover"
"$UNIT_GCC" -Wall -Wextra -Werror -O2 \
	-I"$REPO_ROOT/external/nd-world/include" \
	-I"$REPO_ROOT/external/nd-plant/include" \
	-I"$REPO_ROOT/external/nd-stone/include" \
	-I"$REPO_ROOT/external/nd-seven/include" \
	-I"$REPO_ROOT/external/libchaff/include" \
	-I"$REPO_ROOT/external/libcorolla/include" \
	"$REPO_ROOT/tests/unit/test_cover.c" \
	-lxxhash -lm -o "$BIN"
"$BIN"

if command -v clang-18 >/dev/null 2>&1 && command -v node >/dev/null 2>&1; then
	WASM="$UNIT_TMPDIR/test_cover.wasm"
	clang-18 --target=wasm32-wasi -O3 -DXXH_NO_XXH3 \
		-Wall -Wextra -Werror \
		-I"$REPO_ROOT/external/nd-world/include" \
		-I"$REPO_ROOT/external/nd-plant/include" \
		-I"$REPO_ROOT/external/nd-stone/include" \
		-I"$REPO_ROOT/external/nd-seven/include" \
		-I"$REPO_ROOT/external/libchaff/include" \
		-I"$REPO_ROOT/external/libcorolla/include" \
		"$REPO_ROOT/tests/unit/test_cover.c" \
		-lm -o "$WASM"
	node --no-warnings -e '
		const fs = require("fs");
		const { WASI } = require("node:wasi");
		const wasi = new WASI({ version: "preview1" });
		WebAssembly.instantiate(fs.readFileSync(process.argv[1]), wasi.getImportObject())
			.then(({ instance }) => wasi.start(instance));
	' "$WASM"
fi

if command -v glslangValidator >/dev/null 2>&1; then
	GLSL_CHECK="$UNIT_TMPDIR/emit_cover_glsl"
	cat >"$UNIT_TMPDIR/emit_cover_glsl.c" <<'EOF'
#include <stdio.h>
#include <nd/cover.h>
int main(void) {
	printf("#version 300 es\nprecision highp float;\n"
	       "%s"
	       "out vec4 oCol;\n"
	       "void main() {\n"
	       "    vec4 geo;\n"
	       "    vec4 cov = nd_eval_cover(400.0, 0.12, -0.2, 40.0, 0.65, 94500.0, 0.7, 0.5, 0.0, geo);\n"
	       "    oCol = cov + geo * 0.01;\n"
	       "}\n", ND_COVER_GLSL_FN);
	return 0;
}
EOF
	"$UNIT_GCC" -Wall -Wextra -Werror \
		-I"$REPO_ROOT/external/nd-world/include" \
		-I"$REPO_ROOT/external/libchaff/include" \
		-I"$REPO_ROOT/external/libcorolla/include" \
		"$UNIT_TMPDIR/emit_cover_glsl.c" -lxxhash -lm -o "$GLSL_CHECK"
	"$GLSL_CHECK" >"$UNIT_TMPDIR/cover.frag"
	glslangValidator -S frag "$UNIT_TMPDIR/cover.frag"
	echo "PASS: ND_COVER_GLSL_FN validated cleanly by glslangValidator"
fi
