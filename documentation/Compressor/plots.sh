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

"$BUILD_DIR/documentation/CompressorExplore" "$DATA"

"$PYTHON" "$PLOT" -f "$DATA/cp_curve.txt" -o "$HERE/cp_curve.png" --width 700 --height 340 --cols 2 \
    --legendpos "lower right"
"$PYTHON" "$PLOT" -f "$DATA/cp_dynamics.txt" -o "$HERE/cp_dynamics.png" --width 700 --height 320 --cols 2 \
    --legendpos "lower right"
"$PYTHON" "$PLOT" -f "$DATA/cp_ripple.txt" -o "$HERE/cp_ripple.png" --width 700 --height 340 --cols 2 \
    --legendpos "upper right"
"$PYTHON" "$PLOT" -f "$DATA/cp_lowcut.txt" -o "$HERE/cp_lowcut.png" --width 900 --height 320 \
    --legendpos "lower left"
cat "$DATA/summary.txt"
