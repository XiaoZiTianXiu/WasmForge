// React 18+ lightweight adapter for <wasmforge-viewport> (zero bundler overhead)
import './wasmforge-viewport.js';

/**
 * React hook binding to a `<wasmforge-viewport ref={ref} />` element.
 * Pass `useEffect` and `useState` (or call inside React components) — no hard React import required.
 */
export function createWasmForgeReactHooks(React) {
  const { useEffect, useRef, useState, useCallback } = React;

  function useWasmForge(options = {}) {
    const ref = useRef(null);
    const [ready, setReady] = useState(false);
    const [telemetry, setTelemetry] = useState(null);

    useEffect(() => {
      const el = ref.current;
      if (!el) return;
      const onReady = (ev) => {
        setReady(true);
        if (options.onReady) options.onReady(ev.detail);
      };
      const onTel = (ev) => setTelemetry(ev.detail);
      el.addEventListener('wasmforge-ready', onReady);
      el.addEventListener('wasmforge-telemetry', onTel);
      return () => {
        el.removeEventListener('wasmforge-ready', onReady);
        el.removeEventListener('wasmforge-telemetry', onTel);
        if (options.unmountOnCleanup !== false) el.unmount('react-unmount');
      };
    }, []);

    const send = useCallback((channel, payload) => ref.current && ref.current.send(channel, payload), []);
    const sendBinary = useCallback((channel, data) => ref.current && ref.current.sendBinary(channel, data), []);
    const sendFloats = useCallback((channel, values) => ref.current && ref.current.sendFloats(channel, values), []);
    const on = useCallback((channel, fn) => (ref.current ? ref.current.on(channel, fn) : () => {}), []);
    const onBinary = useCallback((channel, fn) => (ref.current ? ref.current.onBinary(channel, fn) : () => {}), []);

    return { ref, ready, telemetry, send, sendBinary, sendFloats, on, onBinary };
  }

  return { useWasmForge };
}
