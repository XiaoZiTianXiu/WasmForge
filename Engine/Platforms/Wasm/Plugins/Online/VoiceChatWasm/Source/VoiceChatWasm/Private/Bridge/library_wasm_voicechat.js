// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

addToLibrary({
	$WasmVoiceChat__deps: [
		'$UTF8ToString'
	],
	$WasmVoiceChat: {
		'encoder': typeof TextEncoder !== 'undefined' ? new TextEncoder() : null,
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
		'getHostHook': function() {
			return (typeof Module !== 'undefined' && Module['wasmVoiceChat']) ? Module['wasmVoiceChat'] : null;
		},
		'ensureRuntime': function() {
			var rt = Module['wasmVoiceChatRuntime'];
			if (rt) return rt;
			rt = Module['wasmVoiceChatRuntime'] = {
				'initialized': false,
				'iceServers': [{ 'urls': 'stun:stun.l.google.com:19302' }],
				'users': new Map(),
				'context': null,
				'deviceListenerAdded': false,
				'gestureListeners': [],
				'talkingTimer': 0,
				'statsTimer': 0
			};
			return rt;
		},
		'emitEvent': function(userId, kind, payloadObj, code, flag) {
			if (!WasmVoiceChat['isAlive']()) return;
			var json = payloadObj ? JSON.stringify(payloadObj) : '';
			var enc = WasmVoiceChat['encoder'] || (WasmVoiceChat['encoder'] = new TextEncoder());
			var bytes = json ? enc.encode(json) : null;
			var len = bytes ? bytes.length : 0;
			var allocEvt = WasmVoiceChat['exportFn']('WasmVoiceChat_AllocEventBuffer');
			var commitEvt = WasmVoiceChat['exportFn']('WasmVoiceChat_CommitEvent');
			if (!allocEvt || !commitEvt) return;
			var ptr = Number(allocEvt(len));
			if (ptr < 0) return;
			if (len > 0 && ptr > 0) {
				WasmVoiceChat['heapU8']().set(bytes, ptr);
			}
			commitEvt(userId | 0, kind | 0, (code || 0) | 0, flag ? 1 : 0);
		},
		'emitPcm': function(userId, tapKind, sampleRate, channels, channelName, playerName, floatSamples) {
			if (!WasmVoiceChat['isAlive']() || !floatSamples || floatSamples.length === 0) return;
			var allocPcm = WasmVoiceChat['exportFn']('WasmVoiceChat_AllocAudioPcmBuffer');
			var commitPcm = WasmVoiceChat['exportFn']('WasmVoiceChat_CommitAudioPcm');
			if (!allocPcm || !commitPcm) return;
			var enc = WasmVoiceChat['encoder'] || (WasmVoiceChat['encoder'] = new TextEncoder());
			var chanBytes = channelName ? enc.encode(channelName) : new Uint8Array(0);
			var playerBytes = playerName ? enc.encode(playerName) : new Uint8Array(0);
			var totalBytes = chanBytes.length + playerBytes.length + floatSamples.length * 2;
			var ptr = Number(allocPcm(totalBytes));
			if (ptr <= 0) return;
			var heap = WasmVoiceChat['heapU8']();
			if (chanBytes.length > 0) heap.set(chanBytes, ptr);
			if (playerBytes.length > 0) heap.set(playerBytes, ptr + chanBytes.length);
			var pcmOffset = ptr + chanBytes.length + playerBytes.length;
			for (var i = 0; i < floatSamples.length; ++i) {
				var s = Math.max(-1, Math.min(1, floatSamples[i]));
				var s16 = s < 0 ? ((s * 32768) | 0) : ((s * 32767) | 0);
				heap[pcmOffset + i * 2] = s16 & 255;
				heap[pcmOffset + i * 2 + 1] = (s16 >> 8) & 255;
			}
			commitPcm(userId | 0, tapKind | 0, sampleRate | 0, channels | 0, chanBytes.length, playerBytes.length);
		},
		'readStr': function(ptr) {
			return ptr ? UTF8ToString(Number(ptr)) : '';
		},
		'isSupported': function() {
			var hasRtc = typeof RTCPeerConnection !== 'undefined' || typeof globalThis['RTCPeerConnection'] !== 'undefined';
			var hasAudio = typeof AudioContext !== 'undefined' || typeof globalThis['AudioContext'] !== 'undefined';
			return (hasRtc && hasAudio) ? 1 : 0;
		},
		'ensureAudioContext': function() {
			var rt = WasmVoiceChat['ensureRuntime']();
			var ctx = Module['ueAudioContext'];
			if (!ctx || ctx.state === 'closed') {
				var Ctor = globalThis['AudioContext'] || globalThis['webkitAudioContext'];
				if (!Ctor) return null;
				try {
					ctx = new Ctor({ 'latencyHint': 'interactive' });
				} catch (_) {
					return null;
				}
				Module['ueAudioContext'] = ctx;
				if (!Module['ueAudioDevices'] && rt['gestureListeners'].length === 0 && typeof window !== 'undefined') {
					var resumeCtx = function(ev) {
						if (ev && !ev.isTrusted) return;
						var activeCtx = Module['ueAudioContext'] || ctx;
						if (activeCtx && activeCtx.state === 'suspended') activeCtx.resume().catch(function() {});
					};
					var types = ['pointerdown', 'keydown', 'touchend'];
					for (var i = 0; i < types.length; ++i) {
						(function(t) {
							window.addEventListener(t, resumeCtx, true);
							rt['gestureListeners'].push(function() { window.removeEventListener(t, resumeCtx, true); });
						})(types[i]);
					}
				}
			}
			rt['context'] = ctx;
			if (ctx.state === 'suspended' && (typeof navigator === 'undefined' || !navigator['userActivation'] || navigator['userActivation']['hasBeenActive'])) {
				ctx.resume().catch(function() {});
			}
			return ctx;
		},
		'refreshDevices': function() {
			if (typeof navigator === 'undefined' || !navigator.mediaDevices || typeof navigator.mediaDevices.enumerateDevices !== 'function') return;
			navigator.mediaDevices.enumerateDevices().then(function(list) {
				if (!WasmVoiceChat['isAlive']()) return;
				var inputs = [];
				var outputs = [];
				for (var i = 0; i < list.length; ++i) {
					var d = list[i];
					if (!d) continue;
					if (d['kind'] === 'audioinput') {
						inputs.push({ 'id': d['deviceId'] || '', 'label': d['label'] || '' });
					} else if (d['kind'] === 'audiooutput') {
						outputs.push({ 'id': d['deviceId'] || '', 'label': d['label'] || '' });
					}
				}
				WasmVoiceChat['emitEvent'](0, 9, { 'inputs': inputs, 'outputs': outputs }, 0, 1);
			}).catch(function() {});
		},
		'ensureUser': function(userId) {
			var rt = WasmVoiceChat['ensureRuntime']();
			var u = rt['users'].get(userId);
			if (!u) {
				u = {
					'id': userId,
					'playerName': '',
					'signalingUrl': '',
					'iceServers': rt['iceServers'],
					'ws': null,
					'wsReady': false,
					'pendingSignals': [],
					'channels': new Map(),
					'inputStream': null,
					'inputSource': null,
					'inputGain': null,
					'inputAnalyser': null,
					'inputTapNode': null,
					'inputDeviceId': '',
					'inputMuted': false,
					'inputVolume': 1.0,
					'outputMuted': false,
					'outputVolume': 1.0,
					'aec': true,
					'ns': true,
					'agc': true,
					'transmitMode': 1,
					'transmitChannels': new Set(),
					'audioTap': false,
					'localTalking': false,
					'localSilenceTicks': 0,
					'rmsBuf': new Float32Array(256)
				};
				rt['users'].set(userId, u);
			}
			return u;
		},
		'getUser': function(userId) {
			var rt = Module['wasmVoiceChatRuntime'];
			return rt ? rt['users'].get(userId) : null;
		},
		'init': function(iceServersPtr) {
			if (!WasmVoiceChat['isSupported']()) return 0;
			var rt = WasmVoiceChat['ensureRuntime']();
			var iceStr = WasmVoiceChat['readStr'](iceServersPtr);
			if (iceStr) {
				try {
					var parsed = JSON.parse(iceStr);
					if (Array.isArray(parsed)) rt['iceServers'] = parsed;
				} catch (_) {}
			}
			var hook = WasmVoiceChat['getHostHook']();
			if (hook && hook['rtcConfiguration'] && Array.isArray(hook['rtcConfiguration']['iceServers'])) {
				rt['iceServers'] = hook['rtcConfiguration']['iceServers'];
			} else if (hook && Array.isArray(hook['iceServers'])) {
				rt['iceServers'] = hook['iceServers'];
			}
			if (!rt['deviceListenerAdded'] && typeof navigator !== 'undefined' && navigator.mediaDevices && typeof navigator.mediaDevices.addEventListener === 'function') {
				rt['deviceListenerAdded'] = true;
				navigator.mediaDevices.addEventListener('devicechange', function() {
					if (WasmVoiceChat['isAlive']()) WasmVoiceChat['refreshDevices']();
				});
			}
			WasmVoiceChat['refreshDevices']();
			if (!rt['talkingTimer']) {
				rt['talkingTimer'] = setInterval(function() {
					if (!WasmVoiceChat['isAlive']()) return;
					WasmVoiceChat['pollTalking']();
				}, 50); // 20 Hz RMS talking detector
			}
			if (!rt['statsTimer']) {
				rt['statsTimer'] = setInterval(function() {
					if (!WasmVoiceChat['isAlive']()) return;
					WasmVoiceChat['pollStats']();
				}, 1000);
			}
			rt['initialized'] = true;
			return 1;
		},
		'shutdown': function() {
			var rt = Module['wasmVoiceChatRuntime'];
			if (!rt) return;
			if (rt['talkingTimer']) { clearInterval(rt['talkingTimer']); rt['talkingTimer'] = 0; }
			if (rt['statsTimer']) { clearInterval(rt['statsTimer']); rt['statsTimer'] = 0; }
			rt['gestureListeners'].forEach(function(fn) { try { fn(); } catch (_) {} });
			rt['gestureListeners'] = [];
			rt['users'].forEach(function(u) { WasmVoiceChat['teardownUser'](u); });
			rt['users'].clear();
			rt['initialized'] = false;
		},
		'teardownUser': function(u) {
			var chanNames = Array.from(u['channels'].keys());
			for (var i = 0; i < chanNames.length; ++i) {
				WasmVoiceChat['closeChannelInternal'](u, chanNames[i], false);
			}
			WasmVoiceChat['closeSignaling'](u);
			WasmVoiceChat['stopInputStream'](u);
		},
		'closeSignaling': function(u) {
			u['pendingSignals'] = [];
			u['wsReady'] = false;
			if (u['ws']) {
				var ws = u['ws'];
				u['ws'] = null;
				ws.onopen = ws.onmessage = ws.onerror = ws.onclose = null;
				try { if (ws.readyState < 2) ws.close(1000); } catch (_) {}
			}
			var hook = WasmVoiceChat['getHostHook']();
			if (hook && typeof hook['disconnect'] === 'function') {
				try { hook['disconnect']({ 'userId': u['id'] }); } catch (_) {}
			}
		},
		'connect': function(userId, urlPtr, icePtr) {
			var u = WasmVoiceChat['ensureUser'](userId);
			var hook = WasmVoiceChat['getHostHook']();
			var url = WasmVoiceChat['readStr'](urlPtr);
			if (!url && hook && typeof hook['signalingUrl'] === 'string') {
				url = hook['signalingUrl'];
			}
			u['signalingUrl'] = url;

			var iceStr = WasmVoiceChat['readStr'](icePtr);
			if (iceStr) {
				try {
					var parsed = JSON.parse(iceStr);
					if (Array.isArray(parsed)) u['iceServers'] = parsed;
				} catch (_) {}
			}

			if (hook && typeof hook['connect'] === 'function') {
				Promise.resolve(hook['connect']({
					'userId': userId,
					'url': url,
					'onSignal': function(msg) { WasmVoiceChat['onSignalingMessage'](u, msg); },
					'onDisconnect': function(reason) {
						WasmVoiceChat['emitEvent'](userId, 2, { 'reason': String(reason || 'hook_disconnected') }, 0, 0);
					}
				})).then(function() {
					WasmVoiceChat['emitEvent'](userId, 1, { 'ok': true }, 0, 1);
				}).catch(function(err) {
					WasmVoiceChat['emitEvent'](userId, 1, { 'error': (err && err.message) || 'hook_connect_failed' }, 0, 0);
				});
				return 1;
			}

			if (!url) {
				// Deferred or Echo-only mode: signaling will be opened per-channel if ChannelCredentials supplies a URL.
				WasmVoiceChat['emitEvent'](userId, 1, { 'ok': true }, 0, 1);
				return 1;
			}

			WasmVoiceChat['openWebSocket'](u, url, true);
			return 1;
		},
		'openWebSocket': function(u, url, notifyConnect) {
			if (u['ws'] && u['signalingUrl'] === url && u['ws'].readyState <= 1) return;
			WasmVoiceChat['closeSignaling'](u);
			u['signalingUrl'] = url;
			var ws;
			try {
				ws = new WebSocket(url);
			} catch (err) {
				if (notifyConnect) {
					WasmVoiceChat['emitEvent'](u['id'], 1, { 'error': (err && err.message) || 'websocket_open_failed' }, 0, 0);
				}
				return;
			}
			u['ws'] = ws;
			var opened = false;
			ws.onopen = function() {
				if (u['ws'] !== ws || !WasmVoiceChat['isAlive']()) return;
				opened = true;
				u['wsReady'] = true;
				var queued = u['pendingSignals'].slice();
				u['pendingSignals'] = [];
				for (var i = 0; i < queued.length; ++i) {
					try { ws.send(JSON.stringify(queued[i])); } catch (_) {}
				}
				if (notifyConnect) {
					WasmVoiceChat['emitEvent'](u['id'], 1, { 'ok': true }, 0, 1);
				}
			};
			ws.onmessage = function(ev) {
				if (u['ws'] !== ws || !WasmVoiceChat['isAlive']()) return;
				if (typeof ev.data === 'string') {
					try {
						var msg = JSON.parse(ev.data);
						WasmVoiceChat['onSignalingMessage'](u, msg);
					} catch (_) {}
				}
			};
			ws.onerror = function() {};
			ws.onclose = function(ev) {
				if (u['ws'] !== ws) return;
				u['ws'] = null;
				u['wsReady'] = false;
				if (!WasmVoiceChat['isAlive']()) return;
				if (!opened && notifyConnect) {
					WasmVoiceChat['emitEvent'](u['id'], 1, { 'error': 'WebSocket closed (' + ev.code + ')' }, ev.code, 0);
				} else if (opened) {
					WasmVoiceChat['emitEvent'](u['id'], 2, { 'reason': ev.reason || 'WebSocket closed' }, ev.code, ev.wasClean ? 1 : 0);
				}
			};
		},
		'sendSignal': function(u, channel, msg) {
			if (channel && channel['ueSignaling']) {
				WasmVoiceChat['emitEvent'](u['id'], 10, msg, 0, 1);
				return;
			}
			var hook = WasmVoiceChat['getHostHook']();
			if (hook && typeof hook['sendSignal'] === 'function') {
				try { hook['sendSignal'](msg); } catch (_) {}
				return;
			}
			if (u['ws'] && u['ws'].readyState === 1) {
				try { u['ws'].send(JSON.stringify(msg)); } catch (_) {}
			} else if (u['ws'] && u['ws'].readyState === 0) {
				u['pendingSignals'].push(msg);
			}
		},
		'buildRtcConfig': function(u) {
			var hook = WasmVoiceChat['getHostHook']();
			if (hook && hook['rtcConfiguration']) return hook['rtcConfiguration'];
			return { 'iceServers': u['iceServers'] || [] };
		},
		'ensureInputStream': function(u) {
			if (u['inputStream']) return Promise.resolve(u['inputStream']);
			if (u['inputPromise']) return u['inputPromise'];
			if (typeof navigator === 'undefined' || !navigator.mediaDevices || typeof navigator.mediaDevices.getUserMedia !== 'function') {
				return Promise.resolve(null);
			}
			var audioConstraints = {
				'echoCancellation': !!u['aec'],
				'noiseSuppression': !!u['ns'],
				'autoGainControl': !!u['agc']
			};
			if (u['inputDeviceId'] && u['inputDeviceId'] !== 'default') {
				audioConstraints['deviceId'] = { 'exact': u['inputDeviceId'] };
			}
			u['inputPromise'] = navigator.mediaDevices.getUserMedia({ 'audio': audioConstraints }).then(function(stream) {
				u['inputPromise'] = null;
				if (!WasmVoiceChat['isAlive']() || !WasmVoiceChat['getUser'](u['id'])) {
					stream.getTracks().forEach(function(t) { t.stop(); });
					return null;
				}
				u['inputStream'] = stream;
				WasmVoiceChat['setupInputGraph'](u, stream);
				WasmVoiceChat['refreshDevices']();
				return stream;
			}).catch(function(err) {
				u['inputPromise'] = null;
				console.warn('[WasmVoiceChat] Microphone unavailable: ' + ((err && err.name) || 'error'));
				return null;
			});
			return u['inputPromise'];
		},
		'setupInputGraph': function(u, stream) {
			var ctx = WasmVoiceChat['ensureAudioContext']();
			if (!ctx) return;
			try {
				if (u['inputSource']) { try { u['inputSource'].disconnect(); } catch (_) {} }
				u['inputSource'] = ctx.createMediaStreamSource(stream);
				if (!u['inputGain']) {
					u['inputGain'] = ctx.createGain();
				}
				u['inputGain'].gain.value = u['inputMuted'] ? 0 : u['inputVolume'];
				if (!u['inputAnalyser']) {
					u['inputAnalyser'] = ctx.createAnalyser();
					u['inputAnalyser'].fftSize = 256;
				}
				u['inputSource'].connect(u['inputGain']);
				u['inputGain'].connect(u['inputAnalyser']);
				WasmVoiceChat['updateInputTrackMute'](u);
				WasmVoiceChat['updateAudioTap'](u);
			} catch (_) {}
		},
		'updateInputTrackMute': function(u) {
			if (!u['inputStream']) return;
			var tracks = u['inputStream'].getAudioTracks();
			var anyTransmitting = u['transmitMode'] === 1 || (u['transmitMode'] === 2 && u['transmitChannels'].size > 0);
			var enabled = !u['inputMuted'] && anyTransmitting;
			for (var i = 0; i < tracks.length; ++i) {
				tracks[i].enabled = enabled;
			}
			if (u['inputGain']) {
				u['inputGain'].gain.value = u['inputMuted'] ? 0 : u['inputVolume'];
			}
			u['channels'].forEach(function(ch) {
				WasmVoiceChat['updateChannelOutboundMute'](u, ch);
			});
		},
		'updateChannelOutboundMute': function(u, ch) {
			var canSend = !u['inputMuted'] && (
				u['transmitMode'] === 1 ||
				(u['transmitMode'] === 2 && u['transmitChannels'].has(ch['name']))
			);
			if (ch['outboundGain']) {
				ch['outboundGain'].gain.value = canSend ? u['inputVolume'] : 0;
			}
			if (ch['outboundTrack']) {
				ch['outboundTrack'].enabled = canSend;
			}
		},
		'getChannelOutboundTrack': function(u, ch) {
			var ctx = WasmVoiceChat['ensureAudioContext']();
			if (ctx && u['inputSource'] && typeof ctx.createMediaStreamDestination === 'function') {
				if (!ch['outboundGain']) {
					ch['outboundGain'] = ctx.createGain();
					ch['outboundDest'] = ctx.createMediaStreamDestination();
					u['inputSource'].connect(ch['outboundGain']);
					ch['outboundGain'].connect(ch['outboundDest']);
					ch['outboundTrack'] = ch['outboundDest'].stream.getAudioTracks()[0] || null;
				}
				WasmVoiceChat['updateChannelOutboundMute'](u, ch);
				return ch['outboundTrack'];
			}
			if (u['inputStream']) {
				var tracks = u['inputStream'].getAudioTracks();
				return tracks.length > 0 ? tracks[0] : null;
			}
			return null;
		},
		'stopInputStream': function(u) {
			if (u['inputTapNode']) {
				try { u['inputTapNode'].disconnect(); } catch (_) {}
				u['inputTapNode'].onaudioprocess = null;
				u['inputTapNode'] = null;
			}
			if (u['inputSource']) {
				try { u['inputSource'].disconnect(); } catch (_) {}
				u['inputSource'] = null;
			}
			if (u['inputGain']) {
				try { u['inputGain'].disconnect(); } catch (_) {}
				u['inputGain'] = null;
			}
			if (u['inputAnalyser']) {
				try { u['inputAnalyser'].disconnect(); } catch (_) {}
				u['inputAnalyser'] = null;
			}
			if (u['inputStream']) {
				u['inputStream'].getTracks().forEach(function(t) { t.stop(); });
				u['inputStream'] = null;
			}
		},
		'joinChannel': function(userId, channelPtr, credsPtr, channelType, propsPtr) {
			var u = WasmVoiceChat['ensureUser'](userId);
			var room = WasmVoiceChat['readStr'](channelPtr);
			var credsStr = WasmVoiceChat['readStr'](credsPtr);
			var propsStr = WasmVoiceChat['readStr'](propsPtr);
			var props = {};
			var creds = {};
			try { if (propsStr) props = JSON.parse(propsStr); } catch (_) {}
			try { if (credsStr && credsStr.trim()[0] === '{') creds = JSON.parse(credsStr); } catch (_) {}

			var localPeer = props['localPlayer'] || u['playerName'] || ('peer_' + userId);
			var ch = {
				'name': room,
				'type': channelType, // 0: NonPositional, 1: Positional, 2: Echo
				'props': props,
				'localPeer': localPeer,
				'ueSignaling': !!props['ueSignaling'],
				'peers': new Map(),
				'outboundGain': null,
				'outboundDest': null,
				'outboundTrack': null,
				'echoPc1': null,
				'echoPc2': null,
				'joinedAtMs': Date.now(),
				'closed': false
			};
			u['channels'].set(room, ch);

			var ctx = WasmVoiceChat['ensureAudioContext']();
			if (ctx && ctx.state === 'suspended') {
				ctx.resume().catch(function() {});
			}

			var sigUrl = creds['signalingUrl'] || u['signalingUrl'] || props['fallbackSignalingUrl'] || '';
			if (sigUrl && !ch['ueSignaling'] && (!u['ws'] || u['ws'].readyState > 1)) {
				WasmVoiceChat['openWebSocket'](u, sigUrl, false);
			}

			WasmVoiceChat['ensureInputStream'](u).then(function() {
				if (ch['closed'] || !WasmVoiceChat['isAlive']()) return;

				if (channelType === 2) {
					WasmVoiceChat['startEchoLoopback'](u, ch);
					WasmVoiceChat['emitEvent'](userId, 3, { 'channel': room }, 0, 1);
					return;
				}

				var hook = WasmVoiceChat['getHostHook']();
				if (hook && typeof hook['join'] === 'function') {
					Promise.resolve(hook['join']({
						'userId': userId,
						'room': room,
						'localPeer': localPeer,
						'credentials': credsStr,
						'channelType': channelType
					})).then(function(res) {
						if (ch['closed']) return;
						WasmVoiceChat['emitEvent'](userId, 3, { 'channel': room }, 0, 1);
						if (res && Array.isArray(res['peers'])) {
							WasmVoiceChat['applyRoster'](u, ch, res['peers']);
						}
					}).catch(function(err) {
						if (!ch['closed']) {
							WasmVoiceChat['emitEvent'](userId, 3, { 'channel': room, 'error': (err && err.message) || 'hook_join_failed' }, 0, 0);
						}
					});
					return;
				}

				var joinMsg = {
					'type': 'join',
					'room': room,
					'fromPeer': localPeer,
					'token': creds['token'] || credsStr || ''
				};
				WasmVoiceChat['sendSignal'](u, ch, joinMsg);
				WasmVoiceChat['emitEvent'](userId, 3, { 'channel': room }, 0, 1);
			});
		},
		'startEchoLoopback': function(u, ch) {
			var Ctor = globalThis['RTCPeerConnection'];
			var track = WasmVoiceChat['getChannelOutboundTrack'](u, ch);
			if (!Ctor) return;
			try {
				var pc1 = ch['echoPc1'] = new Ctor({});
				var pc2 = ch['echoPc2'] = new Ctor({});
				pc1.onicecandidate = function(ev) {
					if (ev.candidate && !ch['closed']) pc2.addIceCandidate(ev.candidate).catch(function() {});
				};
				pc2.onicecandidate = function(ev) {
					if (ev.candidate && !ch['closed']) pc1.addIceCandidate(ev.candidate).catch(function() {});
				};
				pc2.ontrack = function(ev) {
					if (ch['closed']) return;
					var peer = WasmVoiceChat['ensurePeerRecord'](u, ch, ch['localPeer']);
					WasmVoiceChat['attachRemoteTrack'](u, ch, peer, ev);
				};
				if (track) {
					pc1.addTrack(track, u['inputStream'] || new MediaStream([track]));
				} else {
					pc1.addTransceiver('audio', { 'direction': 'sendonly' });
				}
				pc1.createOffer().then(function(offer) {
					return pc1.setLocalDescription(offer).then(function() { return pc2.setRemoteDescription(offer); });
				}).then(function() {
					return pc2.createAnswer();
				}).then(function(answer) {
					return pc2.setLocalDescription(answer).then(function() { return pc1.setRemoteDescription(answer); });
				}).catch(function() {});
			} catch (_) {}
		},
		'leaveChannel': function(userId, channelPtr) {
			var u = WasmVoiceChat['getUser'](userId);
			if (!u) return;
			var room = WasmVoiceChat['readStr'](channelPtr);
			WasmVoiceChat['closeChannelInternal'](u, room, true);
		},
		'closeChannelInternal': function(u, room, emitExit) {
			var ch = u['channels'].get(room);
			if (!ch) return;
			ch['closed'] = true;
			u['channels'].delete(room);

			if (ch['type'] !== 2) {
				var hook = WasmVoiceChat['getHostHook']();
				if (hook && typeof hook['leave'] === 'function') {
					try { hook['leave']({ 'userId': u['id'], 'room': room, 'localPeer': ch['localPeer'] }); } catch (_) {}
				} else {
					WasmVoiceChat['sendSignal'](u, ch, { 'type': 'leave', 'room': room, 'fromPeer': ch['localPeer'] });
				}
			}

			if (ch['echoPc1']) { try { ch['echoPc1'].close(); } catch (_) {} ch['echoPc1'] = null; }
			if (ch['echoPc2']) { try { ch['echoPc2'].close(); } catch (_) {} ch['echoPc2'] = null; }
			if (ch['outboundGain']) { try { ch['outboundGain'].disconnect(); } catch (_) {} ch['outboundGain'] = null; }
			if (ch['outboundDest']) { ch['outboundDest'] = null; }
			ch['peers'].forEach(function(peer) { WasmVoiceChat['disposePeer'](peer); });
			ch['peers'].clear();

			if (emitExit) {
				WasmVoiceChat['emitEvent'](u['id'], 4, { 'channel': room, 'reason': 'left' }, 0, 1);
			}
		},
		'ensurePeerRecord': function(u, ch, peerId) {
			var peer = ch['peers'].get(peerId);
			if (!peer) {
				peer = {
					'id': peerId,
					'pc': null,
					'dc': null,
					'stream': null,
					'sinkAudio': null,
					'source': null,
					'analyser': null,
					'gain': null,
					'panner': null,
					'tapNode': null,
					'muted': false,
					'volume': 1.0,
					'talking': false,
					'silenceTicks': 0,
					'rmsBuf': new Float32Array(256),
					'makingOffer': false
				};
				ch['peers'].set(peerId, peer);
			}
			return peer;
		},
		'disposePeer': function(peer) {
			if (!peer) return;
			if (peer['tapNode']) {
				try { peer['tapNode'].disconnect(); } catch (_) {}
				peer['tapNode'].onaudioprocess = null;
				peer['tapNode'] = null;
			}
			if (peer['source']) { try { peer['source'].disconnect(); } catch (_) {} peer['source'] = null; }
			if (peer['analyser']) { try { peer['analyser'].disconnect(); } catch (_) {} peer['analyser'] = null; }
			if (peer['gain']) { try { peer['gain'].disconnect(); } catch (_) {} peer['gain'] = null; }
			if (peer['panner']) { try { peer['panner'].disconnect(); } catch (_) {} peer['panner'] = null; }
			if (peer['sinkAudio']) {
				try { peer['sinkAudio'].pause(); peer['sinkAudio'].srcObject = null; } catch (_) {}
				peer['sinkAudio'] = null;
			}
			if (peer['dc']) { try { peer['dc'].close(); } catch (_) {} peer['dc'] = null; }
			if (peer['pc']) { try { peer['pc'].close(); } catch (_) {} peer['pc'] = null; }
		},
		'getOrCreatePeerConnection': function(u, ch, remotePeerId) {
			var peer = WasmVoiceChat['ensurePeerRecord'](u, ch, remotePeerId);
			if (peer['pc']) return peer;

			var Ctor = globalThis['RTCPeerConnection'];
			var pc = peer['pc'] = new Ctor(WasmVoiceChat['buildRtcConfig'](u));
			var track = WasmVoiceChat['getChannelOutboundTrack'](u, ch);
			if (track) {
				var senderStream = ch['outboundDest'] ? ch['outboundDest'].stream : (u['inputStream'] || new MediaStream([track]));
				var transceiver = pc.addTransceiver(track, { 'direction': 'sendrecv', 'streams': [senderStream] });
				WasmVoiceChat['preferOpus'](transceiver);
			} else {
				var recvTransceiver = pc.addTransceiver('audio', { 'direction': 'sendrecv' });
				WasmVoiceChat['preferOpus'](recvTransceiver);
			}

			// Optional unreliable DataChannel for peer 3D positions
			if (ch['type'] === 1 && ch['localPeer'] < remotePeerId) {
				try {
					var dc = peer['dc'] = pc.createDataChannel('ue-voice-pos', { 'ordered': false, 'maxRetransmits': 0 });
					WasmVoiceChat['wirePositionChannel'](u, ch, peer, dc);
				} catch (_) {}
			}
			pc.ondatachannel = function(ev) {
				if (ev.channel && ev.channel.label === 'ue-voice-pos') {
					peer['dc'] = ev.channel;
					WasmVoiceChat['wirePositionChannel'](u, ch, peer, ev.channel);
				}
			};

			pc.onicecandidate = function(ev) {
				if (ev.candidate && !ch['closed']) {
					WasmVoiceChat['sendSignal'](u, ch, {
						'type': 'candidate',
						'room': ch['name'],
						'fromPeer': ch['localPeer'],
						'toPeer': remotePeerId,
						'candidate': ev.candidate.toJSON ? ev.candidate.toJSON() : ev.candidate
					});
				}
			};

			pc.ontrack = function(ev) {
				if (!ch['closed']) {
					WasmVoiceChat['attachRemoteTrack'](u, ch, peer, ev);
				}
			};

			pc.onconnectionstatechange = function() {
				if (ch['closed']) return;
				if (pc.connectionState === 'failed' || pc.connectionState === 'closed') {
					WasmVoiceChat['removePeer'](u, ch, remotePeerId);
				}
			};

			return peer;
		},
		'preferOpus': function(transceiver) {
			try {
				var senderClass = globalThis['RTCRtpSender'];
				if (transceiver && typeof transceiver['setCodecPreferences'] === 'function' && senderClass && typeof senderClass['getCapabilities'] === 'function') {
					var caps = senderClass['getCapabilities']('audio');
					if (caps && caps['codecs']) {
						var opus = caps['codecs'].filter(function(c) { return c['mimeType'] && c['mimeType'].toLowerCase() === 'audio/opus'; });
						var rest = caps['codecs'].filter(function(c) { return !c['mimeType'] || c['mimeType'].toLowerCase() !== 'audio/opus'; });
						if (opus.length > 0) transceiver['setCodecPreferences'](opus.concat(rest));
					}
				}
			} catch (_) {}
		},
		'wirePositionChannel': function(u, ch, peer, dc) {
			dc.onmessage = function(ev) {
				if (typeof ev.data !== 'string' || ch['closed']) return;
				try {
					var d = JSON.parse(ev.data);
					if (d && typeof d['x'] === 'number' && typeof d['y'] === 'number' && typeof d['z'] === 'number') {
						WasmVoiceChat['applyWebAudioPannerPos'](peer, d['x'], d['y'], d['z']);
					}
				} catch (_) {}
			};
		},
		'attachRemoteTrack': function(u, ch, peer, ev) {
			var stream = (ev.streams && ev.streams[0]) ? ev.streams[0] : new MediaStream([ev.track]);
			peer['stream'] = stream;

			// Off-DOM muted <audio> sink workaround: Chromium stalls MediaStreamAudioSourceNode unless an <audio> element pulls the stream.
			if (!peer['sinkAudio'] && typeof document !== 'undefined') {
				var sink = peer['sinkAudio'] = document.createElement('audio');
				sink.muted = true;
				sink.autoplay = true;
				sink.playsInline = true;
				sink.srcObject = stream;
				void sink.play().catch(function() {});
			} else if (peer['sinkAudio']) {
				peer['sinkAudio'].srcObject = stream;
			}

			var ctx = WasmVoiceChat['ensureAudioContext']();
			if (!ctx) return;

			if (peer['source']) { try { peer['source'].disconnect(); } catch (_) {} }
			if (peer['analyser']) { try { peer['analyser'].disconnect(); } catch (_) {} }
			if (peer['gain']) { try { peer['gain'].disconnect(); } catch (_) {} }
			if (peer['panner']) { try { peer['panner'].disconnect(); } catch (_) {} }

			var src = peer['source'] = ctx.createMediaStreamSource(stream);
			var analyser = peer['analyser'] = ctx.createAnalyser();
			analyser.fftSize = 256;

			var gain = peer['gain'] = ctx.createGain();
			WasmVoiceChat['applyPeerGain'](u, peer);

			src.connect(analyser);
			analyser.connect(gain);

			if (ch['type'] === 1) {
				var props = ch['props'] || {};
				var model = props['attenuationModel'] || 'inverse';
				var refDist = Math.max(0.01, (Number(props['minDistance']) || 100) / 100.0);
				var maxDist = Math.max(refDist + 0.01, (Number(props['maxDistance']) || 10000) / 100.0);
				var rolloff = (model === 'none') ? 0 : (Number(props['rolloff']) || 1);
				var distModel = (model === 'linear' || model === 'exponential' || model === 'inverse') ? model : 'inverse';
				var PannerCtor = globalThis['PannerNode'];
				var panner;
				if (typeof PannerCtor === 'function') {
					panner = peer['panner'] = new PannerCtor(ctx, {
						'panningModel': 'HRTF',
						'distanceModel': distModel,
						'refDistance': refDist,
						'maxDistance': maxDist,
						'rolloffFactor': rolloff
					});
				} else {
					panner = peer['panner'] = ctx.createPanner();
					panner['panningModel'] = 'HRTF';
					panner['distanceModel'] = distModel;
					panner['refDistance'] = refDist;
					panner['maxDistance'] = maxDist;
					panner['rolloffFactor'] = rolloff;
				}
				gain.connect(panner);
				panner.connect(ctx.destination);
			} else {
				gain.connect(ctx.destination);
			}

			WasmVoiceChat['updatePeerAudioTap'](u, ch, peer);
		},
		'applyPeerGain': function(u, peer) {
			if (!peer || !peer['gain']) return;
			var effective = (u['outputMuted'] || peer['muted']) ? 0 : (u['outputVolume'] * peer['volume']);
			peer['gain'].gain.value = Math.max(0, Math.min(4, effective));
		},
		'removePeer': function(u, ch, remotePeerId) {
			var peer = ch['peers'].get(remotePeerId);
			if (!peer) return;
			ch['peers'].delete(remotePeerId);
			WasmVoiceChat['disposePeer'](peer);
			WasmVoiceChat['emitEvent'](u['id'], 6, { 'channel': ch['name'], 'player': remotePeerId }, 0, 1);
		},
		'applyRoster': function(u, ch, peerList) {
			for (var i = 0; i < peerList.length; ++i) {
				var remoteId = String(peerList[i]);
				if (!remoteId || remoteId === ch['localPeer']) continue;
				var isNew = !ch['peers'].has(remoteId);
				var peer = WasmVoiceChat['getOrCreatePeerConnection'](u, ch, remoteId);
				if (isNew) {
					WasmVoiceChat['emitEvent'](u['id'], 5, { 'channel': ch['name'], 'player': remoteId }, 0, 1);
				}
				// Tie-breaker: lexicographically smaller peer initiates offer to avoid WebRTC glare.
				if (ch['localPeer'] < remoteId && !peer['makingOffer']) {
					WasmVoiceChat['sendOfferToPeer'](u, ch, peer, remoteId);
				}
			}
		},
		'sendOfferToPeer': function(u, ch, peer, remoteId) {
			var pc = peer['pc'];
			if (!pc || peer['makingOffer']) return;
			peer['makingOffer'] = true;
			pc.createOffer().then(function(offer) {
				return pc.setLocalDescription(offer);
			}).then(function() {
				peer['makingOffer'] = false;
				if (!ch['closed']) {
					WasmVoiceChat['sendSignal'](u, ch, {
						'type': 'offer',
						'room': ch['name'],
						'fromPeer': ch['localPeer'],
						'toPeer': remoteId,
						'sdp': pc.localDescription.toJSON ? pc.localDescription.toJSON() : pc.localDescription
					});
				}
			}).catch(function() {
				peer['makingOffer'] = false;
			});
		},
		'onSignalingMessage': function(u, msg) {
			if (!msg || typeof msg !== 'object') return;
			var type = msg['type'];
			var room = msg['room'];
			if (!room) return;
			var ch = u['channels'].get(room);
			if (!ch || ch['closed']) return;

			if (type === 'roster' && Array.isArray(msg['peers'])) {
				WasmVoiceChat['applyRoster'](u, ch, msg['peers']);
				return;
			}

			var fromPeer = msg['fromPeer'];
			if (!fromPeer || fromPeer === ch['localPeer']) return;
			if (msg['toPeer'] && msg['toPeer'] !== ch['localPeer']) return;

			if (type === 'join') {
				var isNew = !ch['peers'].has(fromPeer);
				var joinedPeer = WasmVoiceChat['getOrCreatePeerConnection'](u, ch, fromPeer);
				if (isNew) {
					WasmVoiceChat['emitEvent'](u['id'], 5, { 'channel': room, 'player': fromPeer }, 0, 1);
				}
				if (ch['localPeer'] < fromPeer) {
					WasmVoiceChat['sendOfferToPeer'](u, ch, joinedPeer, fromPeer);
				}
			} else if (type === 'leave') {
				WasmVoiceChat['removePeer'](u, ch, fromPeer);
			} else if (type === 'offer' && msg['sdp']) {
				var isNewOfferPeer = !ch['peers'].has(fromPeer);
				var offerPeer = WasmVoiceChat['getOrCreatePeerConnection'](u, ch, fromPeer);
				if (isNewOfferPeer) {
					WasmVoiceChat['emitEvent'](u['id'], 5, { 'channel': room, 'player': fromPeer }, 0, 1);
				}
				var pc = offerPeer['pc'];
				pc.setRemoteDescription(msg['sdp']).then(function() {
					return pc.createAnswer();
				}).then(function(answer) {
					return pc.setLocalDescription(answer);
				}).then(function() {
					if (!ch['closed']) {
						WasmVoiceChat['sendSignal'](u, ch, {
							'type': 'answer',
							'room': room,
							'fromPeer': ch['localPeer'],
							'toPeer': fromPeer,
							'sdp': pc.localDescription.toJSON ? pc.localDescription.toJSON() : pc.localDescription
						});
					}
				}).catch(function() {});
			} else if (type === 'answer' && msg['sdp']) {
				var ansPeer = ch['peers'].get(fromPeer);
				if (ansPeer && ansPeer['pc']) {
					ansPeer['pc'].setRemoteDescription(msg['sdp']).catch(function() {});
				}
			} else if (type === 'candidate' && msg['candidate']) {
				var candPeer = WasmVoiceChat['getOrCreatePeerConnection'](u, ch, fromPeer);
				if (candPeer && candPeer['pc']) {
					candPeer['pc'].addIceCandidate(msg['candidate']).catch(function() {});
				}
			} else if (type === 'pos' && typeof msg['x'] === 'number' && typeof msg['y'] === 'number' && typeof msg['z'] === 'number') {
				var posPeer = ch['peers'].get(fromPeer);
				if (posPeer) {
					WasmVoiceChat['applyWebAudioPannerPos'](posPeer, msg['x'], msg['y'], msg['z']);
				}
			}
		},
		'handleSignal': function(userId, jsonPtr) {
			var u = WasmVoiceChat['getUser'](userId);
			if (!u) return;
			try {
				var msg = JSON.parse(WasmVoiceChat['readStr'](jsonPtr));
				WasmVoiceChat['onSignalingMessage'](u, msg);
			} catch (_) {}
		},
		'setInputDevice': function(userId, devicePtr) {
			var u = WasmVoiceChat['ensureUser'](userId);
			u['inputDeviceId'] = WasmVoiceChat['readStr'](devicePtr);
			if (!u['inputStream']) return;
			WasmVoiceChat['stopInputStream'](u);
			WasmVoiceChat['ensureInputStream'](u).then(function() {
				if (!WasmVoiceChat['isAlive']() || !WasmVoiceChat['getUser'](userId)) return;
				u['channels'].forEach(function(ch) {
					ch['outboundGain'] = null;
					ch['outboundDest'] = null;
					ch['outboundTrack'] = null;
					var newTrack = WasmVoiceChat['getChannelOutboundTrack'](u, ch);
					if (newTrack) {
						ch['peers'].forEach(function(peer) {
							if (peer['pc']) {
								var senders = peer['pc'].getSenders();
								for (var i = 0; i < senders.length; ++i) {
									if (senders[i].track && senders[i].track.kind === 'audio') {
										senders[i].replaceTrack(newTrack).catch(function() {});
									}
								}
							}
						});
						if (ch['echoPc1']) {
							var echoSenders = ch['echoPc1'].getSenders();
							for (var j = 0; j < echoSenders.length; ++j) {
								if (echoSenders[j].track && echoSenders[j].track.kind === 'audio') {
									echoSenders[j].replaceTrack(newTrack).catch(function() {});
								}
							}
						}
					}
				});
			});
		},
		'setOutputDevice': function(userId, devicePtr) {
			var deviceId = WasmVoiceChat['readStr'](devicePtr);
			var ctx = WasmVoiceChat['ensureAudioContext']();
			if (ctx && typeof ctx['setSinkId'] === 'function') {
				ctx['setSinkId'](deviceId === 'default' ? '' : deviceId).catch(function() {});
			}
		},
		'setInputState': function(userId, bMuted, volume, bAEC, bNS, bAGC) {
			var u = WasmVoiceChat['ensureUser'](userId);
			u['inputMuted'] = !!bMuted;
			u['inputVolume'] = volume;
			u['aec'] = !!bAEC;
			u['ns'] = !!bNS;
			u['agc'] = !!bAGC;
			WasmVoiceChat['updateInputTrackMute'](u);
			if (u['inputStream']) {
				var tracks = u['inputStream'].getAudioTracks();
				for (var i = 0; i < tracks.length; ++i) {
					if (typeof tracks[i].applyConstraints === 'function') {
						tracks[i].applyConstraints({
							'echoCancellation': !!bAEC,
							'noiseSuppression': !!bNS,
							'autoGainControl': !!bAGC
						}).catch(function() {});
					}
				}
			}
		},
		'setOutputState': function(userId, bMuted, volume) {
			var u = WasmVoiceChat['ensureUser'](userId);
			u['outputMuted'] = !!bMuted;
			u['outputVolume'] = volume;
			u['channels'].forEach(function(ch) {
				ch['peers'].forEach(function(peer) {
					WasmVoiceChat['applyPeerGain'](u, peer);
				});
			});
		},
		'setTransmitState': function(userId, channelsJsonPtr, mode) {
			var u = WasmVoiceChat['ensureUser'](userId);
			u['transmitMode'] = mode;
			u['transmitChannels'].clear();
			var str = WasmVoiceChat['readStr'](channelsJsonPtr);
			if (str) {
				try {
					var arr = JSON.parse(str);
					if (Array.isArray(arr)) {
						for (var i = 0; i < arr.length; ++i) u['transmitChannels'].add(String(arr[i]));
					}
				} catch (_) {}
			}
			WasmVoiceChat['updateInputTrackMute'](u);
		},
		'setPeerAudio': function(userId, channelPtr, playerPtr, bMuted, volume) {
			var u = WasmVoiceChat['getUser'](userId);
			if (!u) return;
			var room = WasmVoiceChat['readStr'](channelPtr);
			var player = WasmVoiceChat['readStr'](playerPtr);
			var ch = u['channels'].get(room);
			if (!ch) return;
			var peer = ch['peers'].get(player);
			if (!peer) return;
			peer['muted'] = !!bMuted;
			peer['volume'] = volume;
			WasmVoiceChat['applyPeerGain'](u, peer);
		},
		'ueToWebAudio': function(xUe, yUe, zUe) {
			// UE Z-up cm -> Web Audio Y-up meters: x_wa = y_ue/100, y_wa = z_ue/100, z_wa = -x_ue/100
			return [yUe / 100.0, zUe / 100.0, -xUe / 100.0];
		},
		'applyWebAudioPannerPos': function(peer, xWa, yWa, zWa) {
			var p = peer && peer['panner'];
			if (!p) return;
			if (p['positionX']) {
				p['positionX']['value'] = xWa;
				p['positionY']['value'] = yWa;
				p['positionZ']['value'] = zWa;
			} else if (typeof p['setPosition'] === 'function') {
				p['setPosition'](xWa, yWa, zWa);
			}
		},
		'set3dPosition': function(userId, channelPtr, xUe, yUe, zUe) {
			var u = WasmVoiceChat['getUser'](userId);
			if (!u) return;
			var room = WasmVoiceChat['readStr'](channelPtr);
			var ch = u['channels'].get(room);
			if (!ch || ch['type'] !== 1) return;

			var wa = WasmVoiceChat['ueToWebAudio'](xUe, yUe, zUe);
			var ctx = WasmVoiceChat['ensureAudioContext']();
			if (ctx && ctx.listener) {
				var l = ctx.listener;
				if (l['positionX']) {
					l['positionX']['value'] = wa[0];
					l['positionY']['value'] = wa[1];
					l['positionZ']['value'] = wa[2];
				} else if (typeof l['setPosition'] === 'function') {
					l['setPosition'](wa[0], wa[1], wa[2]);
				}
			}

			var payload = JSON.stringify({ 'x': wa[0], 'y': wa[1], 'z': wa[2] });
			ch['peers'].forEach(function(peer) {
				if (peer['dc'] && peer['dc'].readyState === 'open') {
					try { peer['dc'].send(payload); } catch (_) {}
				}
			});
		},
		'setPeerPosition': function(userId, channelPtr, playerPtr, xUe, yUe, zUe) {
			var u = WasmVoiceChat['getUser'](userId);
			if (!u) return;
			var room = WasmVoiceChat['readStr'](channelPtr);
			var player = WasmVoiceChat['readStr'](playerPtr);
			var ch = u['channels'].get(room);
			if (!ch) return;
			var peer = ch['peers'].get(player);
			if (!peer) return;
			var wa = WasmVoiceChat['ueToWebAudio'](xUe, yUe, zUe);
			WasmVoiceChat['applyWebAudioPannerPos'](peer, wa[0], wa[1], wa[2]);
		},
		'setAudioTap': function(userId, bEnabled) {
			var u = WasmVoiceChat['ensureUser'](userId);
			u['audioTap'] = !!bEnabled;
			WasmVoiceChat['updateAudioTap'](u);
			u['channels'].forEach(function(ch) {
				ch['peers'].forEach(function(peer) {
					WasmVoiceChat['updatePeerAudioTap'](u, ch, peer);
				});
			});
		},
		'updateAudioTap': function(u) {
			var ctx = WasmVoiceChat['ensureAudioContext']();
			if (!u['audioTap'] || !ctx || !u['inputAnalyser']) {
				if (u['inputTapNode']) {
					try { u['inputTapNode'].disconnect(); } catch (_) {}
					u['inputTapNode'].onaudioprocess = null;
					u['inputTapNode'] = null;
				}
				return;
			}
			if (u['inputTapNode'] || typeof ctx.createScriptProcessor !== 'function') return;
			var tap = u['inputTapNode'] = ctx.createScriptProcessor(1024, 1, 1);
			var sink = ctx.createGain();
			sink.gain.value = 0;
			tap.onaudioprocess = function(ev) {
				if (!u['audioTap'] || !WasmVoiceChat['isAlive']()) return;
				var data = ev.inputBuffer.getChannelData(0);
				WasmVoiceChat['emitPcm'](u['id'], 0, ctx.sampleRate, 1, '', u['playerName'], data);
				WasmVoiceChat['emitPcm'](u['id'], 1, ctx.sampleRate, 1, '', u['playerName'], data);
				WasmVoiceChat['emitPcm'](u['id'], 2, ctx.sampleRate, 1, '', u['playerName'], data);
			};
			u['inputAnalyser'].connect(tap);
			tap.connect(sink);
			sink.connect(ctx.destination);
		},
		'updatePeerAudioTap': function(u, ch, peer) {
			var ctx = WasmVoiceChat['ensureAudioContext']();
			if (!u['audioTap'] || !ctx || !peer['gain']) {
				if (peer['tapNode']) {
					try { peer['tapNode'].disconnect(); } catch (_) {}
					peer['tapNode'].onaudioprocess = null;
					peer['tapNode'] = null;
				}
				return;
			}
			if (peer['tapNode'] || typeof ctx.createScriptProcessor !== 'function') return;
			var tap = peer['tapNode'] = ctx.createScriptProcessor(1024, 1, 1);
			var sink = ctx.createGain();
			sink.gain.value = 0;
			tap.onaudioprocess = function(ev) {
				if (!u['audioTap'] || !WasmVoiceChat['isAlive']()) return;
				var data = ev.inputBuffer.getChannelData(0);
				WasmVoiceChat['emitPcm'](u['id'], 4, ctx.sampleRate, 1, ch['name'], peer['id'], data);
				WasmVoiceChat['emitPcm'](u['id'], 3, ctx.sampleRate, 1, ch['name'], peer['id'], data);
			};
			peer['gain'].connect(tap);
			tap.connect(sink);
			sink.connect(ctx.destination);
		},
		'computeRms': function(analyser, buf) {
			analyser.getFloatTimeDomainData(buf);
			var sum = 0;
			for (var i = 0; i < buf.length; ++i) sum += buf[i] * buf[i];
			return Math.sqrt(sum / buf.length);
		},
		'pollTalking': function() {
			var rt = Module['wasmVoiceChatRuntime'];
			if (!rt) return;
			rt['users'].forEach(function(u) {
				var anyTransmitting = u['transmitMode'] === 1 || (u['transmitMode'] === 2 && u['transmitChannels'].size > 0);
				if (u['inputAnalyser'] && !u['inputMuted'] && anyTransmitting && u['channels'].size > 0) {
					var rms = WasmVoiceChat['computeRms'](u['inputAnalyser'], u['rmsBuf']);
					var nowTalking = u['localTalking'];
					if (rms > 0.015) {
						nowTalking = true;
						u['localSilenceTicks'] = 0;
					} else if (rms < 0.008 && u['localTalking']) {
						if (++u['localSilenceTicks'] >= 6) nowTalking = false;
					}
					if (nowTalking !== u['localTalking']) {
						u['localTalking'] = nowTalking;
						WasmVoiceChat['emitEvent'](u['id'], 7, { 'channel': '', 'player': u['playerName'] }, 0, nowTalking ? 1 : 0);
					}
				} else if (u['localTalking']) {
					u['localTalking'] = false;
					u['localSilenceTicks'] = 0;
					WasmVoiceChat['emitEvent'](u['id'], 7, { 'channel': '', 'player': u['playerName'] }, 0, 0);
				}

				u['channels'].forEach(function(ch) {
					ch['peers'].forEach(function(peer) {
						if (!peer['analyser']) return;
						var peerRms = WasmVoiceChat['computeRms'](peer['analyser'], peer['rmsBuf']);
						var peerTalking = peer['talking'];
						if (peerRms > 0.015) {
							peerTalking = true;
							peer['silenceTicks'] = 0;
						} else if (peerRms < 0.008 && peer['talking']) {
							if (++peer['silenceTicks'] >= 6) peerTalking = false;
						}
						if (peerTalking !== peer['talking']) {
							peer['talking'] = peerTalking;
							WasmVoiceChat['emitEvent'](u['id'], 7, { 'channel': ch['name'], 'player': peer['id'] }, 0, peerTalking ? 1 : 0);
						}
					});
				});
			});
		},
		'pollStats': function() {
			var rt = Module['wasmVoiceChatRuntime'];
			if (!rt) return;
			rt['users'].forEach(function(u) {
				u['channels'].forEach(function(ch) {
					if (ch['peers'].size === 0) return;
					var callLen = Math.max(0, (Date.now() - ch['joinedAtMs']) / 1000.0);
					var pcs = [];
					ch['peers'].forEach(function(peer) { if (peer['pc']) pcs.push(peer['pc']); });
					if (pcs.length === 0) return;
					Promise.all(pcs.map(function(pc) { return pc.getStats().catch(function() { return null; }); })).then(function(reports) {
						if (!WasmVoiceChat['isAlive']() || ch['closed']) return;
						var totalPackets = 0, lostPackets = 0, rttSum = 0, rttCount = 0;
						var minRtt = Infinity, maxRtt = 0;
						for (var i = 0; i < reports.length; ++i) {
							var rep = reports[i];
							if (!rep) continue;
							rep.forEach(function(stat) {
								if (stat['type'] === 'inbound-rtp' && stat['kind'] === 'audio') {
									totalPackets += (stat['packetsReceived'] || 0) + (stat['packetsLost'] || 0);
									lostPackets += (stat['packetsLost'] || 0);
								} else if (stat['type'] === 'candidate-pair' && stat['nominated'] && typeof stat['currentRoundTripTime'] === 'number') {
									var rtt = stat['currentRoundTripTime'];
									rttSum += rtt;
									++rttCount;
									if (rtt < minRtt) minRtt = rtt;
									if (rtt > maxRtt) maxRtt = rtt;
								}
							});
						}
						WasmVoiceChat['emitEvent'](u['id'], 8, {
							'channel': ch['name'],
							'callLength': callLen,
							'minLat': rttCount > 0 ? minRtt : 0,
							'maxLat': rttCount > 0 ? maxRtt : 0,
							'avgLat': rttCount > 0 ? (rttSum / rttCount) : 0,
							'total': totalPackets,
							'lost': lostPackets
						}, 0, 1);
					});
				});
			});
		}
	},

	wasm_voicechat_is_supported__deps: ['$WasmVoiceChat'],
	wasm_voicechat_is_supported__sig: 'i',
	wasm_voicechat_is_supported: function() { return WasmVoiceChat['isSupported'](); },

	wasm_voicechat_init__deps: ['$WasmVoiceChat'],
	wasm_voicechat_init__sig: 'id',
	wasm_voicechat_init: function(icePtr) { return WasmVoiceChat['init'](icePtr); },

	wasm_voicechat_shutdown__deps: ['$WasmVoiceChat'],
	wasm_voicechat_shutdown__sig: 'v',
	wasm_voicechat_shutdown: function() { WasmVoiceChat['shutdown'](); },

	wasm_voicechat_refresh_devices__deps: ['$WasmVoiceChat'],
	wasm_voicechat_refresh_devices__sig: 'v',
	wasm_voicechat_refresh_devices: function() { WasmVoiceChat['refreshDevices'](); },

	wasm_voicechat_connect__deps: ['$WasmVoiceChat'],
	wasm_voicechat_connect__sig: 'iidd',
	wasm_voicechat_connect: function(userId, urlPtr, icePtr) { return WasmVoiceChat['connect'](userId, urlPtr, icePtr); },

	wasm_voicechat_disconnect__deps: ['$WasmVoiceChat'],
	wasm_voicechat_disconnect__sig: 'vi',
	wasm_voicechat_disconnect: function(userId) {
		var u = WasmVoiceChat['getUser'](userId);
		if (u) WasmVoiceChat['teardownUser'](u);
	},

	wasm_voicechat_login__deps: ['$WasmVoiceChat'],
	wasm_voicechat_login__sig: 'vidd',
	wasm_voicechat_login: function(userId, playerPtr, credsPtr) {
		var u = WasmVoiceChat['ensureUser'](userId);
		u['playerName'] = WasmVoiceChat['readStr'](playerPtr);
	},

	wasm_voicechat_logout__deps: ['$WasmVoiceChat'],
	wasm_voicechat_logout__sig: 'vi',
	wasm_voicechat_logout: function(userId) {
		var u = WasmVoiceChat['getUser'](userId);
		if (u) {
			WasmVoiceChat['teardownUser'](u);
			u['playerName'] = '';
		}
	},

	wasm_voicechat_release_user__deps: ['$WasmVoiceChat'],
	wasm_voicechat_release_user__sig: 'vi',
	wasm_voicechat_release_user: function(userId) {
		var rt = Module['wasmVoiceChatRuntime'];
		var u = WasmVoiceChat['getUser'](userId);
		if (u && rt) {
			WasmVoiceChat['teardownUser'](u);
			rt['users'].delete(userId);
		}
	},

	wasm_voicechat_join_channel__deps: ['$WasmVoiceChat'],
	wasm_voicechat_join_channel__sig: 'viddid',
	wasm_voicechat_join_channel: function(userId, channelPtr, credsPtr, channelType, propsPtr) {
		WasmVoiceChat['joinChannel'](userId, channelPtr, credsPtr, channelType, propsPtr);
	},

	wasm_voicechat_leave_channel__deps: ['$WasmVoiceChat'],
	wasm_voicechat_leave_channel__sig: 'vid',
	wasm_voicechat_leave_channel: function(userId, channelPtr) {
		WasmVoiceChat['leaveChannel'](userId, channelPtr);
	},

	wasm_voicechat_set_input_device__deps: ['$WasmVoiceChat'],
	wasm_voicechat_set_input_device__sig: 'vid',
	wasm_voicechat_set_input_device: function(userId, devicePtr) {
		WasmVoiceChat['setInputDevice'](userId, devicePtr);
	},

	wasm_voicechat_set_output_device__deps: ['$WasmVoiceChat'],
	wasm_voicechat_set_output_device__sig: 'vid',
	wasm_voicechat_set_output_device: function(userId, devicePtr) {
		WasmVoiceChat['setOutputDevice'](userId, devicePtr);
	},

	wasm_voicechat_set_input_state__deps: ['$WasmVoiceChat'],
	wasm_voicechat_set_input_state__sig: 'viidiii',
	wasm_voicechat_set_input_state: function(userId, bMuted, volume, bAEC, bNS, bAGC) {
		WasmVoiceChat['setInputState'](userId, bMuted, volume, bAEC, bNS, bAGC);
	},

	wasm_voicechat_set_output_state__deps: ['$WasmVoiceChat'],
	wasm_voicechat_set_output_state__sig: 'viid',
	wasm_voicechat_set_output_state: function(userId, bMuted, volume) {
		WasmVoiceChat['setOutputState'](userId, bMuted, volume);
	},

	wasm_voicechat_set_transmit_state__deps: ['$WasmVoiceChat'],
	wasm_voicechat_set_transmit_state__sig: 'vidi',
	wasm_voicechat_set_transmit_state: function(userId, channelsJsonPtr, mode) {
		WasmVoiceChat['setTransmitState'](userId, channelsJsonPtr, mode);
	},

	wasm_voicechat_set_peer_audio__deps: ['$WasmVoiceChat'],
	wasm_voicechat_set_peer_audio__sig: 'viddid',
	wasm_voicechat_set_peer_audio: function(userId, channelPtr, playerPtr, bMuted, volume) {
		WasmVoiceChat['setPeerAudio'](userId, channelPtr, playerPtr, bMuted, volume);
	},

	wasm_voicechat_set_3d_position__deps: ['$WasmVoiceChat'],
	wasm_voicechat_set_3d_position__sig: 'vidddd',
	wasm_voicechat_set_3d_position: function(userId, channelPtr, xUe, yUe, zUe) {
		WasmVoiceChat['set3dPosition'](userId, channelPtr, xUe, yUe, zUe);
	},

	wasm_voicechat_set_peer_position__deps: ['$WasmVoiceChat'],
	wasm_voicechat_set_peer_position__sig: 'viddddd',
	wasm_voicechat_set_peer_position: function(userId, channelPtr, playerPtr, xUe, yUe, zUe) {
		WasmVoiceChat['setPeerPosition'](userId, channelPtr, playerPtr, xUe, yUe, zUe);
	},

	wasm_voicechat_handle_signal__deps: ['$WasmVoiceChat'],
	wasm_voicechat_handle_signal__sig: 'vid',
	wasm_voicechat_handle_signal: function(userId, jsonPtr) {
		WasmVoiceChat['handleSignal'](userId, jsonPtr);
	},

	wasm_voicechat_set_audio_tap__deps: ['$WasmVoiceChat'],
	wasm_voicechat_set_audio_tap__sig: 'vii',
	wasm_voicechat_set_audio_tap: function(userId, bEnabled) {
		WasmVoiceChat['setAudioTap'](userId, bEnabled);
	}
});
