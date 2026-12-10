// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Test only, never staged with a page: an init script for run_page.py (webrun.py run --init-script fault_gpuoom.js).
// It makes a WebGPU device report out of memory the way a browser does for an allocation it cannot make: after the k-th
// matching creation, in a later task, the device that made it gets an uncapturederror event carrying a GPUOutOfMemoryError.
// That runs the engine's real handling of it on whichever device made the object: the page's device (the default) or the
// engine's own one (-WebGPUNoPageDevice); the wrapped call's `this` is that device, so no other handle is kept.
//   failGpuOom=call:<texture|buffer>,nth:<k>,burst:<n>
// call: the creation to follow, createTexture or a createBuffer not mapped at creation (texture by default); nth: the k-th
// such creation (1 by default); burst: how many events to send in that one task (1 by default; 2 tests a burst). The message
// is "injected: Out of memory". A spec with any other key or value (a count of 0 included) arms nothing and says so, and a
// browser without the error classes prints "FAULT gpuoom unsupported ...". Prints "FAULT gpuoom injected call=<call> nth=<k>
// burst=<n>".
(() => {
  const spec = new URLSearchParams(location.search).get('failGpuOom');
  if (!spec) {
    return;
  }
  if (typeof GPUDevice === 'undefined' || typeof GPUOutOfMemoryError === 'undefined' || typeof GPUUncapturedErrorEvent === 'undefined') {
    console.log(`FAULT gpuoom unsupported ${spec} (this browser has no GPUDevice, GPUOutOfMemoryError or GPUUncapturedErrorEvent)`);
    return;
  }
  const want = {};
  for (const part of spec.split(',')) {
    // counts are 1 or more: a 0 is a bad spec, never the default
    const match = /^(?:(nth|burst):([1-9]\d*)|(call):(texture|buffer))$/.exec(part.trim());
    const key = match && (match[1] || match[3]);
    if (!match || key in want) {
      console.log(`FAULT gpuoom bad spec ${spec} (expected call:texture|buffer[,nth:<n>][,burst:<n>], counts from 1)`);
      return;
    }
    want[key] = match[1] ? Number(match[2]) : match[4];
  }
  const call = want.call || 'texture';
  const nth = want.nth || 1;
  const burst = want.burst || 1;
  let seen = 0;
  const name = call === 'texture' ? 'createTexture' : 'createBuffer';
  const original = GPUDevice.prototype[name];
  GPUDevice.prototype[name] = function (desc) {
    const made = original.call(this, desc);
    if ((call === 'texture' || !(desc && desc.mappedAtCreation)) && ++seen === nth) {
      const device = this;
      console.log(`FAULT gpuoom injected call=${call} nth=${nth} burst=${burst}`);
      setTimeout(() => {
        for (let i = 0; i < burst; ++i) {
          device.dispatchEvent(new GPUUncapturedErrorEvent('uncapturederror', { error: new GPUOutOfMemoryError('injected: Out of memory') }));
        }
      }, 0);
    }
    return made;
  };
  console.log(`FAULT gpuoom armed call=${call} nth=${nth} burst=${burst}`);
})();
