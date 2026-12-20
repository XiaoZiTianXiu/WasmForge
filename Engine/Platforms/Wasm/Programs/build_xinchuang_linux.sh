#!/usr/bin/env bash
# WasmForge Xinchuang Linux Cross-Build Script for wasmforge-cli & WasmNetGateway.
# Supports:
#   - x86_64-unknown-linux-musl       (Zhaoxin KX/KH, Hygon C86, Intel/AMD on UOS/Kylin/openEuler)
#   - aarch64-unknown-linux-musl      (Kunpeng 920, Phytium D2000/D3000, Kirin on UOS/Kylin/openEuler)
#   - loongarch64-unknown-linux-musl  (Loongson 3A5000/3A6000; falls back to gnu target if musl absent)
#
# Usage:
#   ./build_xinchuang_linux.sh --check-env
#   ./build_xinchuang_linux.sh --target aarch64-unknown-linux-musl --out-dir ./dist
#   ./build_xinchuang_linux.sh --target all --out-dir ./dist

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
TARGET="all"
OUT_DIR="${SCRIPT_DIR}/dist-xinchuang"
CHECK_ONLY=0
BUILD_GATEWAY=1

while [[ $# -gt 0 ]]; do
  case "$1" in
    --target)
      TARGET="${2:-all}"
      shift 2
      ;;
    --out-dir)
      OUT_DIR="${2:-${SCRIPT_DIR}/dist-xinchuang}"
      shift 2
      ;;
    --check-env)
      CHECK_ONLY=1
      shift
      ;;
    --cli-only)
      BUILD_GATEWAY=0
      shift
      ;;
    -h|--help)
      sed -n '2,12p' "$0"
      exit 0
      ;;
    *)
      echo "Unknown option: $1" >&2
      exit 2
      ;;
  esac
done

DEFAULT_TARGETS=(
  "x86_64-unknown-linux-musl"
  "aarch64-unknown-linux-musl"
  "loongarch64-unknown-linux-musl"
)

resolve_linker() {
  local triple="$1"
  case "$triple" in
    x86_64-unknown-linux-musl)
      echo "x86_64-linux-musl-gcc"
      ;;
    aarch64-unknown-linux-musl)
      echo "aarch64-linux-musl-gcc"
      ;;
    loongarch64-unknown-linux-musl)
      echo "loongarch64-linux-musl-gcc"
      ;;
    loongarch64-unknown-linux-gnu)
      echo "loongarch64-linux-gnu-gcc"
      ;;
    *)
      echo ""
      ;;
  esac
}

check_target_env() {
  local triple="$1"
  local has_target="no"
  if command -v rustup >/dev/null 2>&1; then
    if rustup target list --installed | grep -qx "$triple"; then
      has_target="yes"
    fi
  fi
  local linker
  linker="$(resolve_linker "$triple")"
  local has_linker="n/a"
  if [[ -n "$linker" ]]; then
    if command -v "$linker" >/dev/null 2>&1; then
      has_linker="yes ($linker)"
    elif command -v zig >/dev/null 2>&1; then
      has_linker="via cargo-zigbuild"
    else
      has_linker="missing ($linker)"
    fi
  fi
  printf "  %-34s rustup=%-4s linker=%s\n" "$triple" "$has_target" "$has_linker"
}

if [[ "$TARGET" == "all" ]]; then
  TARGETS=("${DEFAULT_TARGETS[@]}")
else
  TARGETS=("$TARGET")
fi

echo "[wasmforge-xinchuang] Rust toolchain check"
command -v cargo >/dev/null 2>&1 && echo "  cargo: $(cargo --version)" || echo "  cargo: MISSING"
command -v rustc >/dev/null 2>&1 && echo "  rustc: $(rustc --version)" || echo "  rustc: MISSING"
command -v cargo-zigbuild >/dev/null 2>&1 && echo "  cargo-zigbuild: available" || echo "  cargo-zigbuild: not installed (optional)"

echo "[wasmforge-xinchuang] Target matrix:"
for t in "${TARGETS[@]}"; do
  check_target_env "$t"
  if [[ "$t" == "loongarch64-unknown-linux-musl" ]]; then
    check_target_env "loongarch64-unknown-linux-gnu"
  fi
done

if [[ "$CHECK_ONLY" -eq 1 ]]; then
  echo "[wasmforge-xinchuang] --check-env complete (dry-run)."
  exit 0
fi

mkdir -p "$OUT_DIR"

build_crate() {
  local crate_dir="$1"
  local bin_name="$2"
  local triple="$3"
  local use_zig=0
  local linker
  linker="$(resolve_linker "$triple")"

  if command -v rustup >/dev/null 2>&1 && ! rustup target list --installed | grep -qx "$triple"; then
    echo "  adding rustup target $triple..."
    rustup target add "$triple"
  fi

  if [[ -n "$linker" ]] && ! command -v "$linker" >/dev/null 2>&1 && command -v cargo-zigbuild >/dev/null 2>&1; then
    use_zig=1
  fi

  echo "[wasmforge-xinchuang] Building $bin_name for $triple (zigbuild=$use_zig)"
  (
    cd "$crate_dir"
    if [[ "$use_zig" -eq 1 ]]; then
      cargo zigbuild --release --target "$triple"
    else
      if [[ -n "$linker" ]] && command -v "$linker" >/dev/null 2>&1; then
        local env_key
        env_key="CARGO_TARGET_$(echo "$triple" | tr '[:lower:]-' '[:upper:]_')_LINKER"
        export "${env_key}=${linker}"
      fi
      cargo build --release --target "$triple"
    fi
  )

  local src="${crate_dir}/target/${triple}/release/${bin_name}"
  local dst_dir="${OUT_DIR}/${triple}"
  mkdir -p "$dst_dir"
  cp "$src" "${dst_dir}/${bin_name}"
  chmod +x "${dst_dir}/${bin_name}"
  echo "  -> ${dst_dir}/${bin_name}"
}

for t in "${TARGETS[@]}"; do
  effective="$t"
  if [[ "$t" == "loongarch64-unknown-linux-musl" ]]; then
    if command -v rustup >/dev/null 2>&1 && ! rustup target list --installed | grep -qx "$t"; then
      if rustup target list --installed | grep -qx "loongarch64-unknown-linux-gnu"; then
        echo "  note: using installed loongarch64-unknown-linux-gnu fallback"
        effective="loongarch64-unknown-linux-gnu"
      fi
    fi
  fi
  build_crate "${SCRIPT_DIR}/wasmforge-cli" "wasmforge-cli" "$effective"
  if [[ "$BUILD_GATEWAY" -eq 1 && -d "${SCRIPT_DIR}/WasmNetGateway" ]]; then
    build_crate "${SCRIPT_DIR}/WasmNetGateway" "wasm-net-gateway" "$effective"
  fi
done

echo "[wasmforge-xinchuang] Done. Artifacts written to: $OUT_DIR"
