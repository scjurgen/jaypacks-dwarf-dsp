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

"$BUILD_DIR/documentation/VoiceStealExplore" "$DATA"

"$PYTHON" "$PLOT" -f "$DATA/vs_waveform.txt" -o "$HERE/vs_waveform.png" --width 800 --height 360
"$PYTHON" "$PLOT" -f "$DATA/vs_length.txt" -o "$HERE/vs_length.png" --width 800 --height 400 --logx --hzticks \
    --miny -140
cat "$DATA/summary.txt"
