import type {
  WasmForgeBinaryListener,
  WasmForgeMemoryGuardStats,
  WasmForgeMessageListener,
  WasmForgeOpfsStats,
  WasmForgeUnsubscribe,
} from './wasmforge-bridge';

export interface WasmForgeViewportTelemetry {
  ready: boolean;
  attached: boolean;
  opfs: WasmForgeOpfsStats | null;
  memoryGuard: WasmForgeMemoryGuardStats | null;
}

export interface WasmForgeViewportUrlOptions {
  tier?: 'auto' | 'desktop' | 'deferred' | 'forward' | string | null;
  opfs?: '0' | '1' | string | null;
  memoryGuard?: '0' | '1' | string | null;
  domestic?: 'auto' | 'perf' | 'safe' | 'off' | string | null;
  zeroBlack?: '0' | '1' | string | null;
  args?: string | null;
}

export declare function buildViewportUrl(baseSrc: string, attrs?: WasmForgeViewportUrlOptions): string;
export declare function registerWasmForgeViewport(tagName?: string): void;

export declare class WasmForgeViewportElement extends HTMLElement {
  readonly ready: boolean;
  mount(): void;
  unmount(reason?: string): void;
  getTelemetry(): WasmForgeViewportTelemetry;
  whenReady<T = Record<string, unknown>>(): Promise<T>;
  on<T = unknown>(channel: string, listener: WasmForgeMessageListener<T>): WasmForgeUnsubscribe;
  off(channel: string, listener?: WasmForgeMessageListener<any>): void;
  onBinary(channel: string, listener: WasmForgeBinaryListener): WasmForgeUnsubscribe;
  send(channel: string, payload?: unknown): void;
  sendBinary(channel: string, data: Uint8Array | ArrayBufferView | ArrayBuffer): void;
  sendFloats(channel: string, values: Float32Array | ArrayLike<number>): void;
}

declare global {
  interface HTMLElementTagNameMap {
    'wasmforge-viewport': WasmForgeViewportElement;
  }
}
