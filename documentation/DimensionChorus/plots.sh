#!/bin/bash
# Renders the charts of this folder. Called by dev-scripts/dev-docs-plots.sh with the docs
# build directory and the venv python; run that script instead of this one.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$1"
PYTHON="$2"
PLOT="$HERE/../Plot/PyConPlot.py"
DATA="$HERE/generated"
mkdir -p "$DATA"

"$BUILD_DIR/documentation/DimensionChorusExplore" "$DATA"

"$PYTHON" "$PLOT" -f "$DATA/dc_taps.txt" -o "$HERE/dc_taps.png" --width 900 --height 240 --cols 1 \
    --legendpos "lower right"
"$PYTHON" "$PLOT" -f "$DATA/dc_response.txt" -o "$HERE/dc_response.png" --width 900 --height 240 --cols 1 \
    --legendpos "lower right"
"$PYTHON" "$PLOT" -f "$DATA/dc_interpolation.txt" -o "$HERE/dc_interpolation.png" --width 900 --height 240 --cols 1 \
    --legendpos "lower left"
"$PYTHON" "$PLOT" -f "$DATA/dc_stereo.txt" -o "$HERE/dc_stereo.png" --width 600 --height 300 --cols 2 \
    --legendpos "upper left"
"$PYTHON" "$PLOT" -f "$DATA/dc_pitch.txt" -o "$HERE/dc_pitch.png" --width 600 --height 300 --cols 2 \
    --legendpos "upper left"
cat "$DATA/summary.txt"
