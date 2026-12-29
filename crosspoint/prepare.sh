#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
root="${POCKET_CROSSPOINT:-$HOME/.cache/enve-pocket/crosspoint}"
rev=82bb8a3cb7d0d711afc2a3d360c9c61e00d95171
if [[ ! -d "$root/.git" ]]; then
  mkdir -p "$root"
  git init -q "$root"
  git -C "$root" fetch --depth 1 https://github.com/crosspoint-reader/crosspoint-reader.git "$rev"
  git -C "$root" checkout -q --detach FETCH_HEAD
fi
[[ $(git -C "$root" rev-parse HEAD) == "$rev" ]] || { echo "Expected CrossPoint $rev in $root" >&2; exit 1; }
git -C "$root" submodule update --init --recursive --depth 1
make -C "$root/dessen" build/dessen
