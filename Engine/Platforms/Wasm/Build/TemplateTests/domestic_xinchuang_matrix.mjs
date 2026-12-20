// WasmForge Wave 6: 12-scenario domestic OS / CPU / GPU / browser compatibility matrix test.
// Executes the real Engine/Platforms/Wasm/Build/Template/wasm-profile.js and wasm-compat.js
// inside isolated Node vm sandboxes with zero external dependencies.
//
// Usage:
//   node Engine/Platforms/Wasm/Build/TemplateTests/domestic_xinchuang_matrix.mjs

import assert from 'node:assert/strict';
import fs from 'node:fs';
import path from 'node:path';
import vm from 'node:vm';
import { fileURLToPath } from 'node:url';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
const templateDir = path.resolve(__dirname, '..', 'Template');

const profileCode = fs.readFileSync(path.join(templateDir, 'wasm-profile.js'), 'utf8');
const compatCode = fs.readFileSync(path.join(templateDir, 'wasm-compat.js'), 'utf8');

function isBytes(input, expected) {
  const arr = input instanceof Uint8Array ? input : new Uint8Array(input || 0);
  if (arr.length !== expected.length) return false;
  for (let i = 0; i < expected.length; i++) {
    if (arr[i] !== expected[i]) return false;
  }
  return true;
}

const MEM64_THREADS = [0, 97, 115, 109, 1, 0, 0, 0, 5, 4, 1, 7, 1, 1];
const MEM64 = [0, 97, 115, 109, 1, 0, 0, 0, 5, 3, 1, 4, 1];
const MEM32_THREADS = [0, 97, 115, 109, 1, 0, 0, 0, 5, 4, 1, 3, 1, 1];
const RELAXED_MARKER = [253, 129, 2, 11];

function createStorage() {
  const map = new Map();
  return {
    getItem(k) { return map.has(k) ? map.get(k) : null; },
    setItem(k, v) { map.set(k, String(v)); },
    removeItem(k) { map.delete(k); },
    clear() { map.clear(); },
  };
}

function makeAdapter({
  vendor = '',
  architecture = '',
  device = '',
  description = '',
  isFallbackAdapter = false,
  features = ['texture-compression-bc'],
  limits = {},
} = {}) {
  return {
    info: { vendor, architecture, device, description, isFallbackAdapter },
    isFallbackAdapter,
    features: new Set(features),
    limits: {
      maxStorageBuffersPerShaderStage: 10,
      maxStorageTexturesPerShaderStage: 8,
      maxColorAttachments: 8,
      maxColorAttachmentBytesPerSample: 64,
      maxSampledTexturesPerShaderStage: 16,
      ...limits,
    },
    async requestDevice() {
      throw new Error('mock bench skipped');
    },
  };
}

function createHarness({
  search = '',
  ua = 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/136.0.0.0 Safari/537.36',
  platform = 'Win32',
  userAgentData = null,
  maxTouchPoints = 0,
  hardwareConcurrency = 16,
  deviceMemory = 16,
  metas = {},
  memory64Supported = true,
  relaxedSimdSupported = true,
  coreAdapter = null,
  compatAdapter = null,
  tiersJson = { shaderPlatforms: ['ES3_1', 'ES3_1_DEFERRED'], deferred: true },
  initialStorage = {},
} = {}) {
  const href = `https://intranet.local/app/index.html${search}`;
  const query = new URLSearchParams(search);
  const localStorage = createStorage();
  const sessionStorage = createStorage();
  for (const [k, v] of Object.entries(initialStorage)) {
    localStorage.setItem(k, v);
  }
  const metaMap = new Map(
    Object.entries({
      'ue-project': 'WasmTest',
      'ue-texture-formats': 'texture-compression-bc',
      ...metas,
    }).map(([k, v]) => [k.toLowerCase(), v])
  );
  const logs = [];
  const doc = {
    title: 'WasmForge Matrix Test',
    head: { appendChild() {} },
    body: { innerHTML: '', style: {} },
    querySelector(sel) {
      const m = /^meta\[name=["']?([^"'\]]+)["']?\]$/i.exec(sel);
      if (!m) return null;
      const val = metaMap.get(m[1].toLowerCase());
      return val === undefined ? null : { content: String(val) };
    },
    getElementById() { return null; },
    createElement() {
      return {
        getContext() { return null; },
        style: {},
        click() {},
      };
    },
  };
  const gpuCalls = [];
  const gpu = {
    async requestAdapter(opts = {}) {
      gpuCalls.push(opts);
      if (opts.featureLevel === 'compatibility') {
        return compatAdapter;
      }
      return coreAdapter;
    },
  };
  const wasmMock = {
    Memory: WebAssembly.Memory,
    Suspending: function Suspending() {},
    validate(bytes) {
      if (isBytes(bytes, MEM64_THREADS) || isBytes(bytes, MEM64)) return memory64Supported;
      if (isBytes(bytes, MEM32_THREADS)) return true;
      const arr = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes || 0);
      if (arr.length >= 4) {
        let isRelaxed = true;
        for (let i = 0; i < 4; i++) {
          if (arr[arr.length - 4 + i] !== RELAXED_MARKER[i]) { isRelaxed = false; break; }
        }
        if (isRelaxed) return relaxedSimdSupported;
      }
      return true;
    },
  };
  const win = {
    crossOriginIsolated: true,
    isSecureContext: true,
    devicePixelRatio: 1,
    location: {
      href,
      search,
      protocol: 'https:',
      pathname: '/app/index.html',
      ancestorOrigins: [],
    },
    navigator: {
      userAgent: ua,
      platform,
      userAgentData,
      maxTouchPoints,
      hardwareConcurrency,
      deviceMemory,
      gpu,
      storage: { getDirectory: async () => ({}) },
      clipboard: { writeText: async () => {} },
    },
    document: doc,
    screen: { width: 1920, height: 1080 },
    localStorage,
    sessionStorage,
    addEventListener() {},
    performance: {
      now: () => Date.now(),
      getEntriesByType: () => [],
    },
    fetch: async (url) => {
      if (String(url).includes('wasm-tiers.json')) {
        return { ok: true, status: 200, json: async () => tiersJson };
      }
      return { ok: false, status: 404, json: async () => ({}) };
    },
    console: {
      log: (...a) => logs.push(a.join(' ')),
      warn: (...a) => logs.push('WARN: ' + a.join(' ')),
      error: (...a) => logs.push('ERR: ' + a.join(' ')),
    },
    URLSearchParams,
    SharedArrayBuffer,
    BigUint64Array,
    WebAssembly: wasmMock,
    setTimeout,
    clearTimeout,
    Promise,
    Map,
    Set,
    Array,
    Object,
    String,
    Number,
    Boolean,
    Math,
    JSON,
    RegExp,
    Error,
    Date,
    Uint8Array,
    query,
    ueHarnessRun: false,
    ueDiagnostics: true,
  };
  win.window = win;
  win.self = win;
  win.top = win;
  win.globalThis = win;

  const ctx = vm.createContext(win);
  vm.runInContext(profileCode, ctx, { filename: 'wasm-profile.js' });
  vm.runInContext(compatCode, ctx, { filename: 'wasm-compat.js' });
  return { win, profile: win.ueProfile, compat: win.ueCompat, gpuCalls, logs };
}

async function assertValidReport(compat, label) {
  const r = await compat.report();
  assert.equal(r.version, 2, `${label}: report.version must be 2`);
  assert.equal(typeof r.cpu_arch, 'string', `${label}: report.cpu_arch must be string`);
  assert.equal(typeof r.recommended_launch, 'string', `${label}: report.recommended_launch must be string`);
  assert.ok(r.recommended_launch.length > 0, `${label}: report.recommended_launch non-empty`);
  assert.equal(typeof r.hardware_concurrency, 'number', `${label}: report.hardware_concurrency must be number`);
  return r;
}

const scenarios = [
  {
    name: '1. Moore Threads MTT S80 (Windows Chrome 135, DXC, BC, Core)',
    async run() {
      const { compat } = createHarness({
        ua: 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 Chrome/135.0.0.0 Safari/537.36',
        coreAdapter: makeAdapter({
          vendor: 'moore threads',
          description: 'Moore Threads MTT S80',
          features: ['texture-compression-bc', 'subgroups'],
        }),
      });
      assert.equal(compat.check(), null);
      const probed = await compat.probe();
      assert.equal(probed.message, null);
      assert.equal(probed.adapter.domestic.vendorKey, 'moore-threads');
      assert.equal(probed.adapter.domestic.profile, 'performance');
      assert.equal(probed.adapter.shader_compiler, 'dxc');
      const pick = compat.pickTier(probed.adapter, 0.60, { shaderPlatforms: ['ES3_1', 'ES3_1_DEFERRED'], deferred: true });
      assert.equal(pick.tier, 'deferred');
      await assertValidReport(compat, 'S80-Win');
    },
  },
  {
    name: '2. Moore Threads MTT S80 (UOS Linux UosBrowser Chromium 130, BC, Core)',
    async run() {
      const { compat } = createHarness({
        ua: 'Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 UOS UosBrowser/3.0 Chrome/130.0.0.0 Safari/537.36',
        platform: 'Linux x86_64',
        coreAdapter: makeAdapter({
          vendor: 'mthreads',
          description: 'MTT S80',
          features: ['texture-compression-bc'],
        }),
      });
      const b = compat.browser();
      assert.equal(b.osDistro, 'UOS');
      assert.equal(b.domesticBrowser, 'UOSBrowser');
      assert.equal(compat.check(), null);
      const probed = await compat.probe();
      assert.equal(probed.message, null);
      const args = await compat.startArgs();
      assert.ok(args.includes('-WebGPUNoBgraVertexFormat'), `expected -WebGPUNoBgraVertexFormat in ${args}`);
      await assertValidReport(compat, 'S80-UOS');
    },
  },
  {
    name: '3. Jingjia Micro JM9231 (Kylin Chromium 128, Core->Compatibility Mode fallback, SSBO=4)',
    async run() {
      const { compat } = createHarness({
        ua: 'Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 Kylin Chrome/128.0.0.0 Safari/537.36',
        platform: 'Linux x86_64',
        coreAdapter: null,
        compatAdapter: makeAdapter({
          vendor: 'jingjia',
          description: 'Jingjia JM9231',
          features: ['texture-compression-bc'],
          limits: { maxStorageBuffersPerShaderStage: 4 },
        }),
      });
      assert.equal(compat.check(), null);
      const probed = await compat.probe();
      assert.equal(probed.message, null);
      assert.equal(probed.adapter.compatibility_mode, true);
      assert.equal(probed.adapter.domestic.vendorKey, 'jingjia');
      assert.equal(compat.pickTier(probed.adapter, 0.25, { shaderPlatforms: ['ES3_1', 'ES3_1_DEFERRED'], deferred: true }).tier, 'forward');
      assert.equal(compat.runningTier(['-WebGPUMobileDeferred']), 'forward');
      const args = await compat.startArgs();
      assert.ok(args.includes('-WebGPUCompatibilityMode'), `expected -WebGPUCompatibilityMode in ${args}`);
      assert.ok(args.includes('-WebGPUNoBgraVertexFormat'), `expected -WebGPUNoBgraVertexFormat in ${args}`);
      const r = await assertValidReport(compat, 'JM9231-Kylin');
      assert.ok(r.warnings.some((w) => /Compatibility Mode/i.test(w)));
    },
  },
  {
    name: '4. Glenfly Arise-GT10C0 (Windows 360Browser Chromium 126, ?compat-mode=1, FXC)',
    async run() {
      const { compat } = createHarness({
        search: '?compat-mode=1',
        ua: 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 360Chrome Chrome/126.0.0.0 Safari/537.36',
        coreAdapter: makeAdapter({
          vendor: 'glenfly',
          description: 'Glenfly Arise-GT10C0',
          features: ['texture-compression-bc'],
        }),
        compatAdapter: makeAdapter({
          vendor: 'glenfly',
          description: 'Glenfly Arise-GT10C0',
          features: ['texture-compression-bc'],
        }),
      });
      assert.equal(compat.check(), null);
      const probed = await compat.probe();
      assert.equal(probed.message, null);
      assert.equal(probed.adapter.domestic.vendorKey, 'glenfly');
      assert.equal(probed.adapter.compatibility_mode, true);
      assert.equal(probed.adapter.shader_compiler, 'fxc (likely)');
      const warns = compat.warnings(probed.adapter);
      assert.ok(warns.some((w) => /FXC/i.test(w)), 'expected FXC warning');
      assert.ok(warns.some((w) => /Compatibility Mode/i.test(w)), 'expected Compatibility Mode warning');
      const r = await assertValidReport(compat, 'Glenfly-Win');
      assert.ok(r.recommended_launch.includes('--compat-mode'), `expected --compat-mode in ${r.recommended_launch}`);
    },
  },
  {
    name: '5. Innosilicon Fenghua 2 (openKylin Chromium 134, TBDR prefers ASTC over BC)',
    async run() {
      const { compat } = createHarness({
        ua: 'Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 openKylin Chrome/134.0.0.0 Safari/537.36',
        platform: 'Linux x86_64',
        metas: { 'ue-texture-sets': 'bc=texture-compression-bc;astc=texture-compression-astc' },
        coreAdapter: makeAdapter({
          vendor: 'innosilicon',
          description: 'Fenghua 2',
          features: ['texture-compression-bc', 'texture-compression-astc'],
        }),
      });
      const probed = await compat.probe();
      assert.equal(probed.message, null);
      assert.equal(probed.adapter.domestic.tbdr, true);
      assert.equal(probed.adapter.texture_set, 'astc');
      await assertValidReport(compat, 'Fenghua2-openKylin');
    },
  },
  {
    name: '6. Huawei Maleoon 920 (HarmonyOS 6.0 ArkWeb M132, dual-arch, ASTC, no Memory64)',
    async run() {
      const { compat, profile } = createHarness({
        ua: 'Mozilla/5.0 (Phone; OpenHarmony 6.0; HarmonyOS) AppleWebKit/537.36 ArkWeb/6.0.0.0 Chrome/132.0.0.0 Safari/537.36',
        platform: 'Linux aarch64',
        memory64Supported: false,
        metas: {
          'ue-memory64': 'dual',
          'ue-texture-sets': 'bc=texture-compression-bc;astc=texture-compression-astc',
        },
        coreAdapter: makeAdapter({
          vendor: 'huawei',
          description: 'Maleoon 920',
          features: ['texture-compression-astc'],
        }),
      });
      assert.equal(compat.browser().os, 'HarmonyOS');
      assert.equal(compat.browser().domesticBrowser, 'ArkWeb');
      assert.equal(compat.check(), null);
      const arch = compat.resolveArch({
        wasm64: { js: 'a64.js', wasm: 'a64.wasm' },
        wasm32: { js: 'a32.js', wasm: 'a32.wasm' },
      });
      assert.equal(arch.arch, 'wasm32');
      const probed = await compat.probe();
      assert.equal(probed.message, null);
      assert.equal(probed.adapter.texture_set, 'astc');
      assert.equal(profile.shouldUseMemoryLadder(), true);
      const r = await assertValidReport(compat, 'Maleoon920-HarmonyOS');
      assert.ok(r.warnings.some((w) => /HarmonyOS/i.test(w)));
    },
  },
  {
    name: '7. Loongson 3A6000 LoongArch64 + 7A2000 (LoongBrowser M131, auto wasm32 + memory ladder)',
    async run() {
      const { compat, profile } = createHarness({
        ua: 'Mozilla/5.0 (X11; Linux loongarch64) AppleWebKit/537.36 LoongBrowser/1.0 Chrome/131.0.0.0 Safari/537.36',
        platform: 'Linux loongarch64',
        hardwareConcurrency: 8,
        memory64Supported: true,
        metas: { 'ue-memory64': 'dual' },
        coreAdapter: makeAdapter({
          vendor: 'loongson',
          description: 'Loongson 7A2000',
          features: ['texture-compression-bc'],
        }),
      });
      assert.equal(profile.cpuArch, 'loongarch64');
      assert.equal(profile.recommendedWorkerThreads, 2);
      assert.equal(profile.poolSize, 29);
      assert.equal(profile.shouldUseMemoryLadder(), true);
      assert.ok(profile.linkLadder({ initial: 512 * 16, maximum: 4096 * 16 }).includes(3072 * 16));
      assert.equal(compat.check(), null);
      const arch = compat.resolveArch({
        wasm64: { js: 'a64.js', wasm: 'a64.wasm' },
        wasm32: { js: 'a32.js', wasm: 'a32.wasm' },
      });
      assert.equal(arch.arch, 'wasm32');
      await assertValidReport(compat, 'Loongson-3A6000');
    },
  },
  {
    name: '8. Kunpeng 920 64-core ARM64 Linux (UOS Chromium 135, worker/pool cap)',
    async run() {
      const { compat, profile } = createHarness({
        ua: 'Mozilla/5.0 (X11; Linux aarch64) AppleWebKit/537.36 UOS Chrome/135.0.0.0 Safari/537.36',
        platform: 'Linux aarch64',
        hardwareConcurrency: 64,
        coreAdapter: makeAdapter({
          vendor: 'innosilicon',
          description: 'Fenghua 1',
          features: ['texture-compression-bc'],
        }),
      });
      assert.equal(profile.cpuArch, 'arm64');
      assert.equal(profile.recommendedWorkerThreads, 6);
      assert.equal(profile.poolSize, 33);
      assert.equal(profile.shouldUseMemoryLadder(), true);
      assert.equal(compat.check(), null);
      await assertValidReport(compat, 'Kunpeng920-64c');
    },
  },
  {
    name: '9. Phytium D2000 ARM64 + QAXBrowser M129 (ETC2 fallback texture set)',
    async run() {
      const { compat } = createHarness({
        ua: 'Mozilla/5.0 (X11; Linux aarch64) AppleWebKit/537.36 QAXBrowser/1.0 Chrome/129.0.0.0 Safari/537.36',
        platform: 'Linux aarch64',
        metas: { 'ue-texture-sets': 'bc=texture-compression-bc;astc=texture-compression-astc;etc2=texture-compression-etc2' },
        coreAdapter: makeAdapter({
          vendor: 'phytium',
          description: 'Phytium D2000 GPU',
          features: ['texture-compression-etc2'],
        }),
      });
      assert.equal(compat.browser().domesticBrowser, 'QAXBrowser');
      assert.equal(compat.check(), null);
      const probed = await compat.probe();
      assert.equal(probed.message, null);
      assert.equal(probed.adapter.texture_set, 'etc2');
      await assertValidReport(compat, 'Phytium-D2000-ETC2');
    },
  },
  {
    name: '10. Hygon C86 x86_64 + Zhaoxin C-1080 integrated (Windows 360Browser)',
    async run() {
      const { compat } = createHarness({
        ua: 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 360Browser Chrome/135.0.0.0 Safari/537.36',
        coreAdapter: makeAdapter({
          vendor: 'zhaoxin',
          description: 'Zhaoxin C-1080',
          features: ['texture-compression-bc', 'subgroups'],
        }),
      });
      const probed = await compat.probe();
      assert.equal(probed.message, null);
      assert.equal(probed.adapter.domestic.vendorKey, 'zhaoxin');
      assert.equal(probed.adapter.integrated, true);
      const warns = compat.warnings(probed.adapter);
      assert.ok(warns.some((w) => /integrated GPU/i.test(w)));
      await assertValidReport(compat, 'Zhaoxin-C1080');
    },
  },
  {
    name: '11. UOS Linux SwiftShader fallback guidance',
    async run() {
      const { compat } = createHarness({
        ua: 'Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 UOS Chrome/135.0.0.0 Safari/537.36',
        platform: 'Linux x86_64',
        coreAdapter: makeAdapter({
          vendor: 'google',
          architecture: 'swiftshader',
          description: 'SwiftShader',
          isFallbackAdapter: true,
          features: ['texture-compression-bc'],
        }),
      });
      const probed = await compat.probe();
      assert.equal(probed.adapter.fallback, true);
      const warns = compat.warnings(probed.adapter);
      assert.ok(warns.some((w) => w.includes('--enable-unsafe-webgpu')));
      const r = await assertValidReport(compat, 'UOS-SwiftShader');
      assert.ok(r.recommended_launch.includes('--auto-icd'), `expected --auto-icd in ${r.recommended_launch}`);
    },
  },
  {
    name: '12. Baseline NVIDIA RTX 4090 (Win Chrome 136 parity + non-domestic Chrome 130 gate)',
    async run() {
      const { compat, profile } = createHarness({
        ua: 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 Chrome/136.0.0.0 Safari/537.36',
        hardwareConcurrency: 16,
        deviceMemory: 16,
        tiersJson: { shaderPlatforms: ['ES3_1', 'ES3_1_DEFERRED', 'SM5'], deferred: true, sm5: true },
        coreAdapter: makeAdapter({
          vendor: 'nvidia',
          architecture: 'ada-lovelace',
          description: 'NVIDIA GeForce RTX 4090',
          features: ['texture-compression-bc', 'subgroups', 'clip-distances', 'texture-formats-tier2', 'dual-source-blending'],
          limits: { maxStorageBuffersPerShaderStage: 16 },
        }),
      });
      assert.equal(profile.recommendedWorkerThreads, 0);
      assert.equal(profile.poolSize, null);
      assert.equal(profile.shouldUseMemoryLadder(), false);
      assert.equal(compat.check(), null);
      const probed = await compat.probe();
      assert.equal(probed.message, null);
      assert.equal(probed.adapter.domestic.detected, false);
      const pick = compat.pickTier(probed.adapter, 0.15, { shaderPlatforms: ['ES3_1', 'ES3_1_DEFERRED', 'SM5'], deferred: true, sm5: true });
      assert.equal(pick.tier, 'desktop');
      await assertValidReport(compat, 'RTX4090-Baseline');

      // Non-domestic Chrome 130 must still be rejected by MIN_CHROMIUM=133
      const oldStd = createHarness({
        ua: 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 Chrome/130.0.0.0 Safari/537.36',
        coreAdapter: makeAdapter({ vendor: 'nvidia', description: 'RTX 4090' }),
      });
      const oldMsg = oldStd.compat.check();
      assert.ok(oldMsg && oldMsg.includes('133'), `expected non-domestic Chrome 130 rejection citing 133, got: ${oldMsg}`);
      // With ?legacy-chromium=1 it unlocks
      const oldUnlock = createHarness({
        search: '?legacy-chromium=1',
        ua: 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 Chrome/130.0.0.0 Safari/537.36',
        coreAdapter: makeAdapter({ vendor: 'nvidia', description: 'RTX 4090' }),
      });
      assert.equal(oldUnlock.compat.check(), null);
    },
  },
  {
    name: '13. Compatibility Mode fallback explicitly disabled via ue-compat-mode-fallback=0',
    async run() {
      const { compat, gpuCalls } = createHarness({
        ua: 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 Chrome/136.0.0.0 Safari/537.36',
        metas: { 'ue-compat-mode-fallback': '0' },
        coreAdapter: null,
        compatAdapter: makeAdapter({ vendor: 'jingjia', description: 'JM9231' }),
      });
      const probed = await compat.probe();
      assert.equal(probed.adapter, null, 'fallback must be skipped when ue-compat-mode-fallback=0');
      assert.ok(probed.message, 'must return error message when no adapter and fallback disabled');
      assert.equal(gpuCalls.filter((o) => o && o.featureLevel === 'compatibility').length, 0);
    },
  },
  {
    name: '14. UOS/Kylin no-adapter emits localized Chinese Xinchuang launcher guidance',
    async run() {
      const { compat } = createHarness({
        ua: 'Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 UOS UosBrowser/3.0 Chrome/130.0.0.0 Safari/537.36',
        platform: 'Linux x86_64',
        coreAdapter: null,
        compatAdapter: null,
      });
      const probed = await compat.probe();
      assert.equal(probed.adapter, null);
      assert.ok(probed.message.includes('launch_chromium_uos_kylin.sh'), `expected UOS launcher hint: ${probed.message}`);
      assert.ok(probed.message.includes('--auto-icd') && probed.message.includes('--compat-mode'), `expected flags in: ${probed.message}`);
    },
  },
];

let failed = 0;
for (const s of scenarios) {
  try {
    await s.run();
    console.log(`PASS ${s.name}`);
  } catch (err) {
    failed++;
    console.error(`FAIL ${s.name}: ${err && err.stack ? err.stack : err}`);
  }
}
console.log(`\nDomestic Xinchuang Matrix: ${scenarios.length - failed}/${scenarios.length} passed`);
process.exit(failed ? 1 : 0);
