#!/bin/bash
# Renders the charts of this folder. Called by dev-scripts/dev-docs-plots.sh with the docs
# build directory and the venv python; run that script instead of this one.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PYTHON="$2"
PLOT="$HERE/../Plot/PyConPlot.py"
DATA="$HERE/generated"

"$PYTHON" "$HERE/reference.py" "$DATA"

"$PYTHON" "$PLOT" -f "$DATA/jd_diodes.txt" -o "$HERE/jd_diodes.png" --width 700 --height 340 \
    --legendpos "upper left"
"$PYTHON" "$PLOT" -f "$DATA/jd_response.txt" -o "$HERE/jd_response.png" --width 800 --height 340 --cols 2 \
    --legendpos "upper left"
"$PYTHON" "$PLOT" -f "$DATA/jd_tone.txt" -o "$HERE/jd_tone.png" --width 900 --height 360 \
    --legendpos "upper left" --palette tab10
"$PYTHON" "$PLOT" -f "$DATA/jd_split.txt" -o "$HERE/jd_split.png" --width 800 --height 320 --cols 2 \
    --legendpos "lower left"
"$PYTHON" "$PLOT" -f "$DATA/jd_waveforms.txt" -o "$HERE/jd_waveforms.png" --width 800 --height 320 --cols 2 \
    --legendpos "lower left"
cat "$DATA/summary.txt"
