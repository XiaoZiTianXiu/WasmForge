#!/usr/bin/env bash
# ==============================================================================
# WasmForge — Air-Gapped Xinchuang Offline Kiosk Packager (UOS / Kylin / Deepin)
# ==============================================================================
# Bundles a staged Wasm directory + Linux wasmforge-cli binary + domestic GPU
# launcher into a self-contained offline folder with run-kiosk.sh and a
# freedesktop .desktop shortcut (zero external internet access required).
#
# Usage:
#   ./package_xinchuang_kiosk.sh --stage <StageDir> --cli <wasmforge-cli> --out <OutDir> [--name <AppName>]
# ==============================================================================

set -euo pipefail

STAGE_DIR=""
CLI_BIN=""
OUT_DIR=""
APP_NAME="WasmForgeApp"

while [[ $# -gt 0 ]]; do
  case "$1" in
    --stage) STAGE_DIR="$2"; shift 2 ;;
    --cli) CLI_BIN="$2"; shift 2 ;;
    --out) OUT_DIR="$2"; shift 2 ;;
    --name) APP_NAME="$2"; shift 2 ;;
    *) echo "[WasmForge] Unknown argument: $1" >&2; exit 2 ;;
  esac
done

if [[ -z "${STAGE_DIR}" || -z "${CLI_BIN}" || -z "${OUT_DIR}" ]]; then
  echo "Usage: $0 --stage <StageDir> --cli <wasmforge-cli> --out <OutDir> [--name <AppName>]" >&2
  exit 2
fi

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
mkdir -p "${OUT_DIR}/www" "${OUT_DIR}/bin"
cp -r "${STAGE_DIR}/." "${OUT_DIR}/www/"
cp "${CLI_BIN}" "${OUT_DIR}/bin/wasmforge-cli"
chmod +x "${OUT_DIR}/bin/wasmforge-cli"
cp "${SCRIPT_DIR}/launch_chromium_uos_kylin.sh" "${OUT_DIR}/bin/launch_chromium_uos_kylin.sh"
chmod +x "${OUT_DIR}/bin/launch_chromium_uos_kylin.sh"

cat > "${OUT_DIR}/run-kiosk.sh" << 'EOF'
#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PORT="${WASMFORGE_PORT:-18080}"
"${ROOT}/bin/wasmforge-cli" serve --root "${ROOT}/www" --bind 127.0.0.1 --port "${PORT}" --port-tries 16 --exit-after-session 3 &
SERVER_PID=$!
trap 'kill "${SERVER_PID}" >/dev/null 2>&1 || true' EXIT
sleep 0.4
exec bash "${ROOT}/bin/launch_chromium_uos_kylin.sh" "http://127.0.0.1:${PORT}/index.html?ue-session=1" --auto-icd --ignore-blocklist --kiosk
EOF
chmod +x "${OUT_DIR}/run-kiosk.sh"

cat > "${OUT_DIR}/${APP_NAME}.desktop" << EOF
[Desktop Entry]
Type=Application
Name=${APP_NAME}
Exec=${OUT_DIR}/run-kiosk.sh
Terminal=false
Categories=Game;Graphics;
EOF

echo "[WasmForge] Offline Xinchuang kiosk bundle created at: ${OUT_DIR}"
echo "[WasmForge] Run: bash \"${OUT_DIR}/run-kiosk.sh\""
