#!/bin/bash
set -euo pipefail
root="$(cd "$(dirname "$0")" && pwd)"
deps="${POCKET_DEPS:-$HOME/.cache/enve-pocket}"
idf="${IDF_PATH:-$deps/esp-idf}"
ui="$deps/sticky/examples/esp-idf/dashboard/main/ui"
mkdir -p "$root/generated/host"
flags=(-I"$deps/qr/c" -I"$idf/components/json/cJSON" -I"$deps/miniz" -I"$deps/tinyxml2" -I"$ui" -I"$root/main" -I"$root/generated"
  -DMINIZ_NO_DEFLATE_APIS -DMINIZ_NO_TIME -DMINIZ_NO_ZLIB_APIS -fsanitize=address,undefined -g -O1)
(
  cd "$root/generated/host"
  clang "${flags[@]}" -c "$deps/miniz"/{miniz,miniz_tinfl,miniz_zip}.c
  clang "${flags[@]}" -c "$deps/qr/c/qrcodegen.c"
  clang "${flags[@]}" -Wno-deprecated-declarations -c "$idf/components/json/cJSON/cJSON.c"
  clang++ -std=c++17 "${flags[@]}" -c "$deps/tinyxml2/tinyxml2.cpp" "$ui/canvas.cpp" "$ui/font.cpp" \
    "$root/main/reader.cpp" "$root/main/display.cpp" "$root/main/sync.cpp"
  objects=(miniz*.o qrcodegen.o cJSON.o tinyxml2.o canvas.o font.o reader.o display.o)
  clang++ -std=c++17 "${flags[@]}" "${objects[@]}" "$root/host/test.cpp" -o test
  clang++ -std=c++17 "${flags[@]}" "${objects[@]}" sync.o "$root/host/grimmory.cpp" -lcurl -o grimmory
)
"$root/generated/host/test" "$root/generated/" "$@"
node "$root/host/sync.mjs"
