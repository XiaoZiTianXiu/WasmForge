# `@wasmforge/sdk` — Embeddable `<wasmforge-viewport>` & Vue / React Adapters

Embed an Unreal Engine 5.9 WasmForge WebGPU build inside any Vue 3, React 18, Next.js, or vanilla web application with **clean VRAM/Worker teardown on SPA route changes** and transparent bidirectional messaging (`WasmWebBridge`).

## Vanilla HTML / Web Component

```html
<script type="module" src="./wasmforge-viewport.js"></script>

<wasmforge-viewport
  id="ue"
  src="/builds/MyGame/index.html"
  tier="auto"
  opfs="1"
  memory-guard="1"
  show-hud
  style="width: 100%; height: 720px; border-radius: 12px;"
>
  <div slot="loading">Loading Digital Twin...</div>
</wasmforge-viewport>

<script type="module">
  const vp = document.getElementById('ue');
  vp.on('telemetry', (data) => console.log('From UE:', data));
  vp.send('camera.flyTo', { target: 'Building_A', duration: 1.2 });
  vp.sendFloats('pose', [100.0, 200.0, 50.0]);
  await vp.whenReady();
  // Cleanly release Wasm heap, pthreads Workers, and WebGPU VRAM on unmount:
  // vp.unmount();
</script>
```

## Vue 3 (`<script setup>`)

```ts
import * as Vue from 'vue';
import { createWasmForgeVueComposable } from '@wasmforge/sdk/vue';

const { useWasmForge } = createWasmForgeVueComposable(Vue);
const { viewportRef, ready, telemetry, send, on } = useWasmForge();
```

## React 18+

```tsx
import React from 'react';
import { createWasmForgeReactHooks } from '@wasmforge/sdk/react';

const { useWasmForge } = createWasmForgeReactHooks(React);

export function TwinPanel() {
  const { ref, ready, send } = useWasmForge();
  return <wasmforge-viewport ref={ref} src="/builds/Twin/index.html" show-hud />;
}
```
