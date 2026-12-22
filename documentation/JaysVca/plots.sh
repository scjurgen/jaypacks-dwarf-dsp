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

"$BUILD_DIR/documentation/JaysVcaExplore" "$DATA" "$HERE/../PeakPitch/samples"

"$PYTHON" "$PLOT" -f "$DATA/jv_curve.txt" -o "$HERE/jv_curve.png" --width 900 --height 360 \
    --legendpos "lower left"
"$PYTHON" "$PLOT" -f "$DATA/jv_smooth.txt" -o "$HERE/jv_smooth.png" --width 900 --height 320 \
    --legendpos "lower right"
"$PYTHON" "$PLOT" -f "$DATA/jv_duck.txt" -o "$HERE/jv_duck.png" --width 1000 --height 280 --cols 1 \
    --legendpos "lower left"
cat "$DATA/summary.txt"
