// Test only, never staged: an init script (run_page.py --init-script fault_stuckbegin.js) that reproduces the Intel Arc A770's
// begin-of-pass timestamp that does not advance (UE-411822, UE-413256: Chrome and Edge, Dawn D3D12) on any adapter with
// timestamp-query. Every beginning-of-pass timestamp the page reads back (a pass's timestampWrites.beginningOfPassWriteIndex,
// followed through resolveQuerySet and copyBufferToBuffer into the buffer the page maps) reads the first such timestamp read
// back, as -WebGPUTestStuckBeginTimestamp does in the RHI; end timestamps are left alone. The page's query picks the variant:
//   stuckBegin=0       off (the init script does nothing)
//   stuckBegin=zero    every begin reads 0 (a begin that was never written; also seen on the A770 once, UE-411822 verification)
//   wallExtraMs=<ms>   onSubmittedWorkDone resolves this much later (the queue and browser overhead that made the A770's wall-time
//                      reading about 30 % slower than its timestamp reading, 0.51 against 0.39 ms per draw)
// Prints "FAULT stuckbegin armed ..." once, and "FAULT stuckbegin patched N" for the first few patched reads.
(() => {
  const q = new URLSearchParams(location.search);
  const mode = q.get('stuckBegin') || '1';
  if (mode === '0' || typeof GPUCommandEncoder === 'undefined') return;
  const extraMs = Math.max(0, Number(q.get('wallExtraMs')) || 0);
  console.log(`FAULT stuckbegin armed (mode ${mode === 'zero' ? 'zero' : 'first'}, wallExtraMs ${extraMs})`);
  const beginSlots = new WeakMap();   // GPUQuerySet -> Set of query indices written at the beginning of a pass
  const bufferSlots = new WeakMap();  // GPUBuffer -> Set of byte offsets holding a begin timestamp
  const slotsOf = (map, key) => { let s = map.get(key); if (!s) map.set(key, (s = new Set())); return s; };
  let first = null;
  let patched = 0;
  const note = (desc) => {
    const tw = desc && desc.timestampWrites;
    if (tw && tw.querySet && tw.beginningOfPassWriteIndex !== undefined) slotsOf(beginSlots, tw.querySet).add(tw.beginningOfPassWriteIndex);
  };
  const E = GPUCommandEncoder.prototype;
  for (const name of ['beginRenderPass', 'beginComputePass']) {
    const orig = E[name];
    E[name] = function (desc) { note(desc); return orig.apply(this, arguments); };
  }
  const resolve = E.resolveQuerySet;
  E.resolveQuerySet = function (querySet, firstQuery, count, dst, offset) {
    const s = beginSlots.get(querySet);
    if (s) for (const i of s) if (i >= firstQuery && i < firstQuery + count) slotsOf(bufferSlots, dst).add(offset + (i - firstQuery) * 8);
    return resolve.apply(this, arguments);
  };
  const copy = E.copyBufferToBuffer;
  E.copyBufferToBuffer = function (src, a, b, c, d) {
    // (src, srcOffset, dst, dstOffset, size) or the short form (src, dst, size)
    const [srcOff, dst, dstOff, size] = typeof a === 'number' ? [a, b, c, d] : [0, a, 0, b];
    const s = bufferSlots.get(src);
    if (s) for (const o of s) if (o >= srcOff && (size === undefined || o + 8 <= srcOff + size)) slotsOf(bufferSlots, dst).add(dstOff + o - srcOff);
    return copy.apply(this, arguments);
  };
  const map = GPUBuffer.prototype.getMappedRange;
  GPUBuffer.prototype.getMappedRange = function (offset, size) {
    const range = map.apply(this, arguments);
    const s = bufferSlots.get(this);
    const base = offset || 0;
    if (s) {
      for (const o of s) {
        if (o < base || o + 8 > base + range.byteLength) continue;
        const v = new BigUint64Array(range, o - base, 1);
        if (mode === 'zero') v[0] = 0n;
        else if (first === null) first = v[0];
        else v[0] = first;
        if (patched++ < 3) console.log(`FAULT stuckbegin patched ${patched}: begin reads ${v[0]}`);
      }
    }
    return range;
  };
  if (extraMs) {
    const done = GPUQueue.prototype.onSubmittedWorkDone;
    GPUQueue.prototype.onSubmittedWorkDone = function () {
      return done.apply(this, arguments).then((v) => new Promise((r) => setTimeout(() => r(v), extraMs)));
    };
  }
})();
