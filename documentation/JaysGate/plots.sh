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

"$BUILD_DIR/documentation/JaysGateExplore" "$DATA" "$HERE/../PeakPitch/samples"

"$PYTHON" "$PLOT" -f "$DATA/jg_threshold.txt" -o "$HERE/jg_threshold.png" --width 900 --height 360 \
    --legendpos "lower right"
"$PYTHON" "$PLOT" -f "$DATA/jg_timing.txt" -o "$HERE/jg_timing.png" --width 900 --height 320 \
    --legendpos "lower left"
"$PYTHON" "$PLOT" -f "$DATA/jg_onset.txt" -o "$HERE/jg_onset.png" --width 900 --height 300 \
    --legendpos "lower left"
"$PYTHON" "$PLOT" -f "$DATA/jg_phrase.txt" -o "$HERE/jg_phrase.png" --width 1000 --height 340 \
    --legendpos "upper right"
cat "$DATA/summary.txt"
