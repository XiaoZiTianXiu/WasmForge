// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Test only, never staged with a page: an init script for run_page.py (--init-script fault_shortmap.js) that gives one buffer
// created mapped at creation a mapping shorter than the buffer, as WebKit can under GPU-process memory pressure (UE-416157: on
// iOS a buffer mapped at creation whose allocation fails comes back with a short or empty mapping instead of failing the create).
// Every GPUBuffer.getMappedRange(offset, size) of that buffer then returns only the bytes of [offset, offset + size) that lie in
// its first <backing> bytes (an empty ArrayBuffer past them), so a write into the range that reaches past them does not fit.
// The page's query picks the buffer and the mapping:
//   failMappedRange=nth:<k>,after:<ms>,usage:<bits>,minsize:<bytes>,kind:<short|empty>
// nth: the k-th buffer created mapped at creation (1 by default) counted from the first create at or after <ms> milliseconds since
// the page's navigation start (after, 0 by default) whose usage is exactly <bits> (usage, any by default; the RHI's staging
// upload, WebGPUCreateBufferWithData from WebGPUCopyWordsInOrder, is GPUBufferUsage.COPY_SRC = 4) and whose size is at least
// minsize bytes (0 by default). kind: short (the default: backing = the buffer's size less 4 bytes, so the write that reaches
// the buffer's end is short) or empty (backing = 0: every range is empty). Only the browser main thread (a window) is armed.
// A spec with any other key or value arms nothing and says so. Prints "FAULT shortmap armed ...", then
// "FAULT shortmap injected size=<bytes> usage=<bits> kind=<kind> ..." at the create it picked and "FAULT shortmap short ..."
// at each getMappedRange it shortened
(() => {
  const spec = new URLSearchParams(location.search).get('failMappedRange');
  if (!spec || typeof window === 'undefined' || typeof GPUDevice === 'undefined' || typeof GPUBuffer === 'undefined') {
    return;
  }
  const want = {};
  for (const part of spec.split(',')) {
    const match = /^(?:(nth|after|usage|minsize):(\d+)|(kind):(short|empty))$/.exec(part.trim());
    const key = match && (match[1] || match[3]);
    if (!match || key in want) {
      console.log(`FAULT shortmap bad spec ${spec} (expected nth:<k>,after:<ms>,usage:<bits>,minsize:<bytes>,kind:<short|empty>)`);
      return;
    }
    want[key] = match[1] ? Number(match[2]) : match[4];
  }
  if (want.nth === 0) {
    console.log(`FAULT shortmap bad spec ${spec} (nth counts from 1)`);
    return;
  }
  const nth = want.nth || 1, after = want.after || 0, minsize = want.minsize || 0, kind = want.kind || 'short';
  const backingOf = new WeakMap();   // buffer -> the bytes its mapping really has
  let seen = 0;
  const createBuffer = GPUDevice.prototype.createBuffer;
  GPUDevice.prototype.createBuffer = function (desc) {
    const buffer = createBuffer.call(this, desc);
    if (desc && desc.mappedAtCreation && seen < nth && performance.now() >= after
        && (want.usage === undefined || Number(desc.usage) === want.usage) && Number(desc.size) >= minsize && ++seen === nth) {
      const size = Number(desc.size);
      const backing = kind === 'empty' ? 0 : Math.max(0, size - 4);
      backingOf.set(buffer, backing);
      console.log(`FAULT shortmap injected size=${size} usage=${Number(desc.usage)} kind=${kind} backing=${backing} nth=${nth} after=${after} t=${Math.round(performance.now())}`);
    }
    return buffer;
  };
  const getMappedRange = GPUBuffer.prototype.getMappedRange;
  GPUBuffer.prototype.getMappedRange = function (...args) {
    const mapped = getMappedRange.apply(this, args);
    const backing = backingOf.get(this);
    if (backing === undefined) {
      return mapped;
    }
    const offset = Number(args[0] || 0);
    const got = Math.max(0, Math.min(mapped.byteLength, backing - offset));
    if (got >= mapped.byteLength) {
      return mapped;
    }
    console.log(`FAULT shortmap short offset=${offset} asked=${mapped.byteLength} got=${got}`);
    return got > 0 ? mapped.slice(0, got) : new ArrayBuffer(0);
  };
  console.log(`FAULT shortmap armed nth=${nth} after=${after} usage=${want.usage === undefined ? 'any' : want.usage} minsize=${minsize} kind=${kind}`);
})();
