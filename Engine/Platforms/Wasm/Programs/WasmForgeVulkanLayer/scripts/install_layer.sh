#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${REPO_DIR}/build"
TARGET_DIR="${HOME}/.local/share/vulkan/implicit_layer.d"
LIB_DIR="${HOME}/.local/lib/wasmforge"

if [[ "${1:-}" == "--system" ]]; then
  TARGET_DIR="/usr/share/vulkan/implicit_layer.d"
  LIB_DIR="/usr/local/lib/wasmforge"
fi

if [[ ! -f "${BUILD_DIR}/libVK_LAYER_WASMFORGE_domestic.so" ]]; then
  echo "Building VK_LAYER_WASMFORGE_domestic..."
  cmake -S "${REPO_DIR}" -B "${BUILD_DIR}" -DCMAKE_BUILD_TYPE=Release
  cmake --build "${BUILD_DIR}"
fi

mkdir -p "${TARGET_DIR}" "${LIB_DIR}"
cp "${BUILD_DIR}/libVK_LAYER_WASMFORGE_domestic.so" "${LIB_DIR}/libVK_LAYER_WASMFORGE_domestic.so"

sed "s|./libVK_LAYER_WASMFORGE_domestic.so|${LIB_DIR}/libVK_LAYER_WASMFORGE_domestic.so|g" \
  "${REPO_DIR}/manifest/VK_LAYER_WASMFORGE_domestic.json" \
  > "${TARGET_DIR}/VK_LAYER_WASMFORGE_domestic.json"

echo "Installed VK_LAYER_WASMFORGE_domestic to ${TARGET_DIR}/VK_LAYER_WASMFORGE_domestic.json"
echo "Disable per-process with DISABLE_VK_LAYER_WASMFORGE_DOMESTIC=1"
