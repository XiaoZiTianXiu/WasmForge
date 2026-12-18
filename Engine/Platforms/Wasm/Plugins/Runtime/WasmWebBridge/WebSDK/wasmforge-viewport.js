// WasmForge Embeddable Web Component (<wasmforge-viewport>)
// Hosts a staged UE 5.9 Wasm/WebGPU page inside an isolated browsing context (iframe) so SPA route
// switches cleanly release 100% of Wasm linear memory, pthread Workers, and WebGPU Device VRAM.
// Automatically bridges JSON & binary Float32Array messaging over postMessage and displays a
// modern customizable loading shell + live OPFS/MemoryGuard telemetry.

const TEMPLATE_STYLE = `
:host {
  display: block;
  position: relative;
  width: 100%;
  height: 100%;
  min-height: 240px;
  overflow: hidden;
  background: var(--wf-bg, #0e1118);
  border-radius: var(--wf-radius, 0px);
  font-family: system-ui, -apple-system, BlinkMacSystemFont, "Segoe UI", sans-serif;
}
iframe {
  width: 100%;
  height: 100%;
  border: 0;
  display: block;
  background: transparent;
}
.wf-overlay {
  position: absolute;
  inset: 0;
  display: flex;
  flex-direction: column;
  align-items: center;
  justify-content: center;
  gap: 14px;
  background: radial-gradient(circle at 50% 35%, rgba(28, 36, 56, 0.92), rgba(11, 14, 22, 0.97));
  color: #e6ecf8;
  transition: opacity 0.35s ease;
  z-index: 4;
}
.wf-overlay.wf-hidden {
  opacity: 0;
  pointer-events: none;
}
.wf-spinner {
  width: 34px;
  height: 34px;
  border-radius: 50%;
  border: 3px solid rgba(255, 255, 255, 0.14);
  border-top-color: var(--wf-accent, #f0b429);
  animation: wf-spin 0.85s linear infinite;
}
@keyframes wf-spin { to { transform: rotate(360deg); } }
.wf-title {
  font-size: 15px;
  font-weight: 700;
  letter-spacing: 0.02em;
}
.wf-sub {
  font-size: 12px;
  color: #9ba8c2;
  font-variant-numeric: tabular-nums;
}
.wf-hud {
  position: absolute;
  right: 12px;
  bottom: 12px;
  z-index: 5;
  display: none;
  gap: 8px;
  padding: 5px 10px;
  border-radius: 8px;
  background: rgba(11, 14, 22, 0.78);
  border: 1px solid rgba(255, 255, 255, 0.12);
  color: #d7e1f4;
  font-size: 11px;
  font-variant-numeric: tabular-nums;
  pointer-events: none;
}
:host([show-hud]) .wf-hud {
  display: flex;
}
`;

export function buildViewportUrl(baseSrc, attrs = {}) {
  const url = new URL(baseSrc, typeof location !== 'undefined' ? location.href : 'http://localhost/');
  const setIf = (param, val) => {
    if (val !== null && val !== undefined && val !== '') url.searchParams.set(param, String(val));
  };
  if (attrs.tier && attrs.tier !== 'auto') setIf('tier', attrs.tier);
  if (attrs.opfs !== undefined && attrs.opfs !== null && attrs.opfs !== '') setIf('opfs', attrs.opfs);
  if (attrs.memoryGuard !== undefined && attrs.memoryGuard !== null && attrs.memoryGuard !== '') setIf('memguard', attrs.memoryGuard);
  if (attrs.domestic && attrs.domestic !== 'auto') setIf('domestic', attrs.domestic);
  if (attrs.zeroBlack !== undefined && attrs.zeroBlack !== null && attrs.zeroBlack !== '') setIf('zeroblack', attrs.zeroBlack);
  if (attrs.args) setIf('args', attrs.args);
  return url.toString();
}

export class WasmForgeViewportElement extends (typeof HTMLElement !== 'undefined' ? HTMLElement : class {}) {
  static get observedAttributes() {
    return ['src', 'tier', 'opfs', 'memory-guard', 'domestic', 'zero-black', 'args', 'show-hud'];
  }

  constructor() {
    super();
    this._iframe = null;
    this._overlay = null;
    this._statusEl = null;
    this._hudEl = null;
    this._mounted = false;
    this._ready = false;
    this._telemetry = { ready: false, attached: false, opfs: null, memoryGuard: null };
    this._textListeners = new Map();
    this._binaryListeners = new Map();
    this._pendingMessages = [];
    this._resolveReady = null;
    this._readyPromise = new Promise((r) => { this._resolveReady = r; });
    this._onWindowMessage = this._handleWindowMessage.bind(this);
    this._resizeObserver = null;

    if (typeof this.attachShadow === 'function') {
      const root = this.attachShadow({ mode: 'open' });
      const style = document.createElement('style');
      style.textContent = TEMPLATE_STYLE;
      root.appendChild(style);

      const overlay = document.createElement('div');
      overlay.className = 'wf-overlay';
      overlay.innerHTML = `<slot name="loading"><div class="wf-spinner"></div><div class="wf-title">Loading WebGPU Runtime...</div><div class="wf-sub">Initializing WasmForge</div></slot>`;
      this._overlay = overlay;
      this._statusEl = overlay.querySelector('.wf-sub');
      root.appendChild(overlay);

      const hud = document.createElement('div');
      hud.className = 'wf-hud';
      this._hudEl = hud;
      root.appendChild(hud);
    }
  }

  connectedCallback() {
    if (typeof window !== 'undefined') {
      window.addEventListener('message', this._onWindowMessage);
    }
    if (typeof ResizeObserver === 'function' && !this._resizeObserver) {
      this._resizeObserver = new ResizeObserver(() => {
        if (this._iframe && this._iframe.contentWindow) {
          try { this._iframe.contentWindow.dispatchEvent(new Event('resize')); } catch (e) {}
        }
      });
      this._resizeObserver.observe(this);
    }
    if (this.getAttribute('src') && !this._mounted) {
      this.mount();
    }
  }

  disconnectedCallback() {
    this.unmount('disconnected');
  }

  attributeChangedCallback(name, oldVal, newVal) {
    if (oldVal === newVal) return;
    if (name === 'src' && this.isConnected && newVal) {
      this.unmount('src-changed');
      this.mount();
    }
  }

  mount() {
    const src = this.getAttribute('src');
    if (!src || !this.shadowRoot) return;
    if (this._mounted) return;
    this._mounted = true;
    this._ready = false;
    this._readyPromise = new Promise((r) => { this._resolveReady = r; });
    if (this._overlay) this._overlay.classList.remove('wf-hidden');

    const fullUrl = buildViewportUrl(src, {
      tier: this.getAttribute('tier'),
      opfs: this.getAttribute('opfs'),
      memoryGuard: this.getAttribute('memory-guard'),
      domestic: this.getAttribute('domestic'),
      zeroBlack: this.getAttribute('zero-black'),
      args: this.getAttribute('args'),
    });

    const iframe = document.createElement('iframe');
    iframe.src = fullUrl;
    iframe.setAttribute('allow', 'cross-origin-isolated; autoplay; fullscreen; gamepad; pointer-lock; clipboard-read; clipboard-write');
    iframe.setAttribute('allowfullscreen', '');
    iframe.addEventListener('load', () => {
      this._flushPending();
    });
    this._iframe = iframe;
    this.shadowRoot.insertBefore(iframe, this._overlay);
  }

  /** Cleanly unmounts the iframe browsing context so the browser immediately frees Wasm RAM, Workers, and WebGPU VRAM. */
  unmount(reason = 'unmount') {
    if (typeof window !== 'undefined' && reason === 'disconnected') {
      window.removeEventListener('message', this._onWindowMessage);
    }
    if (this._resizeObserver && reason === 'disconnected') {
      this._resizeObserver.disconnect();
      this._resizeObserver = null;
    }
    if (this._iframe) {
      try {
        this._postToIframe({ kind: 'unmount', reason });
      } catch (e) {}
      try {
        this._iframe.src = 'about:blank';
        this._iframe.remove();
      } catch (e) {}
      this._iframe = null;
    }
    this._mounted = false;
    this._ready = false;
    this._pendingMessages.length = 0;
  }

  get ready() { return this._ready; }
  getTelemetry() { return this._telemetry; }
  whenReady() { return this._readyPromise; }

  on(channel, listener) {
    let set = this._textListeners.get(channel);
    if (!set) { set = new Set(); this._textListeners.set(channel, set); }
    set.add(listener);
    return () => { set.delete(listener); if (!set.size) this._textListeners.delete(channel); };
  }

  off(channel, listener) {
    const set = this._textListeners.get(channel);
    if (!set) return;
    if (listener) { set.delete(listener); if (!set.size) this._textListeners.delete(channel); }
    else this._textListeners.delete(channel);
  }

  onBinary(channel, listener) {
    let set = this._binaryListeners.get(channel);
    if (!set) { set = new Set(); this._binaryListeners.set(channel, set); }
    set.add(listener);
    return () => { set.delete(listener); if (!set.size) this._binaryListeners.delete(channel); };
  }

  send(channel, payload) {
    const msg = { kind: 'text', channel, payload };
    if (this._iframe && this._iframe.contentWindow) this._postToIframe(msg);
    else this._pendingMessages.push(msg);
  }

  sendBinary(channel, data) {
    const u8 = data instanceof Uint8Array
      ? new Uint8Array(data)
      : ArrayBuffer.isView(data)
        ? new Uint8Array(data.buffer.slice(data.byteOffset, data.byteOffset + data.byteLength))
        : new Uint8Array(data);
    const msg = { kind: 'binary', channel, buffer: u8.buffer };
    if (this._iframe && this._iframe.contentWindow) this._postToIframe(msg, [u8.buffer]);
    else this._pendingMessages.push(msg);
  }

  sendFloats(channel, values) {
    const f32 = values instanceof Float32Array ? values : new Float32Array(values);
    this.sendBinary(channel, f32);
  }

  _targetOrigin() {
    const attr = this.getAttribute('allow-origin');
    if (attr) return attr;
    try { return new URL(this._iframe.src, location.href).origin; } catch (e) { return '*'; }
  }

  _postToIframe(payload, transfer) {
    if (!this._iframe || !this._iframe.contentWindow) return;
    this._iframe.contentWindow.postMessage(
      Object.assign({ __wasmforge: 1, dir: 'host->ue' }, payload),
      this._targetOrigin(),
      transfer || []
    );
  }

  _flushPending() {
    while (this._pendingMessages.length && this._iframe && this._iframe.contentWindow) {
      const msg = this._pendingMessages.shift();
      this._postToIframe(msg, msg.buffer ? [msg.buffer] : []);
    }
  }

  _handleWindowMessage(ev) {
    if (!this._iframe || ev.source !== this._iframe.contentWindow) return;
    const msg = ev.data;
    if (!msg || msg.__wasmforge !== 1 || msg.dir !== 'ue->host') return;

    if (msg.kind === 'ready') {
      this._ready = true;
      if (this._overlay) this._overlay.classList.add('wf-hidden');
      if (this._resolveReady) this._resolveReady(msg.metadata || {});
      this.dispatchEvent(new CustomEvent('wasmforge-ready', { detail: msg.metadata || {} }));
      return;
    }

    if (msg.kind === 'message') {
      const dispatch = (set) => {
        if (!set) return;
        for (const fn of [...set]) { try { fn(msg.data, msg.raw, msg.channel); } catch (e) { console.error(e); } }
      };
      dispatch(this._textListeners.get(msg.channel));
      dispatch(this._textListeners.get('*'));
      this.dispatchEvent(new CustomEvent('wasmforge-message', { detail: { channel: msg.channel, data: msg.data, raw: msg.raw } }));
      return;
    }

    if (msg.kind === 'binary' && msg.buffer) {
      const u8 = new Uint8Array(msg.buffer);
      const dispatch = (set) => {
        if (!set) return;
        for (const fn of [...set]) { try { fn(u8, u8.buffer, msg.channel); } catch (e) { console.error(e); } }
      };
      dispatch(this._binaryListeners.get(msg.channel));
      dispatch(this._binaryListeners.get('*'));
      this.dispatchEvent(new CustomEvent('wasmforge-binary', { detail: { channel: msg.channel, bytes: u8 } }));
      return;
    }

    if (msg.kind === 'telemetry') {
      this._telemetry = msg;
      if (this._statusEl && !this._ready && msg.opfs && msg.opfs.totalFiles > 0) {
        const pct = Math.round((msg.opfs.warmFiles / msg.opfs.totalFiles) * 100);
        this._statusEl.textContent = `OPFS cache warm: ${msg.opfs.warmFiles}/${msg.opfs.totalFiles} files (${pct}%)`;
      }
      if (this._hudEl && msg.memoryGuard) {
        const mg = msg.memoryGuard;
        this._hudEl.textContent = `Guard:${mg.state} | VRAM ${mg.vramTotalMB}/${mg.vramBudgetMB}MB | Heap ${mg.heapUsedMB}MB | SP ${mg.screenPercentage}%`;
      }
      this.dispatchEvent(new CustomEvent('wasmforge-telemetry', { detail: msg }));
    }
  }
}

export function registerWasmForgeViewport(tagName = 'wasmforge-viewport') {
  if (typeof customElements !== 'undefined' && !customElements.get(tagName)) {
    customElements.define(tagName, WasmForgeViewportElement);
  }
}

registerWasmForgeViewport();
