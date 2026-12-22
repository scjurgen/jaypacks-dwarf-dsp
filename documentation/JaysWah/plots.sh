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

"$BUILD_DIR/documentation/JaysWahExplore" "$DATA" "$HERE/../PeakPitch/samples"

"$PYTHON" "$PLOT" -f "$DATA/jw_taper.txt" -o "$HERE/jw_taper.png" --width 700 --height 380 --cols 2 \
    --legendpos "upper left"
"$PYTHON" "$PLOT" -f "$DATA/jw_response.txt" -o "$HERE/jw_response.png" --width 620 --height 300 --cols 2 \
    --legendpos "lower left"
"$PYTHON" "$PLOT" -f "$DATA/jw_peak.txt" -o "$HERE/jw_peak.png" --width 900 --height 320 \
    --legendpos "upper right"
"$PYTHON" "$PLOT" -f "$DATA/jw_level.txt" -o "$HERE/jw_level.png" --width 700 --height 380 --cols 2 \
    --legendpos "upper left"
cat "$DATA/summary.txt"
