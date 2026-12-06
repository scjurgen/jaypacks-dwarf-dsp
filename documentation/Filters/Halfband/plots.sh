#!/bin/bash
# Renders the charts of this folder. Called by dev-scripts/dev-docs-plots.sh with the docs
# build directory and the venv python; run that script instead of this one.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$1"
PYTHON="$2"
PLOT="$HERE/../../Plot/PyConPlot.py"
DATA="$HERE/generated"

"$BUILD_DIR/documentation/HalfbandExplore" "$DATA"

"$PYTHON" "$PLOT" -f "$DATA/hb_response.txt" -o "$HERE/hb_response.png" \
    --labelx "frequency (Hz)" --labely "amplitude (dB)" --width 1200 --height 360 --cols 2 --legendpos "lower left"
"$PYTHON" "$PLOT" -f "$DATA/hb_pair.txt" -o "$HERE/hb_pair.png" \
    --labelx "frequency of the input tone (Hz)" --labely "level (dB)" --width 1200 --height 360 --cols 1 \
    --legendpos "lower left"
cat "$DATA/summary.txt"
