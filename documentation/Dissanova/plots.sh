#!/bin/bash
# Renders the charts of this folder. Called by dev-scripts/dev-docs-plots.sh with the docs
# build directory and the venv python; run that script instead of this one.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$1"
PYTHON="$2"
PLOT="$HERE/../Plot/PyConPlot.py"
DATA="$HERE/generated"

"$BUILD_DIR/documentation/DissanovaExplore" "$DATA"

"$PYTHON" "$PLOT" -f "$DATA/dz_pulse_spectrum.txt" -o "$HERE/dz_pulse_spectrum.png" \
    --width 900 --height 300 --cols 2
"$PYTHON" "$PLOT" -f "$DATA/dz_level.txt" -o "$HERE/dz_level.png" \
    --width 700 --height 300 --cols 2
"$PYTHON" "$PLOT" -f "$DATA/dz_crossfade.txt" -o "$HERE/dz_crossfade.png" \
    --width 900 --height 260 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/dz_lines.txt" -o "$HERE/dz_lines.png" \
    --width 900 --height 260 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/dz_gate.txt" -o "$HERE/dz_gate.png" \
    --width 900 --height 260 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/dz_aliasing.txt" -o "$HERE/dz_aliasing.png" \
    --width 900 --height 320 --cols 1 --legendpos "lower left"
"$PYTHON" "$PLOT" -f "$DATA/dz_gate_level.txt" -o "$HERE/dz_gate_level.png" \
    --width 900 --height 260 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/dz_interval.txt" -o "$HERE/dz_interval.png" \
    --width 900 --height 260 --cols 1
cat "$DATA/summary.txt"
