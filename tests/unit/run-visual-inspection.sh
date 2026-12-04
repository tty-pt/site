#!/bin/sh
set -eu
. "$(dirname "$0")/common.sh"

mkdir -p "$REPO_ROOT/art/visual-inspection"
unit_run_nd_seven_test tests/unit/test_visual_locations.c "-Wall -Wextra -O1"

# Convert PPM to PNG for all locations
echo "Converting PPM captures to optimized PNGs..."
for ppm in art/visual-inspection/*.ppm; do
    png="${ppm%.ppm}.png"
    magick "$ppm" "$png"
    rm -f "$ppm"
done

echo "Visual captures complete. PNG files generated in art/visual-inspection/:"
ls -lh art/visual-inspection/*.png
