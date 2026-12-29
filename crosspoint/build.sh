#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
./apps.sh
node tests/apps.mjs
node tests/companion.mjs
"${CXX:-c++}" -std=c++17 -Wall -Wextra -Werror tests/policy.cpp -o build/policy
build/policy
dest=$(python3 stage.py "$@")
cd "$dest"
pio run -e sticky-gh_release -j "${JOBS:-6}"
