// WasmForge Frontend Bridge SDK (wasmforge-bridge.js)
// Clean-room bidirectional JSON & binary messaging API between web apps (Vue, React, Next.js, vanilla JS)
// and Unreal Engine's UWasmWebBridgeSubsystem (Engine/Platforms/Wasm/Plugins/Runtime/WasmWebBridge).
//
// Pre-ready queueing guarantees messages sent before UE boots are delivered automatically in FIFO order
// once UWasmWebBridgeSubsystem::Initialize() attaches.
(() => {
  'use strict';

  const textListeners = new Map();
  const binaryListeners = new Map();
  const pendingText = [];
  const pendingBinary = [];

  let transport = null;
  let readyResolved = false;
  let readyMetadata = null;
  let resolveReady = null;
  const readyPromise = new Promise((resolve) => { resolveReady = resolve; });

  function addListener(map, channel, fn) {
    if (typeof channel !== 'string' || !channel || typeof fn !== 'function') {
      return () => {};
    }
    let set = map.get(channel);
    if (!set) {
      set = new Set();
      map.set(channel, set);
    }
    set.add(fn);
    return () => {
      const current = map.get(channel);
      if (current) {
        current.delete(fn);
        if (!current.size) map.delete(channel);
      }
    };
  }

  function removeListener(map, channel, fn) {
    const set = map.get(channel);
    if (!set) return;
    if (typeof fn === 'function') {
      set.delete(fn);
      if (!set.size) map.delete(channel);
    } else {
      map.delete(channel);
    }
  }

  function safeParseJson(raw) {
    if (typeof raw !== 'string') return raw;
    const trimmed = raw.trim();
    if (!trimmed) return '';
    const first = trimmed[0];
    if (first === '{' || first === '[' || first === '"' || first === '-' || (first >= '0' && first <= '9')
      || trimmed === 'true' || trimmed === 'false' || trimmed === 'null') {
      try { return JSON.parse(trimmed); } catch (e) { /* return raw string */ }
    }
    return raw;
  }

  function toUint8Array(data) {
    if (data instanceof Uint8Array) return data;
    if (ArrayBuffer.isView(data)) return new Uint8Array(data.buffer, data.byteOffset, data.byteLength);
    if (data instanceof ArrayBuffer) return new Uint8Array(data);
    throw new TypeError('wasmforge.sendBinary expects a Uint8Array, TypedArray (e.g. Float32Array), or ArrayBuffer');
  }

  function dispatchListeners(map, channel, arg1, arg2) {
    const specific = map.get(channel);
    if (specific) {
      for (const fn of [...specific]) {
        try { fn(arg1, arg2, channel); } catch (e) { console.error('[wasmforge] listener error on "' + channel + '":', e); }
      }
    }
    const wildcard = map.get('*');
    if (wildcard) {
      for (const fn of [...wildcard]) {
        try { fn(arg1, arg2, channel); } catch (e) { console.error('[wasmforge] wildcard listener error:', e); }
      }
    }
  }

  const bridge = {
    version: '1.0.0',

    get attached() { return !!transport; },
    get ready() { return readyResolved; },
    get pendingCount() { return pendingText.length + pendingBinary.length; },

    /** Subscribe to JSON / text messages from UE on `channel` (use '*' for all channels). Returns an unsubscribe function. */
    on(channel, listener) {
      return addListener(textListeners, channel, listener);
    },

    /** Unsubscribe a listener (or all listeners when `listener` is omitted) from `channel`. */
    off(channel, listener) {
      removeListener(textListeners, channel, listener);
    },

    /** Subscribe to binary Uint8Array buffers from UE on `channel` (use '*' for all channels). Returns an unsubscribe function. */
    onBinary(channel, listener) {
      return addListener(binaryListeners, channel, listener);
    },

    /** Unsubscribe a binary listener from `channel`. */
    offBinary(channel, listener) {
      removeListener(binaryListeners, channel, listener);
    },

    /** Send a JSON-serializable object or string to UE's UWasmWebBridgeSubsystem::OnMessageReceived. */
    send(channel, payload) {
      if (typeof channel !== 'string' || !channel) {
        throw new TypeError('wasmforge.send requires a non-empty string channel');
      }
      const serialized = typeof payload === 'string'
        ? payload
        : JSON.stringify(payload === undefined ? null : payload);
      if (transport && typeof transport['sendText'] === 'function') {
        transport['sendText'](channel, serialized);
      } else {
        pendingText.push([channel, serialized]);
      }
    },

    /** Send a binary payload (Uint8Array, Float32Array, ArrayBuffer) to UE's UWasmWebBridgeSubsystem::OnBinaryReceived. */
    sendBinary(channel, data) {
      if (typeof channel !== 'string' || !channel) {
        throw new TypeError('wasmforge.sendBinary requires a non-empty string channel');
      }
      const u8 = toUint8Array(data);
      if (transport && typeof transport['sendBinary'] === 'function') {
        transport['sendBinary'](channel, u8);
      } else {
        pendingBinary.push([channel, new Uint8Array(u8)]);
      }
    },

    /** Convenience helper to send a Float32Array (e.g. camera pose / bone transforms / telemetry) over sendBinary. */
    sendFloats(channel, values) {
      const f32 = values instanceof Float32Array ? values : new Float32Array(values);
      this.sendBinary(channel, f32);
    },

    /** Resolves when UE calls NotifyWebReady() or dispatches 'ue-ready'. */
    whenReady() {
      return readyPromise;
    },

    /** Internal hooks invoked by WasmWebBridgeSubsystem (bracket-safe for Emscripten Closure). */
    _attach(nextTransport) {
      transport = nextTransport;
      while (pendingText.length && transport && typeof transport['sendText'] === 'function') {
        const [ch, payload] = pendingText.shift();
        transport['sendText'](ch, payload);
      }
      while (pendingBinary.length && transport && typeof transport['sendBinary'] === 'function') {
        const [ch, bytes] = pendingBinary.shift();
        transport['sendBinary'](ch, bytes);
      }
      window.dispatchEvent(new CustomEvent('wasmforge-attached'));
    },

    _detach() {
      transport = null;
      window.dispatchEvent(new CustomEvent('wasmforge-detached'));
    },

    _onEngineMessage(channel, rawPayload) {
      const parsed = safeParseJson(rawPayload);
      dispatchListeners(textListeners, channel, parsed, rawPayload);
      window.dispatchEvent(new CustomEvent('wasmforge-message', {
        detail: { channel, data: parsed, raw: rawPayload },
      }));
      postToParent({ kind: 'message', channel, data: parsed, raw: rawPayload });
    },

    _onEngineBinary(channel, bytes) {
      const u8 = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes);
      dispatchListeners(binaryListeners, channel, u8, u8.buffer);
      window.dispatchEvent(new CustomEvent('wasmforge-binary', {
        detail: { channel, bytes: u8 },
      }));
      const copy = new Uint8Array(u8);
      postToParent({ kind: 'binary', channel, buffer: copy.buffer }, [copy.buffer]);
    },

    _onEngineReady(rawMetadata) {
      const parsed = safeParseJson(rawMetadata || '{}');
      readyMetadata = parsed;
      if (!readyResolved) {
        readyResolved = true;
        if (resolveReady) resolveReady(parsed);
      }
      window.dispatchEvent(new CustomEvent('wasmforge-ready', { detail: parsed }));
      postToParent({ kind: 'ready', metadata: parsed });
    },
  };

  // Transparent same-origin iframe relay for <wasmforge-viewport> host apps (Vue 3 / React 18 / Next.js)
  const inIframe = (() => { try { return typeof window !== 'undefined' && window.parent && window.parent !== window; } catch (e) { return false; } })();
  function postToParent(payload, transfer) {
    if (!inIframe) return;
    try {
      const targetOrigin = (typeof location !== 'undefined' && location.origin && location.origin !== 'null') ? location.origin : '*';
      window.parent.postMessage(Object.assign({ __wasmforge: 1, dir: 'ue->host' }, payload), targetOrigin, transfer || []);
    } catch (e) { /* detached parent */ }
  }

  if (inIframe) {
    window.addEventListener('message', (ev) => {
      try {
        if (typeof location !== 'undefined' && location.origin && location.origin !== 'null' && ev.origin !== location.origin) return;
        const msg = ev.data;
        if (!msg || msg.__wasmforge !== 1 || msg.dir !== 'host->ue') return;
        if (msg.kind === 'text' && typeof msg.channel === 'string') {
          bridge.send(msg.channel, msg.payload);
        } else if (msg.kind === 'binary' && typeof msg.channel === 'string' && msg.buffer) {
          bridge.sendBinary(msg.channel, new Uint8Array(msg.buffer));
        } else if (msg.kind === 'unmount') {
          if (transport) {
            try { bridge.send('__wasmforge.unmount', { reason: msg.reason || 'host-unmount' }); } catch (e) {}
          }
          window.dispatchEvent(new CustomEvent('wasmforge-host-unmount'));
        }
      } catch (e) { /* ignore malformed host message */ }
    });
    // Relay 1 Hz OPFS & WebGPUMemoryGuard telemetry to <wasmforge-viewport> loading/HUD overlays
    setInterval(() => {
      postToParent({
        kind: 'telemetry',
        ready: readyResolved,
        attached: !!transport,
        opfs: window.ueOpfsStats || null,
        memoryGuard: window.ueMemoryGuard || null,
      });
    }, 1000);
  }

  // Live Editor Viewport Camera Sync (?wf-sync=1): subscribes to local preview server SSE stream
  // (/__wasmforge/editor-camera/stream) and forwards poses into UWasmWebBridgeSubsystem ('__wasmforge.editorCamera').
  let cameraSyncSource = null;
  let cameraSyncActive = false;

  function startCameraSync(streamUrl) {
    if (typeof EventSource === 'undefined') return false;
    stopCameraSync();
    const url = streamUrl || '/__wasmforge/editor-camera/stream';
    try {
      cameraSyncSource = new EventSource(url);
      cameraSyncActive = true;
      cameraSyncSource.onmessage = (ev) => {
        if (ev && typeof ev.data === 'string' && ev.data.trim()) {
          try { bridge.send('__wasmforge.editorCamera', ev.data); } catch (e) {}
        }
      };
      cameraSyncSource.onerror = () => {
        // Browser EventSource automatically retries; keep status flag accurate
      };
      console.log('[wasmforge] Editor viewport camera sync listening on ' + url);
      return true;
    } catch (e) {
      cameraSyncActive = false;
      return false;
    }
  }

  function stopCameraSync() {
    if (cameraSyncSource) {
      try { cameraSyncSource.close(); } catch (e) {}
      cameraSyncSource = null;
    }
    cameraSyncActive = false;
  }

  bridge.startCameraSync = startCameraSync;
  bridge.stopCameraSync = stopCameraSync;
  Object.defineProperty(bridge, 'cameraSyncActive', { get() { return cameraSyncActive; } });

  try {
    if (typeof location !== 'undefined' && typeof URLSearchParams !== 'undefined') {
      const qs = new URLSearchParams(location.search || '');
      const syncFlag = (qs.get('wf-sync') || '').toLowerCase();
      if (syncFlag === '1' || syncFlag === 'true') {
        startCameraSync();
      }
    }
  } catch (e) { /* non-browser environment */ }

  // Fallback: if a project doesn't explicitly call NotifyWebReady(), resolve when the engine signals 'ue-ready'
  window.addEventListener('ue-ready', () => {
    if (!readyResolved) {
      readyResolved = true;
      readyMetadata = { source: 'ue-ready' };
      if (resolveReady) resolveReady(readyMetadata);
      postToParent({ kind: 'ready', metadata: readyMetadata });
    }
  }, { once: true });

  window['wasmforge'] = bridge;
})();
