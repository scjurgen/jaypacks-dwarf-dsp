#!/bin/bash
# Renders the charts of this folder. Called by dev-scripts/dev-docs-plots.sh with the docs
# build directory and the venv python; run that script instead of this one.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$1"
PYTHON="$2"
PLOT="$HERE/../../Plot/PyConPlot.py"
DATA="$HERE/generated"

"$BUILD_DIR/documentation/ChebyshevExplore" "$DATA"

"$PYTHON" "$PLOT" -f "$DATA/ch_response.txt" -o "$HERE/ch_response.png" \
    --labelx "frequency (Hz)" --labely "magnitude (dB)" --width 700 --height 320 --cols 2 --legendpos "lower left"
"$PYTHON" "$PLOT" -f "$DATA/ch_stopband.txt" -o "$HERE/ch_stopband.png" \
    --labelx "frequency (Hz)" --labely "magnitude (dB)" --width 900 --height 320 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/ch_precision.txt" -o "$HERE/ch_precision.png" \
    --labelx "cutoff (Hz)" --labely "largest error (dB)" --width 900 --height 320 --cols 1
cat "$DATA/summary.txt"
