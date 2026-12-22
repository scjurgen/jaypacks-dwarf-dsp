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

"$BUILD_DIR/documentation/JaysCompExplore" "$DATA" "$HERE/../PeakPitch/samples"

"$PYTHON" "$PLOT" -f "$DATA/jc_detector.txt" -o "$HERE/jc_detector.png" --width 700 --height 340 --cols 2 \
    --legendpos "upper right"
"$PYTHON" "$PLOT" -f "$DATA/jc_attack.txt" -o "$HERE/jc_attack.png" --width 700 --height 340 --cols 2 \
    --legendpos "upper left"
"$PYTHON" "$PLOT" -f "$DATA/jc_pick.txt" -o "$HERE/jc_pick.png" --width 900 --height 340 \
    --legendpos "lower right"
"$PYTHON" "$PLOT" -f "$DATA/jc_curve.txt" -o "$HERE/jc_curve.png" --width 700 --height 340 --cols 2 \
    --legendpos "lower right"
"$PYTHON" "$PLOT" -f "$DATA/jc_lowcut.txt" -o "$HERE/jc_lowcut.png" --width 900 --height 320 \
    --legendpos "lower right"
cat "$DATA/summary.txt"
