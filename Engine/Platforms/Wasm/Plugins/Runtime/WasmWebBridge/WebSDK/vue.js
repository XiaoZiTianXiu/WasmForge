// Vue 3 Composition API lightweight adapter for <wasmforge-viewport>
import './wasmforge-viewport.js';

/**
 * Creates a Vue 3 composable bound to `<wasmforge-viewport ref="viewportRef" />`.
 * Automatically calls `unmount()` in `onBeforeUnmount` so SPA route navigation frees all WebGPU VRAM & Workers.
 */
export function createWasmForgeVueComposable(Vue) {
  const { ref, onMounted, onBeforeUnmount } = Vue;

  function useWasmForge(options = {}) {
    const viewportRef = ref(null);
    const ready = ref(false);
    const telemetry = ref(null);
    const cleanups = [];

    const handleReady = (ev) => {
      ready.value = true;
      if (options.onReady) options.onReady(ev.detail);
    };
    const handleTelemetry = (ev) => {
      telemetry.value = ev.detail;
    };

    onMounted(() => {
      const el = viewportRef.value;
      if (!el) return;
      el.addEventListener('wasmforge-ready', handleReady);
      el.addEventListener('wasmforge-telemetry', handleTelemetry);
    });

    onBeforeUnmount(() => {
      for (const fn of cleanups.splice(0)) { try { fn(); } catch (e) {} }
      const el = viewportRef.value;
      if (!el) return;
      el.removeEventListener('wasmforge-ready', handleReady);
      el.removeEventListener('wasmforge-telemetry', handleTelemetry);
      if (options.unmountOnCleanup !== false) el.unmount('vue-unmount');
    });

    return {
      viewportRef,
      ready,
      telemetry,
      send: (channel, payload) => viewportRef.value && viewportRef.value.send(channel, payload),
      sendBinary: (channel, data) => viewportRef.value && viewportRef.value.sendBinary(channel, data),
      sendFloats: (channel, values) => viewportRef.value && viewportRef.value.sendFloats(channel, values),
      on: (channel, fn) => {
        const unsub = viewportRef.value ? viewportRef.value.on(channel, fn) : () => {};
        cleanups.push(unsub);
        return unsub;
      },
      onBinary: (channel, fn) => {
        const unsub = viewportRef.value ? viewportRef.value.onBinary(channel, fn) : () => {};
        cleanups.push(unsub);
        return unsub;
      },
    };
  }

  return { useWasmForge };
}
