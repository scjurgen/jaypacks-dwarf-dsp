#!/bin/bash
# Renders the charts of this folder. Called by dev-scripts/dev-docs-plots.sh with the docs
# build directory and the venv python; run that script instead of this one.
set -euo pipefail
HERE="$(dirname "${BASH_SOURCE[0]}")"
BUILD_DIR="$1"
PYTHON="$2"
PLOT="$HERE/../Plot/PyConPlot.py"
DATA="$HERE/generated"
mkdir -p "$DATA"

"$BUILD_DIR/documentation/SilenceGateExplore" "$DATA"

"$PYTHON" "$PLOT" -f "$DATA/sg_bman.txt" -o "$HERE/sg_bman.png" --width 700 --height 340 --legendpos "upper right"
"$PYTHON" "$PLOT" -f "$DATA/sg_eigenghost.txt" -o "$HERE/sg_eigenghost.png" --width 700 --height 340 \
    --legendpos "upper right"
cat "$DATA/summary.txt"
