// WasmForge Enterprise Deployment Kit — Electron main-process GPU & COOP/COEP helper.
// Dual-licensed MIT OR Apache-2.0.
// Call configureWasmForgeElectron(app, session, { backend: 'vulkan' | 'gl' }) BEFORE app.whenReady().
'use strict';

function configureWasmForgeGpuSwitches(app, options = {}) {
  const backend = options.backend || 'vulkan';
  const isLinux = process.platform === 'linux';

  if (isLinux && options.icdPath && !process.env.VK_ICD_FILENAMES) {
    process.env.VK_ICD_FILENAMES = options.icdPath;
  }
  if (isLinux && options.prime && !process.env.DRI_PRIME) {
    process.env.DRI_PRIME = '1';
  }
  if (isLinux && options.vkCacheDir && !process.env.WASMFORGE_VK_CACHE_DIR) {
    process.env.WASMFORGE_VK_CACHE_DIR = options.vkCacheDir;
  }

  app.commandLine.appendSwitch('enable-unsafe-webgpu');
  app.commandLine.appendSwitch('enable-gpu-rasterization');
  app.commandLine.appendSwitch('enable-zero-copy');
  if (options.ignoreGpuBlocklist !== false) {
    app.commandLine.appendSwitch('ignore-gpu-blocklist');
  }
  if (options.disableGpuSandbox === true) {
    app.commandLine.appendSwitch('disable-gpu-sandbox');
  }

  if (backend === 'vulkan') {
    app.commandLine.appendSwitch('enable-features', 'Vulkan,SharedArrayBuffer');
    app.commandLine.appendSwitch('use-angle', 'vulkan');
    if (isLinux) {
      app.commandLine.appendSwitch('use-vulkan', 'native');
    }
  } else if (backend === 'gl') {
    app.commandLine.appendSwitch('use-angle', 'gl-egl');
    app.commandLine.appendSwitch('enable-features', 'SharedArrayBuffer');
  }
}

function attachCrossOriginIsolationHeaders(session) {
  session.webRequest.onHeadersReceived((details, callback) => {
    const responseHeaders = { ...(details.responseHeaders || {}) };
    responseHeaders['Cross-Origin-Opener-Policy'] = ['same-origin'];
    responseHeaders['Cross-Origin-Embedder-Policy'] = ['require-corp'];
    responseHeaders['Cross-Origin-Resource-Policy'] = ['same-origin'];
    callback({ responseHeaders });
  });
}

function configureWasmForgeElectron(app, session, options = {}) {
  configureWasmForgeGpuSwitches(app, options);
  if (session) {
    attachCrossOriginIsolationHeaders(session);
  }
}

module.exports = {
  configureWasmForgeGpuSwitches,
  attachCrossOriginIsolationHeaders,
  configureWasmForgeElectron,
};
