#!/usr/bin/env bash
set -euo pipefail

TARGET_DIR="${HOME}/.local/share/vulkan/implicit_layer.d"
LIB_DIR="${HOME}/.local/lib/wasmforge"

if [[ "${1:-}" == "--system" ]]; then
  TARGET_DIR="/usr/share/vulkan/implicit_layer.d"
  LIB_DIR="/usr/local/lib/wasmforge"
fi

rm -f "${TARGET_DIR}/VK_LAYER_WASMFORGE_domestic.json"
rm -f "${LIB_DIR}/libVK_LAYER_WASMFORGE_domestic.so"
echo "Uninstalled VK_LAYER_WASMFORGE_domestic from ${TARGET_DIR}"
