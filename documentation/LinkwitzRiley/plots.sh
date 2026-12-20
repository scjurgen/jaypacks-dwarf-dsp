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

"$BUILD_DIR/documentation/LinkwitzRileyExplore" "$DATA"

for chart in response phase late; do
    "$PYTHON" "$PLOT" -f "$DATA/lr_$chart.txt" -o "$HERE/lr_$chart.png" --width 900 --height 260 --cols 1 \
        --legendpos "lower left"
done
cat "$DATA/summary.txt"
