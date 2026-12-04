#!/bin/sh
set -eu
. "$(dirname "$0")/common.sh"

unit_run_nd_seven_test tests/unit/test_torus_planetary_renderer.c "-Wall -Wextra -Werror -O1"

"$UNIT_GCC" -Wall -Wextra -Werror -O1 \
    -I"$REPO_ROOT/external/nd-world/include" \
    -I"$REPO_ROOT/external/libchaff/include" \
    -I"$REPO_ROOT/external/libxylem/include" \
    -o "$UNIT_TMPDIR/test_planetary_continents" \
    "$REPO_ROOT/tests/unit/test_planetary_continents.c" \
    -lxxhash -lm
"$UNIT_TMPDIR/test_planetary_continents"
