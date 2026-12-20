// Copyright Epic Games, Inc. All Rights Reserved.
// ONNX Runtime Web bridge for NNERuntimeWasm (WASM SIMD CPU + shared-GPUDevice WebGPU EP / RDG zero-copy).
// Closure-safe (--closure 1), Memory64-safe (all Wasm heap addresses cross as doubles), zero JSPI/Asyncify dependency.
// Async JS Promises signal completion to waiting pthread workers via Atomics.store + Atomics.notify.

mergeInto(LibraryManager.library, {
  $UEWasmNNE: {
    sessions: null,
    nextHandle: 1,
    loadingPromise: null,
    utf8Encoder: null,

    getSessions: function() {
      if (!UEWasmNNE.sessions) UEWasmNNE.sessions = new Map();
      return UEWasmNNE.sessions;
    },

    getEncoder: function() {
      if (!UEWasmNNE.utf8Encoder) UEWasmNNE.utf8Encoder = new TextEncoder();
      return UEWasmNNE.utf8Encoder;
    },

    heapU8: function() {
      if (typeof wasmMemory !== 'undefined' && wasmMemory && wasmMemory.buffer && wasmMemory.buffer !== HEAPU8.buffer) {
        return new Uint8Array(wasmMemory.buffer);
      }
      return HEAPU8;
    },

    heapI32: function() {
      if (typeof wasmMemory !== 'undefined' && wasmMemory && wasmMemory.buffer && wasmMemory.buffer !== HEAP32.buffer) {
        return new Int32Array(wasmMemory.buffer);
      }
      return HEAP32;
    },

    dataView: function() {
      var mem = UEWasmNNE.heapU8();
      return new DataView(mem.buffer, mem.byteOffset, mem.byteLength);
    },

    signalCompletion: function(completionPtr, result) {
      var addr = Number(completionPtr);
      if (!addr) return;
      var i32 = UEWasmNNE.heapI32();
      var idx = addr / 4;
      Atomics.store(i32, idx + 1, result | 0);
      Atomics.store(i32, idx, 1);
      try { Atomics.notify(i32, idx); } catch (_) {}
    },

    readDoubles: function(addr, count) {
      var out = new Array(count);
      var base = Number(addr);
      if (!base || count <= 0) return out;
      var dv = UEWasmNNE.dataView();
      for (var i = 0; i < count; ++i) {
        out[i] = dv.getFloat64(base + i * 8, true);
      }
      return out;
    },

    readInt32s: function(addr, count) {
      var out = new Array(count);
      var base = Number(addr);
      if (!base || count <= 0) return out;
      var dv = UEWasmNNE.dataView();
      for (var i = 0; i < count; ++i) {
        out[i] = dv.getInt32(base + i * 4, true);
      }
      return out;
    },

    nneTypeToOrt: function(typeId) {
      switch (typeId) {
        case 2:  return 'bool';
        case 3:  return 'float16';
        case 4:  return 'float32';
        case 5:  return 'float64';
        case 6:  return 'int8';
        case 7:  return 'int16';
        case 8:  return 'int32';
        case 9:  return 'int64';
        case 10: return 'uint8';
        case 11: return 'uint16';
        case 12: return 'uint32';
        case 13: return 'uint64';
        default: return 'float32';
      }
    },

    makeTypedArrayFromBuffer: function(ortType, arrayBuf) {
      switch (ortType) {
        case 'bool':    return new Uint8Array(arrayBuf);
        case 'float16': return new Uint16Array(arrayBuf);
        case 'float32': return new Float32Array(arrayBuf);
        case 'float64': return new Float64Array(arrayBuf);
        case 'int8':    return new Int8Array(arrayBuf);
        case 'int16':   return new Int16Array(arrayBuf);
        case 'int32':   return new Int32Array(arrayBuf);
        case 'int64':   return new BigInt64Array(arrayBuf);
        case 'uint8':   return new Uint8Array(arrayBuf);
        case 'uint16':  return new Uint16Array(arrayBuf);
        case 'uint32':  return new Uint32Array(arrayBuf);
        case 'uint64':  return new BigUint64Array(arrayBuf);
        default:        return new Float32Array(arrayBuf);
      }
    },

    resolveScriptUrl: function() {
      var mod = (typeof Module !== 'undefined' && Module) ? Module : null;
      var configured = mod && mod['wasmNneScriptUrl'];
      if (configured) return String(configured);
      var base = '';
      if (typeof scriptDirectory !== 'undefined' && scriptDirectory) {
        base = scriptDirectory;
      } else if (typeof globalThis !== 'undefined' && globalThis['location'] && globalThis['location']['href']) {
        base = globalThis['location']['href'];
      }
      if (base) {
        try {
          return new URL('wasm-nne/ort.webgpu.min.js', base).href;
        } catch (_) {}
      }
      return './wasm-nne/ort.webgpu.min.js';
    },

    loadOrt: function() {
      if (typeof globalThis !== 'undefined' && globalThis['ort']) {
        return Promise.resolve(globalThis['ort']);
      }
      if (!UEWasmNNE.loadingPromise) {
        UEWasmNNE.loadingPromise = new Promise(function(resolve, reject) {
          var url = UEWasmNNE.resolveScriptUrl();
          if (typeof document !== 'undefined' && document['head']) {
            var script = document['createElement']('script');
            var done = false;
            var timer = setTimeout(function() {
              if (done) return;
              done = true;
              script['onload'] = null;
              script['onerror'] = null;
              if (script['remove']) script['remove']();
              reject(new Error('Timed out loading ONNX Runtime Web from ' + url));
            }, 30000);
            script['onload'] = function() {
              if (done) return;
              done = true;
              clearTimeout(timer);
              script['onload'] = null;
              script['onerror'] = null;
              if (typeof globalThis !== 'undefined' && globalThis['ort']) {
                resolve(globalThis['ort']);
              } else {
                reject(new Error('ONNX Runtime Web script loaded without globalThis.ort'));
              }
            };
            script['onerror'] = function() {
              if (done) return;
              done = true;
              clearTimeout(timer);
              script['onload'] = null;
              script['onerror'] = null;
              reject(new Error('Failed to load ONNX Runtime Web from ' + url));
            };
            script['src'] = url;
            document['head']['appendChild'](script);
            return;
          }

          if (typeof importScripts === 'function' && !/\.mjs(\?|#|$)/i.test(url)) {
            try {
              importScripts(url);
              if (typeof globalThis !== 'undefined' && globalThis['ort']) {
                resolve(globalThis['ort']);
                return;
              }
            } catch (_) {}
          }

          var dynamicImport = new Function('u', 'return import(u);');
          dynamicImport(url).then(function(mod) {
            var lib = (typeof globalThis !== 'undefined' && globalThis['ort']) || (mod && (mod['default'] || mod));
            if (lib && lib['InferenceSession']) {
              globalThis['ort'] = lib;
              resolve(lib);
            } else {
              reject(new Error('ONNX Runtime Web ESM module missing InferenceSession'));
            }
          }).catch(function(error) {
            reject(error || new Error('Failed to import ONNX Runtime Web in worker'));
          });
        }).catch(function(error) {
          UEWasmNNE.loadingPromise = null;
          throw error;
        });
      }
      return UEWasmNNE.loadingPromise;
    },

    buildMetadataList: function(names, metadataObj) {
      var list = [];
      for (var i = 0; i < names.length; ++i) {
        var name = String(names[i]);
        var entry = null;
        if (Array.isArray(metadataObj) && metadataObj[i]) {
          entry = metadataObj[i];
        } else if (metadataObj && typeof metadataObj === 'object' && metadataObj[name]) {
          entry = metadataObj[name];
        }
        var dataType = (entry && entry['type']) ? String(entry['type']) : 'float32';
        var rawShape = (entry && Array.isArray(entry['shape'])) ? entry['shape'] : [];
        var shape = [];
        for (var j = 0; j < rawShape.length; ++j) {
          var dim = Number(rawShape[j]);
          shape.push(Number.isFinite(dim) && dim > 0 ? Math.floor(dim) : -1);
        }
        list.push({ 'name': name, 'type': dataType, 'shape': shape });
      }
      return list;
    }
  },

  wasm_nne_create_session__sig: 'vddidd',
  wasm_nne_create_session__deps: ['$UEWasmNNE', '$WebGPU'],
  wasm_nne_create_session: function(modelDataPtr, modelDataSize, useWebGPU, wgpuDevicePtr, completionPtr) {
    (async function() {
      var resultHandle = 0;
      try {
        var addr = Number(modelDataPtr);
        var size = Number(modelDataSize);
        if (!addr || size <= 0) return;

        // Copy out of SharedArrayBuffer-backed Wasm memory into a standalone ArrayBuffer before awaiting.
        var mem = UEWasmNNE.heapU8();
        var modelBytes = mem.slice(addr, addr + size);

        var ort = await UEWasmNNE.loadOrt();
        if (!ort || !ort['InferenceSession']) return;

        if (ort['env'] && ort['env']['wasm']) {
          ort['env']['wasm']['simd'] = true;
          // Avoid spawning nested pthreads inside UE's worker pool.
          ort['env']['wasm']['numThreads'] = 1;
        }

        var providers = ['wasm'];
        if (useWebGPU) {
          var devicePtr = Number(wgpuDevicePtr);
          var wgpuDevice = (devicePtr && typeof WebGPU !== 'undefined' && typeof WebGPU.getJsObject === 'function')
            ? WebGPU.getJsObject(devicePtr)
            : null;
          if (wgpuDevice && ort['env'] && ort['env']['webgpu']) {
            ort['env']['webgpu']['device'] = wgpuDevice;
          }
          providers = ['webgpu', 'wasm'];
        }

        var session = await ort['InferenceSession']['create'](modelBytes, {
          'executionProviders': providers
        });

        var inputNames = Array.isArray(session['inputNames']) ? session['inputNames'] : [];
        var outputNames = Array.isArray(session['outputNames']) ? session['outputNames'] : [];
        var metaJson = JSON.stringify({
          'inputs': UEWasmNNE.buildMetadataList(inputNames, session['inputMetadata']),
          'outputs': UEWasmNNE.buildMetadataList(outputNames, session['outputMetadata'])
        });

        var handle = UEWasmNNE.nextHandle++;
        UEWasmNNE.getSessions().set(handle, {
          'ort': ort,
          'session': session,
          'inputNames': inputNames,
          'outputNames': outputNames,
          'metaBytes': UEWasmNNE.getEncoder().encode(metaJson)
        });
        resultHandle = handle;
      } catch (error) {
        if (typeof err === 'function') {
          err('[NNERuntimeWasm] Session creation failed: ' + (error && error['message'] ? error['message'] : error));
        }
        resultHandle = 0;
      } finally {
        UEWasmNNE.signalCompletion(completionPtr, resultHandle);
      }
    })();
  },

  wasm_nne_destroy_session__sig: 'vi',
  wasm_nne_destroy_session__deps: ['$UEWasmNNE'],
  wasm_nne_destroy_session: function(sessionHandle) {
    try {
      var record = UEWasmNNE.getSessions().get(sessionHandle);
      if (!record) return;
      UEWasmNNE.getSessions().delete(sessionHandle);
      var session = record['session'];
      if (session && typeof session['release'] === 'function') {
        var maybePromise = session['release']();
        if (maybePromise && typeof maybePromise['catch'] === 'function') {
          maybePromise['catch'](function() {});
        }
      }
    } catch (_) {}
  },

  wasm_nne_get_io_metadata_json__sig: 'iidi',
  wasm_nne_get_io_metadata_json__deps: ['$UEWasmNNE'],
  wasm_nne_get_io_metadata_json: function(sessionHandle, outBufPtr, outBufSize) {
    try {
      var record = UEWasmNNE.getSessions().get(sessionHandle);
      if (!record) return 0;
      var bytes = record['metaBytes'];
      var addr = Number(outBufPtr);
      if (!addr || outBufSize <= 0) {
        return bytes.byteLength;
      }
      var count = Math.min(bytes.byteLength, outBufSize);
      UEWasmNNE.heapU8().set(bytes.subarray(0, count), addr);
      return count;
    } catch (_) {
      return 0;
    }
  },

  wasm_nne_run_sync__sig: 'viidddddidddddd',
  wasm_nne_run_sync__deps: ['$UEWasmNNE'],
  wasm_nne_run_sync: function(
    sessionHandle,
    numInputs,
    inputPtrsAddr,
    inputByteSizesAddr,
    inputTypesAddr,
    inputRankOffsetsAddr,
    inputDimsAddr,
    numOutputs,
    outputPtrsAddr,
    outputByteSizesAddr,
    outputTypesAddr,
    outputRankOffsetsAddr,
    outputDimsAddr,
    completionPtr
  ) {
    (async function() {
      var createdInputs = [];
      var ok = 0;
      try {
        var record = UEWasmNNE.getSessions().get(sessionHandle);
        if (!record) return;

        var ort = record['ort'];
        var session = record['session'];
        var inputNames = record['inputNames'];
        var outputNames = record['outputNames'];
        if (numInputs !== inputNames.length || numOutputs !== outputNames.length) return;

        var mem = UEWasmNNE.heapU8();
        var inPtrs = UEWasmNNE.readDoubles(inputPtrsAddr, numInputs);
        var inSizes = UEWasmNNE.readDoubles(inputByteSizesAddr, numInputs);
        var inTypes = UEWasmNNE.readInt32s(inputTypesAddr, numInputs);
        var inOffsets = UEWasmNNE.readInt32s(inputRankOffsetsAddr, numInputs + 1);
        var totalInDims = inOffsets.length > 0 ? inOffsets[inOffsets.length - 1] : 0;
        var inAllDims = UEWasmNNE.readInt32s(inputDimsAddr, totalInDims);

        var feeds = {};
        for (var i = 0; i < numInputs; ++i) {
          var ptr = Number(inPtrs[i]);
          var byteSize = Number(inSizes[i]);
          var ortType = UEWasmNNE.nneTypeToOrt(inTypes[i]);
          var copyBuf = (ptr && byteSize > 0) ? mem.slice(ptr, ptr + byteSize).buffer : new ArrayBuffer(0);
          var typed = UEWasmNNE.makeTypedArrayFromBuffer(ortType, copyBuf);
          var dims = inAllDims.slice(inOffsets[i], inOffsets[i + 1]);
          var tensor = new ort['Tensor'](ortType, typed, dims);
          createdInputs.push(tensor);
          feeds[inputNames[i]] = tensor;
        }

        var results = await session['run'](feeds);

        var outPtrs = UEWasmNNE.readDoubles(outputPtrsAddr, numOutputs);
        var outSizes = UEWasmNNE.readDoubles(outputByteSizesAddr, numOutputs);
        var outMem = UEWasmNNE.heapU8();
        for (var j = 0; j < numOutputs; ++j) {
          var outTensor = results[outputNames[j]];
          if (!outTensor || !outTensor['data']) return;
          var outData = outTensor['data'];
          var dstAddr = Number(outPtrs[j]);
          var dstCap = Number(outSizes[j]);
          var srcBytes = new Uint8Array(outData.buffer, outData.byteOffset, outData.byteLength);
          if (dstAddr && dstCap > 0) {
            if (srcBytes.byteLength > dstCap) return;
            outMem.set(srcBytes, dstAddr);
          }
          if (typeof outTensor['dispose'] === 'function') {
            outTensor['dispose']();
          }
        }
        ok = 1;
      } catch (error) {
        if (typeof err === 'function') {
          err('[NNERuntimeWasm] RunSync failed: ' + (error && error['message'] ? error['message'] : error));
        }
        ok = 0;
      } finally {
        for (var k = 0; k < createdInputs.length; ++k) {
          if (createdInputs[k] && typeof createdInputs[k]['dispose'] === 'function') {
            try { createdInputs[k]['dispose'](); } catch (_) {}
          }
        }
        UEWasmNNE.signalCompletion(completionPtr, ok);
      }
    })();
  },

  wasm_nne_run_rdg_zero_copy__sig: 'viiddddiddddd',
  wasm_nne_run_rdg_zero_copy__deps: ['$UEWasmNNE', '$WebGPU'],
  wasm_nne_run_rdg_zero_copy: function(
    sessionHandle,
    numInputs,
    inputGpuBufsAddr,
    inputTypesAddr,
    inputRankOffsetsAddr,
    inputDimsAddr,
    numOutputs,
    outputGpuBufsAddr,
    outputTypesAddr,
    outputRankOffsetsAddr,
    outputDimsAddr,
    completionPtr
  ) {
    (async function() {
      var ok = 0;
      try {
        var record = UEWasmNNE.getSessions().get(sessionHandle);
        if (!record) return;

        var ort = record['ort'];
        var session = record['session'];
        var inputNames = record['inputNames'];
        var outputNames = record['outputNames'];
        if (numInputs !== inputNames.length || numOutputs !== outputNames.length) return;
        if (!ort['Tensor'] || typeof ort['Tensor']['fromGpuBuffer'] !== 'function') return;
        if (typeof WebGPU === 'undefined' || typeof WebGPU.getJsObject !== 'function') return;

        var inBufPtrs = UEWasmNNE.readDoubles(inputGpuBufsAddr, numInputs);
        var inTypes = UEWasmNNE.readInt32s(inputTypesAddr, numInputs);
        var inOffsets = UEWasmNNE.readInt32s(inputRankOffsetsAddr, numInputs + 1);
        var totalInDims = inOffsets.length > 0 ? inOffsets[inOffsets.length - 1] : 0;
        var inAllDims = UEWasmNNE.readInt32s(inputDimsAddr, totalInDims);

        var feeds = {};
        for (var i = 0; i < numInputs; ++i) {
          var inBuf = WebGPU.getJsObject(Number(inBufPtrs[i]));
          if (!inBuf) return;
          var inDims = inAllDims.slice(inOffsets[i], inOffsets[i + 1]);
          feeds[inputNames[i]] = ort['Tensor']['fromGpuBuffer'](inBuf, {
            'dataType': UEWasmNNE.nneTypeToOrt(inTypes[i]),
            'dims': inDims
          });
        }

        var outBufPtrs = UEWasmNNE.readDoubles(outputGpuBufsAddr, numOutputs);
        var outTypes = UEWasmNNE.readInt32s(outputTypesAddr, numOutputs);
        var outOffsets = UEWasmNNE.readInt32s(outputRankOffsetsAddr, numOutputs + 1);
        var totalOutDims = outOffsets.length > 0 ? outOffsets[outOffsets.length - 1] : 0;
        var outAllDims = UEWasmNNE.readInt32s(outputDimsAddr, totalOutDims);

        var fetches = {};
        for (var j = 0; j < numOutputs; ++j) {
          var outBuf = WebGPU.getJsObject(Number(outBufPtrs[j]));
          if (!outBuf) return;
          var outDims = outAllDims.slice(outOffsets[j], outOffsets[j + 1]);
          fetches[outputNames[j]] = ort['Tensor']['fromGpuBuffer'](outBuf, {
            'dataType': UEWasmNNE.nneTypeToOrt(outTypes[j]),
            'dims': outDims
          });
        }

        // Caller retains ownership of UE RDG GPUBuffers; zero CPU readback.
        await session['run'](feeds, fetches, {
          'preferredOutputLocation': 'gpu-buffer'
        });
        ok = 1;
      } catch (error) {
        if (typeof err === 'function') {
          err('[NNERuntimeWasm] Zero-copy RDG inference failed: ' + (error && error['message'] ? error['message'] : error));
        }
        ok = 0;
      } finally {
        UEWasmNNE.signalCompletion(completionPtr, ok);
      }
    })();
  }
});
