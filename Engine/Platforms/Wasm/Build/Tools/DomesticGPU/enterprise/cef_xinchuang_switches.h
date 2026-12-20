// WasmForge Enterprise Deployment Kit — Clean-room CEF command-line helper for domestic GPUs.
// Dual-licensed MIT OR Apache-2.0.
// Call ApplyWasmForgeDomesticCefSwitches(command_line, opts) inside CefApp::OnBeforeCommandLineProcessing.
#pragma once

#include <string>

namespace WasmForgeCef {

struct DomesticGpuOptions {
    // Preferred ANGLE backend: "vulkan" (recommended on UOS/Kylin/MTT/Fenghua), "gl" (GLES Compatibility Mode), or "default".
    std::string AngleBackend = "vulkan";
    // Pass --ignore-gpu-blocklist for domestic GPUs not yet allowlisted in older Chromium builds.
    bool bIgnoreGpuBlocklist = true;
    // Pass --use-vulkan=native on Linux domestic distributions.
    bool bUseNativeVulkan = true;
    // Keep GPU sandbox off only on air-gapped enterprise kiosks where vendor ICDs require direct DRM node access.
    bool bDisableGpuSandboxForLegacyIcd = false;
    // Enable GPU disk pipeline cache persistence.
    bool bEnableZeroCopy = true;
};

template <typename CefCommandLinePtr>
inline void ApplyWasmForgeDomesticCefSwitches(CefCommandLinePtr CommandLine, const DomesticGpuOptions& Opts = DomesticGpuOptions()) {
    if (!CommandLine) {
        return;
    }
    CommandLine->AppendSwitch("enable-unsafe-webgpu");
    CommandLine->AppendSwitch("enable-gpu-rasterization");
    if (Opts.bEnableZeroCopy) {
        CommandLine->AppendSwitch("enable-zero-copy");
    }
    if (Opts.bIgnoreGpuBlocklist) {
        CommandLine->AppendSwitch("ignore-gpu-blocklist");
    }
    if (Opts.bDisableGpuSandboxForLegacyIcd) {
        CommandLine->AppendSwitch("disable-gpu-sandbox");
    }
    if (Opts.AngleBackend == "vulkan") {
        CommandLine->AppendSwitchWithValue("enable-features", "Vulkan,SharedArrayBuffer");
        CommandLine->AppendSwitchWithValue("use-angle", "vulkan");
#if defined(__linux__)
        if (Opts.bUseNativeVulkan) {
            CommandLine->AppendSwitchWithValue("use-vulkan", "native");
        }
#endif
    } else if (Opts.AngleBackend == "gl") {
        // WebGPU Compatibility Mode fallback (OpenGL ES 3.1 via ANGLE)
        CommandLine->AppendSwitchWithValue("use-angle", "gl-egl");
        CommandLine->AppendSwitchWithValue("enable-features", "SharedArrayBuffer,UnsafeWebGPU");
    }
}

} // namespace WasmForgeCef
