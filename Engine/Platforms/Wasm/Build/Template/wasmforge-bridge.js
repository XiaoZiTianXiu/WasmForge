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
    },

    _onEngineBinary(channel, bytes) {
      const u8 = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes);
      dispatchListeners(binaryListeners, channel, u8, u8.buffer);
      window.dispatchEvent(new CustomEvent('wasmforge-binary', {
        detail: { channel, bytes: u8 },
      }));
    },

    _onEngineReady(rawMetadata) {
      const parsed = safeParseJson(rawMetadata || '{}');
      readyMetadata = parsed;
      if (!readyResolved) {
        readyResolved = true;
        if (resolveReady) resolveReady(parsed);
      }
      window.dispatchEvent(new CustomEvent('wasmforge-ready', { detail: parsed }));
    },
  };

  // Fallback: if a project doesn't explicitly call NotifyWebReady(), resolve when the engine signals 'ue-ready'
  window.addEventListener('ue-ready', () => {
    if (!readyResolved) {
      readyResolved = true;
      readyMetadata = { source: 'ue-ready' };
      if (resolveReady) resolveReady(readyMetadata);
    }
  }, { once: true });

  window['wasmforge'] = bridge;
})();
