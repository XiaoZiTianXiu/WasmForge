# WasmForge Domestic GPU Vulkan Implicit Layer (`VK_LAYER_WASMFORGE_domestic`)

Standalone, zero-SDK, clean-room (**MIT OR Apache-2.0**) Vulkan Implicit Layer for Linux Xinchuang (统信 UOS / 银河麒麟 Kylin OS / openKylin / Deepin / openEuler) Chromium / Dawn / WebGPU deployments.

## Capabilities
1. **Physical-Device Reordering**: Sorts Chinese domestic and discrete GPUs (`0x1ED5`, `0x1FDE`, `0x1F66`, `0x1F0A`, `0x0731`, `0x6766`, `0x19E5`, `0x1D17`, `0x0014`, `0x1E3E`, `0x1F6C`) ahead of software rasterizers (`llvmpipe` / `lavapipe`).
2. **Extension Sanitizer**: Removes problematic driver extensions via `WASMFORGE_VK_STRIP_EXTS` (comma-separated) during `vkEnumerateDeviceExtensionProperties`.
3. **Persistent `VkPipelineCache`**: Automatically loads and atomically flushes per-`(vendorID, deviceID, driverVersion)` pipeline cache blobs in `$WASMFORGE_VK_CACHE_DIR` (or `$XDG_CACHE_HOME/wasmforge-vk-cache`).

## Build, Test & Install
```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure

# User-level install (~/.local/share/vulkan/implicit_layer.d/)
bash scripts/install_layer.sh
# Disable temporarily for A/B comparison
DISABLE_VK_LAYER_WASMFORGE_DOMESTIC=1 chromium ...
# Uninstall
bash scripts/uninstall_layer.sh
```
