import type { WasmForgeViewportElement, WasmForgeViewportTelemetry } from './wasmforge-viewport';
import type { WasmForgeBinaryListener, WasmForgeMessageListener, WasmForgeUnsubscribe } from './wasmforge-bridge';

export interface UseWasmForgeReactOptions {
  onReady?: (metadata: Record<string, unknown>) => void;
  unmountOnCleanup?: boolean;
}

export interface UseWasmForgeReactResult {
  ref: { current: WasmForgeViewportElement | null };
  ready: boolean;
  telemetry: WasmForgeViewportTelemetry | null;
  send: (channel: string, payload?: unknown) => void;
  sendBinary: (channel: string, data: Uint8Array | ArrayBufferView | ArrayBuffer) => void;
  sendFloats: (channel: string, values: Float32Array | ArrayLike<number>) => void;
  on: <T = unknown>(channel: string, listener: WasmForgeMessageListener<T>) => WasmForgeUnsubscribe;
  onBinary: (channel: string, listener: WasmForgeBinaryListener) => WasmForgeUnsubscribe;
}

export declare function createWasmForgeReactHooks(React: any): {
  useWasmForge(options?: UseWasmForgeReactOptions): UseWasmForgeReactResult;
};
