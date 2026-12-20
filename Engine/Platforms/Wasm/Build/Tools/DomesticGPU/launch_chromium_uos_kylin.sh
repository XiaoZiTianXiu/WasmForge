#!/usr/bin/env bash
# ==============================================================================
# WasmForge — Linux / UOS (统信) / Kylin (银河麒麟) / openKylin / Deepin /
#             openEuler / NFS Chromium WebGPU Launcher
# ==============================================================================
# Supports x86_64 (Hygon / Zhaoxin), ARM64 (Kunpeng / Phytium / Kirin), and
# LoongArch64 (Loongson 3A5000 / 3A6000 / 3C6000) with Moore Threads (MTT),
# Jingjia Micro (JM), Glenfly (Arise), Zhaoxin, Innosilicon (Fenghua),
# Huawei (Maleoon), and Loongson GPUs.
#
# Usage:
#   ./launch_chromium_uos_kylin.sh [URL] [options]
#
# Options:
#   --prime             Export DRI_PRIME=1 (prefer discrete domestic GPU)
#   --auto-icd          Auto-select hardware domestic Vulkan ICD (default: on)
#   --no-auto-icd       Disable automatic VK_ICD_FILENAMES selection
#   --ignore-blocklist  Pass --ignore-gpu-blocklist
#   --compat-mode       Fallback ANGLE backend to GL/GLES (when Vulkan ICD absent)
#   --check-only        Print OS / arch / page-size / Vulkan ICD diagnostics only
#   --check-json        Emit structured JSON diagnostics report and exit
#   --kiosk             Launch in chromeless --app= window mode
# ==============================================================================

set -euo pipefail

TARGET_URL="http://127.0.0.1:8080/?compat=1"
USE_PRIME=0
AUTO_ICD=1
IGNORE_BLOCKLIST=0
COMPAT_MODE=0
CHECK_ONLY=0
CHECK_JSON=0
KIOSK_MODE=0

for arg in "$@"; do
  case "$arg" in
    --prime) USE_PRIME=1 ;;
    --auto-icd) AUTO_ICD=1 ;;
    --no-auto-icd) AUTO_ICD=0 ;;
    --ignore-blocklist) IGNORE_BLOCKLIST=1 ;;
    --compat-mode) COMPAT_MODE=1 ;;
    --check-only) CHECK_ONLY=1 ;;
    --check-json) CHECK_JSON=1; CHECK_ONLY=1 ;;
    --kiosk) KIOSK_MODE=1 ;;
    http://*|https://*) TARGET_URL="$arg" ;;
    *) echo "[WasmForge] Unknown argument: $arg" >&2; exit 2 ;;
  esac
done

HOST_ARCH="$(uname -m)"
PAGE_SIZE="$(getconf PAGESIZE 2>/dev/null || echo 4096)"
SESSION_TYPE="${XDG_SESSION_TYPE:-x11}"

OS_PRETTY="$(uname -s)"
if [[ -f /etc/os-release ]]; then
  VAL="$(grep -E '^PRETTY_NAME=' /etc/os-release | head -n1 | cut -d= -f2- | tr -d '"' || true)"
  [[ -n "${VAL}" ]] && OS_PRETTY="${VAL}"
fi
OS_FAMILY="linux"
if [[ -f /etc/uos-release ]] || echo "${OS_PRETTY}" | grep -qiE 'UOS|UnionTech'; then
  OS_FAMILY="uos"
elif [[ -f /etc/kylin-release ]] || echo "${OS_PRETTY}" | grep -qiE 'openKylin'; then
  OS_FAMILY="openkylin"
elif echo "${OS_PRETTY}" | grep -qiE 'Kylin'; then
  OS_FAMILY="kylin"
elif [[ -f /etc/deepin-version ]] || echo "${OS_PRETTY}" | grep -qiE 'Deepin'; then
  OS_FAMILY="deepin"
elif [[ -f /etc/openEuler-release ]] || echo "${OS_PRETTY}" | grep -qiE 'openEuler'; then
  OS_FAMILY="openeuler"
elif echo "${OS_PRETTY}" | grep -qiE 'NFS|FangDe'; then
  OS_FAMILY="nfs"
fi

# Discover Vulkan ICD manifests and prefer real hardware domestic ICDs over CPU lavapipe (lvp_icd).
ICD_SELECTED=""
ICD_MISSING_LIBS=""
ICD_ALL=()
HW_ICD_LIST=()
DOMESTIC_ICD_LIST=()

for dir in /etc/vulkan/icd.d /usr/share/vulkan/icd.d; do
  [[ -d "${dir}" ]] || continue
  while IFS= read -r icd; do
    [[ -n "${icd}" ]] || continue
    ICD_ALL+=("${icd}")
    base="$(basename "${icd}" | tr '[:upper:]' '[:lower:]')"
    if echo "${base}" | grep -qE 'lvp|swrast|llvmpipe|swiftshader'; then
      continue
    fi
    HW_ICD_LIST+=("${icd}")
    if echo "${base}" | grep -qE 'musa|mthreads|mt_|vk_mt|jingjia|jm_|glenfly|gf_|arise|inno|fenghua|pvr|loong|zhaoxin|maleoon'; then
      DOMESTIC_ICD_LIST+=("${icd}")
    fi
  done < <(find "${dir}" -maxdepth 1 -name '*.json' 2>/dev/null | sort || true)
done

if [[ "${#DOMESTIC_ICD_LIST[@]}" -gt 0 ]]; then
  ICD_SELECTED="${DOMESTIC_ICD_LIST[0]}"
elif [[ "${#HW_ICD_LIST[@]}" -gt 0 ]]; then
  ICD_SELECTED="${HW_ICD_LIST[0]}"
elif [[ "${#ICD_ALL[@]}" -gt 0 ]]; then
  ICD_SELECTED="${ICD_ALL[0]}"
fi

# Verify shared library dependencies of selected ICD (catches missing libSPIRV-Tools-shared.so on Moore Threads, etc.).
if [[ -n "${ICD_SELECTED}" ]] && command -v ldd >/dev/null 2>&1; then
  LIB_PATH="$(grep -E '"library_path"' "${ICD_SELECTED}" 2>/dev/null | head -n1 | sed -E 's/.*"library_path"[[:space:]]*:[[:space:]]*"([^"]+)".*/\1/' || true)"
  if [[ -n "${LIB_PATH}" && -f "${LIB_PATH}" ]]; then
    MISSING="$(ldd "${LIB_PATH}" 2>/dev/null | awk '/not found/{print $1}' | paste -sd, - || true)"
    if [[ -n "${MISSING}" ]]; then
      ICD_MISSING_LIBS="${MISSING}"
    fi
  fi
fi

if [[ "${CHECK_JSON}" -eq 1 ]]; then
  printf '{"os":"%s","os_family":"%s","arch":"%s","page_size":%s,"session_type":"%s","icd_count":%d,"selected_icd":"%s","missing_libs":"%s"}\n' \
    "$(echo "${OS_PRETTY}" | sed 's/"/\\"/g')" \
    "${OS_FAMILY}" \
    "${HOST_ARCH}" \
    "${PAGE_SIZE}" \
    "${SESSION_TYPE}" \
    "${#ICD_ALL[@]}" \
    "${ICD_SELECTED}" \
    "${ICD_MISSING_LIBS}"
  exit 0
fi

echo "[WasmForge] Host arch: ${HOST_ARCH} | OS: ${OS_PRETTY} (${OS_FAMILY}) | Page size: ${PAGE_SIZE} B | Session: ${SESSION_TYPE}"
if [[ "${PAGE_SIZE}" -ge 16384 ]]; then
  echo "[WasmForge] NOTE: ${PAGE_SIZE}-byte kernel page size detected (common on LoongArch64 / ARM64 servers)."
  echo "[WasmForge]       Prefer -WasmDualArch stages (auto-routes older LoongArch64 Chromium to wasm32) and cap workers."
fi

echo "[WasmForge] Detected Vulkan ICD manifests: ${#ICD_ALL[@]} (hardware: ${#HW_ICD_LIST[@]}, domestic: ${#DOMESTIC_ICD_LIST[@]})"
if [[ -n "${ICD_SELECTED}" ]]; then
  echo "[WasmForge] Preferred ICD: ${ICD_SELECTED}"
  if [[ -n "${ICD_MISSING_LIBS}" ]]; then
    echo "[WasmForge] WARNING: Missing shared libraries for ICD: ${ICD_MISSING_LIBS}" >&2
    echo "[WasmForge]          Install missing runtime deps (e.g. libspirv-tools-shared / vendor Vulkan runtime)." >&2
  fi
  if [[ "${AUTO_ICD}" -eq 1 && -z "${VK_ICD_FILENAMES:-}" && "${#HW_ICD_LIST[@]}" -gt 0 ]]; then
    export VK_ICD_FILENAMES="${ICD_SELECTED}"
    echo "[WasmForge] Exported VK_ICD_FILENAMES=${VK_ICD_FILENAMES}"
  fi
else
  echo "[WasmForge] WARNING: No Vulkan ICD JSON found in /etc/vulkan/icd.d or /usr/share/vulkan/icd.d." >&2
  echo "[WasmForge]          Install the latest vendor Vulkan driver package or retry with --compat-mode." >&2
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
  uos-browser-stable \
  kylin-browser \
  loongbrowser \
  qaxbrowser-safe \
  browser360-cn-stable \
  360chrome \
  browser \
  microsoft-edge \
  microsoft-edge-stable; do
  if command -v "$candidate" >/dev/null 2>&1; then
    BROWSER="$(command -v "$candidate")"
    break
  fi
done

if [[ -z "$BROWSER" ]]; then
  echo "[WasmForge] Could not locate Chromium/Chrome/UOS/Kylin/LoongBrowser/QAX/360 browser in PATH." >&2
  exit 1
fi

FLAGS=(
  "--enable-unsafe-webgpu"
  "--enable-gpu-rasterization"
  "--enable-zero-copy"
)

if [[ "${COMPAT_MODE}" -eq 1 ]]; then
  FLAGS+=("--use-angle=gl" "--enable-unsafe-swiftshader")
  echo "[WasmForge] Compatibility mode: using ANGLE GL/GLES backend."
else
  FLAGS+=("--enable-features=Vulkan" "--use-angle=vulkan")
fi

if [[ "${SESSION_TYPE}" == "wayland" ]]; then
  FLAGS+=("--enable-features=UseOzonePlatform,Vulkan" "--ozone-platform=wayland")
fi

if [[ "${IGNORE_BLOCKLIST}" -eq 1 ]]; then
  FLAGS+=("--ignore-gpu-blocklist")
fi

if [[ "${USE_PRIME}" -eq 1 ]]; then
  export DRI_PRIME=1
  echo "[WasmForge] Exported DRI_PRIME=1 (prefer discrete domestic GPU)."
fi

if [[ "${KIOSK_MODE}" -eq 1 ]]; then
  FLAGS+=("--app=${TARGET_URL}")
  echo "[WasmForge] Launching (kiosk): ${BROWSER} ${FLAGS[*]}"
  exec "${BROWSER}" "${FLAGS[@]}"
fi

echo "[WasmForge] Launching: ${BROWSER} ${FLAGS[*]} ${TARGET_URL}"
exec "${BROWSER}" "${FLAGS[@]}" "${TARGET_URL}"
