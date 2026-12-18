#!/bin/bash
# Renders the charts of this folder. Called by dev-scripts/dev-docs-plots.sh with the docs
# build directory and the venv python; run that script instead of this one.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$1"
PYTHON="$2"
PLOT="$HERE/../Plot/PyConPlot.py"
DATA="$HERE/generated"

"$BUILD_DIR/documentation/PeakPitchExplore" "$DATA" "$HERE/samples" "$HERE/../Chronochroma/samples"

"$PYTHON" "$PLOT" -f "$DATA/peak_spectrum.txt" -o "$HERE/peak_spectrum.png" --width 900 --height 200 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/peak_error.txt" -o "$HERE/peak_error.png" --width 900 --height 220 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/peak_weak_fundamental.txt" -o "$HERE/peak_weak_fundamental.png" --width 600 \
    --height 240 --cols 2 --legendpos "lower left"
"$PYTHON" "$PLOT" -f "$DATA/peak_noise.txt" -o "$HERE/peak_noise.png" --width 900 --height 240 --cols 1 \
    --legendpos "lower right"
"$PYTHON" "$PLOT" -f "$DATA/peak_note_change.txt" -o "$HERE/peak_note_change.png" --width 900 --height 260 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/peak_guitar.txt" -o "$HERE/peak_guitar.png" --width 1200 --height 260 --cols 1
"$PYTHON" "$PLOT" -f "$DATA/peak_guitar_bends.txt" -o "$HERE/peak_guitar_bends.png" --width 1200 --height 260 \
    --cols 1
"$PYTHON" "$PLOT" -f "$DATA/peak_midi.txt" -o "$HERE/peak_midi.png" --width 900 --height 260 --cols 1 \
    --legendpos "lower right"
cat "$DATA/summary.txt"
