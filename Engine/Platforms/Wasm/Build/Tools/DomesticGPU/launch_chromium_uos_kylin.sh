#!/usr/bin/env bash
# ==============================================================================
# WasmForge — Linux / UOS (统信) / Kylin (银河麒麟) Chromium WebGPU Launcher
# ==============================================================================
# Supports x86_64, ARM64 (Kunpeng / Phytium / Kirin), and LoongArch64 (Loongson)
# with Moore Threads (MTT), Jingjia Micro (JM), Glenfly (Arise), Zhaoxin,
# Innosilicon (Fenghua), Huawei (Maleoon), and Loongson GPUs.
#
# Usage:
#   ./launch_chromium_uos_kylin.sh [URL] [--prime] [--ignore-blocklist] [--check-only]
#
# Examples:
#   ./launch_chromium_uos_kylin.sh http://127.0.0.1:8080/?compat=1
#   ./launch_chromium_uos_kylin.sh http://127.0.0.1:8080/ --prime --ignore-blocklist
# ==============================================================================

set -euo pipefail

TARGET_URL="http://127.0.0.1:8080/?compat=1"
USE_PRIME=0
IGNORE_BLOCKLIST=0
CHECK_ONLY=0

for arg in "$@"; do
  case "$arg" in
    --prime) USE_PRIME=1 ;;
    --ignore-blocklist) IGNORE_BLOCKLIST=1 ;;
    --check-only) CHECK_ONLY=1 ;;
    http://*|https://*) TARGET_URL="$arg" ;;
    *) echo "[WasmForge] Unknown argument: $arg" >&2; exit 2 ;;
  esac
done

echo "[WasmForge] Host arch: $(uname -m) | OS: $(grep -E '^PRETTY_NAME=' /etc/os-release 2>/dev/null | cut -d= -f2- | tr -d '"' || uname -s)"

# Pre-flight Vulkan ICD check (WebGPU on Linux Chromium requires a working Vulkan ICD).
ICD_COUNT=$(find /usr/share/vulkan/icd.d /etc/vulkan/icd.d -maxdepth 1 -name '*.json' 2>/dev/null | wc -l || true)
echo "[WasmForge] Detected Vulkan ICD manifests: ${ICD_COUNT}"
if [[ "${ICD_COUNT}" -eq 0 ]]; then
  echo "[WasmForge] WARNING: No Vulkan ICD JSON found in /usr/share/vulkan/icd.d or /etc/vulkan/icd.d." >&2
  echo "[WasmForge]          Install the latest vendor Vulkan driver package for your domestic GPU." >&2
fi

if command -v vulkaninfo >/dev/null 2>&1; then
  echo "[WasmForge] Vulkan GPUs reported by vulkaninfo:"
  vulkaninfo --summary 2>/dev/null | grep -E 'deviceName|driverName|driverInfo|apiVersion' || true
else
  echo "[WasmForge] Tip: install 'vulkan-tools' to verify GPU Vulkan ICD via 'vulkaninfo --summary'."
fi

if [[ "${CHECK_ONLY}" -eq 1 ]]; then
  exit 0
fi

BROWSER=""
for candidate in \
  chromium \
  chromium-browser \
  google-chrome \
  google-chrome-stable \
  browser \
  qaxbrowser-safe \
  microsoft-edge \
  microsoft-edge-stable; do
  if command -v "$candidate" >/dev/null 2>&1; then
    BROWSER="$(command -v "$candidate")"
    break
  fi
done

if [[ -z "$BROWSER" ]]; then
  echo "[WasmForge] Could not locate Chromium/Chrome/UOS/Kylin browser in PATH." >&2
  exit 1
fi

FLAGS=(
  "--enable-unsafe-webgpu"
  "--enable-features=Vulkan"
  "--use-angle=vulkan"
  "--enable-gpu-rasterization"
  "--enable-zero-copy"
)
if [[ "${IGNORE_BLOCKLIST}" -eq 1 ]]; then
  FLAGS+=("--ignore-gpu-blocklist")
fi

if [[ "${USE_PRIME}" -eq 1 ]]; then
  export DRI_PRIME=1
  echo "[WasmForge] Exported DRI_PRIME=1 (prefer discrete domestic GPU)."
fi

echo "[WasmForge] Launching: ${BROWSER} ${FLAGS[*]} ${TARGET_URL}"
exec "${BROWSER}" "${FLAGS[@]}" "${TARGET_URL}"
