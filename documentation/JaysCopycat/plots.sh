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
"$BUILD_DIR/documentation/JaysCopycatExplore" "$DATA"

"$PYTHON" "$PLOT" -f "$DATA/jc_age.txt" -o "$HERE/jc_age.png" --width 900 --height 640 --cols 1 \
    --legendpos "lower left"
"$PYTHON" "$PLOT" -f "$DATA/jc_ageing.txt" -o "$HERE/jc_ageing.png" --width 900 --height 900 --cols 1 \
    --legendpos "lower left"
"$PYTHON" "$PLOT" -f "$DATA/jc_guard.txt" -o "$HERE/jc_guard.png" --width 600 --height 360 --cols 1 \
    --legendpos "upper left"
"$PYTHON" "$PLOT" -f "$DATA/jc_diffusion.txt" -o "$HERE/jc_diffusion.png" --width 900 --height 360 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/jc_stereo.txt" -o "$HERE/jc_stereo.png" --width 900 --height 520 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/jc_time.txt" -o "$HERE/jc_time.png" --width 900 --height 240 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/jc_loopfx.txt" -o "$HERE/jc_loopfx.png" --width 900 --height 640 --cols 1 \
    --legendpos "lower left"
"$PYTHON" "$PLOT" -f "$DATA/jc_switches.txt" -o "$HERE/jc_switches.png" --width 900 --height 640 --cols 1 \
    --legendpos "lower left"
cat "$DATA/summary.txt"
