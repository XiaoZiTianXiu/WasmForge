// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Test only, never staged with a page: an init script for run_page.py (webrun.py run --init-script fault_createbuffer.js).
// It makes the page's GPUDevice.createBuffer throw for one buffer, as a browser may when it cannot allocate it, so the
// engine's handling of that failure runs through the real WebGPU bindings.
// The page's query picks the create and the exception:
//   failCreateBuffer=size:<bytes>,usage:<GPUBufferUsage bits>,nth:<k>,mapped:<0|1>,oddsize:<0|1>,kind:<kind>
// size, usage, nth or any of them pick the k-th matching create (nth, 1 by default); mapped:1 (the default) matches creates
// mapped at creation only, mapped:0 creates that are not. kind is what is thrown: range (the default, a RangeError), type (a
// TypeError), operation (a DOMException named OperationError), invalidstate (a DOMException named InvalidStateError with the
// text one browser gives when it cannot reach its GPU process), invalidstatewords (the same with a text that names memory),
// string (the plain string "out of memory") or object (an object that is not an Error). oddsize:1 makes the size one byte
// smaller before the throw, as a caller's bug would (a size mapped at creation that is not a multiple of 4).
// A spec with any other key or value arms nothing and says so. The injection prints
// "FAULT createBuffer injected size=<n> usage=<u> nth=<k> mapped=<0|1> kind=<kind>".
(() => {
  const spec = new URLSearchParams(location.search).get('failCreateBuffer');
  if (!spec || typeof GPUDevice === 'undefined') {
    return;
  }
  // strict: only size, usage, nth, mapped, oddsize and kind, each once; anything else arms nothing and says so
  const want = {};
  for (const part of spec.split(',')) {
    const match = /^(?:(size|usage|nth|mapped|oddsize):(\d+)|(kind):(range|type|operation|invalidstate|invalidstatewords|string|object))$/.exec(part.trim());
    const key = match && (match[1] || match[3]);
    if (!match || key in want) {
      console.log(`FAULT createBuffer bad spec ${spec} (expected [size:<n>][,usage:<n>][,nth:<n>][,mapped:0|1][,oddsize:0|1][,kind:<kind>])`);
      return;
    }
    want[key] = match[1] ? Number(match[2]) : match[4];
  }
  const mapped = want.mapped === undefined ? 1 : want.mapped;
  const kind = want.kind || 'range';
  const oddsize = want.oddsize || 0;
  if ((mapped !== 0 && mapped !== 1) || (oddsize !== 0 && oddsize !== 1)) {
    console.log(`FAULT createBuffer bad spec ${spec} (mapped and oddsize are 0 or 1)`);
    return;
  }
  if (mapped && want.size !== undefined && (want.size === 0 || want.size % 4 !== 0)) {
    console.log(`FAULT createBuffer bad spec ${spec} (a size mapped at creation is a non-zero multiple of 4)`);
    return;
  }
  if (want.size === undefined && want.usage === undefined && want.nth === undefined) {
    console.log(`FAULT createBuffer bad spec ${spec} (give size, usage or nth)`);
    return;
  }
  if (want.nth === 0) {
    console.log(`FAULT createBuffer bad spec ${spec} (nth counts from 1)`);
    return;
  }
  const nth = want.nth || 1;
  // Most texts name memory on purpose: no line the bindings print may read as out of memory
  const make = () => kind === 'type' ? new TypeError('injected: Out of memory')
    : kind === 'operation' ? new DOMException('injected: Out of memory', 'OperationError')
    : kind === 'invalidstate' ? new DOMException('GPUDevice.createBuffer: Unable to create buffer.', 'InvalidStateError')
    : kind === 'invalidstatewords' ? new DOMException('injected: Out of memory', 'InvalidStateError')
    : kind === 'string' ? 'out of memory'
    : kind === 'object' ? { reason: 'injected: Out of memory' }
    : new RangeError('injected: the mapping could not be allocated');
  let seen = 0;
  const createBuffer = GPUDevice.prototype.createBuffer;
  GPUDevice.prototype.createBuffer = function (desc) {
    if (desc && !!desc.mappedAtCreation === !!mapped && (want.size === undefined || Number(desc.size) === want.size)
        && (want.usage === undefined || Number(desc.usage) === want.usage) && ++seen === nth) {
      if (oddsize) {
        desc.size = Number(desc.size) - 1;   // the caller's bug: the bindings classify the call by the descriptor they passed
      }
      console.log(`FAULT createBuffer injected size=${desc.size} usage=${desc.usage} nth=${nth} mapped=${mapped} kind=${kind}`);
      throw make();
    }
    return createBuffer.call(this, desc);
  };
  console.log(`FAULT createBuffer armed size=${want.size} usage=${want.usage} nth=${nth} mapped=${mapped} oddsize=${oddsize} kind=${kind}`);
})();
