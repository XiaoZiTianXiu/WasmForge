// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Test only, never staged with a page: an init script for run_page.py (webrun.py run --init-script fault_mapasync.js).
// It makes one answer of the page's WebGPU device unexpected, so the WebGPU bindings' handling of it runs for real:
//   failMapAsync=nth:<k>,count:<n>,name:<Name>,value:<error|string>,text:<memory|plain>   the k-th GPUBuffer.mapAsync (1 by
//       default) and the n-1 after it (n is 1 by default) reject with a DOMException of that name (UnknownError by default)
//       and the injected text, or with that text as a plain string when value is string (a rejection that is not an Error)
//   failPopScope=nth:<k>,text:<memory|plain>                  the k-th GPUDevice.popErrorScope (1 by default) resolves with an
//       error of a class the bindings do not know, its message the injected text
// The injected text: memory (the default) names memory in the page's out-of-memory pattern's words ("injected: Out of memory"
// for a map, "injected: OOM" for a scope); plain ("injected: unexpected answer") names nothing the pattern matches, for a path
// where the engine prints the browser's text on its own line.
// A spec with any other key or value arms nothing and says so. Each injection prints "FAULT <call> injected ...".
(() => {
  if (typeof GPUDevice === 'undefined' || typeof GPUBuffer === 'undefined') {
    return;
  }
  const query = new URLSearchParams(location.search);
  const parse = (spec, rule, what) => {
    const want = {};
    for (const part of spec.split(',')) {
      const match = rule.exec(part.trim());
      // the key and value of whichever alternative matched
      const at = match ? match.findIndex((v, i) => i > 0 && i % 2 === 1 && v !== undefined) : -1;
      if (!match || at < 0 || match[at] in want) {
        console.log(`FAULT ${what} bad spec ${spec}`);
        return null;
      }
      want[match[at]] = match[at + 1];
    }
    return want;
  };
  const mapSpec = query.get('failMapAsync');
  if (mapSpec) {
    // each key's value has its own shape (a count, a name, error or string)
    const want = parse(mapSpec,
      /^(?:(nth):([1-9]\d*)|(count):([1-9]\d*)|(name):([A-Za-z]+)|(value):(error|string)|(text):(memory|plain))$/, 'mapAsync');
    if (want) {
      const nth = Number(want.nth || 1), count = Number(want.count || 1), name = want.name || 'UnknownError';
      const value = want.value || 'error', text = (want.text || 'memory') === 'plain' ? 'injected: unexpected answer' : 'injected: Out of memory';
      let seen = 0;
      const mapAsync = GPUBuffer.prototype.mapAsync;
      GPUBuffer.prototype.mapAsync = function (...args) {
        ++seen;
        if (seen >= nth && seen < nth + count) {
          console.log(`FAULT mapAsync injected nth=${seen} name=${name} value=${value} text=${text}`);
          return Promise.reject(value === 'string' ? text : new DOMException(text, name));
        }
        return mapAsync.apply(this, args);
      };
      console.log(`FAULT mapAsync armed nth=${nth} count=${count} name=${name} value=${value} text=${text}`);
    }
  }
  const popSpec = query.get('failPopScope');
  if (popSpec) {
    const want = parse(popSpec, /^(?:(nth):([1-9]\d*)|(text):(memory|plain))$/, 'popErrorScope');
    if (want) {
      const nth = Number(want.nth || 1), text = (want.text || 'memory') === 'plain' ? 'injected: unexpected answer' : 'injected: OOM';
      let seen = 0;
      const popErrorScope = GPUDevice.prototype.popErrorScope;
      GPUDevice.prototype.popErrorScope = function (...args) {
        const answer = popErrorScope.apply(this, args);
        if (++seen !== nth) {
          return answer;
        }
        console.log(`FAULT popErrorScope injected nth=${nth} text=${text}`);
        // the real scope is still popped, so the device's stack stays balanced; its answer is replaced
        // an object with no name, of a named class, as a GPUError is
        return answer.then(() => new (class GPUUnknownClassError { constructor(m) { this.message = m; } })(text));
      };
      console.log(`FAULT popErrorScope armed nth=${nth} text=${text}`);
    }
  }
})();
