// Copyright Epic Games, Inc. All Rights Reserved.
// Emscripten JS bridge for WasmWebBrowser (2D DOM iframe overlay + 3D zero-readback WebGPU VideoFrame upload).
addToLibrary({
  $WasmWebBrowser: {
    polled: new Map(),
    pendingEventJson: new Map(),
    heap32: function() {
      if (typeof wasmMemory !== 'undefined' && typeof HEAP32 !== 'undefined' && HEAP32.buffer !== wasmMemory.buffer) {
        return new Int32Array(wasmMemory.buffer);
      }
      return HEAP32;
    },
    factory: function createWasmWebBrowser(env) {
      const views = new Map();
      const frames = new Map();
      let nextView = 1, nextFrame = 1, nextCallId = 1;
      let overlayRoot = null;
      let globalMessageListener = null;
      const config = () => env.config() || {};
      const isCurrent = (v, generation) => views.has(v.id) && v.generation === generation;

      function enqueueEvent(v, evt) {
        if (!v || v.closed) return;
        if (v.events.length >= 256) v.events.shift();
        v.events.push(evt);
      }

      function ensureOverlayRoot() {
        if (overlayRoot && overlayRoot.isConnected !== false) return overlayRoot;
        const doc = env.document;
        if (!doc || !doc.body || typeof doc.createElement !== 'function') return null;
        let root = typeof doc.getElementById === 'function' ? doc.getElementById('ue-webbrowser-overlay-root') : null;
        if (!root) {
          root = doc.createElement('div');
          root.id = 'ue-webbrowser-overlay-root';
          if (root.style) {
            root.style.cssText = 'position:fixed;left:0;top:0;width:0;height:0;overflow:visible;pointer-events:none;z-index:5;';
          }
          doc.body.appendChild(root);
        }
        overlayRoot = root;
        return overlayRoot;
      }

      function ensureGlobalMessageListener() {
        if (globalMessageListener || typeof env.addEventListener !== 'function') return;
        globalMessageListener = (event) => {
          if (!event || !event.data || typeof event.data !== 'object') return;
          const data = event.data;
          if ((data['channel'] !== 'wasm-overlay' && data['channel'] !== 'ue-webbrowser') || data['type'] !== 'broadcast') return;
          for (const v of views.values()) {
            if (v.iframe && v.iframe.contentWindow && event.source === v.iframe.contentWindow) {
              const cbId = typeof data['callbackId'] === 'string' ? data['callbackId'] : '';
              const callId = cbId ? ('ext_' + (nextCallId++) + '_' + cbId) : ('call_' + (nextCallId++));
              if (cbId) {
                v.pendingCalls.set(callId, {
                  'resolve': (res) => {
                    try {
                      v.iframe?.contentWindow?.['__wasmInvokeInterface']?.(cbId, JSON.stringify(res === undefined ? null : res));
                    } catch (_) {}
                  },
                  'reject': () => {}
                });
              }
              const payload = data['data'];
              enqueueEvent(v, {
                'type': 'uobject-call',
                'callId': callId,
                'object': 'interface',
                'method': String(data['name'] || ''),
                'args': [payload === undefined || payload === null ? '' : (typeof payload === 'string' ? payload : JSON.stringify(payload))]
              });
              break;
            }
          }
        };
        env.addEventListener('message', globalMessageListener);
      }

      function resolveUrlTarget(rawUrl, options) {
        if (typeof rawUrl !== 'string' || rawUrl.length > 8192) throw new Error('Invalid target URL');
        const trimmed = rawUrl.trim();
        if (!trimmed || trimmed === 'about:blank') {
          return { 'effectiveUrl': 'about:blank', 'sameOrigin': true, 'proxied': false, 'isSpecial': true };
        }
        const locHref = env.location?.href || env.document?.location?.href || '';
        const locOrigin = env.location?.origin || env.document?.location?.origin || '';
        const target = locHref ? new URL(trimmed, locHref) : new URL(trimmed);
        if (!['http:', 'https:'].includes(target.protocol) || target.username || target.password) {
          throw new Error('Invalid target URL');
        }
        const sameOrigin = !!(locOrigin && target.origin === locOrigin);
        const rawPrefix = options['proxyPrefix'] === undefined
          ? '/wasm-proxy/'
          : (typeof options['proxyPrefix'] === 'string' ? options['proxyPrefix'].trim() : '');
        if (!sameOrigin && rawPrefix) {
          const prefix = rawPrefix.endsWith('/') ? rawPrefix : (rawPrefix + '/');
          if (target.pathname.startsWith(prefix)) {
            return { 'effectiveUrl': target.href, 'sameOrigin': true, 'proxied': true, 'isSpecial': false };
          }
          const proto = target.protocol.slice(0, -1);
          const proxiedPath = prefix + proto + '/' + target.host + target.pathname + target.search + target.hash;
          return { 'effectiveUrl': proxiedPath, 'sameOrigin': true, 'proxied': true, 'isSpecial': false };
        }
        return { 'effectiveUrl': target.href, 'sameOrigin': sameOrigin, 'proxied': false, 'isSpecial': false };
      }

      function callBoundMethod(v, objectName, methodName, args) {
        return new Promise((resolve, reject) => {
          if (v.closed) { reject(new Error('Browser closed')); return; }
          const callId = 'call_' + (nextCallId++);
          v.pendingCalls.set(callId, { 'resolve': resolve, 'reject': reject });
          enqueueEvent(v, {
            'type': 'uobject-call',
            'callId': callId,
            'object': objectName,
            'method': methodName,
            'args': args
          });
        });
      }

      function injectBindings(v) {
        if (!v.iframe) return;
        let win = null;
        try { win = v.iframe.contentWindow; } catch (_) { win = null; }
        if (!win) return;
        try {
          if (!win['ue'] || typeof win['ue'] !== 'object') win['ue'] = {};
          const ue = win['ue'];
          const nativeBroadcast = (name, data, callbackId) => {
            const payload = (data === undefined || data === null) ? '' : (typeof data === 'string' ? data : JSON.stringify(data));
            const cb = typeof callbackId === 'string' ? callbackId : '';
            const callId = 'call_' + (nextCallId++);
            if (cb) {
              v.pendingCalls.set(callId, {
                'resolve': (res) => {
                  try {
                    const fn = win['ue']?.['interface']?.[cb] || win['__wasmInvokeInterface'];
                    if (typeof fn === 'function') fn(res);
                  } catch (_) {}
                },
                'reject': () => {}
              });
            }
            enqueueEvent(v, {
              'type': 'uobject-call',
              'callId': callId,
              'object': 'interface',
              'method': String(name || ''),
              'args': [payload]
            });
          };
          if (!ue['interface'] || typeof ue['interface'] !== 'object') {
            ue['interface'] = { 'broadcast': nativeBroadcast };
          } else if (typeof ue['interface']['broadcast'] !== 'function') {
            ue['interface']['broadcast'] = nativeBroadcast;
          }
          if (typeof win['ue4'] !== 'function') {
            win['ue4'] = (name, data, callback) => {
              if (typeof name !== 'string') return;
              if (typeof data === 'function') { callback = data; data = null; }
              const callId = 'call_' + (nextCallId++);
              if (typeof callback === 'function') {
                v.pendingCalls.set(callId, { 'resolve': callback, 'reject': () => {} });
              }
              enqueueEvent(v, {
                'type': 'uobject-call',
                'callId': callId,
                'object': 'interface',
                'method': name,
                'args': [data === undefined || data === null ? '' : (typeof data === 'string' ? data : JSON.stringify(data))]
              });
            };
          }
          for (const [lowerName, entry] of v.bindings.entries()) {
            const targetObj = {};
            const methods = Array.isArray(entry.methods) ? entry.methods : [];
            for (let i = 0; i < methods.length; ++i) {
              const m = String(methods[i]);
              const fn = (...args) => callBoundMethod(v, lowerName, m, args);
              targetObj[m] = fn;
              targetObj[m.toLowerCase()] = fn;
            }
            ue[lowerName] = targetObj;
            if (entry.rawName && entry.rawName !== lowerName) {
              ue[entry.rawName] = targetObj;
            }
          }
        } catch (_) {
          // Cross-origin frame: cannot mutate contentWindow directly.
        }
      }

      function executeScriptInIframe(v, script) {
        if (!v.iframe || typeof script !== 'string') return false;
        if (v.state === 'loading') {
          if (v.pendingScripts.length < 128) v.pendingScripts.push(script);
          return true;
        }
        try {
          const win = v.iframe.contentWindow;
          if (!win) return false;
          if (typeof win['__wasmExecuteScript'] === 'function') {
            win['__wasmExecuteScript'](script);
          } else if (typeof win['eval'] === 'function') {
            win['eval'](script);
          } else {
            return false;
          }
          v.domDirty = true;
          return true;
        } catch (_) {
          try {
            v.iframe.contentWindow?.postMessage({ 'channel': 'ue-webbrowser', 'type': 'eval', 'script': script }, '*');
            return true;
          } catch (_) {
            return false;
          }
        }
      }

      function updateOverlayElementStyle(v) {
        const iframe = v.iframe;
        if (!iframe || !iframe.style) return;
        if (v.surface !== 'dom-iframe') {
          iframe.style.cssText = 'position:fixed;left:-99999px;top:-99999px;width:' + v.width + 'px;height:' + v.height + 'px;border:0;opacity:0;pointer-events:none;';
          return;
        }
        const ov = v.overlay;
        const doc = env.document;
        const canvas = doc && typeof doc.getElementById === 'function'
          ? (doc.getElementById('canvas') || (typeof doc.querySelector === 'function' ? doc.querySelector('canvas') : null))
          : null;
        let scaleX = 1 / (ov.dpr || env.devicePixelRatio || 1);
        let scaleY = scaleX;
        let originX = 0;
        let originY = 0;
        if (canvas && typeof canvas.getBoundingClientRect === 'function' && canvas.width > 0 && canvas.height > 0) {
          const rect = canvas.getBoundingClientRect();
          if (rect && rect.width > 0 && rect.height > 0) {
            scaleX = rect.width / canvas.width;
            scaleY = rect.height / canvas.height;
            originX = rect.left;
            originY = rect.top;
          }
        }
        const cssLeft = originX + ov.x * scaleX;
        const cssTop = originY + ov.y * scaleY;
        const cssW = Math.max(1, ov.width * scaleX);
        const cssH = Math.max(1, ov.height * scaleY);
        const show = !!(ov.visible && !v.disabled && ov.width >= 1 && ov.height >= 1);
        iframe.style.position = 'fixed';
        iframe.style.left = '0px';
        iframe.style.top = '0px';
        iframe.style.margin = '0';
        iframe.style.padding = '0';
        iframe.style.border = '0';
        iframe.style.opacity = '1';
        iframe.style.transformOrigin = '0 0';
        iframe.style.background = v.transparent ? 'transparent' : '#ffffff';
        iframe.style.width = cssW.toFixed(2) + 'px';
        iframe.style.height = cssH.toFixed(2) + 'px';
        iframe.style.transform = 'translate3d(' + cssLeft.toFixed(2) + 'px,' + cssTop.toFixed(2) + 'px,0)';
        iframe.style.display = show ? 'block' : 'none';
        iframe.style.pointerEvents = show ? 'auto' : 'none';
      }

      function audioState(v, state) {
        if (v.audioState === state) return;
        v.audioState = state;
        try { config()['onAudioStateChanged']?.({ 'viewId': v.id, 'state': state }); } catch (_) {}
      }

      function playAudio(v) {
        if (!v.audio || v.disabled || v.audioState === 'playing' || v.audioState === 'starting') return;
        const generation = v.generation, attempt = ++v.audioAttempt;
        audioState(v, 'starting');
        // Called synchronously from trusted gestures, before transient activation expires.
        v.audio.play().then(() => {
          if (isCurrent(v, generation) && v.audioAttempt === attempt) audioState(v, 'playing');
        }).catch((error) => {
          if (isCurrent(v, generation) && v.audioAttempt === attempt)
            audioState(v, error?.name === 'NotAllowedError' ? 'blocked' : 'error');
        });
      }

      function clearFrame(v) {
        if (v.frame) v.frame.close();
        v.frame = null;
        if (v.token) release(v.token);
        v.capturedVideoSerial = -1;
      }

      function cleanupIframe(v) {
        if (v.mutationObserver) {
          try { v.mutationObserver.disconnect(); } catch (_) {}
          v.mutationObserver = null;
        }
        if (v.elementVideo) {
          try { v.elementVideo.pause(); } catch (_) {}
          try {
            const stream = v.elementVideo.srcObject;
            if (stream && typeof stream.getTracks === 'function') {
              stream.getTracks().forEach((t) => { try { t.stop(); } catch (_) {} });
            }
          } catch (_) {}
          v.elementVideo.srcObject = null;
          v.elementVideo = null;
        }
        v.elementCaptureTried = false;
        v.elementCaptureActive = false;
        v.compositeCanvas = null;
        v.compositeCtx = null;
        v.compositeFrameDirty = false;
        v.serializing = false;
        if (v.iframe) {
          try { v.iframe.onload = null; v.iframe.onerror = null; } catch (_) {}
          try { v.iframe.src = 'about:blank'; } catch (_) {}
          try { v.iframe.remove?.(); } catch (_) {
            try { v.iframe.parentNode?.removeChild(v.iframe); } catch (_) {}
          }
          v.iframe = null;
        }
      }

      function dispose(v, keepBindings = true) {
        ++v.generation;
        v.abort?.abort(); v.abort = null;
        clearTimeout(v.timeout); clearTimeout(v.disconnectTimer);
        if (v.raf) env.cancelAnimationFrame(v.raf);
        v.raf = 0;
        clearFrame(v);
        cleanupIframe(v);
        if (v.video) {
          if (v.videoCallback !== null) v.video.cancelVideoFrameCallback?.(v.videoCallback);
          v.videoCallback = null;
          v.video.pause(); v.video.srcObject = null; v.video = null;
        }
        if (v.audio) { v.audio.pause(); v.audio.srcObject = null; v.audio = null; }
        if (v.audioGesture) {
          for (const evName of ['pointerdown', 'keydown', 'click']) env.document.removeEventListener(evName, v.audioGesture, true);
          v.audioGesture = null;
        }
        if (v.audioState) audioState(v, 'closed');
        if (v.peer) { v.peer.close(); v.peer = null; }
        v.channel = null;
        const provider = v.provider; v.provider = null;
        try { Promise.resolve(provider?.['close']?.()).catch(() => {}); } catch (_) { /* teardown must continue */ }
        const remote = v.remote; v.remote = null;
        try { Promise.resolve(remote?.['close']?.()).catch(() => {}); } catch (_) {}
        if (!keepBindings) {
          for (const pending of v.pendingCalls.values()) {
            try { pending['reject'](new Error('Browser closed')); } catch (_) {}
          }
          v.pendingCalls.clear();
          v.bindings.clear();
          v.pendingScripts.length = 0;
        }
      }

      function fail(v, message) {
        dispose(v); v.state = 'error'; v.error = message;
        env.log('[WasmWebBrowser] ' + message); // Never log target URLs, SDP or credentials.
      }

      function ensureCompositeCanvas(v, w, h) {
        if (!v.compositeCanvas && env.document && typeof env.document.createElement === 'function') {
          v.compositeCanvas = env.document.createElement('canvas');
        }
        if (!v.compositeCanvas) return null;
        if (v.compositeCanvas.width !== w) v.compositeCanvas.width = w;
        if (v.compositeCanvas.height !== h) v.compositeCanvas.height = h;
        if (!v.compositeCtx && typeof v.compositeCanvas.getContext === 'function') {
          v.compositeCtx = v.compositeCanvas.getContext('2d');
        }
        return v.compositeCanvas;
      }

      function findFastCanvasSource(v, doc) {
        if (!doc || typeof doc.querySelector !== 'function') return null;
        const explicit = doc.querySelector('canvas[data-ue-surface]');
        if (explicit && explicit.width > 0 && explicit.height > 0) {
          return { 'canvas': explicit, 'multi': false };
        }
        const list = typeof doc.querySelectorAll === 'function' ? Array.from(doc.querySelectorAll('canvas')) : [];
        const valid = list.filter((c) => c && c.width > 0 && c.height > 0);
        if (!valid.length) return null;
        if (valid.length === 1) {
          const c = valid[0];
          const children = doc.body?.children ? doc.body.children.length : 1;
          const textLen = typeof doc.body?.innerText === 'string' ? doc.body.innerText.trim().length : 0;
          const coversMost = (c.width >= v.width * 0.8 && c.height >= v.height * 0.8);
          if (children <= 2 || textLen === 0 || coversMost) {
            return { 'canvas': c, 'multi': false };
          }
        } else if (doc.body?.innerText?.trim?.().length === 0) {
          return { 'canvases': valid, 'multi': true };
        }
        return null;
      }

      async function tryStartRestrictionTarget(v, doc, generation) {
        if (v.elementCaptureTried) return;
        v.elementCaptureTried = true;
        const rt = env.RestrictionTarget || globalThis['RestrictionTarget'];
        const targetEl = doc?.documentElement || doc?.body;
        if (!rt || typeof rt['from'] !== 'function' || !targetEl) return;
        try {
          let stream = null;
          const preStream = config()['elementCaptureStream'];
          if (typeof preStream === 'function') {
            stream = await preStream({ 'viewId': v.id, 'element': targetEl, 'signal': v.abort?.signal });
          } else if (preStream && typeof preStream.getVideoTracks === 'function') {
            stream = preStream;
          } else if (typeof targetEl['captureStream'] === 'function') {
            stream = targetEl['captureStream'](v.fps);
          } else if (config()['allowElementCapturePrompt'] === true && env.navigator?.userActivation?.isActive && typeof env.navigator?.mediaDevices?.getDisplayMedia === 'function') {
            stream = await env.navigator.mediaDevices.getDisplayMedia({ 'video': true, 'preferCurrentTab': true });
          }
          if (!stream || !isCurrent(v, generation)) {
            stream?.getTracks?.().forEach((t) => { try { t.stop(); } catch (_) {} });
            return;
          }
          const tracks = typeof stream.getVideoTracks === 'function' ? stream.getVideoTracks() : [];
          const track = tracks[0];
          if (!track) return;
          const target = await rt['from'](targetEl);
          if (!isCurrent(v, generation)) {
            tracks.forEach((t) => { try { t.stop(); } catch (_) {} });
            return;
          }
          if (typeof track['restrictTo'] === 'function') {
            await track['restrictTo'](target);
          }
          if (!isCurrent(v, generation)) {
            tracks.forEach((t) => { try { t.stop(); } catch (_) {} });
            return;
          }
          const video = env.document.createElement('video');
          video.muted = true; video.playsInline = true; video.autoplay = true;
          video.srcObject = stream;
          v.elementVideo = video;
          v.elementCaptureActive = true;
          await video.play?.().catch(() => {});
        } catch (_) {
          v.elementCaptureActive = false;
        }
      }

      function collectSameOriginStyles(doc) {
        let css = '';
        try {
          const sheets = doc.styleSheets;
          if (!sheets) return '';
          for (let i = 0; i < sheets.length; ++i) {
            try {
              const rules = sheets[i]?.cssRules;
              if (!rules) continue;
              for (let j = 0; j < rules.length; ++j) {
                css += rules[j].cssText + '\n';
              }
            } catch (_) {}
          }
        } catch (_) {}
        return css;
      }

      function serializeDomToComposite(v, doc, generation, now) {
        if (v.serializing || !doc?.documentElement) return;
        const SerializerCtor = env.XMLSerializer || globalThis['XMLSerializer'];
        const ImgCtor = env.Image || globalThis['Image'];
        if (typeof SerializerCtor !== 'function') return;
        const canvas = ensureCompositeCanvas(v, v.width, v.height);
        if (!canvas || !v.compositeCtx) return;
        v.serializing = true;
        v.lastDomSerialize = now;
        v.domDirty = false;
        try {
          const clone = doc.documentElement.cloneNode(true);
          if (typeof clone.setAttribute === 'function') {
            clone.setAttribute('xmlns', 'http://www.w3.org/1999/xhtml');
          }
          if (typeof clone.querySelectorAll === 'function') {
            const scripts = clone.querySelectorAll('script');
            for (let i = 0; i < scripts.length; ++i) scripts[i].remove?.();
            const origControls = doc.querySelectorAll ? doc.querySelectorAll('input, textarea, select') : [];
            const clonedControls = clone.querySelectorAll('input, textarea, select');
            for (let i = 0; i < clonedControls.length && i < origControls.length; ++i) {
              const orig = origControls[i];
              const dst = clonedControls[i];
              if (typeof orig.value === 'string') {
                dst.setAttribute?.('value', orig.value);
                if (dst.tagName === 'TEXTAREA') dst.textContent = orig.value;
              }
              if (orig.checked) dst.setAttribute?.('checked', '');
              else dst.removeAttribute?.('checked');
            }
            const origCanvases = doc.querySelectorAll ? doc.querySelectorAll('canvas') : [];
            const clonedCanvases = clone.querySelectorAll('canvas');
            for (let i = 0; i < clonedCanvases.length && i < origCanvases.length; ++i) {
              try {
                const dataUrl = origCanvases[i].toDataURL();
                const imgEl = doc.createElement('img');
                imgEl.src = dataUrl;
                imgEl.width = origCanvases[i].width;
                imgEl.height = origCanvases[i].height;
                imgEl.style.cssText = origCanvases[i].style?.cssText || '';
                clonedCanvases[i].replaceWith?.(imgEl);
              } catch (_) {}
            }
          }
          const cssText = collectSameOriginStyles(doc);
          if (cssText && typeof doc.createElement === 'function') {
            const styleEl = doc.createElement('style');
            styleEl.textContent = cssText;
            const head = clone.querySelector?.('head') || clone;
            head.appendChild?.(styleEl);
          }
          const xhtml = new SerializerCtor().serializeToString(clone);
          const svg = '<svg xmlns="http://www.w3.org/2000/svg" width="' + v.width + '" height="' + v.height + '">' +
            '<foreignObject width="100%" height="100%">' + xhtml + '</foreignObject></svg>';
          const svgUrl = 'data:image/svg+xml;charset=utf-8,' + encodeURIComponent(svg);
          const img = typeof ImgCtor === 'function' ? new ImgCtor() : env.document.createElement('img');
          img.onload = () => {
            v.serializing = false;
            if (!isCurrent(v, generation)) return;
            try {
              v.compositeCtx.clearRect(0, 0, v.width, v.height);
              v.compositeCtx.drawImage(img, 0, 0, v.width, v.height);
              v.compositeFrameDirty = true;
            } catch (_) {
              if (!v.taintedWarned) {
                v.taintedWarned = true;
                env.log('[WasmWebBrowser] Warning: cross-origin tainted resource in DOM fallback');
              }
            }
          };
          img.onerror = () => { v.serializing = false; };
          img.src = svgUrl;
        } catch (_) {
          v.serializing = false;
        }
      }

      function capture(v, generation) {
        if (!isCurrent(v, generation)) return;
        v.raf = env.requestAnimationFrame(() => capture(v, generation));
        if (v.disabled || v.token || env.document.hidden) return;
        const now = env.now();
        if (now - v.lastCapture < 1000 / v.fps) return;

        if (v.backend === 'iframe-3d') {
          let doc = null;
          try { doc = v.iframe?.contentDocument || null; } catch (_) { doc = null; }
          if (!doc) return;
          let source = null;
          const fast = findFastCanvasSource(v, doc);
          if (fast) {
            if (fast['multi']) {
              const comp = ensureCompositeCanvas(v, v.width, v.height);
              if (comp && v.compositeCtx) {
                v.compositeCtx.clearRect(0, 0, v.width, v.height);
                for (let i = 0; i < fast['canvases'].length; ++i) {
                  try { v.compositeCtx.drawImage(fast['canvases'][i], 0, 0); } catch (_) {}
                }
                source = comp;
              }
            } else {
              source = fast['canvas'];
            }
          } else if (v.elementCaptureActive && v.elementVideo && v.elementVideo.readyState >= 2) {
            source = v.elementVideo;
          } else {
            if (!v.elementCaptureTried) void tryStartRestrictionTarget(v, doc, generation);
            if (v.domDirty || (now - v.lastDomSerialize >= 1000 / v.fps && v.hasCssAnimations)) {
              serializeDomToComposite(v, doc, generation, now);
            }
            if (v.compositeFrameDirty && v.compositeCanvas) {
              source = v.compositeCanvas;
            }
          }
          if (!source) return;
          try {
            const frame = new env.VideoFrame(source, { 'timestamp': Math.round(now * 1000) });
            if (!frame.displayWidth || !frame.displayHeight || frame.displayWidth > 4096 || frame.displayHeight > 4096) {
              frame.close(); throw new Error('size');
            }
            if (v.frame) v.frame.close();
            v.frame = frame; v.lastCapture = now; v.compositeFrameDirty = false;
            v.state = 'completed'; v.error = '';
          } catch (_) {
            if (!v.taintedWarned) {
              v.taintedWarned = true;
              env.log('[WasmWebBrowser] Warning: 3D iframe source is tainted or unavailable');
            }
            if (v.mode === 'auto' && typeof config()['remote'] === 'function') {
              void navigate(v, v.url, true);
            }
          }
          return;
        }

        const source = v.provider?.['source'] || v.video;
        if (!source || (v.video && v.video.readyState < 2)) return;
        // A congested video may present one frame while the game keeps ticking.
        // Keep the existing texture instead of repeatedly uploading that frame.
        if (v.video && v.videoCallback !== null && v.videoSerial === v.capturedVideoSerial) return;
        try {
          const frame = new env.VideoFrame(source, { timestamp: Math.round(now * 1000) });
          if (!frame.displayWidth || !frame.displayHeight || frame.displayWidth > 4096 || frame.displayHeight > 4096) {
            frame.close(); throw new Error('size');
          }
          if (v.frame) v.frame.close();
          v.frame = frame; v.lastCapture = now; v.capturedVideoSerial = v.videoSerial;
          v.state = 'completed'; v.error = '';
        } catch (_) {
          // A canvas can become tainted later. Auto may fall back, but never bypasses CORS.
          if (v.mode === 'auto' && v.backend === 'local' && config()['remote']) {
            void navigate(v, v.url, true);
          } else fail(v, 'Texture source is unavailable, tainted or too large');
        }
      }

      function dispatchInputToIframe(v, data) {
        const doc = (() => { try { return v.iframe?.contentDocument || null; } catch (_) { return null; } })();
        const win = (() => { try { return v.iframe?.contentWindow || null; } catch (_) { return null; } })();
        if (!doc || !win) return false;
        const type = data['type'];
        const px = Math.max(0, Math.min(v.width - 1, Math.round(Number(data['x'] || 0) * v.width)));
        const py = Math.max(0, Math.min(v.height - 1, Math.round(Number(data['y'] || 0) * v.height)));
        const buttonName = String(data['button'] || 'LeftMouseButton');
        const btnIndex = buttonName === 'RightMouseButton' ? 2 : buttonName === 'MiddleMouseButton' ? 1 : 0;
        const target = (typeof doc.elementFromPoint === 'function' ? doc.elementFromPoint(px, py) : null) || doc.body || doc.documentElement;
        const dispatchMouse = (evType, el, detail = 0) => {
          if (!el || typeof el.dispatchEvent !== 'function') return;
          const PointerCtor = win['PointerEvent'] || env.PointerEvent;
          const MouseCtor = win['MouseEvent'] || env.MouseEvent;
          const init = { 'bubbles': true, 'cancelable': true, 'view': win, 'clientX': px, 'clientY': py, 'button': btnIndex, 'buttons': type === 'pointerup' ? 0 : (1 << btnIndex), 'detail': detail, 'pointerId': 1, 'pointerType': 'mouse', 'isPrimary': true };
          if (evType.startsWith('pointer') && typeof PointerCtor === 'function') {
            el.dispatchEvent(new PointerCtor(evType, init));
          } else if (typeof MouseCtor === 'function') {
            el.dispatchEvent(new MouseCtor(evType, init));
          }
        };
        if (type === 'pointermove') {
          dispatchMouse('pointermove', target);
          dispatchMouse('mousemove', target);
          v.domDirty = true;
          return true;
        }
        if (type === 'pointerdown') {
          v.lastDownTarget = target;
          if (target && typeof target.focus === 'function') {
            try { target.focus({ 'preventScroll': true }); } catch (_) {}
          }
          dispatchMouse('pointerdown', target, 1);
          dispatchMouse('mousedown', target, 1);
          v.domDirty = true;
          return true;
        }
        if (type === 'pointerup') {
          dispatchMouse('pointerup', target, 1);
          dispatchMouse('mouseup', target, 1);
          if (btnIndex === 0 && target && (!v.lastDownTarget || v.lastDownTarget === target || target.contains?.(v.lastDownTarget))) {
            dispatchMouse('click', target, 1);
          }
          v.lastDownTarget = null;
          v.domDirty = true;
          return true;
        }
        if (type === 'pointerleave') {
          dispatchMouse('pointerleave', target);
          dispatchMouse('mouseleave', target);
          v.domDirty = true;
          return true;
        }
        if (type === 'wheel') {
          const WheelCtor = win['WheelEvent'] || env.WheelEvent;
          const deltaY = -Number(data['wheel'] || 0) * 120;
          if (target && typeof WheelCtor === 'function') {
            const cancelled = !target.dispatchEvent(new WheelCtor('wheel', {
              'bubbles': true, 'cancelable': true, 'clientX': px, 'clientY': py, 'deltaY': deltaY, 'deltaMode': 0
            }));
            if (!cancelled && typeof win.scrollBy === 'function') {
              win.scrollBy(0, deltaY);
            }
          }
          v.domDirty = true;
          return true;
        }
        if (type === 'keydown' || type === 'keyup') {
          const active = doc.activeElement || doc.body || doc.documentElement;
          const KeyCtor = win['KeyboardEvent'] || env.KeyboardEvent;
          const key = String(data['key'] || '');
          if (active && typeof KeyCtor === 'function') {
            active.dispatchEvent(new KeyCtor(type, {
              'bubbles': true, 'cancelable': true, 'key': key, 'keyCode': Number(data['keyCode'] || 0),
              'shiftKey': !!data['shift'], 'ctrlKey': !!data['control'], 'altKey': !!data['alt'],
              'metaKey': !!data['meta'], 'repeat': !!data['repeat']
            }));
          }
          if (type === 'keydown' && (key === 'BackSpace' || key === 'Backspace') && active && typeof active.value === 'string' && !active.readOnly && !active.disabled) {
            const s = typeof active.selectionStart === 'number' ? active.selectionStart : active.value.length;
            const e = typeof active.selectionEnd === 'number' ? active.selectionEnd : active.value.length;
            if (e > s) {
              active.value = active.value.slice(0, s) + active.value.slice(e);
              if (typeof active.setSelectionRange === 'function') active.setSelectionRange(s, s);
            } else if (s > 0) {
              active.value = active.value.slice(0, s - 1) + active.value.slice(e);
              if (typeof active.setSelectionRange === 'function') active.setSelectionRange(s - 1, s - 1);
            }
            const EventCtor = win['Event'] || env.Event;
            if (typeof EventCtor === 'function') active.dispatchEvent(new EventCtor('input', { 'bubbles': true }));
          }
          v.domDirty = true;
          return true;
        }
        if (type === 'text') {
          const active = doc.activeElement;
          const ch = String(data['text'] || '');
          if (active && typeof active.value === 'string' && !active.readOnly && !active.disabled && ch) {
            const code = ch.charCodeAt(0);
            if (code >= 32) {
              const s = typeof active.selectionStart === 'number' ? active.selectionStart : active.value.length;
              const e = typeof active.selectionEnd === 'number' ? active.selectionEnd : active.value.length;
              active.value = active.value.slice(0, s) + ch + active.value.slice(e);
              if (typeof active.setSelectionRange === 'function') active.setSelectionRange(s + ch.length, s + ch.length);
              const EventCtor = win['Event'] || env.Event;
              if (typeof EventCtor === 'function') active.dispatchEvent(new EventCtor('input', { 'bubbles': true }));
            }
          }
          v.domDirty = true;
          return true;
        }
        if (type === 'blur' || type === 'capturelost') {
          try { doc.activeElement?.blur?.(); } catch (_) {}
          v.domDirty = true;
          return true;
        }
        if (type === 'focus') {
          try { win.focus?.(); } catch (_) {}
          v.domDirty = true;
          return true;
        }
        return false;
      }

      function mountIframe(v, generation, effectiveUrl, contents) {
        const doc = env.document;
        if (!doc || typeof doc.createElement !== 'function' || !doc.body) {
          throw new Error('DOM iframe unavailable');
        }
        ensureGlobalMessageListener();
        const is2D = v.surface === 'dom-iframe';
        v.backend = is2D ? 'dom-iframe' : 'iframe-3d';
        const iframe = doc.createElement('iframe');
        iframe.className = is2D ? 'ue-webbrowser-overlay' : 'ue-webbrowser-offscreen';
        if (v.transparent) iframe.allowTransparency = 'true';
        iframe.allow = 'autoplay; fullscreen; clipboard-read; clipboard-write';
        v.iframe = iframe;
        updateOverlayElementStyle(v);

        const onLoad = () => {
          if (!isCurrent(v, generation)) return;
          clearTimeout(v.timeout);
          let subDoc = null;
          try { subDoc = iframe.contentDocument || null; } catch (_) { subDoc = null; }
          if (!is2D && !subDoc) {
            if (v.mode === 'auto' && typeof config()['remote'] === 'function') {
              void navigate(v, v.url, true);
            } else {
              fail(v, 'Cross-origin iframe cannot be captured into 3D texture without configured proxyPrefix (default /wasm-proxy/) or CORS');
            }
            return;
          }
          v.state = 'completed';
          v.error = '';
          if (subDoc) {
            try { if (typeof subDoc.title === 'string') v.title = subDoc.title.slice(0, 1024); } catch (_) {}
            try {
              const href = iframe.contentWindow?.location?.href;
              if (href && href !== 'about:srcdoc' && !v.isLoadString) v.url = href;
            } catch (_) {}
            injectBindings(v);
            while (v.pendingScripts.length > 0) {
              const script = v.pendingScripts.shift();
              executeScriptInIframe(v, script);
            }
            if (!is2D) {
              v.domDirty = true;
              v.hasCssAnimations = false;
              try {
                if (typeof subDoc.querySelector === 'function') {
                  v.hasCssAnimations = !!subDoc.querySelector('[style*="animation"], style');
                }
              } catch (_) {}
              const ObserverCtor = env.MutationObserver || globalThis['MutationObserver'];
              if (typeof ObserverCtor === 'function' && subDoc.documentElement) {
                const observer = new ObserverCtor(() => { v.domDirty = true; });
                observer.observe(subDoc.documentElement, { 'childList': true, 'subtree': true, 'attributes': true, 'characterData': true });
                v.mutationObserver = observer;
              }
              const markDirty = () => { v.domDirty = true; };
              subDoc.addEventListener?.('input', markDirty, true);
              subDoc.addEventListener?.('change', markDirty, true);
              subDoc.addEventListener?.('scroll', markDirty, true);
              capture(v, generation);
            }
          }
        };
        iframe.onload = onLoad;
        iframe.onerror = () => {
          if (isCurrent(v, generation)) fail(v, 'Iframe navigation failed');
        };
        if (is2D) {
          const root = ensureOverlayRoot() || doc.body;
          root.appendChild(iframe);
        } else {
          doc.body.appendChild(iframe);
        }
        if (typeof contents === 'string') {
          v.isLoadString = true;
          iframe.srcdoc = contents;
        } else {
          v.isLoadString = false;
          iframe.src = effectiveUrl;
        }
      }

      async function waitForIce(peer, signal) {
        if (peer.iceGatheringState === 'complete') return;
        await new Promise((resolve, reject) => {
          const done = () => { if (peer.iceGatheringState === 'complete') finish(); };
          const abort = () => finish(new Error('cancelled'));
          const timer = setTimeout(() => finish(new Error('ICE gathering timed out')), 10000);
          function finish(error) {
            clearTimeout(timer); peer.removeEventListener('icegatheringstatechange', done);
            signal.removeEventListener('abort', abort); error ? reject(error) : resolve();
          }
          peer.addEventListener('icegatheringstatechange', done);
          signal.addEventListener('abort', abort, { once: true });
          if (signal.aborted) abort(); else done();
        });
      }

      async function startRemote(v, generation, signal) {
        const remote = config()['remote'];
        if (typeof remote !== 'function') throw new Error('No WebRTC renderer configured');
        v.backend = 'remote';
        const rtc = config()['rtcConfiguration'];
        const rtcOptions = typeof rtc === 'function' ? await rtc({ 'signal': signal }) : rtc;
        if (!isCurrent(v, generation)) return;
        const peer = new env.RTCPeerConnection(rtcOptions || {});
        v.peer = peer;
        const video = env.document.createElement('video');
        video.muted = true; video.playsInline = true; video.autoplay = true;
        v.video = video;
        v.videoCallback = null; v.videoSerial = 0; v.capturedVideoSerial = -1;
        if (typeof video.requestVideoFrameCallback === 'function') {
          const presented = () => {
            if (!isCurrent(v, generation)) return;
            ++v.videoSerial;
            v.videoCallback = video.requestVideoFrameCallback(presented);
          };
          v.videoCallback = video.requestVideoFrameCallback(presented);
        }
        peer.addTransceiver('video', { direction: 'recvonly' });
        const receiveAudio = config()['audio'] !== false;
        if (receiveAudio) peer.addTransceiver('audio', { direction: 'recvonly' });
        audioState(v, receiveAudio ? 'waiting' : 'disabled');
        const channel = peer.createDataChannel('wasm-webbrowser', { ordered: true });
        v.channel = channel;
        channel.onopen = () => {
          if (isCurrent(v, generation)) command(v.id, { 'type': 'resize', 'width': v.width, 'height': v.height });
        };
        channel.onmessage = (event) => {
          if (!isCurrent(v, generation) || typeof event.data !== 'string' || event.data.length > 16384) return;
          try {
            const data = JSON.parse(event.data);
            if (data['type'] === 'title' && typeof data['value'] === 'string') v.title = data['value'].slice(0, 1024);
            // URLs are informational only; no remote script or automatic local navigation.
          } catch (_) {}
        };
        peer.ontrack = (event) => {
          if (!isCurrent(v, generation)) return;
          if (event.track.kind === 'video') {
            video.srcObject = new env.MediaStream([event.track]);
            video.play().catch(() => { if (isCurrent(v, generation)) fail(v, 'Browser refused WebRTC video playback'); });
          } else if (event.track.kind === 'audio' && receiveAudio) {
            // Keep audio separate: autoplay rejection must not stop the video texture,
            // and an audio track arriving last must not replace its video stream.
            if (!v.audio) {
              v.audio = env.document.createElement('audio');
              const volume = Number(config()['volume'] ?? 1);
              v.audio.volume = Number.isFinite(volume) ? Math.max(0, Math.min(1, volume)) : 1;
              v.audioGesture = (ev) => { if (ev.isTrusted) playAudio(v); };
              for (const evName of ['pointerdown', 'keydown', 'click']) env.document.addEventListener(evName, v.audioGesture, true);
            }
            ++v.audioAttempt;
            v.audio.srcObject = new env.MediaStream([event.track]);
            audioState(v, v.disabled ? 'disabled' : 'waiting');
            playAudio(v);
          }
        };
        peer.onconnectionstatechange = () => {
          if (!isCurrent(v, generation)) return;
          clearTimeout(v.disconnectTimer);
          if (peer.connectionState === 'failed' || peer.connectionState === 'closed') fail(v, 'WebRTC renderer disconnected');
          else if (peer.connectionState === 'disconnected') v.disconnectTimer = setTimeout(() => {
            if (isCurrent(v, generation)) fail(v, 'WebRTC renderer connection timed out');
          }, 10000);
        };
        await peer.setLocalDescription(await peer.createOffer());
        await waitForIce(peer, signal);
        const response = await remote({
          'url': v.url, 'width': v.width, 'height': v.height,
          'offer': peer.localDescription.toJSON(), 'signal': signal,
          'onFailure': (message) => { if (isCurrent(v, generation)) fail(v, String(message).slice(0, 256)); }
        });
        if (!isCurrent(v, generation)) { await response?.['close']?.(); return; }
        v.remote = response;
        await peer.setRemoteDescription(response['answer']);
        if (isCurrent(v, generation) && receiveAudio && !v.audio) audioState(v, 'unavailable');
      }

      async function navigate(v, url, remoteOnly = false, contents = null) {
        dispose(v, true);
        v.url = url; v.contents = contents; v.title = ''; v.error = ''; v.state = 'loading'; v.backend = '';
        v.taintedWarned = false;
        const generation = v.generation;
        const options = config();
        v.mode = String(options['mode'] || 'auto').toLowerCase();
        if (!['auto', 'local', 'remote', 'dom'].includes(v.mode)) { fail(v, 'Unknown browser rendering mode'); return; }
        if (v.surface === 'auto') {
          // Wait for C++ Slate/OnPaint to resolve 2D DOM overlay vs 3D texture capture.
          return;
        }
        v.abort = new AbortController();
        const signal = v.abort.signal;
        const timeoutMs = Math.max(1000, Math.min(90000, Number(options['connectionTimeoutMs']) || 20000));
        v.timeout = setTimeout(() => { if (isCurrent(v, generation) && v.state !== 'completed') fail(v, 'Browser texture startup timed out'); }, timeoutMs);
        try {
          if (v.surface === 'dom-iframe') {
            const resolved = typeof contents === 'string' ? { 'effectiveUrl': 'about:blank', 'sameOrigin': true, 'proxied': false } : resolveUrlTarget(url, options);
            mountIframe(v, generation, resolved['effectiveUrl'], contents);
            return;
          }
          // 3D texture-capture mode:
          const local = typeof contents !== 'string' ? options['localProviders']?.[url] : null;
          let resolved = null;
          if (typeof contents === 'string') {
            resolved = { 'effectiveUrl': 'about:blank', 'sameOrigin': true, 'proxied': false };
          } else if (typeof local !== 'function' || remoteOnly || v.mode === 'remote') {
            resolved = resolveUrlTarget(url, options);
          }
          if (typeof contents === 'string') {
            mountIframe(v, generation, 'about:blank', contents);
            return;
          }
          if (!remoteOnly && v.mode !== 'remote' && v.mode !== 'dom' && typeof local === 'function') {
            v.backend = 'local';
            const provider = await local({ 'url': url, 'width': v.width, 'height': v.height, 'signal': signal });
            if (!isCurrent(v, generation)) { await provider?.['close']?.(); return; }
            v.provider = provider;
            if (!provider?.['source']) throw new Error('Local provider did not return a canvas');
            provider['resize']?.(v.width, v.height);
            // Probe origin cleanliness before declaring the local backend usable.
            const probe = new env.VideoFrame(provider['source'], { timestamp: 0 }); probe.close();
            if (isCurrent(v, generation)) capture(v, generation);
            return;
          }
          if (v.mode === 'local') throw new Error('No local canvas provider registered for this URL');
          const canUseRemote = typeof options['remote'] === 'function';
          const canCreateDomIframe = !!(env.document && typeof env.document.createElement === 'function' && env.document.body);
          const preferIframe = v.mode === 'dom' || (!remoteOnly && canCreateDomIframe && (!canUseRemote || resolved?.['sameOrigin'] || resolved?.['proxied']));
          if (v.mode !== 'remote' && preferIframe && canCreateDomIframe) {
            mountIframe(v, generation, resolved['effectiveUrl'], null);
            return;
          }
          if (canUseRemote) {
            await startRemote(v, generation, signal);
            if (isCurrent(v, generation)) capture(v, generation);
            return;
          }
          throw new Error('No readable local canvas, same-origin iframe, or configured WebRTC renderer');
        } catch (_) {
          if (!isCurrent(v, generation)) return;
          if (v.mode === 'auto' && v.backend === 'local' && typeof options['remote'] === 'function') void navigate(v, url, true);
          else fail(v, v.backend === 'remote' ? 'WebRTC renderer setup failed' : 'No readable local canvas or configured WebRTC renderer');
        }
      }

      function open(url, opts) {
        if (views.size >= 8 || !env.document) return 0;
        const surface = (opts && typeof opts['surface'] === 'string') ? opts['surface'] : 'texture-3d';
        if (surface === 'texture-3d' && !env.VideoFrame) return 0;
        const contents = (opts && typeof opts['contents'] === 'string') ? opts['contents'] : null;
        const v = {
          id: nextView++, generation: 0, width: 1024, height: 768, frame: null, token: 0,
          lastCapture: -Infinity, lastDomSerialize: -Infinity, fps: Math.max(1, Math.min(60, Number(config()['maxFrameRate']) || 30)),
          disabled: false, audioAttempt: 0, surface, transparent: !!(opts && opts['transparent']),
          contents, overlay: { visible: false, x: 0, y: 0, width: 1024, height: 768, dpr: 1 },
          events: [], bindings: new Map(), pendingCalls: new Map(), pendingScripts: [], closed: false
        };
        views.set(v.id, v);
        void navigate(v, url, false, contents);
        return v.id;
      }

      function close(id) {
        const v = views.get(id);
        if (v) {
          v.closed = true;
          dispose(v, false);
          views.delete(id);
        }
      }

      function command(id, data) {
        const v = views.get(id); if (!v || !data || typeof data !== 'object') return false;
        switch (data['type']) {
        case 'mode': {
          const nextSurface = data['surface'];
          if (!['dom-iframe', 'texture-3d'].includes(nextSurface)) return false;
          if (v.surface === nextSurface) return true;
          const prevSurface = v.surface;
          v.surface = nextSurface;
          if (prevSurface === 'auto') {
            void navigate(v, v.url, false, v.contents);
            return true;
          }
          if (v.iframe && (v.backend === 'dom-iframe' || v.backend === 'iframe-3d')) {
            const root = nextSurface === 'dom-iframe' ? (ensureOverlayRoot() || env.document.body) : env.document.body;
            if (root && v.iframe.parentNode !== root) root.appendChild(v.iframe);
            v.backend = nextSurface === 'dom-iframe' ? 'dom-iframe' : 'iframe-3d';
            updateOverlayElementStyle(v);
            if (nextSurface === 'texture-3d') {
              clearFrame(v);
              if (v.raf) env.cancelAnimationFrame(v.raf);
              v.raf = 0;
              v.domDirty = true;
              capture(v, v.generation);
            } else {
              if (v.raf) env.cancelAnimationFrame(v.raf);
              v.raf = 0;
              clearFrame(v);
            }
            return true;
          }
          void navigate(v, v.url, false, v.contents);
          return true;
        }
        case 'overlay':
          v.overlay.visible = !!data['visible'];
          if (typeof data['x'] === 'number') v.overlay.x = data['x'];
          if (typeof data['y'] === 'number') v.overlay.y = data['y'];
          if (typeof data['width'] === 'number') v.overlay.width = data['width'];
          if (typeof data['height'] === 'number') v.overlay.height = data['height'];
          if (typeof data['dpr'] === 'number' && data['dpr'] > 0) v.overlay.dpr = data['dpr'];
          updateOverlayElementStyle(v);
          return true;
        case 'navigate':
          if (typeof data['url'] !== 'string') return false;
          void navigate(v, data['url'], false, null);
          return true;
        case 'loadstring':
          if (typeof data['contents'] !== 'string') return false;
          void navigate(v, typeof data['url'] === 'string' ? data['url'] : 'about:blank', false, data['contents']);
          return true;
        case 'reload':
          if (v.iframe && v.surface === 'dom-iframe' && typeof v.contents !== 'string') {
            try { v.iframe.contentWindow?.location?.reload(); return true; } catch (_) {}
          }
          void navigate(v, v.url, false, v.contents);
          return true;
        case 'stop':
          dispose(v, true); v.state = 'stopped'; return true;
        case 'goback':
          try { v.iframe?.contentWindow?.history?.back(); return true; } catch (_) { return false; }
        case 'goforward':
          try { v.iframe?.contentWindow?.history?.forward(); return true; } catch (_) { return false; }
        case 'eval':
          if (v.disabled || (v.surface !== 'dom-iframe' && v.backend !== 'iframe-3d')) return false;
          return executeScriptInIframe(v, data['script']);
        case 'getsource': {
          const reqId = Number(data['requestId'] || 0);
          let html = '';
          try { html = v.iframe?.contentDocument?.documentElement?.outerHTML || ''; } catch (_) { html = ''; }
          enqueueEvent(v, { 'type': 'source', 'requestId': reqId, 'html': html });
          return true;
        }
        case 'bindobject': {
          const lowerName = String(data['name'] || '').toLowerCase();
          if (!lowerName) return false;
          v.bindings.set(lowerName, {
            'rawName': String(data['rawName'] || lowerName),
            'methods': Array.isArray(data['methods']) ? data['methods'] : [],
            'permanent': data['permanent'] !== false
          });
          injectBindings(v);
          return true;
        }
        case 'unbindobject': {
          const lowerName = String(data['name'] || '').toLowerCase();
          v.bindings.delete(lowerName);
          try {
            const ue = v.iframe?.contentWindow?.['ue'];
            if (ue) {
              delete ue[lowerName];
              if (typeof data['rawName'] === 'string') delete ue[data['rawName']];
            }
          } catch (_) {}
          return true;
        }
        case 'uobject-result': {
          const callId = String(data['callId'] || '');
          const pending = v.pendingCalls.get(callId);
          if (!pending) return false;
          v.pendingCalls.delete(callId);
          if (data['ok']) pending['resolve'](data['result']);
          else pending['reject'](new Error(String(data['error'] || 'UObject call failed')));
          return true;
        }
        case 'disabled':
          v.disabled = !!data['value'];
          if (v.disabled) {
            clearFrame(v);
            if (v.audio) { ++v.audioAttempt; v.audio.pause(); audioState(v, 'disabled'); }
          } else if (v.audio) { audioState(v, 'waiting'); playAudio(v); }
          updateOverlayElementStyle(v);
          return true;
        case 'resize':
          v.width = Math.max(1, Math.min(4096, Math.round(Number(data['width']) || 1)));
          v.height = Math.max(1, Math.min(4096, Math.round(Number(data['height']) || 1)));
          clearFrame(v);
          if (v.backend === 'iframe-3d' && v.iframe) {
            updateOverlayElementStyle(v);
            v.domDirty = true;
            return true;
          }
          if (v.surface === 'dom-iframe') return true;
          try { v.provider?.['resize']?.(v.width, v.height); } catch (_) { fail(v, 'Local provider resize failed'); return false; }
          data = { 'type': 'resize', 'width': v.width, 'height': v.height }; break;
        default:
          if (v.disabled || !['pointerdown', 'pointerup', 'pointermove', 'pointerleave', 'wheel', 'keydown', 'keyup', 'text', 'focus', 'blur', 'capturelost'].includes(data['type'])) return false;
        }
        if (v.backend === 'iframe-3d') {
          return dispatchInputToIframe(v, data);
        }
        if (v.backend === 'local') {
          try { return v.provider?.['input']?.(data) === true; } catch (_) { fail(v, 'Local provider input failed'); return false; }
        }
        if (v.channel?.readyState !== 'open' || v.channel.bufferedAmount > 131072) return false;
        const encoded = JSON.stringify(data); if (encoded.length > 16384) return false;
        try { v.channel.send(encoded); return true; } catch (_) { return false; }
      }

      function acquire(id) {
        const v = views.get(id); if (!v?.frame || v.token || v.disabled || v.surface === 'dom-iframe') return [0, 0, 0];
        const token = nextFrame++; const frame = v.frame; v.frame = null; v.token = token;
        frames.set(token, { v, frame }); return [token, frame.displayWidth, frame.displayHeight];
      }

      function takeFrame(token) {
        const entry = frames.get(token);
        if (!entry) return null;
        const frame = entry.frame;
        entry.frame = null;
        return frame;
      }

      function release(token) {
        const entry = frames.get(token); if (!entry) return;
        entry.frame?.close(); entry.v.token = 0; frames.delete(token);
      }

      function poll(id) {
        const v = views.get(id);
        return v ? { 'state': v.state, 'error': v.error, 'title': v.title, 'url': v.url, 'backend': v.backend, 'audioState': v.audioState, 'surface': v.surface } : { 'state': 'closed' };
      }

      function pollEvents(id) {
        const v = views.get(id);
        if (!v || !v.events.length) return null;
        return v.events.splice(0, 64);
      }

      return { open, close, command, poll, pollEvents, acquire, takeFrame, release };
    },
    get: function() {
      if (!WasmWebBrowser.instance) WasmWebBrowser.instance = WasmWebBrowser.factory({
        config: function() { return Module['wasmWebBrowser'] || globalThis['UEWasmWebBrowser']; },
        document: typeof document === 'undefined' ? null : document,
        location: typeof location === 'undefined' ? null : location,
        navigator: typeof navigator === 'undefined' ? null : navigator,
        devicePixelRatio: typeof devicePixelRatio === 'undefined' ? 1 : devicePixelRatio,
        addEventListener: typeof addEventListener === 'function' ? addEventListener.bind(globalThis) : null,
        VideoFrame: globalThis['VideoFrame'],
        RTCPeerConnection: globalThis['RTCPeerConnection'],
        MediaStream: globalThis['MediaStream'],
        PointerEvent: globalThis['PointerEvent'],
        MouseEvent: globalThis['MouseEvent'],
        WheelEvent: globalThis['WheelEvent'],
        KeyboardEvent: globalThis['KeyboardEvent'],
        Event: globalThis['Event'],
        XMLSerializer: globalThis['XMLSerializer'],
        Image: globalThis['Image'],
        MutationObserver: globalThis['MutationObserver'],
        RestrictionTarget: globalThis['RestrictionTarget'],
        now: function() { return performance.now(); },
        requestAnimationFrame: function(fn) { return requestAnimationFrame(fn); },
        cancelAnimationFrame: function(id) { cancelAnimationFrame(id); },
        log: function(message) { if (typeof err === 'function') err(message); }
      });
      return WasmWebBrowser.instance;
    }
  },
  wasm_browser_open__proxy: 'sync',
  wasm_browser_open__sig: 'ip',
  wasm_browser_open__deps: ['$WasmWebBrowser', '$UTF8ToString'],
  wasm_browser_open: function(url) {
    return WasmWebBrowser.get().open(UTF8ToString(Number(url)));
  },
  wasm_browser_open_ex__proxy: 'sync',
  wasm_browser_open_ex__sig: 'idd',
  wasm_browser_open_ex__deps: ['$WasmWebBrowser', '$UTF8ToString'],
  wasm_browser_open_ex: function(urlPtr, optsPtr) {
    var opts = optsPtr ? JSON.parse(UTF8ToString(Number(optsPtr))) : {};
    return WasmWebBrowser.get().open(UTF8ToString(Number(urlPtr)), opts);
  },
  wasm_browser_close__proxy: 'sync',
  wasm_browser_close__sig: 'vi',
  wasm_browser_close__deps: ['$WasmWebBrowser'],
  wasm_browser_close: function(id) {
    WasmWebBrowser.get().close(id);
    WasmWebBrowser.polled.delete(id);
    WasmWebBrowser.pendingEventJson.delete(id);
  },
  wasm_browser_command__proxy: 'sync',
  wasm_browser_command__sig: 'iip',
  wasm_browser_command__deps: ['$WasmWebBrowser', '$UTF8ToString'],
  wasm_browser_command: function(id, data) {
    return WasmWebBrowser.get().command(id, JSON.parse(UTF8ToString(Number(data)))) ? 1 : 0;
  },
  wasm_browser_poll__proxy: 'sync',
  wasm_browser_poll__sig: 'iipi',
  wasm_browser_poll__deps: ['$WasmWebBrowser', '$stringToUTF8'],
  wasm_browser_poll: function(id, output, size) {
    // Writes and returns 1 only when the serialized state differs from the previous poll of this view.
    var text = JSON.stringify(WasmWebBrowser.get().poll(id));
    if (WasmWebBrowser.polled.get(id) === text) return 0;
    WasmWebBrowser.polled.set(id, text);
    stringToUTF8(text, Number(output), size);
    return 1;
  },
  wasm_browser_poll_events__proxy: 'sync',
  wasm_browser_poll_events__sig: 'iidi',
  wasm_browser_poll_events__deps: ['$WasmWebBrowser', '$stringToUTF8', '$lengthBytesUTF8'],
  wasm_browser_poll_events: function(id, output, size) {
    var text = WasmWebBrowser.pendingEventJson.get(id);
    if (!text) {
      var events = WasmWebBrowser.get().pollEvents(id);
      if (!events) return 0;
      text = JSON.stringify(events);
    }
    var bytes = lengthBytesUTF8(text) + 1;
    if (bytes > size || !output) {
      WasmWebBrowser.pendingEventJson.set(id, text);
      return -bytes;
    }
    WasmWebBrowser.pendingEventJson.delete(id);
    stringToUTF8(text, Number(output), size);
    return bytes;
  },
  wasm_browser_acquire__proxy: 'sync',
  wasm_browser_acquire__sig: 'iip',
  wasm_browser_acquire__deps: ['$WasmWebBrowser'],
  wasm_browser_acquire: function(id, info) {
    var values = WasmWebBrowser.get().acquire(id);
    WasmWebBrowser.heap32().set(values.slice(1), Number(info) / 4);
    return values[0];
  },
  wasm_browser_release__proxy: 'sync',
  wasm_browser_release__sig: 'vi',
  wasm_browser_release__deps: ['$WasmWebBrowser'],
  wasm_browser_release: function(token) {
    WasmWebBrowser.get().release(token);
  },
  // Runs synchronously on the WebGPU executor thread (browser main thread on Wasm) inside UE::WebGPU::FlushAndRunOnExecutor.
  wasm_browser_upload__sig: 'iidddii',
  wasm_browser_upload__deps: ['$WasmWebBrowser', '$WebGPU'],
  wasm_browser_upload: function(token, queuePtr, primaryTexturePtr, secondaryTexturePtr, width, height) {
    var frame = null;
    try {
      frame = WasmWebBrowser.get().takeFrame(token);
      if (!frame || frame.displayWidth !== width || frame.displayHeight !== height) return 0;
      var queue = WebGPU.getJsObject(Number(queuePtr));
      var primaryTex = WebGPU.getJsObject(Number(primaryTexturePtr));
      if (!queue || !primaryTex) return 0;
      queue.copyExternalImageToTexture(
        { 'source': frame },
        { 'texture': primaryTex, 'colorSpace': 'srgb' },
        [width, height]
      );
      if (secondaryTexturePtr) {
        var secondaryTex = WebGPU.getJsObject(Number(secondaryTexturePtr));
        if (secondaryTex && secondaryTex !== primaryTex) {
          queue.copyExternalImageToTexture(
            { 'source': frame },
            { 'texture': secondaryTex, 'colorSpace': 'srgb' },
            [width, height]
          );
        }
      }
      return 1;
    } catch (_) {
      if (typeof err === 'function') err('[WasmWebBrowser] GPU texture upload failed');
      return 0;
    } finally {
      if (frame) { try { frame.close(); } catch (_) {} }
      WasmWebBrowser.get().release(token);
    }
  }
});
