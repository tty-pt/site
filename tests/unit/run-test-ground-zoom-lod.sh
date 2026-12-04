#!/bin/sh
set -eu
. "$(dirname "$0")/common.sh"
unit_run_nd_seven_test tests/unit/test_ground_zoom_lod.c "-Wall -Wextra -Werror -O1"
