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
"$BUILD_DIR/documentation/JaysOrganExplore" "$DATA"

"$PYTHON" "$PLOT" -f "$DATA/jo_levels.txt" -o "$HERE/jo_levels.png" --width 900 --height 480 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/jo_key.txt" -o "$HERE/jo_key.png" --width 900 --height 300 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/jo_percussion.txt" -o "$HERE/jo_percussion.png" --width 900 --height 400 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/jo_expression.txt" -o "$HERE/jo_expression.png" --width 900 --height 400 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/jo_keys.txt" -o "$HERE/jo_keys.png" --width 900 --height 360 --cols 1
cat "$DATA/summary.txt"
