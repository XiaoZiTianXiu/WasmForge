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
    lastReconcileMs: 0,
    lastError: '',
  };

  let dirsPromise = null;
  let knownHashes = new Set();
  let lastFiles = [];
  let mirrorScheduled = false;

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

  // Reconcile OPFS content-addressed blobs against the build's wasm-cache.json list:
  // keeps every matching sha1 blob untouched and deletes only obsolete hashes from older builds.
  async function reconcile(files) {
    if (!enabled || !Array.isArray(files)) return stats;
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

    const present = new Map();
    let pruned = 0;
    try {
      for await (const [name, handle] of dirs.blobsDir.entries()) {
        if (!handle || handle.kind !== 'file') continue;
        if (!name.endsWith('.bin')) {
          try { await dirs.blobsDir.removeEntry(name); pruned++; } catch (e) {}
          continue;
        }
        const hash = name.slice(0, -4).toLowerCase();
        if (!wanted.has(hash)) {
          try { await dirs.blobsDir.removeEntry(name); pruned++; } catch (e) {}
          continue;
        }
        try {
          const f = await handle.getFile();
          const expectedSize = wanted.get(hash).size;
          if (expectedSize > 0 && f.size !== expectedSize) {
            await dirs.blobsDir.removeEntry(name);
            pruned++;
            continue;
          }
          present.set(hash, f.size);
        } catch (e) {
          try { await dirs.blobsDir.removeEntry(name); pruned++; } catch (_) {}
        }
      }
    } catch (e) {
      stats.lastError = String((e && e.message) || e);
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
