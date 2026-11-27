#!/bin/bash
# Renders the charts of this folder. Called by dev-scripts/dev-docs-plots.sh with the docs
# build directory and the venv python; run that script instead of this one.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$1"
PYTHON="$2"
PLOT="$HERE/../Plot/PyConPlot.py"
DATA="$HERE/generated"

"$BUILD_DIR/documentation/ChronochromaExplore" "$DATA" "$HERE/samples"

"$PYTHON" "$PLOT" -f "$DATA/cc_taps.txt" -o "$HERE/cc_taps.png" \
    --width 900 --height 600 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/cc_chain.txt" -o "$HERE/cc_chain.png" \
    --width 900 --height 320 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/cc_tempo.txt" -o "$HERE/cc_tempo.png" \
    --width 900 --height 520 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/cc_comb.txt" -o "$HERE/cc_comb.png" \
    --width 900 --height 700 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/cc_lp24.txt" -o "$HERE/cc_lp24.png" \
    --width 900 --height 320 --cols 1 --legendpos "lower left"
"$PYTHON" "$PLOT" -f "$DATA/cc_ring.txt" -o "$HERE/cc_ring.png" \
    --width 900 --height 900 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/cc_feedback.txt" -o "$HERE/cc_feedback.png" \
    --width 900 --height 520 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/cc_stereo.txt" -o "$HERE/cc_stereo.png" \
    --width 900 --height 320 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/cc_makeup.txt" -o "$HERE/cc_makeup.png" \
    --width 900 --height 320 --cols 1 --legendpos "lower left"
"$PYTHON" "$PLOT" -f "$DATA/cc_levels.txt" -o "$HERE/cc_levels.png" \
    --width 900 --height 900 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/cc_soundoff.txt" -o "$HERE/cc_soundoff.png" \
    --width 900 --height 600 --cols 1
cat "$DATA/summary.txt"
