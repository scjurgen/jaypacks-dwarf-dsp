#!/bin/bash
# Cross-builds the plugins for the Dwarf (docker), empties the Dwarf's graph and installs them.
# Usage: dev-deploy-all.sh [plugin...]   (default: all plugins)
# The graph is emptied because mod-ui refuses to replace a plugin the loaded graph uses; the saved
# pedalboards stay on the device, load one again afterwards.
# Full logs: build-tests/scratch/deploy-all-build.log and deploy-all-deploy.log
set -euo pipefail
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$SCRIPT_DIR/_env.sh"

JP="$ROOT_DIR/tools/jp.py"
BUILD_LOG="$SCRATCH_DIR/deploy-all-build.log"
DEPLOY_LOG="$SCRATCH_DIR/deploy-all-deploy.log"

echo "building for the Dwarf (a few minutes for all plugins) ..."
if ! "$JP" build-dwarf "$@" >"$BUILD_LOG" 2>&1; then
    tail -n 20 "$BUILD_LOG"
    echo "build failed, see $BUILD_LOG"
    exit 1
fi
tail -n 3 "$BUILD_LOG"

echo "emptying the graph on the Dwarf ..."
python3 -I -c "
import sys, time
sys.path.insert(0, '$ROOT_DIR/tools')
import modui
modui.reset()
time.sleep(3)
"

echo "installing ..."
if ! "$JP" deploy "$@" >"$DEPLOY_LOG" 2>&1; then
    cat "$DEPLOY_LOG"
    echo "deploy failed, see $DEPLOY_LOG"
    exit 1
fi
cat "$DEPLOY_LOG"
