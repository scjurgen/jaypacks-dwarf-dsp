#!/bin/bash
# Renders the charts of this folder. Called by dev-scripts/dev-docs-plots.sh with the docs
# build directory and the venv python; run that script instead of this one.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$1"
PYTHON="$2"
PLOT="$HERE/../Plot/PyConPlot.py"
DATA="$HERE/generated"

"$BUILD_DIR/documentation/StrangersGhostExplore" "$DATA"

"$PYTHON" "$PLOT" -f "$DATA/sg_impulse.txt" -o "$HERE/sg_impulse.png" --width 900 --height 180 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/sg_density.txt" -o "$HERE/sg_density.png" --width 900 --height 260 \
    --legendpos "lower right"
"$PYTHON" "$PLOT" -f "$DATA/sg_switch.txt" -o "$HERE/sg_switch.png" --width 900 --height 200 --cols 1
cat "$DATA/summary.txt"
