#!/bin/bash
# Renders the charts of this folder. Called by dev-scripts/dev-docs-plots.sh with the docs
# build directory and the venv python; run that script instead of this one.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$1"
PYTHON="$2"
PLOT="$HERE/../../Plot/PyConPlot.py"
DATA="$HERE/generated"

"$BUILD_DIR/documentation/PinkFilterExplore" "$DATA"

"$PYTHON" "$PLOT" -f "$DATA/pk_spectrum.txt" -o "$HERE/pk_spectrum.png" \
    --labelx "frequency (Hz)" --labely "power density (dB)" --width 700 --height 320 --cols 2
cat "$DATA/summary.txt"
