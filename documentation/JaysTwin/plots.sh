#!/bin/bash
# Renders the charts of this folder. Called by dev-scripts/dev-docs-plots.sh with the docs
# build directory and the venv python; run that script instead of this one.
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="$1"
PYTHON="$2"
PLOT="$HERE/../Plot/PyConPlot.py"
DATA="$HERE/generated"

"$BUILD_DIR/documentation/JaysTwinExplore" "$DATA"

"$PYTHON" "$PLOT" -f "$DATA/jt_tonestack.txt" -o "$HERE/jt_tonestack.png" --width 700 --height 320 --cols 2 \
    --legendpos "lower right"
"$PYTHON" "$PLOT" -f "$DATA/jt_bright.txt" -o "$HERE/jt_bright.png" --width 900 --height 300 \
    --legendpos "upper left"
"$PYTHON" "$PLOT" -f "$DATA/jt_cabinet.txt" -o "$HERE/jt_cabinet.png" --width 900 --height 340 --cols 1 \
    --legendpos "lower center"
"$PYTHON" "$PLOT" -f "$DATA/jt_chain.txt" -o "$HERE/jt_chain.png" --width 900 --height 320 \
    --legendpos "lower center"
"$PYTHON" "$PLOT" -f "$DATA/jt_levels.txt" -o "$HERE/jt_levels.png" --width 600 --height 380 \
    --legendpos "lower right"
"$PYTHON" "$PLOT" -f "$DATA/jt_harmonics.txt" -o "$HERE/jt_harmonics.png" --width 900 --height 340 --cols 2 \
    --legendpos "lower right"
"$PYTHON" "$PLOT" -f "$DATA/jt_burst.txt" -o "$HERE/jt_burst.png" --width 700 --height 340 \
    --legendpos "lower right"
"$PYTHON" "$PLOT" -f "$DATA/jt_imd.txt" -o "$HERE/jt_imd.png" --width 900 --height 340 --cols 2 \
    --legendpos "lower left"
"$PYTHON" "$PLOT" -f "$DATA/jt_reverb.txt" -o "$HERE/jt_reverb.png" --width 900 --height 960 --cols 2 \
    --legendpos "upper right"
"$PYTHON" "$PLOT" -f "$DATA/jt_quality.txt" -o "$HERE/jt_quality.png" --width 1200 --height 360 --cols 1 \
    --legendpos "upper right"
"$PYTHON" "$HERE/twin_stages.py" "$DATA" >/dev/null
"$PYTHON" "$PLOT" -f "$DATA/jt_od_levels.txt" -o "$HERE/jt_od_levels.png" --width 900 --height 340 --cols 2 \
    --legendpos "lower left"
"$PYTHON" "$PLOT" -f "$DATA/jt_od_stages.txt" -o "$HERE/jt_od_stages.png" --width 900 --height 340 --cols 2 \
    --legendpos "lower right"
"$PYTHON" "$PLOT" -f "$DATA/jt_od_harmonics.txt" -o "$HERE/jt_od_harmonics.png" --width 600 --height 380 \
    --legendpos "lower right"
"$BUILD_DIR/documentation/TwinSplitExplore" "$DATA"
"$PYTHON" "$HERE/split_tanks.py" "$DATA"
"$PYTHON" "$PLOT" -f "$DATA/jt_split_levels.txt" -o "$HERE/jt_split_levels.png" --width 600 --height 340 \
    --legendpos "upper left"
"$PYTHON" "$PLOT" -f "$DATA/jt_split_tone.txt" -o "$HERE/jt_split_tone.png" --width 900 --height 320 \
    --legendpos "lower left"
"$PYTHON" "$PLOT" -f "$DATA/jt_split_wet.txt" -o "$HERE/jt_split_wet.png" --width 900 --height 320 \
    --legendpos "lower center"
"$PYTHON" "$PLOT" -f "$DATA/jt_split_tanks.txt" -o "$HERE/jt_split_tanks.png" --width 900 --height 640 --cols 1 \
    --palette tab10 --legendpos "upper right"
"$PYTHON" "$PLOT" -f "$DATA/jt_split_correlation.txt" -o "$HERE/jt_split_correlation.png" --width 600 --height 320 \
    --legendpos "upper right"
"$PYTHON" "$PLOT" -f "$DATA/jt_split_length.txt" -o "$HERE/jt_split_length.png" --width 900 --height 320 \
    --legendpos "upper right"
"$PYTHON" "$PLOT" -f "$DATA/jt_split_sides.txt" -o "$HERE/jt_split_sides.png" --width 1200 --height 640 --cols 2 \
    --palette tab10 --legendpos "lower center"
cat "$DATA/summary.txt"
cat "$DATA/twin_stages_summary.txt"
cat "$DATA/split_summary.txt"
cat "$DATA/split_tanks_summary.txt"
