#!/bin/bash
# Renders the charts of this folder. Called by dev-scripts/dev-docs-plots.sh (with an absolute
# path) with the docs build directory and the venv python; run that script instead of this one.
set -euo pipefail
HERE="${BASH_SOURCE[0]%/*}"
BUILD_DIR="$1"
PYTHON="$2"
PLOT="$HERE/../Plot/PyConPlot.py"
DATA="$HERE/generated"
mkdir -p "$DATA"

"$BUILD_DIR/documentation/RotaryExplore" "$DATA"

for chart in rotor_speed rotor_curve rotor_stop horn_turn horn_doppler horn_filter horn_reflections drum_doppler band_sum; do
    "$PYTHON" "$PLOT" -f "$DATA/$chart.txt" -o "$HERE/$chart.png" --width 900 --height 260 --cols 1 \
        --legendpos "upper right"
done
cat "$DATA/summary.txt"
