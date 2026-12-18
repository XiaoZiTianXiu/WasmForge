// TypeScript definitions for the WasmForge Web Bridge SDK (wasmforge-bridge.js)

export type WasmForgeUnsubscribe = () => void;

export type WasmForgeMessageListener<T = unknown> = (
  data: T,
  raw: string,
  channel: string
) => void;

export type WasmForgeBinaryListener = (
  bytes: Uint8Array,
  buffer: ArrayBufferLike,
  channel: string
) => void;

export interface WasmForgeMemoryGuardStats {
  enabled: boolean;
  state: 'Normal' | 'Pressure' | 'Critical';
  vramTexturesMB: number;
  vramBuffersMB: number;
  vramTotalMB: number;
  vramBudgetMB: number;
  vramRatio: number;
  heapUsedMB: number;
  heapBudgetMB: number;
  heapRatio: number;
  poolSizeMB: number;
  screenPercentage: number;
  trimCount: number;
}

export interface WasmForgeOpfsStats {
  enabled: boolean;
  supported: boolean;
  scopeHash: string;
  warmFiles: number;
  totalFiles: number;
  warmBytes: number;
  totalBytes: number;
  prunedBlobs: number;
  hits: number;
  misses: number;
  storedBlobs: number;
  mirroredFiles: number;
  lastReconcileMs: number;
  lastError: string;
}

export interface WasmForgeBridge {
  readonly version: string;
  readonly attached: boolean;
  readonly ready: boolean;
  readonly pendingCount: number;

  on<T = unknown>(channel: string, listener: WasmForgeMessageListener<T>): WasmForgeUnsubscribe;
  off(channel: string, listener?: WasmForgeMessageListener<any>): void;

  onBinary(channel: string, listener: WasmForgeBinaryListener): WasmForgeUnsubscribe;
  offBinary(channel: string, listener?: WasmForgeBinaryListener): void;

  send(channel: string, payload?: unknown): void;
  sendBinary(channel: string, data: Uint8Array | ArrayBufferView | ArrayBuffer): void;
  sendFloats(channel: string, values: Float32Array | ArrayLike<number>): void;

  whenReady<T = Record<string, unknown>>(): Promise<T>;
}

declare global {
  interface Window {
    wasmforge?: WasmForgeBridge;
    ueMemoryGuard?: WasmForgeMemoryGuardStats;
    ueOpfsStats?: WasmForgeOpfsStats;
  }
}
