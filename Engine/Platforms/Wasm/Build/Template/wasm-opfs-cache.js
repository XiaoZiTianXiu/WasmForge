// WasmForge OPFS Content-Addressed Differential Cache (wasm-opfs-cache.js)
// Stores immutable staged blobs keyed by their wasm-cache.json sha1 hash in the Origin Private File System
// (navigator.storage.getDirectory()). On version updates, only obsolete sha1 blobs are pruned while unchanged
// files stay warm on disk even if Cache Storage is evicted.
//
// Controls:
//   <meta name="ue-opfs-cache" content="1|0">  (default 1; set via Project Settings -> Wasm -> WasmForge)
//   ?opfs=0                                     (bypass OPFS cache for this visit)
//   window.ueOpfsCache / window.ueOpfsStats     (runtime inspection & clear() API)
(() => {
  'use strict';

  const metaOn = (typeof pageMeta === 'function' ? pageMeta('ue-opfs-cache', '1') : '1') !== '0';
  const queryOff = typeof query !== 'undefined' && query.get('opfs') === '0';
  const supported = !!(navigator.storage && typeof navigator.storage.getDirectory === 'function');
  const enabled = metaOn && !queryOff && supported;

  // Deterministic 64-bit-ish hex scope id so multiple staged builds on the same origin keep isolated namespaces
  function hashScope(text) {
    let h1 = 0x811c9dc5 >>> 0;
    let h2 = 0x9e3779b9 >>> 0;
    for (let i = 0; i < text.length; i++) {
      const c = text.charCodeAt(i);
      h1 = Math.imul(h1 ^ c, 16777619) >>> 0;
      h2 = Math.imul(h2 ^ (c + i), 2246822519) >>> 0;
    }
    return h1.toString(16).padStart(8, '0') + h2.toString(16).padStart(8, '0');
  }

  const scopeUrl = new URL('.', location.href).href;
  const scopeHash = hashScope(scopeUrl);
  const ROOT_DIR = 'wasmforge-opfs-v1';
  const BLOBS_DIR = 'blobs';
  const INDEX_FILE = 'index.json';
  const MAX_MIRROR_BYTES = 512 * 1024 * 1024; // cap background mirroring to 512 MB unless more quota is comfortably free
  const SHA1_RE = /^[0-9a-f]{40}$/i;

  const stats = {
    enabled,
    supported,
    scopeHash,
    warmFiles: 0,
    totalFiles: 0,
    warmBytes: 0,
    totalBytes: 0,
    prunedBlobs: 0,
    hits: 0,
    misses: 0,
    storedBlobs: 0,
    mirroredFiles: 0,
    deltaPatchedFiles: 0,
    deltaSavedBytes: 0,
    lastReconcileMs: 0,
    lastError: '',
    tabSlot: 0,
    isPrimaryWriter: true,
    peerTabs: 1,
  };

  let dirsPromise = null;
  let knownHashes = new Set();
  let lastFiles = [];
  let mirrorScheduled = false;

  // Multi-tab lease isolation via SharedWorker (wasm-opfs-broker.js):
  // Only the primary tab prunes obsolete OPFS hashes or mutates index.json, preventing cross-tab OPFS lock races.
  const tabId = 'wf-' + Math.random().toString(36).slice(2, 10);
  let brokerPort = null;
  let brokerHeartbeat = null;
  let leaseReadyPromise = Promise.resolve();
  if (enabled && typeof SharedWorker === 'function') {
    leaseReadyPromise = new Promise((resolve) => {
      let settled = false;
      const done = () => { if (!settled) { settled = true; resolve(); } };
      const timer = setTimeout(done, 400);
      try {
        const worker = new SharedWorker('wasm-opfs-broker.js', { name: 'wasmforge-opfs-broker' });
        brokerPort = worker.port;
        brokerPort.onmessage = (ev) => {
          const msg = ev && ev.data;
          if (msg && msg.type === 'lease' && msg.scopeHash === scopeHash) {
            stats.tabSlot = Number(msg.slotId) || 1;
            stats.isPrimaryWriter = !!msg.isPrimaryWriter;
            stats.peerTabs = Number(msg.peerCount) || 1;
            clearTimeout(timer);
            done();
          }
        };
        brokerPort.start();
        brokerPort.postMessage({ type: 'register', scopeHash, tabId });
        brokerHeartbeat = setInterval(() => {
          try { if (brokerPort) brokerPort.postMessage({ type: 'heartbeat', scopeHash, tabId }); } catch (e) {}
        }, 15000);
        window.addEventListener('pagehide', () => {
          try {
            if (brokerHeartbeat) clearInterval(brokerHeartbeat);
            if (brokerPort) brokerPort.postMessage({ type: 'release', scopeHash, tabId });
          } catch (e) {}
        });
      } catch (e) {
        clearTimeout(timer);
        done();
      }
    });
  }

  async function openDirs() {
    if (!enabled) return null;
    if (!dirsPromise) {
      dirsPromise = (async () => {
        const root = await navigator.storage.getDirectory();
        const cacheRoot = await root.getDirectoryHandle(ROOT_DIR, { create: true });
        const scopeDir = await cacheRoot.getDirectoryHandle(scopeHash, { create: true });
        const blobsDir = await scopeDir.getDirectoryHandle(BLOBS_DIR, { create: true });
        return { cacheRoot, scopeDir, blobsDir };
      })().catch((e) => {
        stats.lastError = String((e && e.message) || e);
        dirsPromise = null;
        return null;
      });
    }
    return dirsPromise;
  }

  async function writeJson(dir, name, data) {
    const handle = await dir.getFileHandle(name, { create: true });
    const writable = await handle.createWritable();
    await writable.write(JSON.stringify(data));
    await writable.close();
  }

  async function hasQuotaFor(bytes) {
    if (!bytes || bytes <= 0) return true;
    try {
      if (navigator.storage && typeof navigator.storage.estimate === 'function') {
        const est = await navigator.storage.estimate();
        if (est && typeof est.quota === 'number' && typeof est.usage === 'number') {
          const free = est.quota - est.usage;
          // Keep at least 2x headroom plus 64 MB free so we never push the origin near eviction
          return free > bytes * 2 + 64 * 1024 * 1024;
        }
      }
    } catch (e) { /* fall through */ }
    return bytes <= 256 * 1024 * 1024;
  }

  function blobName(sha1) {
    return String(sha1).toLowerCase() + '.bin';
  }

  // Applies a WFDP v1 binary delta patch from an existing OPFS base blob into a new target blob,
  // verifying target SHA-1 via WebCrypto before committing into OPFS.
  async function applyWfdpDelta(dirs, baseHash, targetHash, patchEntry) {
    try {
      const baseHandle = await dirs.blobsDir.getFileHandle(blobName(baseHash));
      const baseFile = await baseHandle.getFile();
      if (patchEntry.baseSize && baseFile.size !== patchEntry.baseSize) return false;
      const resp = await fetch(patchEntry.url, { credentials: 'same-origin' });
      if (!resp.ok) return false;
      const patchBuf = new Uint8Array(await resp.arrayBuffer());
      if (patchBuf.byteLength < 64) return false;
      // Check "WFDP" magic + version 1
      if (patchBuf[0] !== 0x57 || patchBuf[1] !== 0x46 || patchBuf[2] !== 0x44 || patchBuf[3] !== 0x50) return false;
      const dv = new DataView(patchBuf.buffer, patchBuf.byteOffset, patchBuf.byteLength);
      if (dv.getUint32(4, true) !== 1) return false;
      const baseSize = Number(dv.getBigUint64(8, true));
      const targetSize = Number(dv.getBigUint64(16, true));
      if (baseFile.size !== baseSize || (patchEntry.targetSize && targetSize !== patchEntry.targetSize)) return false;
      if (!(await hasQuotaFor(targetSize))) return false;

      const baseBytes = new Uint8Array(await baseFile.arrayBuffer());
      const out = new Uint8Array(targetSize);
      let pos = 64;
      let outPos = 0;
      while (pos < patchBuf.byteLength) {
        const op = patchBuf[pos++];
        if (op === 1) { // OP_COPY
          const offset = Number(dv.getBigUint64(pos, true));
          const len = dv.getUint32(pos + 8, true);
          pos += 12;
          if (offset + len > baseBytes.byteLength || outPos + len > targetSize) return false;
          out.set(baseBytes.subarray(offset, offset + len), outPos);
          outPos += len;
        } else if (op === 2) { // OP_INSERT
          const len = dv.getUint32(pos, true);
          pos += 4;
          if (pos + len > patchBuf.byteLength || outPos + len > targetSize) return false;
          out.set(patchBuf.subarray(pos, pos + len), outPos);
          pos += len;
          outPos += len;
        } else {
          return false;
        }
      }
      if (outPos !== targetSize) return false;

      if (window.crypto && crypto.subtle) {
        const dig = await crypto.subtle.digest('SHA-1', out);
        const hex = Array.from(new Uint8Array(dig)).map((b) => b.toString(16).padStart(2, '0')).join('');
        if (hex !== targetHash.toLowerCase()) return false;
      }

      const targetHandle = await dirs.blobsDir.getFileHandle(blobName(targetHash), { create: true });
      const writable = await targetHandle.createWritable();
      await writable.write(out);
      await writable.close();
      stats.deltaPatchedFiles++;
      stats.deltaSavedBytes += Math.max(0, targetSize - (patchEntry.patchBrBytes || patchBuf.byteLength));
      return true;
    } catch (e) {
      stats.lastError = String((e && e.message) || e);
      return false;
    }
  }

  // Reconcile OPFS content-addressed blobs against the build's wasm-cache.json list:
  // 1) Optionally applies WFDP binary delta patches (wasm-delta.json) from existing old blobs before pruning.
  // 2) Keeps every matching sha1 blob untouched and deletes only obsolete hashes from older builds.
  async function reconcile(files) {
    if (!enabled || !Array.isArray(files)) return stats;
    await leaseReadyPromise;
    const t0 = performance.now();
    lastFiles = files.slice();
    const dirs = await openDirs();
    if (!dirs) return stats;

    const wanted = new Map();
    let totalBytes = 0;
    for (const entry of files) {
      if (!entry || typeof entry.url !== 'string' || !SHA1_RE.test(entry.sha1 || '')) continue;
      const hash = entry.sha1.toLowerCase();
      wanted.set(hash, { url: entry.url, size: Number(entry.size) || 0 });
      totalBytes += Number(entry.size) || 0;
    }

    // First inventory existing OPFS blobs (before pruning, so old hashes can serve as delta patch bases!)
    const existing = new Map();
    const invalidNames = [];
    try {
      for await (const [name, handle] of dirs.blobsDir.entries()) {
        if (!handle || handle.kind !== 'file') continue;
        if (!name.endsWith('.bin')) {
          invalidNames.push(name);
          continue;
        }
        const hash = name.slice(0, -4).toLowerCase();
        try {
          const f = await handle.getFile();
          existing.set(hash, f.size);
        } catch (e) {
          invalidNames.push(name);
        }
      }
    } catch (e) {
      stats.lastError = String((e && e.message) || e);
    }

    // Attempt binary delta patching for any missing wanted hash whose baseSha1 is warm in OPFS
    if (existing.size > 0) {
      try {
        const deltaResp = await fetch('wasm-delta.json', { cache: 'no-cache' });
        if (deltaResp.ok) {
          const deltaManifest = await deltaResp.json();
          const patches = (deltaManifest && deltaManifest.patches) || {};
          for (const [targetHash, info] of wanted.entries()) {
            if (existing.has(targetHash)) continue;
            const patch = patches[targetHash];
            if (!patch || !patch.baseSha1 || !patch.url) continue;
            const baseHash = String(patch.baseSha1).toLowerCase();
            if (!existing.has(baseHash)) continue;
            if (await applyWfdpDelta(dirs, baseHash, targetHash, patch)) {
              existing.set(targetHash, info.size);
              console.log(`PAGE OPFS_DELTA_PATCHED ${info.url} (${(patch.patchBrBytes / 1024).toFixed(1)} KiB patch -> ${(info.size / (1024 * 1024)).toFixed(1)} MiB)`);
            }
          }
        }
      } catch (e) { /* wasm-delta.json is optional */ }
    }

    const present = new Map();
    let pruned = 0;
    if (stats.isPrimaryWriter) {
      for (const bad of invalidNames) {
        try { await dirs.blobsDir.removeEntry(bad); pruned++; } catch (e) {}
      }
    }
    for (const [hash, size] of existing.entries()) {
      if (!wanted.has(hash)) {
        if (stats.isPrimaryWriter) {
          try { await dirs.blobsDir.removeEntry(blobName(hash)); pruned++; } catch (e) {}
        }
        continue;
      }
      const expectedSize = wanted.get(hash).size;
      if (expectedSize > 0 && size !== expectedSize) {
        if (stats.isPrimaryWriter) {
          try { await dirs.blobsDir.removeEntry(blobName(hash)); pruned++; } catch (e) {}
        }
        continue;
      }
      present.set(hash, size);
    }

    knownHashes = new Set(present.keys());
    let warmFiles = 0;
    let warmBytes = 0;
    const indexEntries = {};
    for (const [hash, info] of wanted.entries()) {
      if (present.has(hash)) {
        warmFiles++;
        warmBytes += present.get(hash) || info.size;
        indexEntries[info.url] = { sha1: hash, size: present.get(hash) || info.size };
      }
    }

    stats.warmFiles = warmFiles;
    stats.totalFiles = wanted.size;
    stats.warmBytes = warmBytes;
    stats.totalBytes = totalBytes;
    stats.prunedBlobs += pruned;
    stats.storedBlobs = present.size;
    stats.lastReconcileMs = Math.round(performance.now() - t0);

    try {
      await writeJson(dirs.scopeDir, INDEX_FILE, {
        version: 1,
        scope: scopeUrl,
        updatedAt: new Date().toISOString(),
        entries: indexEntries,
      });
    } catch (e) { /* non-fatal */ }

    const mb = (n) => (n / (1024 * 1024)).toFixed(1);
    console.log(`PAGE OPFS_DIFF warm=${warmFiles}/${wanted.size} files (${mb(warmBytes)}/${mb(totalBytes)} MB), pruned=${pruned} old blobs (${stats.lastReconcileMs} ms)`);
    return stats;
  }

  // Returns a streaming Response directly from OPFS if the exact sha1 + size blob is present; null otherwise.
  async function getResponse(url, sha1, expectedSize, contentType) {
    if (!enabled || !SHA1_RE.test(sha1 || '')) return null;
    const hash = sha1.toLowerCase();
    const dirs = await openDirs();
    if (!dirs) return null;
    try {
      const handle = await dirs.blobsDir.getFileHandle(blobName(hash));
      const file = await handle.getFile();
      if (expectedSize && file.size !== expectedSize) {
        stats.misses++;
        return null;
      }
      stats.hits++;
      knownHashes.add(hash);
      const headers = new Headers();
      if (contentType) headers.set('Content-Type', contentType);
      headers.set('Content-Length', String(file.size));
      headers.set('X-WasmForge-Cache', 'opfs-hit');
      return new Response(file.stream(), { status: 200, statusText: 'OK', headers });
    } catch (e) {
      stats.misses++;
      return null;
    }
  }

  // Streams a Response body into OPFS keyed by sha1 (atomic write via createWritable, quota-checked).
  async function putResponse(url, sha1, response, expectedSize) {
    if (!enabled || !response || !response.ok || !response.body || !SHA1_RE.test(sha1 || '')) return false;
    const hash = sha1.toLowerCase();
    if (knownHashes.has(hash)) return true;
    const size = Number(expectedSize) || Number(response.headers.get('Content-Length')) || 0;
    if (!(await hasQuotaFor(size))) return false;
    const dirs = await openDirs();
    if (!dirs) return false;
    try {
      const handle = await dirs.blobsDir.getFileHandle(blobName(hash), { create: true });
      const writable = await handle.createWritable();
      await response.body.pipeTo(writable);
      const saved = await handle.getFile();
      if (expectedSize && saved.size !== expectedSize) {
        await dirs.blobsDir.removeEntry(blobName(hash)).catch(() => {});
        return false;
      }
      knownHashes.add(hash);
      stats.storedBlobs = knownHashes.size;
      stats.mirroredFiles++;
      stats.warmFiles = Math.min(stats.totalFiles || knownHashes.size, stats.warmFiles + 1);
      stats.warmBytes += saved.size;
      return true;
    } catch (e) {
      stats.lastError = String((e && e.message) || e);
      return false;
    }
  }

  // Background post-ready mirroring: copies already-downloaded core startup files (from SW/HTTP cache, zero extra network)
  // into content-addressed OPFS blobs so future visits survive Cache Storage eviction and diff cleanly across releases.
  function schedulePostReadyMirror(files, earlyWasmUrl) {
    if (!enabled || mirrorScheduled || !Array.isArray(files) || !files.length) return;
    mirrorScheduled = true;
    const run = async () => {
      let budgeted = 0;
      // Prioritize the main .wasm binary, prewarm packs, and small startup metadata/tocs
      const candidates = [];
      for (const f of files) {
        if (!f || typeof f.url !== 'string' || !SHA1_RE.test(f.sha1 || '')) continue;
        const hash = f.sha1.toLowerCase();
        if (knownHashes.has(hash)) continue;
        const isWasm = f.url === earlyWasmUrl || /\.wasm$/i.test(f.url);
        const isPrewarm = /WebGPUPrewarm-.*\.json$/i.test(f.url);
        const isMeta = /\.(utoc|json|js)$/i.test(f.url) && (Number(f.size) || 0) <= 32 * 1024 * 1024;
        if (isWasm || isPrewarm || isMeta) {
          candidates.push({ entry: f, priority: isWasm ? 0 : isPrewarm ? 1 : 2 });
        }
      }
      candidates.sort((a, b) => a.priority - b.priority);
      for (const item of candidates) {
        const size = Number(item.entry.size) || 0;
        if (budgeted + size > MAX_MIRROR_BYTES) continue;
        try {
          const resp = await fetch(item.entry.url, { credentials: 'same-origin' });
          if (resp.ok && (await putResponse(item.entry.url, item.entry.sha1, resp, size))) {
            budgeted += size;
          }
        } catch (e) { /* best-effort background mirror */ }
      }
      if (budgeted > 0) {
        console.log(`PAGE OPFS_MIRROR stored ${stats.mirroredFiles} blobs (${(budgeted / (1024 * 1024)).toFixed(1)} MB)`);
      }
    };
    const trigger = () => setTimeout(() => { run().catch(() => {}); }, 2500);
    window.addEventListener('ue-ready', trigger, { once: true });
  }

  async function clear() {
    if (!supported) return;
    try {
      const root = await navigator.storage.getDirectory();
      const cacheRoot = await root.getDirectoryHandle(ROOT_DIR);
      await cacheRoot.removeEntry(scopeHash, { recursive: true });
      knownHashes.clear();
      dirsPromise = null;
      stats.warmFiles = 0;
      stats.warmBytes = 0;
      stats.storedBlobs = 0;
      console.log('PAGE OPFS_CLEARED scope=' + scopeHash);
    } catch (e) { /* directory did not exist */ }
  }

  window.ueOpfsStats = stats;
  window.ueOpfsCache = {
    enabled,
    supported,
    scopeHash,
    stats,
    reconcile,
    getResponse,
    putResponse,
    schedulePostReadyMirror,
    clear,
  };
})();
