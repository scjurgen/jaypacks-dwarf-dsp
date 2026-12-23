#!/bin/bash
# Renders the charts of this folder. Called by dev-scripts/dev-docs-plots.sh with the docs
# build directory and the venv python; run that script instead of this one.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$1"
PYTHON="$2"
PLOT="$HERE/../Plot/PyConPlot.py"
DATA="$HERE/generated"

"$PYTHON" "$HERE/reference.py" "$DATA"
# the pedal against the reference, and what only the pedal can show
"$BUILD_DIR/documentation/JaysDriveExplore" "$DATA"
# the cheaper diode solves against today's, on guitar recordings and test signals (a few minutes)
"$BUILD_DIR/documentation/JaysDriveQuality" "$DATA" "$HERE"/../Chronochroma/samples/*.wav "$HERE"/../PeakPitch/samples/*.wav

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
"$PYTHON" "$PLOT" -f "$DATA/jd_pedal_response.txt" -o "$HERE/jd_pedal_response.png" --width 800 --height 320 \
    --cols 2 --legendpos "upper left"
"$PYTHON" "$PLOT" -f "$DATA/jd_pedal_waveforms.txt" -o "$HERE/jd_pedal_waveforms.png" --width 900 --height 440 \
    --cols 3 --legendpos "upper right"
"$PYTHON" "$PLOT" -f "$DATA/jd_harmonics.txt" -o "$HERE/jd_harmonics.png" --width 900 --height 340 --cols 2 \
    --legendpos "lower right"
"$PYTHON" "$PLOT" -f "$DATA/jd_aliasing.txt" -o "$HERE/jd_aliasing.png" --width 900 --height 560 --cols 2 \
    --legendpos "upper left"
"$PYTHON" "$PLOT" -f "$DATA/jd_oversampling.txt" -o "$HERE/jd_oversampling.png" --width 700 --height 320 \
    --legendpos "lower left"
"$PYTHON" "$PLOT" -f "$DATA/jd_level.txt" -o "$HERE/jd_level.png" --width 900 --height 340 --cols 2 \
    --legendpos "upper left"
"$PYTHON" "$PLOT" -f "$DATA/jd_diode_solve.txt" -o "$HERE/jd_diode_solve.png" --width 1000 --height 420 \
    --cols 2 --legendpos "upper left"
"$PYTHON" "$PLOT" -f "$DATA/jd_quality_residual.txt" -o "$HERE/jd_quality_residual.png" --width 1000 --height 400 \
    --cols 2 --legendpos "upper left"
"$PYTHON" "$PLOT" -f "$DATA/jd_quality_spectrum.txt" -o "$HERE/jd_quality_spectrum.png" --width 1000 --height 420 \
    --cols 2 --legendpos "upper right"
cat "$DATA/summary.txt" "$DATA/summary_pedal.txt" "$DATA/summary_quality.txt"
