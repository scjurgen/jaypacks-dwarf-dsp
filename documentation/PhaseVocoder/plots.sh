#!/bin/bash
# Renders the charts of this folder. Called by dev-scripts/dev-docs-plots.sh with the docs
# build directory and the venv python; run that script instead of this one.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$1"
PYTHON="$2"
PLOT="$HERE/../Plot/PyConPlot.py"
DATA="$HERE/generated"

"$BUILD_DIR/documentation/PhaseVocoderExplore" "$DATA"

"$PYTHON" "$PLOT" -f "$DATA/pv_pitch.txt" -o "$HERE/pv_pitch.png" --width 900 --height 220 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/pv_shift.txt" -o "$HERE/pv_shift.png" --width 900 --height 220 --cols 1 \
    --legendpos "upper left"
"$PYTHON" "$PLOT" -f "$DATA/pv_frequency.txt" -o "$HERE/pv_frequency.png" --width 900 --height 240 --cols 1 \
    --legendpos "lower right"
"$PYTHON" "$PLOT" -f "$DATA/pv_spectrum.txt" -o "$HERE/pv_spectrum.png" --width 900 --height 180 --cols 1
cat "$DATA/summary.txt"
