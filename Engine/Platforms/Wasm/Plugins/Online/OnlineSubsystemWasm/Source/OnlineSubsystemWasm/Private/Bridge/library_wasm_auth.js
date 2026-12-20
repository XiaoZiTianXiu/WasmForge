// Copyright Epic Games, Inc. All Rights Reserved.
// Emscripten JS library for OnlineSubsystemWasm:
// - OAuth2 Authorization Code + PKCE (S256 via crypto.subtle.digest)
// - window.open popup + BroadcastChannel('ue-wasm-auth') / same-origin postMessage callback
// - Module['wasmAuth'] / window['UEWasmAuth'] pre-authenticated host config reader
// - IndexedDB refresh-token persistence (never in URL query strings, localStorage, or console logs)
// - Module['wasmSessionSignaling'] relay hook for WasmWebRTCNet / VoiceChatWasm
//
// Closure-safe (--closure 1): all external / host config / message keys use quoted bracket notation.
// Memory64-safe (-sMEMORY64=1 & -sMEMORY64=2): all pointers converted with Number(ptr).

addToLibrary({
	$WasmOnlineAuth__deps: ['$UTF8ToString', '$stringToUTF8'],
	$WasmOnlineAuth: {
		nextReqId: 1,
		flows: new Map(),
		idbReads: new Map(),
		authChannel: null,
		messageListenerInstalled: false,
		activeWebPopup: null,
		signalingActive: false,
		outboundSignalingQueue: [],
		jsSignalingSubscribers: new Set(),

		readStr: function (ptr) {
			var addr = Number(ptr);
			return addr ? UTF8ToString(addr) : '';
		},

		writeStr: function (value, outPtr, maxBytes) {
			var addr = Number(outPtr);
			var cap = Number(maxBytes) | 0;
			if (!addr || cap <= 0) {
				return 0;
			}
			var str = String(value || '');
			return stringToUTF8(str, addr, cap);
		},

		base64UrlEncode: function (bytes) {
			var bin = '';
			for (var i = 0; i < bytes.length; i++) {
				bin += String.fromCharCode(bytes[i]);
			}
			var b64 = typeof btoa === 'function'
				? btoa(bin)
				: Buffer.from(bytes).toString('base64');
			return b64.replace(/\+/g, '-').replace(/\//g, '_').replace(/=+$/g, '');
		},

		randomBase64Url: function (byteLen) {
			var buf = new Uint8Array(byteLen);
			if (typeof crypto !== 'undefined' && crypto && typeof crypto.getRandomValues === 'function') {
				crypto.getRandomValues(buf);
			} else {
				throw new Error('Secure Web Crypto RNG unavailable');
			}
			return WasmOnlineAuth.base64UrlEncode(buf);
		},

		sha256Base64Url: async function (verifier) {
			if (typeof crypto === 'undefined' || !crypto || !crypto.subtle || typeof crypto.subtle.digest !== 'function') {
				throw new Error('Web Crypto subtle.digest unavailable (HTTPS or localhost required)');
			}
			var data = new TextEncoder().encode(verifier);
			var digest = await crypto.subtle.digest('SHA-256', data);
			return WasmOnlineAuth.base64UrlEncode(new Uint8Array(digest));
		},

		constantTimeEqual: function (a, b) {
			var sa = String(a || '');
			var sb = String(b || '');
			if (!sa || sa.length !== sb.length) {
				return false;
			}
			var diff = 0;
			for (var i = 0; i < sa.length; i++) {
				diff |= sa.charCodeAt(i) ^ sb.charCodeAt(i);
			}
			return diff === 0;
		},

		getOrigin: function () {
			try {
				if (typeof window !== 'undefined' && window && window.location && window.location.origin && window.location.origin !== 'null') {
					return String(window.location.origin);
				}
			} catch (_) {}
			return '';
		},

		getHostAuthObject: function () {
			try {
				if (typeof Module === 'object' && Module && Module['wasmAuth'] && typeof Module['wasmAuth'] === 'object') {
					return Module['wasmAuth'];
				}
				if (typeof window !== 'undefined' && window && window['UEWasmAuth'] && typeof window['UEWasmAuth'] === 'object') {
					return window['UEWasmAuth'];
				}
			} catch (_) {}
			return null;
		},

		readHostConfigJson: function () {
			var src = WasmOnlineAuth.getHostAuthObject();
			if (!src) {
				return '';
			}
			var out = {};
			var stringKeys = [
				'accessToken', 'idToken', 'refreshToken', 'userId', 'displayName',
				'apiBaseUrl', 'signalingUrl', 'authorizeUrl', 'tokenUrl',
				'userInfoUrl', 'revokeUrl', 'clientId', 'redirectUri', 'scope', 'appId'
			];
			for (var i = 0; i < stringKeys.length; i++) {
				var k = stringKeys[i];
				if (typeof src[k] === 'string' && src[k]) {
					out[k] = src[k];
				}
			}
			if (typeof src['expiresIn'] === 'number' && Number.isFinite(src['expiresIn'])) {
				out['expiresIn'] = src['expiresIn'];
			}
			if (typeof src['useCredentialsCookie'] === 'boolean') {
				out['useCredentialsCookie'] = src['useCredentialsCookie'];
			}
			// Optional async host token provider: kick off background resolution without blocking or logging tokens.
			if (!out['accessToken'] && typeof src['getToken'] === 'function' && !src['_ueResolving']) {
				src['_ueResolving'] = true;
				try {
					Promise.resolve(src['getToken']()).then(function (resolved) {
						src['_ueResolving'] = false;
						if (typeof resolved === 'string' && resolved) {
							src['accessToken'] = resolved;
						} else if (resolved && typeof resolved === 'object') {
							if (typeof resolved['accessToken'] === 'string') { src['accessToken'] = resolved['accessToken']; }
							if (typeof resolved['userId'] === 'string') { src['userId'] = resolved['userId']; }
							if (typeof resolved['displayName'] === 'string') { src['displayName'] = resolved['displayName']; }
							if (typeof resolved['expiresIn'] === 'number') { src['expiresIn'] = resolved['expiresIn']; }
						}
					}, function () {
						src['_ueResolving'] = false;
					});
				} catch (_) {
					src['_ueResolving'] = false;
				}
			}
			return JSON.stringify(out);
		},

		handleCallbackPayload: function (data) {
			if (!data || typeof data !== 'object') {
				return;
			}
			var incomingState = typeof data['state'] === 'string' ? data['state'] : '';
			if (!incomingState) {
				return;
			}
			WasmOnlineAuth.flows.forEach(function (flow) {
				if (flow.status !== 0) {
					return;
				}
				if (!WasmOnlineAuth.constantTimeEqual(flow.state, incomingState)) {
					return;
				}
				WasmOnlineAuth.cleanupFlowPopup(flow);
				if (typeof data['error'] === 'string' && data['error']) {
					flow.status = data['error'] === 'access_denied' ? -2 : -1;
					flow.error = String(data['error_description'] || data['error']).slice(0, 200);
					flow.codeVerifier = '';
					return;
				}
				var authCode = typeof data['code'] === 'string' ? data['code'] : '';
				if (!authCode) {
					flow.status = -1;
					flow.error = 'Missing authorization code in callback';
					flow.codeVerifier = '';
					return;
				}
				flow.status = 1;
				flow.resultJson = JSON.stringify({
					'code': authCode,
					'codeVerifier': flow.codeVerifier,
					'redirectUri': flow.redirectUri
				});
				flow.codeVerifier = '';
			});
		},

		ensureCallbackChannels: function () {
			if (!WasmOnlineAuth.authChannel) {
				var ChannelCtor = typeof BroadcastChannel === 'function'
					? BroadcastChannel
					: (typeof window !== 'undefined' && window && typeof window['BroadcastChannel'] === 'function' ? window['BroadcastChannel'] : null);
				if (ChannelCtor) {
					try {
						WasmOnlineAuth.authChannel = new ChannelCtor('ue-wasm-auth');
						WasmOnlineAuth.authChannel.onmessage = function (ev) {
							WasmOnlineAuth.handleCallbackPayload(ev && ev.data);
						};
					} catch (_) {
						WasmOnlineAuth.authChannel = null;
					}
				}
			}
			if (!WasmOnlineAuth.messageListenerInstalled && typeof window !== 'undefined' && window && typeof window.addEventListener === 'function') {
				WasmOnlineAuth.messageListenerInstalled = true;
				window.addEventListener('message', function (ev) {
					var expectedOrigin = WasmOnlineAuth.getOrigin();
					if (!ev || !expectedOrigin || ev.origin !== expectedOrigin) {
						return;
					}
					var payload = ev.data;
					if (payload && typeof payload === 'object' && (payload['type'] === 'ue-wasm-auth' || typeof payload['state'] === 'string')) {
						WasmOnlineAuth.handleCallbackPayload(payload);
					}
				});
			}
		},

		cleanupFlowPopup: function (flow) {
			if (flow.closeWatchTimer) {
				clearInterval(flow.closeWatchTimer);
				flow.closeWatchTimer = 0;
			}
			if (flow.gestureCleanup) {
				try { flow.gestureCleanup(); } catch (_) {}
				flow.gestureCleanup = null;
			}
			if (flow.popup) {
				try {
					if (!flow.popup.closed) {
						flow.popup.close();
					}
				} catch (_) {}
				flow.popup = null;
			}
		},

		startPkceFlow: function (authorizeUrl, clientId, redirectUri, scope, openPopup) {
			if (typeof window === 'undefined' || !window || !authorizeUrl || !clientId) {
				return 0;
			}
			WasmOnlineAuth.ensureCallbackChannels();

			var resolvedRedirect = redirectUri;
			if (!resolvedRedirect) {
				var origin = WasmOnlineAuth.getOrigin();
				resolvedRedirect = origin ? (origin + '/auth/callback.html') : '';
			} else if (resolvedRedirect.charAt(0) === '/') {
				var baseOrigin = WasmOnlineAuth.getOrigin();
				if (baseOrigin) {
					resolvedRedirect = baseOrigin + resolvedRedirect;
				}
			}
			if (!resolvedRedirect) {
				return 0;
			}

			var verifier = '';
			var stateNonce = '';
			try {
				verifier = WasmOnlineAuth.randomBase64Url(32);
				stateNonce = WasmOnlineAuth.randomBase64Url(16);
			} catch (_) {
				return 0;
			}

			var id = WasmOnlineAuth.nextReqId++;
			var flow = {
				id: id,
				status: 0,
				state: stateNonce,
				codeVerifier: verifier,
				redirectUri: resolvedRedirect,
				authUrl: '',
				resultJson: '',
				error: '',
				popup: null,
				closeWatchTimer: 0,
				gestureCleanup: null
			};
			WasmOnlineAuth.flows.set(id, flow);

			// Open popup synchronously before async SHA-256 digest so transient user activation is preserved.
			if (openPopup && typeof window.open === 'function') {
				try {
					flow.popup = window.open('about:blank', 'ue_wasm_oauth', 'popup=yes,width=520,height=680');
				} catch (_) {
					flow.popup = null;
				}
			}

			var installCloseWatch = function () {
				if (!flow.popup || flow.closeWatchTimer) {
					return;
				}
				flow.closeWatchTimer = setInterval(function () {
					if (flow.status !== 0) {
						WasmOnlineAuth.cleanupFlowPopup(flow);
						return;
					}
					try {
						if (flow.popup && flow.popup.closed) {
							// Give BroadcastChannel / postMessage 350ms grace in case callback closed popup immediately after posting.
							var checkId = flow.id;
							WasmOnlineAuth.cleanupFlowPopup(flow);
							setTimeout(function () {
								var current = WasmOnlineAuth.flows.get(checkId);
								if (current && current.status === 0) {
									current.status = -2;
									current.error = 'Login window closed by user';
									current.codeVerifier = '';
								}
							}, 350);
						}
					} catch (_) {}
				}, 400);
			};

			WasmOnlineAuth.sha256Base64Url(verifier).then(function (challenge) {
				if (!WasmOnlineAuth.flows.has(id) || flow.status !== 0) {
					return;
				}
				var parsed;
				try {
					parsed = new URL(authorizeUrl, window.location && window.location.href ? window.location.href : undefined);
				} catch (_) {
					flow.status = -1;
					flow.error = 'Invalid OAuth2 authorize URL';
					flow.codeVerifier = '';
					WasmOnlineAuth.cleanupFlowPopup(flow);
					return;
				}
				parsed.searchParams.set('response_type', 'code');
				parsed.searchParams.set('client_id', clientId);
				parsed.searchParams.set('redirect_uri', resolvedRedirect);
				parsed.searchParams.set('code_challenge', challenge);
				parsed.searchParams.set('code_challenge_method', 'S256');
				parsed.searchParams.set('state', stateNonce);
				if (scope) {
					parsed.searchParams.set('scope', scope);
				}
				flow.authUrl = parsed.href;

				if (!openPopup) {
					return;
				}

				if (flow.popup && !flow.popup.closed) {
					try {
						flow.popup.location.replace(flow.authUrl);
						installCloseWatch();
						return;
					} catch (_) {}
				}

				// Popup was blocked outside a user gesture; launch on the next trusted user interaction.
				if (typeof document !== 'undefined' && document && typeof document.addEventListener === 'function') {
					var launchOnGesture = function () {
						if (flow.gestureCleanup) {
							flow.gestureCleanup();
							flow.gestureCleanup = null;
						}
						if (flow.status !== 0 || !flow.authUrl) {
							return;
						}
						try {
							flow.popup = window.open(flow.authUrl, 'ue_wasm_oauth', 'popup=yes,width=520,height=680');
							if (flow.popup) {
								installCloseWatch();
							} else {
								flow.status = -1;
								flow.error = 'Popup blocked by browser';
								flow.codeVerifier = '';
							}
						} catch (_) {
							flow.status = -1;
							flow.error = 'Popup blocked by browser';
							flow.codeVerifier = '';
						}
					};
					flow.gestureCleanup = function () {
						document.removeEventListener('click', launchOnGesture, true);
						document.removeEventListener('pointerdown', launchOnGesture, true);
						document.removeEventListener('keydown', launchOnGesture, true);
					};
					document.addEventListener('click', launchOnGesture, true);
					document.addEventListener('pointerdown', launchOnGesture, true);
					document.addEventListener('keydown', launchOnGesture, true);
				} else {
					flow.status = -1;
					flow.error = 'Popup unavailable';
					flow.codeVerifier = '';
				}
			}, function () {
				flow.status = -1;
				flow.error = 'PKCE SHA-256 challenge generation failed';
				flow.codeVerifier = '';
				WasmOnlineAuth.cleanupFlowPopup(flow);
			});

			return id;
		},

		pollFlow: function (requestId, outPtr, maxBytes) {
			var flow = WasmOnlineAuth.flows.get(requestId);
			if (!flow) {
				return -1;
			}
			if (flow.status === 0) {
				return 0;
			}
			WasmOnlineAuth.flows.delete(requestId);
			WasmOnlineAuth.cleanupFlowPopup(flow);
			if (flow.status === 1) {
				WasmOnlineAuth.writeStr(flow.resultJson, outPtr, maxBytes);
				flow.resultJson = '';
				return 1;
			}
			WasmOnlineAuth.writeStr(JSON.stringify({ 'error': flow.error || 'Authentication failed' }), outPtr, maxBytes);
			return flow.status;
		},

		cancelFlow: function (requestId) {
			var flow = WasmOnlineAuth.flows.get(requestId);
			if (!flow) {
				return;
			}
			flow.status = -2;
			flow.codeVerifier = '';
			flow.resultJson = '';
			WasmOnlineAuth.cleanupFlowPopup(flow);
			WasmOnlineAuth.flows.delete(requestId);
		},

		openIdb: function () {
			return new Promise(function (resolve, reject) {
				if (typeof indexedDB === 'undefined' || !indexedDB || typeof indexedDB.open !== 'function') {
					reject(new Error('IndexedDB unavailable'));
					return;
				}
				var req = indexedDB.open('ue-wasm-auth-db', 1);
				req.onupgradeneeded = function () {
					var db = req.result;
					if (!db.objectStoreNames.contains('refresh_tokens')) {
						db.createObjectStore('refresh_tokens');
					}
				};
				req.onsuccess = function () { resolve(req.result); };
				req.onerror = function () { reject(req.error || new Error('IndexedDB open error')); };
			});
		},

		storeRefreshToken: function (userId, refreshToken) {
			if (!userId || !refreshToken) {
				return;
			}
			WasmOnlineAuth.openIdb().then(function (db) {
				try {
					var tx = db.transaction('refresh_tokens', 'readwrite');
					tx.objectStore('refresh_tokens').put({
						'token': refreshToken,
						'updatedAt': Date.now()
					}, userId);
					tx.oncomplete = function () { db.close(); };
					tx.onerror = function () { db.close(); };
				} catch (_) {
					try { db.close(); } catch (_2) {}
				}
			}).catch(function () {});
		},

		startLoadRefreshToken: function (userId) {
			var key = userId || '__default__';
			var reqId = WasmOnlineAuth.nextReqId++;
			var entry = { status: 0, token: '' };
			WasmOnlineAuth.idbReads.set(reqId, entry);

			WasmOnlineAuth.openIdb().then(function (db) {
				try {
					var tx = db.transaction('refresh_tokens', 'readonly');
					var store = tx.objectStore('refresh_tokens');
					var getReq = userId ? store.get(key) : store.getAll();
					getReq.onsuccess = function () {
						var res = getReq.result;
						if (userId) {
							entry.token = (res && typeof res['token'] === 'string') ? res['token'] : '';
						} else if (Array.isArray(res) && res.length > 0) {
							res.sort(function (a, b) { return (Number(b['updatedAt']) || 0) - (Number(a['updatedAt']) || 0); });
							entry.token = (res[0] && typeof res[0]['token'] === 'string') ? res[0]['token'] : '';
						}
						entry.status = entry.token ? 1 : -1;
						db.close();
					};
					getReq.onerror = function () {
						entry.status = -1;
						db.close();
					};
				} catch (_) {
					entry.status = -1;
					try { db.close(); } catch (_2) {}
				}
			}).catch(function () {
				entry.status = -1;
			});

			return reqId;
		},

		pollLoadRefreshToken: function (reqId, outPtr, maxBytes) {
			var entry = WasmOnlineAuth.idbReads.get(reqId);
			if (!entry) {
				return -1;
			}
			if (entry.status === 0) {
				return 0;
			}
			WasmOnlineAuth.idbReads.delete(reqId);
			if (entry.status === 1 && entry.token) {
				WasmOnlineAuth.writeStr(entry.token, outPtr, maxBytes);
				entry.token = '';
				return 1;
			}
			return -1;
		},

		clearRefreshToken: function (userId) {
			WasmOnlineAuth.openIdb().then(function (db) {
				try {
					var tx = db.transaction('refresh_tokens', 'readwrite');
					var store = tx.objectStore('refresh_tokens');
					if (userId) {
						store.delete(userId);
					} else {
						store.clear();
					}
					tx.oncomplete = function () { db.close(); };
					tx.onerror = function () { db.close(); };
				} catch (_) {
					try { db.close(); } catch (_2) {}
				}
			}).catch(function () {});
		},

		ensureSignalingBridge: function () {
			if (typeof Module !== 'object' || !Module) {
				return;
			}
			if (!Module['wasmSessionSignaling']) {
				Module['wasmSessionSignaling'] = {
					'isActive': function () {
						return WasmOnlineAuth.signalingActive;
					},
					'send': function (msg) {
						if (!WasmOnlineAuth.signalingActive || !msg) {
							return false;
						}
						var serialized = typeof msg === 'string' ? msg : JSON.stringify(msg);
						if (WasmOnlineAuth.outboundSignalingQueue.length >= 256) {
							WasmOnlineAuth.outboundSignalingQueue.shift();
						}
						WasmOnlineAuth.outboundSignalingQueue.push(serialized);
						return true;
					},
					'subscribe': function (fn) {
						if (typeof fn !== 'function') {
							return function () {};
						}
						WasmOnlineAuth.jsSignalingSubscribers.add(fn);
						return function () {
							WasmOnlineAuth.jsSignalingSubscribers.delete(fn);
						};
					}
				};
			}
		}
	},

	wasm_auth_get_origin__proxy: 'sync',
	wasm_auth_get_origin__sig: 'ipi',
	wasm_auth_get_origin__deps: ['$WasmOnlineAuth'],
	wasm_auth_get_origin: function (outOriginPtr, maxBytes) {
		return WasmOnlineAuth.writeStr(WasmOnlineAuth.getOrigin(), outOriginPtr, maxBytes);
	},

	wasm_auth_read_host_config__proxy: 'sync',
	wasm_auth_read_host_config__sig: 'ipi',
	wasm_auth_read_host_config__deps: ['$WasmOnlineAuth'],
	wasm_auth_read_host_config: function (outJsonPtr, maxBytes) {
		var json = WasmOnlineAuth.readHostConfigJson();
		if (!json) {
			return 0;
		}
		return WasmOnlineAuth.writeStr(json, outJsonPtr, maxBytes);
	},

	wasm_auth_start_pkce_flow__proxy: 'sync',
	wasm_auth_start_pkce_flow__sig: 'ippppi',
	wasm_auth_start_pkce_flow__deps: ['$WasmOnlineAuth'],
	wasm_auth_start_pkce_flow: function (authorizeUrlPtr, clientIdPtr, redirectUriPtr, scopePtr, openPopup) {
		return WasmOnlineAuth.startPkceFlow(
			WasmOnlineAuth.readStr(authorizeUrlPtr),
			WasmOnlineAuth.readStr(clientIdPtr),
			WasmOnlineAuth.readStr(redirectUriPtr),
			WasmOnlineAuth.readStr(scopePtr),
			!!openPopup
		);
	},

	wasm_auth_poll_flow__proxy: 'sync',
	wasm_auth_poll_flow__sig: 'iipi',
	wasm_auth_poll_flow__deps: ['$WasmOnlineAuth'],
	wasm_auth_poll_flow: function (requestId, outJsonPtr, maxBytes) {
		return WasmOnlineAuth.pollFlow(requestId, outJsonPtr, maxBytes);
	},

	wasm_auth_cancel_flow__proxy: 'sync',
	wasm_auth_cancel_flow__sig: 'vi',
	wasm_auth_cancel_flow__deps: ['$WasmOnlineAuth'],
	wasm_auth_cancel_flow: function (requestId) {
		WasmOnlineAuth.cancelFlow(requestId);
	},

	wasm_auth_open_web_url__proxy: 'sync',
	wasm_auth_open_web_url__sig: 'ip',
	wasm_auth_open_web_url__deps: ['$WasmOnlineAuth'],
	wasm_auth_open_web_url: function (urlPtr) {
		var url = WasmOnlineAuth.readStr(urlPtr);
		if (!url || typeof window === 'undefined' || !window || typeof window.open !== 'function') {
			return 0;
		}
		try {
			var parsed = new URL(url, window.location ? window.location.href : undefined);
			if (parsed.protocol !== 'https:' && parsed.protocol !== 'http:') {
				return 0;
			}
			if (WasmOnlineAuth.activeWebPopup && !WasmOnlineAuth.activeWebPopup.closed) {
				WasmOnlineAuth.activeWebPopup.close();
			}
			WasmOnlineAuth.activeWebPopup = window.open(parsed.href, 'ue_wasm_webui', 'popup=yes,width=900,height=700,noopener=no');
			return WasmOnlineAuth.activeWebPopup ? 1 : 0;
		} catch (_) {
			return 0;
		}
	},

	wasm_auth_is_web_url_open__proxy: 'sync',
	wasm_auth_is_web_url_open__sig: 'i',
	wasm_auth_is_web_url_open__deps: ['$WasmOnlineAuth'],
	wasm_auth_is_web_url_open: function () {
		try {
			if (WasmOnlineAuth.activeWebPopup && !WasmOnlineAuth.activeWebPopup.closed) {
				return 1;
			}
		} catch (_) {}
		WasmOnlineAuth.activeWebPopup = null;
		return 0;
	},

	wasm_auth_close_web_url__proxy: 'sync',
	wasm_auth_close_web_url__sig: 'v',
	wasm_auth_close_web_url__deps: ['$WasmOnlineAuth'],
	wasm_auth_close_web_url: function () {
		try {
			if (WasmOnlineAuth.activeWebPopup && !WasmOnlineAuth.activeWebPopup.closed) {
				WasmOnlineAuth.activeWebPopup.close();
			}
		} catch (_) {}
		WasmOnlineAuth.activeWebPopup = null;
	},

	wasm_auth_store_refresh_token__proxy: 'sync',
	wasm_auth_store_refresh_token__sig: 'vpp',
	wasm_auth_store_refresh_token__deps: ['$WasmOnlineAuth'],
	wasm_auth_store_refresh_token: function (userIdPtr, refreshTokenPtr) {
		WasmOnlineAuth.storeRefreshToken(WasmOnlineAuth.readStr(userIdPtr), WasmOnlineAuth.readStr(refreshTokenPtr));
	},

	wasm_auth_load_refresh_token_start__proxy: 'sync',
	wasm_auth_load_refresh_token_start__sig: 'ip',
	wasm_auth_load_refresh_token_start__deps: ['$WasmOnlineAuth'],
	wasm_auth_load_refresh_token_start: function (userIdPtr) {
		return WasmOnlineAuth.startLoadRefreshToken(WasmOnlineAuth.readStr(userIdPtr));
	},

	wasm_auth_load_refresh_token_poll__proxy: 'sync',
	wasm_auth_load_refresh_token_poll__sig: 'iipi',
	wasm_auth_load_refresh_token_poll__deps: ['$WasmOnlineAuth'],
	wasm_auth_load_refresh_token_poll: function (requestId, outTokenPtr, maxBytes) {
		return WasmOnlineAuth.pollLoadRefreshToken(requestId, outTokenPtr, maxBytes);
	},

	wasm_auth_clear_refresh_token__proxy: 'sync',
	wasm_auth_clear_refresh_token__sig: 'vp',
	wasm_auth_clear_refresh_token__deps: ['$WasmOnlineAuth'],
	wasm_auth_clear_refresh_token: function (userIdPtr) {
		WasmOnlineAuth.clearRefreshToken(WasmOnlineAuth.readStr(userIdPtr));
	},

	wasm_auth_signaling_set_active__proxy: 'sync',
	wasm_auth_signaling_set_active__sig: 'vi',
	wasm_auth_signaling_set_active__deps: ['$WasmOnlineAuth'],
	wasm_auth_signaling_set_active: function (active) {
		WasmOnlineAuth.ensureSignalingBridge();
		WasmOnlineAuth.signalingActive = !!active;
		if (!active) {
			WasmOnlineAuth.outboundSignalingQueue.length = 0;
		}
	},

	wasm_auth_signaling_deliver_to_js__proxy: 'sync',
	wasm_auth_signaling_deliver_to_js__sig: 'vp',
	wasm_auth_signaling_deliver_to_js__deps: ['$WasmOnlineAuth'],
	wasm_auth_signaling_deliver_to_js: function (jsonPtr) {
		WasmOnlineAuth.ensureSignalingBridge();
		var raw = WasmOnlineAuth.readStr(jsonPtr);
		if (!raw) {
			return;
		}
		var parsed = null;
		try { parsed = JSON.parse(raw); } catch (_) { return; }
		WasmOnlineAuth.jsSignalingSubscribers.forEach(function (fn) {
			try { fn(parsed); } catch (_) {}
		});
		var sigObj = Module['wasmSessionSignaling'];
		if (sigObj && typeof sigObj['onMessage'] === 'function') {
			try { sigObj['onMessage'](parsed); } catch (_) {}
		}
	},

	wasm_auth_signaling_poll_from_js__proxy: 'sync',
	wasm_auth_signaling_poll_from_js__sig: 'ipi',
	wasm_auth_signaling_poll_from_js__deps: ['$WasmOnlineAuth'],
	wasm_auth_signaling_poll_from_js: function (outJsonPtr, maxBytes) {
		if (!WasmOnlineAuth.outboundSignalingQueue.length) {
			return 0;
		}
		var next = WasmOnlineAuth.outboundSignalingQueue.shift();
		return WasmOnlineAuth.writeStr(next, outJsonPtr, maxBytes);
	}
});
