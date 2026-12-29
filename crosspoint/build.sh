#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
./apps.sh
node tests/apps.mjs
node tests/companion.mjs
dest=$(python3 stage.py "$@")
cd "$dest"
pio run -e sticky-gh_release -j "${JOBS:-6}"
