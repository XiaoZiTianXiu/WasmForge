// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Test only, never staged with a page: an init script for run_page.py (webrun.py run --init-script fault_gpucall.js).
// It makes one call of the page's WebGPU objects throw, as a browser may, so the engine's handling of a JavaScript exception
// that escapes a WebGPU call on the browser main thread (UE-414229) runs through the real WebGPU bindings.
// The page's query picks the call and the exception:
//   failGpuCall=call:<Interface>.<method>,nth:<k>,after:<ms>,kind:<kind>,atcreation:<0|1>
// call is a method of a WebGPU interface's prototype (GPUCommandEncoder.beginRenderPass, GPUQueue.writeBuffer,
// GPUBuffer.getMappedRange, ...); nth picks the k-th call (1 by default) counted from the first call at or after <ms>
// milliseconds since the page's navigation start (after, 0 by default). kind is what happens:
// range (the default, a RangeError), type (a TypeError), operation (a DOMException named OperationError), invalidstate (a
// DOMException named InvalidStateError), string (a thrown string) or object (a thrown object that is not an Error); short
// (GPUBuffer.getMappedRange only) makes that call return a mapping 4 bytes shorter than asked, as the iPhone of UE-414229 did,
// so the bindings' own copy into it throws the browser's RangeError. atcreation:1 (GPUBuffer methods only) counts only calls on
// buffers created mapped at creation (the engine's writes into a new buffer, wgpuBufferWriteMappedRange).
// Only the browser main thread (a window) is armed. A spec with any other key or value arms nothing and says so. The injection
// prints "FAULT gpucall injected call=<call> nth=<k> kind=<kind>"
(() => {
  const spec = new URLSearchParams(location.search).get('failGpuCall');
  if (!spec || typeof window === 'undefined' || typeof GPUDevice === 'undefined') {
    return;
  }
  const want = {};
  for (const part of spec.split(',')) {
    const match = /^(?:(nth|after|atcreation):(\d+)|(call):(GPU[A-Za-z]+)\.([A-Za-z]+)|(kind):(range|type|operation|invalidstate|string|object|short))$/.exec(part.trim());
    const key = match && (match[1] || match[3] || match[6]);
    if (!match || key in want) {
      console.log(`FAULT gpucall bad spec ${spec} (expected call:<Interface>.<method>[,nth:<n>][,after:<ms>][,kind:<kind>])`);
      return;
    }
    want[key] = match[1] ? Number(match[2]) : match[3] ? [match[4], match[5]] : match[7];
  }
  if (!want.call) {
    console.log(`FAULT gpucall bad spec ${spec} (give call)`);
    return;
  }
  const [iface, method] = want.call;
  const proto = globalThis[iface] && globalThis[iface].prototype;
  if (!proto || typeof proto[method] !== 'function') {
    console.log(`FAULT gpucall bad spec ${spec} (${iface}.${method} is not a method in this browser)`);
    return;
  }
  const kind = want.kind || 'range';
  if (kind === 'short' && want.call.join('.') !== 'GPUBuffer.getMappedRange') {
    console.log(`FAULT gpucall bad spec ${spec} (kind:short is for GPUBuffer.getMappedRange)`);
    return;
  }
  if (want.nth === 0) {
    console.log(`FAULT gpucall bad spec ${spec} (nth counts from 1)`);
    return;
  }
  const nth = want.nth || 1;
  const atcreation = want.atcreation || 0;
  if (atcreation > 1 || (atcreation && iface !== 'GPUBuffer')) {
    console.log(`FAULT gpucall bad spec ${spec} (atcreation is 0 or 1, for GPUBuffer methods)`);
    return;
  }
  // buffers created mapped at creation (atcreation:1)
  const createdMapped = new WeakSet();
  if (atcreation) {
    const createBuffer = GPUDevice.prototype.createBuffer;
    GPUDevice.prototype.createBuffer = function (desc) {
      const buffer = createBuffer.call(this, desc);
      if (desc && desc.mappedAtCreation) {
        createdMapped.add(buffer);
      }
      return buffer;
    };
  }
  const after = want.after || 0;
  const make = () => kind === 'type' ? new TypeError('injected: ' + iface + '.' + method + ' failed')
    : kind === 'operation' ? new DOMException('injected: ' + iface + '.' + method + ' failed', 'OperationError')
    : kind === 'invalidstate' ? new DOMException('injected: ' + iface + '.' + method + ' failed', 'InvalidStateError')
    : kind === 'string' ? 'injected: ' + iface + '.' + method + ' failed'
    : kind === 'object' ? { reason: 'injected: ' + iface + '.' + method + ' failed' }
    : new RangeError('injected: Range consisting of offset and length are out of bounds');
  let seen = 0;
  const original = proto[method];
  proto[method] = function (...args) {
    if (seen < nth && performance.now() >= after && (!atcreation || createdMapped.has(this)) && ++seen === nth) {
      console.log(`FAULT gpucall injected call=${iface}.${method} nth=${nth} after=${after} kind=${kind} atcreation=${atcreation} t=${Math.round(performance.now())}`);
      if (kind === 'short') {
        const mapped = original.apply(this, args);
        return mapped.byteLength > 4 ? mapped.slice(0, mapped.byteLength - 4) : new ArrayBuffer(0);
      }
      throw make();
    }
    return original.apply(this, args);
  };
  console.log(`FAULT gpucall armed call=${iface}.${method} nth=${nth} after=${after} kind=${kind} atcreation=${atcreation}`);
})();
