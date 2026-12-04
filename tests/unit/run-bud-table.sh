#!/bin/sh
set -e

DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT="$DIR/../.."

${CC:-clang} -Wall -Wextra -Werror -I"$ROOT/external/libbud/include" -I"$ROOT/external/libhyle-bud/include" \
    -I"$ROOT/external/libhyle/include" -I"$ROOT/external/libhyle-source/include" \
    -I"$ROOT/external/libstele/include" \
    "$DIR/bud_table_test.c" \
    "$ROOT/external/libstele/src/stele_json.c" \
    "$ROOT/external/libbud/src/libbud.c" \
    "$ROOT/external/libbud/src/bud_tpl.c" \
    "$ROOT/external/libbud/src/bud_render.c" \
    "$ROOT/external/libbud/src/bud_runtime.c" \
    "$ROOT/external/libbud/src/bud_json.c" \
    "$ROOT/external/libhyle-bud/src/libhyle-bud.c" \
    "$ROOT/external/libhyle-bud/src/table.c" \
    -o "$DIR/bud_table_test"

"$DIR/bud_table_test"
rm -f "$DIR/bud_table_test"
