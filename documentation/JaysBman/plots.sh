#!/bin/bash
# Renders the charts of this folder. Called by dev-scripts/dev-docs-plots.sh with the docs
# build directory and the venv python; run that script instead of this one.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$1"
PYTHON="$2"
PLOT="$HERE/../Plot/PyConPlot.py"
DATA="$HERE/generated"

"$BUILD_DIR/documentation/JaysBmanExplore" "$DATA"

"$PYTHON" "$PLOT" -f "$DATA/jb_tonestack.txt" -o "$HERE/jb_tonestack.png" --width 700 --height 320 --cols 2 \
    --legendpos "lower right"
"$PYTHON" "$PLOT" -f "$DATA/jb_loading.txt" -o "$HERE/jb_loading.png" --width 900 --height 320 \
    --legendpos "lower center"
"$PYTHON" "$PLOT" -f "$DATA/jb_yatsc.txt" -o "$HERE/jb_yatsc.png" --width 900 --height 320 \
    --legendpos "lower left"
"$PYTHON" "$PLOT" -f "$DATA/jb_cabinet.txt" -o "$HERE/jb_cabinet.png" --width 900 --height 340 \
    --legendpos "lower center"
"$PYTHON" "$PLOT" -f "$DATA/jb_drive.txt" -o "$HERE/jb_drive.png" --width 700 --height 380 \
    --legendpos "lower right"
"$PYTHON" "$PLOT" -f "$DATA/jb_chain.txt" -o "$HERE/jb_chain.png" --width 900 --height 320 \
    --legendpos "lower center"
"$PYTHON" "$PLOT" -f "$DATA/jb_reggae.txt" -o "$HERE/jb_reggae.png" --width 900 --height 320 \
    --legendpos "lower center"
cat "$DATA/summary.txt"
