#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
export POCKET_DEPS="${POCKET_DEPS:-$HOME/.cache/enve-pocket}"
idf="${IDF_PATH:-$POCKET_DEPS/esp-idf}"
if [[ ! -f "$idf/components/json/cJSON/cJSON.c" ]]; then
  echo "Load the ESP-IDF 5.4.5 environment with its cJSON submodule before preparing Pocket." >&2
  exit 1
fi
mkdir -p "$POCKET_DEPS" generated

dependency() {
  local checkout="$POCKET_DEPS/$1"
  if [[ ! -d "$checkout" ]]; then
    local tmp
    tmp=$(mktemp -d "$POCKET_DEPS/$1.XXXXXX")
    git init -q "$tmp"
    git -C "$tmp" fetch --depth 1 "https://github.com/$2.git" "$3"
    git -C "$tmp" checkout -q --detach FETCH_HEAD
    mv "$tmp" "$checkout"
  fi
  [[ "$(git -C "$checkout" rev-parse HEAD)" = "$3" ]] || { echo "Unexpected revision in $checkout"; exit 1; }
}

dependency sticky Seeed-Projects/OSHW-reTerminal-Sticky 7b47ebec7148d90cd5e2374e9a30e41ecc1e879d
dependency miniz richgel999/miniz 293d4db1b7d0ffee9756d035b9ac6f7431ef8492
dependency tinyxml2 leethomason/tinyxml2 9148bdf719e997d1f474be6bcc7943881046dba1
dependency qr nayuki/QR-Code-generator 9a217d443937f60cc56c1458c39a211d7f2d3af5
node assets.js
for license in "$POCKET_DEPS"/{sticky/LICENSE,miniz/LICENSE,tinyxml2/LICENSE.txt} "$idf"/{LICENSE,components/json/cJSON/LICENSE} \
  ../node_modules/@fontsource-variable/{inter,source-serif-4}/LICENSE; do
  printf '\n%s\n\n' "$(basename "$(dirname "$license")")"
  cat "$license"
done > generated/NOTICES.txt
sed -n "1,23p" "$POCKET_DEPS/qr/c/qrcodegen.h" >> generated/NOTICES.txt
