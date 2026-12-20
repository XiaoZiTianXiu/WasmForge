// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

addToLibrary({
	$WasmAudioCapture__deps: [
		'$UTF8ToString'
	],
	$WasmAudioCapture: {
		'exportFn': function(name) {
			if (typeof wasmExports !== 'undefined' && wasmExports && typeof wasmExports[name] === 'function') return wasmExports[name];
			if (typeof Module !== 'undefined' && Module && typeof Module['_' + name] === 'function') return Module['_' + name];
			return null;
		},
		'isAlive': function() {
			return !(typeof ABORT !== 'undefined' && ABORT) && !(typeof runtimeExited !== 'undefined' && runtimeExited);
		},
		'heapU8': function() {
			if (typeof wasmMemory !== 'undefined' && wasmMemory && wasmMemory.buffer) {
				if (typeof HEAPU8 === 'undefined' || HEAPU8.buffer !== wasmMemory.buffer || HEAPU8.byteLength !== wasmMemory.buffer.byteLength) {
					return new Uint8Array(wasmMemory.buffer);
				}
			}
			return HEAPU8;
		},
		'sharedBuffer': function() {
			if (typeof wasmMemory !== 'undefined' && wasmMemory && wasmMemory.buffer) {
				return wasmMemory.buffer;
			}
			if (typeof HEAPF32 !== 'undefined' && HEAPF32 && HEAPF32.buffer) {
				return HEAPF32.buffer;
			}
			return null;
		},
		'ensureState': function() {
			var api = Module['ueAudioCapture'];
			if (api) return api;
			api = Module['ueAudioCapture'] = {
				'devices': [],
				'devicesQueried': false,
				'deviceListenerAdded': false,
				'context': null,
				'contextListenerSet': typeof WeakSet !== 'undefined' ? new WeakSet() : null,
				'workletModules': typeof WeakMap !== 'undefined' ? new WeakMap() : null,
				'standaloneListeners': [],
				'stream': null,
				'sourceNode': null,
				'workletNode': null,
				'sinkGain': null,
				'connected': false,
				'wantCapture': false,
				'activeGeneration': 0,
				'encoder': typeof TextEncoder !== 'undefined' ? new TextEncoder() : null
			};
			return api;
		},
		'isAvailable': function() {
			return (typeof navigator !== 'undefined' &&
				navigator.mediaDevices &&
				typeof navigator.mediaDevices.getUserMedia === 'function' &&
				(typeof AudioContext !== 'undefined' || typeof globalThis['AudioContext'] !== 'undefined') &&
				typeof AudioWorkletNode !== 'undefined') ? 1 : 0;
		},
		'workletSource': function() {
			return [
				'class UECapture extends AudioWorkletProcessor {',
				'  constructor(Options) {',
				'    super();',
				'    var O = Options.processorOptions;',
				'    this.Ring = new Float32Array(O.Buffer, O.Ring, O.Frames * O.MaxChannels);',
				'    this.State = new Int32Array(O.Buffer, O.State, 8);',
				'    this.Mask = O.Frames - 1;',
				'    this.Capacity = O.Frames;',
				'    this.MaxChannels = O.MaxChannels;',
				'    this.Generation = O.Generation | 0;',
				'  }',
				'  process(Inputs, Outputs) {',
				'    if (Outputs && Outputs.length > 0) {',
				'      var Out = Outputs[0];',
				'      for (var OC = 0; OC < Out.length; ++OC) {',
				'        Out[OC].fill(0);',
				'      }',
				'    }',
				'    var CurGen = Atomics.load(this.State, 7);',
				'    var RunState = Atomics.load(this.State, 3);',
				'    if (CurGen !== this.Generation || RunState >= 2) {',
				'      if (CurGen === this.Generation) {',
				'        Atomics.store(this.State, 3, 3);',
				'      }',
				'      return false;',
				'    }',
				'    if (RunState !== 1) {',
				'      return true;',
				'    }',
				'    if (!Inputs || Inputs.length === 0 || !Inputs[0] || Inputs[0].length === 0) {',
				'      return true;',
				'    }',
				'    var In = Inputs[0];',
				'    var SrcChannels = In.length;',
				'    var Ch0 = In[0];',
				'    if (!Ch0 || Ch0.length === 0) {',
				'      return true;',
				'    }',
				'    var Frames = Ch0.length;',
				'    var Read = Atomics.load(this.State, 0) >>> 0;',
				'    var Write = Atomics.load(this.State, 1) >>> 0;',
				'    var Used = (Write - Read) >>> 0;',
				'    if (Frames > this.Capacity || Used > (this.Capacity - Frames)) {',
				'      Atomics.add(this.State, 2, 1);',
				'      return true;',
				'    }',
				'    var RawCh = Atomics.load(this.State, 4);',
				'    var DstChannels = (RawCh >= 1 && RawCh <= this.MaxChannels) ? RawCh : 1;',
				'    var Mask = this.Mask;',
				'    var Ring = this.Ring;',
				'    var MaxCh = this.MaxChannels;',
				'    if (DstChannels === 1) {',
				'      if (SrcChannels === 1) {',
				'        for (var I = 0; I < Frames; ++I) {',
				'          var Slot = ((Write + I) & Mask) * MaxCh;',
				'          Ring[Slot] = Ch0[I];',
				'          Ring[Slot + 1] = 0.0;',
				'        }',
				'      } else {',
				'        var InvCh = 1.0 / SrcChannels;',
				'        for (var I = 0; I < Frames; ++I) {',
				'          var Sum = 0.0;',
				'          for (var C = 0; C < SrcChannels; ++C) {',
				'            Sum += In[C][I];',
				'          }',
				'          var Slot = ((Write + I) & Mask) * MaxCh;',
				'          Ring[Slot] = Sum * InvCh;',
				'          Ring[Slot + 1] = 0.0;',
				'        }',
				'      }',
				'    } else {',
				'      var Ch1 = SrcChannels >= 2 ? In[1] : Ch0;',
				'      for (var I = 0; I < Frames; ++I) {',
				'        var Slot = ((Write + I) & Mask) * MaxCh;',
				'        Ring[Slot] = Ch0[I];',
				'        Ring[Slot + 1] = Ch1[I];',
				'      }',
				'    }',
				'    Atomics.store(this.State, 1, (Write + Frames) | 0);',
				'    return true;',
				'  }',
				'}',
				'registerProcessor("ue-capture", UECapture);'
			].join('\n');
		},
		'ensureWorkletLoaded': function(ctx, api) {
			if (!ctx || !ctx.audioWorklet) {
				return Promise.reject(new Error('audioWorklet unavailable'));
			}
			var modules = api['workletModules'];
			if (modules && modules.has(ctx)) {
				return modules.get(ctx);
			}
			var url = URL.createObjectURL(new Blob([WasmAudioCapture['workletSource']()], { 'type': 'application/javascript' }));
			var promise = ctx.audioWorklet.addModule(url).then(function() {
				URL.revokeObjectURL(url);
			}, function(err) {
				URL.revokeObjectURL(url);
				if (modules) modules.delete(ctx);
				throw err;
			});
			if (modules) modules.set(ctx, promise);
			return promise;
		},
		'refreshDevices': function() {
			if (!WasmAudioCapture['isAvailable']()) return;
			var api = WasmAudioCapture['ensureState']();
			if (!api['deviceListenerAdded'] && typeof navigator.mediaDevices.addEventListener === 'function') {
				api['deviceListenerAdded'] = true;
				navigator.mediaDevices.addEventListener('devicechange', function() {
					if (WasmAudioCapture['isAlive']()) WasmAudioCapture['refreshDevices']();
				});
			}
			if (typeof navigator.mediaDevices.enumerateDevices !== 'function') return;
			navigator.mediaDevices.enumerateDevices().then(function(list) {
				if (!WasmAudioCapture['isAlive']()) return;
				var inputs = [];
				for (var i = 0; i < list.length; ++i) {
					var dev = list[i];
					if (dev && dev['kind'] === 'audioinput') {
						inputs.push({
							'id': dev['deviceId'] || '',
							'label': dev['label'] || ''
						});
					}
				}
				api['devices'] = inputs;
				api['devicesQueried'] = true;
			}).catch(function() {
				api['devicesQueried'] = true;
			});
		},
		'fillDevices': function(ctxPtr) {
			if (!WasmAudioCapture['isAvailable']()) return 0;
			var api = WasmAudioCapture['ensureState']();
			if (!api['devicesQueried']) {
				WasmAudioCapture['refreshDevices']();
			}
			var list = api['devices'];
			if (!list || list.length === 0) {
				list = [{ 'id': 'default', 'label': 'Default Browser Microphone' }];
			}
			var enc = api['encoder'] || (api['encoder'] = new TextEncoder());
			var allocField = WasmAudioCapture['exportFn']('WasmAudioCapture_AllocDeviceField');
			var commitDev = WasmAudioCapture['exportFn']('WasmAudioCapture_CommitDevice');
			if (!allocField || !commitDev) return 0;
			for (var i = 0; i < list.length; ++i) {
				var idBytes = enc.encode(list[i]['id'] || '');
				var idPtr = Number(allocField(ctxPtr, 0, idBytes.length));
				if (idPtr > 0 && idBytes.length > 0) {
					WasmAudioCapture['heapU8']().set(idBytes, idPtr);
				}
				var labelBytes = enc.encode(list[i]['label'] || '');
				var labelPtr = Number(allocField(ctxPtr, 1, labelBytes.length));
				if (labelPtr > 0 && labelBytes.length > 0) {
					WasmAudioCapture['heapU8']().set(labelBytes, labelPtr);
				}
				commitDev(ctxPtr);
			}
			return 1;
		},
		'attachStandaloneResume': function(ctx, api) {
			if (api['standaloneListeners'].length > 0 || typeof window === 'undefined') return;
			var resumeIfAllowed = function() {
				if (!WasmAudioCapture['isAlive']()) return;
				var activeCtx = api['context'] || ctx;
				if (activeCtx && activeCtx.state !== 'running' && activeCtx.state !== 'closed' && api['wantCapture']) {
					activeCtx.resume().catch(function() {});
				}
			};
			var events = ['pointerdown', 'keydown', 'touchend'];
			for (var i = 0; i < events.length; ++i) {
				(function(evName) {
					var handler = function(ev) {
						if (ev && ev.isTrusted) resumeIfAllowed();
					};
					window.addEventListener(evName, handler, true);
					api['standaloneListeners'].push(function() { window.removeEventListener(evName, handler, true); });
				})(events[i]);
			}
		},
		'ensureContext': function(requestedSampleRate) {
			if (!WasmAudioCapture['isAvailable']()) return null;
			var api = WasmAudioCapture['ensureState']();
			var ctx = Module['ueAudioContext'];
			if (!ctx || ctx.state === 'closed') {
				var AudioCtxCtor = globalThis['AudioContext'] || globalThis['webkitAudioContext'];
				if (!AudioCtxCtor) return null;
				try {
					var opts = { 'latencyHint': 'interactive' };
					if (requestedSampleRate > 0) opts['sampleRate'] = requestedSampleRate;
					ctx = new AudioCtxCtor(opts);
				} catch (_) {
					try {
						ctx = new AudioCtxCtor({ 'latencyHint': 'interactive' });
					} catch (err2) {
						console.warn('[WasmAudioCapture] Failed to create AudioContext: ' + (err2 && err2.message));
						return null;
					}
				}
				Module['ueAudioContext'] = ctx;
				WasmAudioCapture['attachStandaloneResume'](ctx, api);
			}
			api['context'] = ctx;
			var listenerSet = api['contextListenerSet'];
			if (!listenerSet || !listenerSet.has(ctx)) {
				if (listenerSet) listenerSet.add(ctx);
				ctx.addEventListener('statechange', function() {
					if (WasmAudioCapture['isAlive']() && api['context'] === ctx) {
						var onCtx = WasmAudioCapture['exportFn']('WasmAudioCapture_OnContextState');
						if (onCtx) onCtx(ctx.state === 'running' ? 1 : 0);
					}
				});
			}
			var onCtxNow = WasmAudioCapture['exportFn']('WasmAudioCapture_OnContextState');
			if (onCtxNow) onCtxNow(ctx.state === 'running' ? 1 : 0);
			return ctx;
		},
		'buildConstraints': function(deviceId, bAEC, bNS, bAGC) {
			var audioConstraints = {
				'echoCancellation': !!bAEC,
				'noiseSuppression': !!bNS,
				'autoGainControl': !!bAGC
			};
			if (deviceId && deviceId !== 'default') {
				audioConstraints['deviceId'] = { 'exact': deviceId };
			}
			return audioConstraints;
		},
		'openStream': function(deviceIdPtr, requestedSampleRate, numChannels, bAEC, bNS, bAGC, ringOffset, stateOffset, ringFrames, maxChannels, generation) {
			if (!WasmAudioCapture['isAvailable']()) return 0;
			var ctx = WasmAudioCapture['ensureContext'](requestedSampleRate);
			if (!ctx) return 0;

			var buf = WasmAudioCapture['sharedBuffer']();
			if (!buf) {
				console.warn('[WasmAudioCapture] Shared Wasm memory buffer unavailable');
				return 0;
			}

			var api = WasmAudioCapture['ensureState']();
			api['activeGeneration'] = generation;

			var deviceId = deviceIdPtr ? UTF8ToString(Number(deviceIdPtr)) : '';
			var constraints = {
				'audio': WasmAudioCapture['buildConstraints'](deviceId, bAEC, bNS, bAGC)
			};

			var settledFailure = false;
			var acquiredStream = null;
			var stopStream = function(s) {
				if (s) {
					s.getTracks().forEach(function(t) { try { t.stop(); } catch (_) {} });
				}
			};

			var workletPromise = WasmAudioCapture['ensureWorkletLoaded'](ctx, api);
			var mediaPromise = navigator.mediaDevices.getUserMedia(constraints).then(function(stream) {
				if (settledFailure || !WasmAudioCapture['isAlive']() || api['activeGeneration'] !== generation || ctx.state === 'closed') {
					stopStream(stream);
					return null;
				}
				acquiredStream = stream;
				return stream;
			});

			Promise.all([workletPromise, mediaPromise]).then(function(results) {
				var stream = results[1];
				if (!stream || !WasmAudioCapture['isAlive']() || api['activeGeneration'] !== generation || ctx.state === 'closed') {
					stopStream(stream);
					return;
				}

				api['stream'] = stream;
				var sourceNode = ctx.createMediaStreamSource(stream);
				if (!api['sinkGain'] || api['sinkGain'].context !== ctx) {
					api['sinkGain'] = ctx.createGain();
					api['sinkGain'].gain.value = 0;
				}

				var channels = Math.max(1, Math.min(maxChannels | 0, numChannels | 0));
				var workletNode = new AudioWorkletNode(ctx, 'ue-capture', {
					'numberOfInputs': 1,
					'numberOfOutputs': 1,
					'outputChannelCount': [1],
					'channelCount': channels,
					'channelCountMode': 'explicit',
					'channelInterpretation': 'speakers',
					'processorOptions': {
						'Buffer': buf,
						'Ring': Number(ringOffset),
						'State': Number(stateOffset),
						'Frames': ringFrames | 0,
						'MaxChannels': maxChannels | 0,
						'Generation': generation | 0
					}
				});

				api['sourceNode'] = sourceNode;
				api['workletNode'] = workletNode;
				sourceNode.connect(workletNode);
				WasmAudioCapture['updateRouting']();

				if (ctx.state === 'suspended') {
					ctx.resume().catch(function() {});
				}

				WasmAudioCapture['refreshDevices']();
				var onReady = WasmAudioCapture['exportFn']('WasmAudioCapture_OnStreamReady');
				if (onReady) onReady(generation, 1);
			}).catch(function(errObj) {
				settledFailure = true;
				stopStream(acquiredStream);
				acquiredStream = null;
				console.warn('[WasmAudioCapture] Stream initialization failed: ' + ((errObj && (errObj.message || errObj.name)) || 'error'));
				if (WasmAudioCapture['isAlive']() && api['activeGeneration'] === generation) {
					var onFail = WasmAudioCapture['exportFn']('WasmAudioCapture_OnStreamReady');
					if (onFail) onFail(generation, 0);
				}
			});

			return (ctx.sampleRate | 0) || 48000;
		},
		'applyConstraints': function(bAEC, bNS, bAGC) {
			var api = Module['ueAudioCapture'];
			if (!api || !api['stream']) return;
			var tracks = api['stream'].getAudioTracks();
			var c = {
				'echoCancellation': !!bAEC,
				'noiseSuppression': !!bNS,
				'autoGainControl': !!bAGC
			};
			for (var i = 0; i < tracks.length; ++i) {
				if (typeof tracks[i].applyConstraints === 'function') {
					tracks[i].applyConstraints(c).catch(function() {});
				}
			}
		},
		'updateRouting': function() {
			var api = Module['ueAudioCapture'];
			if (!api || !api['workletNode'] || !api['sinkGain'] || !api['context']) return;
			var shouldConnect = !!api['wantCapture'];
			if (shouldConnect && !api['connected']) {
				api['workletNode'].connect(api['sinkGain']);
				api['sinkGain'].connect(api['context'].destination);
				api['connected'] = true;
				if (api['context'].state === 'suspended' && (typeof navigator === 'undefined' || !navigator['userActivation'] || navigator['userActivation']['hasBeenActive'])) {
					api['context'].resume().catch(function() {});
				}
			} else if (!shouldConnect && api['connected']) {
				try { api['workletNode'].disconnect(api['sinkGain']); } catch (_) {}
				try { api['sinkGain'].disconnect(); } catch (_) {}
				api['connected'] = false;
			}
		},
		'setCapturing': function(bCapture) {
			var api = WasmAudioCapture['ensureState']();
			api['wantCapture'] = !!bCapture;
			WasmAudioCapture['updateRouting']();
		},
		'closeStream': function(generation) {
			var api = Module['ueAudioCapture'];
			if (!api) return;
			api['activeGeneration'] = generation;
			api['wantCapture'] = false;
			api['connected'] = false;
			if (api['sourceNode']) {
				try { api['sourceNode'].disconnect(); } catch (_) {}
				api['sourceNode'] = null;
			}
			if (api['workletNode']) {
				try { api['workletNode'].disconnect(); } catch (_) {}
				api['workletNode'] = null;
			}
			if (api['sinkGain']) {
				try { api['sinkGain'].disconnect(); } catch (_) {}
			}
			if (api['stream']) {
				api['stream'].getTracks().forEach(function(t) { try { t.stop(); } catch (_) {} });
				api['stream'] = null;
			}
		}
	},

	wasm_audiocapture_is_available__deps: ['$WasmAudioCapture'],
	wasm_audiocapture_is_available__sig: 'i',
	wasm_audiocapture_is_available: function() {
		return WasmAudioCapture['isAvailable']();
	},

	wasm_audiocapture_warm_devices__deps: ['$WasmAudioCapture'],
	wasm_audiocapture_warm_devices__sig: 'v',
	wasm_audiocapture_warm_devices: function() {
		WasmAudioCapture['refreshDevices']();
	},

	wasm_audiocapture_fill_devices__deps: ['$WasmAudioCapture'],
	wasm_audiocapture_fill_devices__sig: 'id',
	wasm_audiocapture_fill_devices: function(ctxPtr) {
		return WasmAudioCapture['fillDevices'](ctxPtr);
	},

	wasm_audiocapture_get_sample_rate__sig: 'i',
	wasm_audiocapture_get_sample_rate: function() {
		var ctx = Module['ueAudioContext'];
		return (ctx && ctx.state !== 'closed' && ctx.sampleRate) ? (ctx.sampleRate | 0) : 0;
	},

	wasm_audiocapture_get_supported_features__sig: 'i',
	wasm_audiocapture_get_supported_features: function() {
		if (typeof navigator === 'undefined' || !navigator.mediaDevices || typeof navigator.mediaDevices.getSupportedConstraints !== 'function') {
			return 7;
		}
		var supported = navigator.mediaDevices.getSupportedConstraints();
		var mask = 0;
		if (supported && supported['echoCancellation']) mask |= 1;
		if (supported && supported['noiseSuppression']) mask |= 2;
		if (supported && supported['autoGainControl']) mask |= 4;
		return mask;
	},

	wasm_audiocapture_open_stream__deps: ['$WasmAudioCapture', '$UTF8ToString'],
	wasm_audiocapture_open_stream__sig: 'idiiiiiddiii',
	wasm_audiocapture_open_stream: function(deviceIdPtr, requestedSampleRate, numChannels, bAEC, bNS, bAGC, ringOffset, stateOffset, ringFrames, maxChannels, generation) {
		return WasmAudioCapture['openStream'](deviceIdPtr, requestedSampleRate, numChannels, bAEC, bNS, bAGC, ringOffset, stateOffset, ringFrames, maxChannels, generation);
	},

	wasm_audiocapture_apply_constraints__deps: ['$WasmAudioCapture'],
	wasm_audiocapture_apply_constraints__sig: 'viii',
	wasm_audiocapture_apply_constraints: function(bAEC, bNS, bAGC) {
		WasmAudioCapture['applyConstraints'](bAEC, bNS, bAGC);
	},

	wasm_audiocapture_set_capturing__deps: ['$WasmAudioCapture'],
	wasm_audiocapture_set_capturing__sig: 'vi',
	wasm_audiocapture_set_capturing: function(bCapture) {
		WasmAudioCapture['setCapturing'](bCapture);
	},

	wasm_audiocapture_close_stream__deps: ['$WasmAudioCapture'],
	wasm_audiocapture_close_stream__sig: 'vi',
	wasm_audiocapture_close_stream: function(generation) {
		WasmAudioCapture['closeStream'](generation);
	}
});
