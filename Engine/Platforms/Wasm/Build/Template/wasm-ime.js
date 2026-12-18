// WasmForge Browser CJK IME & Mobile Virtual Keyboard Proxy (wasm-ime.js)
// Bridges HTML5 compositionstart/compositionupdate/compositionend and mobile soft keyboard input
// into FWasmTextInputMethodSystem so Chinese/Japanese/Korean IME candidate windows anchor accurately
// at the UE Slate caret and never drop or duplicate characters.
(() => {
  'use strict';

  let hooks = null;
  let textarea = null;
  let active = false;
  let composing = false;

  function ensureTextarea() {
    if (textarea || typeof document === 'undefined' || !document.body) return textarea;
    const el = document.createElement('textarea');
    el.id = 'wasmforge-ime-input';
    el.setAttribute('autocomplete', 'off');
    el.setAttribute('autocorrect', 'off');
    el.setAttribute('autocapitalize', 'off');
    el.setAttribute('spellcheck', 'false');
    el.setAttribute('aria-hidden', 'true');
    el.tabIndex = -1;
    el.style.cssText = [
      'position:fixed',
      'left:0px',
      'top:0px',
      'width:2px',
      'height:24px',
      'padding:0',
      'margin:0',
      'border:0',
      'outline:none',
      'opacity:0',
      'pointer-events:none',
      'background:transparent',
      'color:transparent',
      'caret-color:transparent',
      'resize:none',
      'overflow:hidden',
      'z-index:10',
      'font-size:16px', // >= 16px prevents iOS Safari auto-zoom on soft keyboard focus
    ].join(';');

    el.addEventListener('compositionstart', () => {
      composing = true;
      if (hooks && typeof hooks['compositionStart'] === 'function') {
        hooks['compositionStart']();
      }
    });

    el.addEventListener('compositionupdate', (e) => {
      composing = true;
      if (hooks && typeof hooks['compositionUpdate'] === 'function') {
        hooks['compositionUpdate'](e.data || el.value || '');
      }
    });

    el.addEventListener('compositionend', (e) => {
      composing = false;
      const committed = (typeof e.data === 'string' ? e.data : '') || el.value || '';
      el.value = '';
      if (hooks && typeof hooks['compositionEnd'] === 'function') {
        hooks['compositionEnd'](committed);
      }
    });

    // Handles mobile soft keyboard commits, voice dictation, swipe typing, and emoji pickers
    el.addEventListener('input', (e) => {
      if (composing || (e && e.isComposing)) return;
      const val = el.value;
      el.value = '';
      if (!val) return;
      // On desktop non-touch keyboards, standard ASCII printable keys are already handled via Emscripten keydown;
      // route multi-char commits (autocomplete/emoji/paste) or non-ASCII / touch-device commits via directInput.
      const isTouch = (typeof matchMedia === 'function' && matchMedia('(pointer: coarse)').matches) || ('ontouchstart' in window);
      const hasNonAscii = /[^\x20-\x7e]/.test(val);
      if (isTouch || hasNonAscii || val.length > 1) {
        if (hooks && typeof hooks['directInput'] === 'function') {
          hooks['directInput'](val);
        }
      }
    });

    el.addEventListener('blur', () => {
      if (composing) {
        composing = false;
        const text = el.value || '';
        el.value = '';
        if (hooks && typeof hooks['compositionEnd'] === 'function') {
          hooks['compositionEnd'](text);
        }
      }
    });

    document.body.appendChild(el);
    textarea = el;
    return el;
  }

  function positionTextarea(x, y, w, h) {
    const el = ensureTextarea();
    if (!el) return;
    const canvas = document.getElementById('canvas');
    const rect = canvas ? canvas.getBoundingClientRect() : { left: 0, top: 0, width: window.innerWidth, height: window.innerHeight };
    const scale = (window.Module && typeof window.Module['canvasScale'] === 'number' && window.Module['canvasScale'] > 0)
      ? window.Module['canvasScale']
      : ((canvas && rect.width > 0) ? (canvas.width / rect.width) : 1);
    const cssX = Math.max(0, Math.min(window.innerWidth - 4, rect.left + (Number(x) || 0) / scale));
    const cssY = Math.max(0, Math.min(window.innerHeight - 24, rect.top + (Number(y) || 0) / scale));
    const cssH = Math.max(18, Math.min(64, (Number(h) || 24) / scale));
    el.style.left = Math.round(cssX) + 'px';
    el.style.top = Math.round(cssY) + 'px';
    el.style.height = Math.round(cssH) + 'px';
  }

  window['ueIme'] = {
    get active() { return active; },
    get composing() { return composing; },

    _attach(nextHooks) {
      hooks = nextHooks;
      ensureTextarea();
    },

    _setActive(isActive, x, y, w, h) {
      active = !!isActive;
      const el = ensureTextarea();
      if (!el) return;
      if (active) {
        positionTextarea(x, y, w, h);
        el.value = '';
        try { el.focus({ preventScroll: true }); } catch (e) { try { el.focus(); } catch (_) {} }
      } else {
        composing = false;
        el.value = '';
        if (document.activeElement === el) {
          el.blur();
          const canvas = document.getElementById('canvas');
          if (canvas) { try { canvas.focus({ preventScroll: true }); } catch (e) {} }
        }
      }
    },

    _setCaret(x, y, w, h) {
      if (active) positionTextarea(x, y, w, h);
    },
  };
})();
