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
"$BUILD_DIR/documentation/ParticklelayExplore" "$DATA"

"$PYTHON" "$PLOT" -f "$DATA/pd_fade.txt" -o "$HERE/pd_fade.png" --width 900 --height 360 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/pd_rate.txt" -o "$HERE/pd_rate.png" --width 900 --height 760 --cols 1 \
    --legendpos "lower left"
"$PYTHON" "$PLOT" -f "$DATA/pd_guard.txt" -o "$HERE/pd_guard.png" --width 900 --height 400 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/pd_pan.txt" -o "$HERE/pd_pan.png" --width 900 --height 640 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/pd_cloud.txt" -o "$HERE/pd_cloud.png" --width 900 --height 400 --cols 1
cat "$DATA/summary.txt"
