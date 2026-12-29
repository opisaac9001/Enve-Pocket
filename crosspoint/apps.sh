#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
sdk="${POCKET_CROSSPOINT:-$HOME/.cache/enve-pocket/crosspoint}/dessen/sdk"
out="$PWD/build"
mkdir -p "$out/plugins"
node assets.mjs
for app in apps/*; do
  id="enve-${app##*/}"
  dest="$out/plugins/$id"
  mkdir -p "$dest"
  flags=(-march=rv32im -mabi=ilp32 -Os -ffreestanding -nostdlib -mno-relax -Wall -Wextra -Werror
         -I"$sdk" -T "$sdk/app.ld" -Wl,--defsym=APP_STACK=8192 "$sdk/crt0.S" "$sdk/rt.c" "$app/main.c" -o "$out/$id.elf")
  if [[ -n "${RISCV:-}" ]]; then
    "${RISCV}gcc" -fno-tree-loop-distribute-patterns -Wl,--no-warn-rwx-segments "${flags[@]}"
    "${RISCV}objcopy" -O binary "$out/$id.elf" "$dest/app.bin"
  else
    clang --target=riscv32-unknown-elf -fuse-ld=lld "${flags[@]}"
    llvm-objcopy -O binary "$out/$id.elf" "$dest/app.bin"
  fi
  cp "$app/manifest.json" "$dest"
  wc -c "$dest/app.bin"
done
