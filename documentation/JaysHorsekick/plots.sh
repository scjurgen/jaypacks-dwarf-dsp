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
rm -f "$DATA"/jh_*.txt

# the original recordings (samples/ at the top of the repository) are not committed; without them jh_takes.png stays
"$BUILD_DIR/documentation/JaysHorsekickExplore" "$DATA" "$HERE/../../plugins/jayshorsekick" "$HERE/../../samples"

"$PYTHON" "$PLOT" -f "$DATA/jh_timing.txt" -o "$HERE/jh_timing.png" --width 900 --height 320 \
    --legendpos "lower right"
"$PYTHON" "$PLOT" -f "$DATA/jh_accents.txt" -o "$HERE/jh_accents.png" --width 560 --height 260 --cols 2 \
    --legendpos "upper right"
"$PYTHON" "$PLOT" -f "$DATA/jh_transport.txt" -o "$HERE/jh_transport.png" --width 1200 --height 380 \
    --legendpos "lower right"
"$PYTHON" "$PLOT" -f "$DATA/jh_rates.txt" -o "$HERE/jh_rates.png" --width 900 --height 300 \
    --legendpos "upper right"
if [[ -f "$DATA/jh_takes.txt" ]]; then
    "$PYTHON" "$PLOT" -f "$DATA/jh_takes.txt" -o "$HERE/jh_takes.png" --width 560 --height 280 --cols 2 \
        --legendpos "upper right"
fi
cat "$DATA/summary.txt"
