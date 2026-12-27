#!/usr/bin/env bash
# Build vkm_reusable on Linux or WSL (aarch64-linux-gnu-gcc required).
# Run from repository root: bash bl_unlock/build.sh
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"
aarch64-linux-gnu-gcc -nostdlib -fno-builtin -O2 -fno-stack-protector -Wno-unused-function \
  -Wl,--allow-shlib-undefined -Wl,--unresolved-symbols=ignore-all \
  -Wl,-dynamic-linker,/system/bin/linker64 \
  bl_unlock/vkm_reusable.c \
  bl_unlock/devlibs/libQSEEComAPI.so bl_unlock/devlibs/libc.so \
  -o bl_unlock/vkm_reusable
echo "[OK] Built $ROOT/bl_unlock/vkm_reusable"
