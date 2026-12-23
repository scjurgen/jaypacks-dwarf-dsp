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

"$BUILD_DIR/documentation/LabExplore" "$DATA"

"$PYTHON" "$PLOT" -f "$DATA/lab_lfo.txt" -o "$HERE/lab_lfo.png" --width 620 --height 240 --cols 2 \
    --legendpos "upper right"
"$PYTHON" "$PLOT" -f "$DATA/lab_cv.txt" -o "$HERE/lab_cv.png" --width 700 --height 340 --cols 2 \
    --legendpos "upper right"
"$PYTHON" "$PLOT" -f "$DATA/lab_midi.txt" -o "$HERE/lab_midi.png" --width 700 --height 340 \
    --legendpos "upper left"
cat "$DATA/summary.txt"
