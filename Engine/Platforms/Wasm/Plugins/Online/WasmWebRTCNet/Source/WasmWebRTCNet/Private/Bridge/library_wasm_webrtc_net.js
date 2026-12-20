// Copyright Epic Games, Inc. All Rights Reserved.
// Browser-main-thread WebRTC unreliable RTCDataChannel ("ue-net") & P2P Listen Server bridge.
// Closure-safe (--closure 1) and Memory64-safe (all Wasm heap addresses cross as doubles).
addToLibrary({
  $WasmWebRTCNet: {
    alive: function() {
      return !(typeof ABORT !== 'undefined' && ABORT) && !(typeof runtimeExited !== 'undefined' && runtimeExited);
    },
    heapU8: function() {
      if (typeof wasmMemory !== 'undefined' && wasmMemory && wasmMemory.buffer && wasmMemory.buffer !== HEAPU8.buffer) {
        return new Uint8Array(wasmMemory.buffer);
      }
      return HEAPU8;
    },
    readUtf8: function(address) {
      var start = Number(address);
      if (!start) return '';
      var mem = WasmWebRTCNet.heapU8();
      var end = start;
      while (end < mem.length && mem[end] !== 0) ++end;
      return new TextDecoder('utf-8').decode(mem.slice(start, end));
    },
    exportFn: function(name) {
      if (typeof wasmExports !== 'undefined' && wasmExports && typeof wasmExports[name] === 'function') return wasmExports[name];
      if (typeof Module !== 'undefined' && Module && typeof Module['_' + name] === 'function') return Module['_' + name];
      return null;
    },
    factory: function createWasmWebRTCNet(env) {
      var LOW_WATERMARK = 64 * 1024;
      var HIGH_WATERMARK = 256 * 1024;
      var MAX_DATAGRAM = 16384;
      var EVENT_FATAL = -1;
      var EVENT_PEER_CONNECTED = 1;
      var EVENT_PEER_DISCONNECTED = 2;
      var EVENT_SOCKET_READY = 3;

      var sockets = new Map();
      var encoder = new TextEncoder();

      function hashPeerIdToVirtualIp(peerId) {
        var bytes = encoder.encode(String(peerId || ''));
        var hash = 2166136261 >>> 0;
        for (var i = 0; i < bytes.length; ++i) {
          hash = (hash ^ bytes[i]) >>> 0;
          hash = Math.imul(hash, 16777619) >>> 0;
        }
        var low24 = hash & 0x00FFFFFF;
        if (low24 === 0 || low24 === 0x00FFFFFF) low24 = 1;
        return (0x0A000000 | low24) >>> 0;
      }

      function deriveClientPort(virtualIp) {
        return 49152 + ((virtualIp >>> 0) & 0x3FFF);
      }

      function randomPeerId() {
        var bytes = new Uint8Array(8);
        if (env.crypto && typeof env.crypto.getRandomValues === 'function') {
          env.crypto.getRandomValues(bytes);
        } else {
          for (var i = 0; i < bytes.length; ++i) bytes[i] = Math.floor(Math.random() * 256);
        }
        var hex = '';
        for (var j = 0; j < bytes.length; ++j) hex += bytes[j].toString(16).padStart(2, '0');
        return 'peer-' + hex;
      }

      function getConfig() {
        var cfg = env.config();
        return cfg && typeof cfg === 'object' ? cfg : {};
      }

      function getRtcConfig(cfg) {
        var custom = cfg['rtcConfiguration'];
        if (custom && typeof custom === 'object') return custom;
        var ice = cfg['iceServers'];
        if (Array.isArray(ice) && ice.length) {
          return { 'iceServers': ice };
        }
        return { 'iceServers': [{ 'urls': 'stun:stun.l.google.com:19302' }] };
      }

      function sendSignal(s, message) {
        if (s.closed) return;
        var cfg = s.config;
        if (typeof cfg['sendSignal'] === 'function') {
          try { cfg['sendSignal'](message); } catch (_) {}
          return;
        }
        if (s.ws && s.ws.readyState === 1) {
          try { s.ws.send(JSON.stringify(message)); } catch (_) {}
        } else {
          if (s.pendingSignals.length < 128) s.pendingSignals.push(message);
        }
      }

      function flushPendingSignals(s) {
        if (!s.ws || s.ws.readyState !== 1) return;
        while (s.pendingSignals.length) {
          var msg = s.pendingSignals.shift();
          try { s.ws.send(JSON.stringify(msg)); } catch (_) { break; }
        }
      }

      function cleanupPeer(s, peer, notifyEngine) {
        if (!peer || peer.closed) return;
        peer.closed = true;
        s.peersByIp.delete(peer.virtualIp);
        if (peer.remotePeerId) s.peersById.delete(peer.remotePeerId);
        if (peer.dc) {
          peer.dc.onopen = peer.dc.onmessage = peer.dc.onbufferedamountlow = peer.dc.onclose = peer.dc.onerror = null;
          try { peer.dc.close(); } catch (_) {}
          peer.dc = null;
        }
        if (peer.pc) {
          peer.pc.onicecandidate = peer.pc.ondatachannel = peer.pc.oniceconnectionstatechange = peer.pc.onconnectionstatechange = null;
          try { peer.pc.close(); } catch (_) {}
          peer.pc = null;
        }
        if (notifyEngine && !s.closed) {
          env.onPeerEvent(s.handle, EVENT_PEER_DISCONNECTED, peer.virtualIp, peer.port, peer.remotePeerId || '');
          if (!s.isHost) {
            failSocket(s, 'WebRTC peer closed or ICE failed');
          }
        }
      }

      function disposeSocket(s) {
        s.closed = true;
        ++s.generation;
        if (s.ws) {
          s.ws.onopen = s.ws.onmessage = s.ws.onerror = s.ws.onclose = null;
          try { s.ws.close(); } catch (_) {}
          s.ws = null;
        }
        var peers = Array.from(s.peersByIp.values());
        for (var i = 0; i < peers.length; ++i) {
          cleanupPeer(s, peers[i], false);
        }
        s.peersByIp.clear();
        s.peersById.clear();
        s.pendingSignals = [];
      }

      function failSocket(s, reason) {
        if (s.failed) return;
        s.failed = true;
        disposeSocket(s);
        sockets.delete(s.handle);
        env.log('[WasmWebRTCNet] ' + reason);
        env.onPeerEvent(s.handle, EVENT_FATAL, 0, 0, '');
      }

      function bindDataChannel(s, peer, dc, generation) {
        peer.dc = dc;
        dc.binaryType = 'arraybuffer';
        try { dc.bufferedAmountLowThreshold = LOW_WATERMARK; } catch (_) {}

        dc.onopen = function() {
          if (s.closed || s.generation !== generation || peer.closed) return;
          peer.open = true;
          env.onPeerEvent(s.handle, EVENT_PEER_CONNECTED, peer.virtualIp, peer.port, peer.remotePeerId || '');
        };

        dc.onmessage = function(event) {
          if (s.closed || s.generation !== generation || peer.closed) return;
          var data = event.data;
          if (data instanceof ArrayBuffer) {
            if (data.byteLength > 0 && data.byteLength <= MAX_DATAGRAM) {
              env.onPacket(s.handle, peer.virtualIp, peer.port, new Uint8Array(data));
            }
          } else if (data && typeof data.arrayBuffer === 'function') {
            data.arrayBuffer().then(function(buf) {
              if (!s.closed && s.generation === generation && !peer.closed && buf.byteLength > 0 && buf.byteLength <= MAX_DATAGRAM) {
                env.onPacket(s.handle, peer.virtualIp, peer.port, new Uint8Array(buf));
              }
            }).catch(function() {});
          }
        };

        dc.onbufferedamountlow = function() {
          if (s.closed || s.generation !== generation || peer.closed) return;
          if (s.txBackpressure) {
            s.txBackpressure = false;
            queueMicrotask(function() {
              if (!s.closed && s.generation === generation) env.onTxReady(s.handle);
            });
          }
        };

        dc.onclose = function() {
          if (s.closed || s.generation !== generation || peer.closed) return;
          cleanupPeer(s, peer, true);
        };

        dc.onerror = function() {
          if (s.closed || s.generation !== generation || peer.closed) return;
          cleanupPeer(s, peer, true);
        };

        if (dc.readyState === 'open') {
          dc.onopen();
        }
      }

      function attachPeerLifecycle(s, peer, pc, generation) {
        pc.onicecandidate = function(event) {
          if (s.closed || s.generation !== generation || peer.closed || !event.candidate) return;
          sendSignal(s, {
            'type': 'candidate',
            'roomId': s.roomId,
            'fromPeer': s.localPeerId,
            'toPeer': peer.signalingPeerId || peer.remotePeerId,
            'candidate': event.candidate
          });
        };

        var checkState = function() {
          if (s.closed || s.generation !== generation || peer.closed) return;
          var ice = pc.iceConnectionState;
          var conn = pc.connectionState;
          if (ice === 'failed' || ice === 'closed' || conn === 'failed' || conn === 'closed') {
            cleanupPeer(s, peer, true);
          }
        };
        pc.oniceconnectionstatechange = checkState;
        pc.onconnectionstatechange = checkState;
      }

      async function drainPendingCandidates(peer) {
        if (!peer.pc || !peer.remoteDescSet || peer.closed) return;
        while (peer.pendingCandidates.length && !peer.closed) {
          var cand = peer.pendingCandidates.shift();
          try { await peer.pc.addIceCandidate(cand); } catch (_) {}
        }
      }

      async function handleHostOffer(s, msg, generation) {
        var fromPeer = msg['fromPeer'];
        var sdp = msg['sdp'];
        if (typeof fromPeer !== 'string' || !fromPeer || typeof sdp !== 'string' || !sdp) return;

        var existing = s.peersById.get(fromPeer);
        if (existing) cleanupPeer(s, existing, false);

        if (s.peersByIp.size >= s.maxBacklog) {
          env.log('[WasmWebRTCNet] Rejecting incoming client: maxBacklog reached');
          return;
        }

        if (!env.RTCPeerConnection) {
          failSocket(s, 'RTCPeerConnection unavailable');
          return;
        }

        var virtualIp = hashPeerIdToVirtualIp(fromPeer);
        var port = deriveClientPort(virtualIp);
        var pc;
        try {
          pc = new env.RTCPeerConnection(getRtcConfig(s.config));
        } catch (_) {
          return;
        }

        var peer = {
          remotePeerId: fromPeer,
          virtualIp: virtualIp,
          port: port,
          pc: pc,
          dc: null,
          open: false,
          closed: false,
          remoteDescSet: false,
          pendingCandidates: []
        };
        s.peersByIp.set(virtualIp, peer);
        s.peersById.set(fromPeer, peer);

        attachPeerLifecycle(s, peer, pc, generation);
        pc.ondatachannel = function(event) {
          if (s.closed || s.generation !== generation || peer.closed) return;
          if (event.channel && event.channel.label === 'ue-net') {
            bindDataChannel(s, peer, event.channel, generation);
          }
        };

        try {
          await pc.setRemoteDescription({ 'type': 'offer', 'sdp': sdp });
          if (s.closed || s.generation !== generation || peer.closed) return;
          peer.remoteDescSet = true;
          await drainPendingCandidates(peer);
          var answer = await pc.createAnswer();
          if (s.closed || s.generation !== generation || peer.closed) return;
          await pc.setLocalDescription(answer);
          if (s.closed || s.generation !== generation || peer.closed) return;
          sendSignal(s, {
            'type': 'answer',
            'roomId': s.roomId,
            'fromPeer': s.localPeerId,
            'toPeer': fromPeer,
            'sdp': answer.sdp
          });
        } catch (_) {
          cleanupPeer(s, peer, true);
        }
      }

      async function handleClientAnswer(s, msg, generation) {
        var peer = s.primaryPeer;
        var sdp = msg['sdp'];
        if (!peer || peer.closed || !peer.pc || typeof sdp !== 'string' || !sdp) return;
        if (typeof msg['fromPeer'] === 'string' && msg['fromPeer']) {
          peer.signalingPeerId = msg['fromPeer'];
        }
        try {
          await peer.pc.setRemoteDescription({ 'type': 'answer', 'sdp': sdp });
          if (s.closed || s.generation !== generation || peer.closed) return;
          peer.remoteDescSet = true;
          await drainPendingCandidates(peer);
        } catch (_) {
          cleanupPeer(s, peer, true);
        }
      }

      async function handleCandidate(s, msg, generation) {
        var cand = msg['candidate'];
        if (!cand) return;
        var peer = s.isHost ? s.peersById.get(msg['fromPeer']) : s.primaryPeer;
        if (!peer || peer.closed || !peer.pc) return;
        if (!peer.remoteDescSet) {
          if (peer.pendingCandidates.length < 64) peer.pendingCandidates.push(cand);
          return;
        }
        try { await peer.pc.addIceCandidate(cand); } catch (_) {}
      }

      function handleSignalMessage(s, msg, generation) {
        if (s.closed || s.generation !== generation || !msg || typeof msg !== 'object') return;
        if (msg['toPeer'] && msg['toPeer'] !== s.localPeerId && msg['toPeer'] !== s.roomId) return;
        var type = msg['type'];
        if (type === 'offer' && s.isHost) {
          void handleHostOffer(s, msg, generation);
        } else if (type === 'answer' && !s.isHost) {
          void handleClientAnswer(s, msg, generation);
        } else if (type === 'candidate') {
          void handleCandidate(s, msg, generation);
        } else if (type === 'peer-leave' && s.isHost) {
          var leaving = s.peersById.get(msg['fromPeer']);
          if (leaving) cleanupPeer(s, leaving, true);
        } else if (type === 'error') {
          if (!s.isHost && (!s.primaryPeer || !s.primaryPeer.open)) {
            failSocket(s, 'Signaling server rejected connection');
          }
        }
      }

      function connectSignaling(s, onReady) {
        var generation = s.generation;
        var cfg = s.config;
        if (typeof cfg['sendSignal'] === 'function') {
          queueMicrotask(function() {
            if (!s.closed && s.generation === generation) onReady();
          });
          return true;
        }
        var rawUrl = cfg['signalingUrl'];
        if (typeof rawUrl !== 'string' || !rawUrl || !env.WebSocket) {
          failSocket(s, 'Missing Module.wasmWebRTC.signalingUrl or WebSocket');
          return false;
        }
        var wsUrl = rawUrl;
        try {
          var parsed = new URL(rawUrl);
          if (parsed.protocol === 'https:') parsed.protocol = 'wss:';
          else if (parsed.protocol === 'http:') parsed.protocol = 'ws:';
          if (parsed.protocol !== 'wss:' && parsed.protocol !== 'ws:') {
            failSocket(s, 'Invalid signaling URL protocol');
            return false;
          }
          wsUrl = parsed.href;
        } catch (_) {
          failSocket(s, 'Malformed signaling URL');
          return false;
        }

        var ws;
        try {
          ws = new env.WebSocket(wsUrl);
        } catch (_) {
          failSocket(s, 'Failed to open signaling WebSocket');
          return false;
        }
        s.ws = ws;
        ws.onopen = function() {
          if (s.closed || s.generation !== generation) return;
          onReady();
          flushPendingSignals(s);
        };
        ws.onmessage = function(event) {
          if (s.closed || s.generation !== generation) return;
          if (typeof event.data !== 'string') return;
          try {
            var parsedMsg = JSON.parse(event.data);
            handleSignalMessage(s, parsedMsg, generation);
          } catch (_) {}
        };
        ws.onerror = function() {};
        ws.onclose = function() {
          if (s.closed || s.generation !== generation) return;
          s.ws = null;
          // Once a client DataChannel is open, media/data flows P2P without needing signaling.
          if (!s.isHost && s.primaryPeer && s.primaryPeer.open) return;
          failSocket(s, 'Signaling WebSocket closed');
        };
        return true;
      }

      function openClient(handle, targetPeerId, targetVirtualIp, targetPort) {
        if (!env.RTCPeerConnection) {
          env.log('[WasmWebRTCNet] RTCPeerConnection is unavailable');
          return 0;
        }
        var cfg = getConfig();
        if (cfg && typeof cfg === 'object') {
          cfg['receiveSignal'] = receiveSignal;
        }
        var existing = sockets.get(handle);
        if (existing) disposeSocket(existing);

        var roomId = targetPeerId || cfg['roomId'] || 'default';
        var localPeerId = typeof cfg['peerId'] === 'string' && cfg['peerId'] ? cfg['peerId'] : randomPeerId();
        var s = {
          handle: handle,
          isHost: false,
          config: cfg,
          roomId: roomId,
          localPeerId: localPeerId,
          maxBacklog: 1,
          generation: 1,
          closed: false,
          failed: false,
          txBackpressure: false,
          ws: null,
          pendingSignals: [],
          peersByIp: new Map(),
          peersById: new Map(),
          primaryPeer: null
        };
        sockets.set(handle, s);

        var pc;
        try {
          pc = new env.RTCPeerConnection(getRtcConfig(cfg));
        } catch (_) {
          failSocket(s, 'Failed to construct RTCPeerConnection');
          return 0;
        }

        var vIp = (targetVirtualIp >>> 0) || hashPeerIdToVirtualIp(roomId);
        var peer = {
          remotePeerId: roomId,
          signalingPeerId: roomId,
          virtualIp: vIp,
          port: targetPort || 7777,
          pc: pc,
          dc: null,
          open: false,
          closed: false,
          remoteDescSet: false,
          pendingCandidates: []
        };
        s.primaryPeer = peer;
        s.peersByIp.set(vIp, peer);
        s.peersById.set(roomId, peer);

        attachPeerLifecycle(s, peer, pc, s.generation);
        var dc = pc.createDataChannel('ue-net', { 'ordered': false, 'maxRetransmits': 0 });
        bindDataChannel(s, peer, dc, s.generation);

        var gen = s.generation;
        if (!connectSignaling(s, function() {
          sendSignal(s, { 'type': 'join', 'roomId': roomId, 'peerId': localPeerId });
          pc.createOffer().then(function(offer) {
            if (s.closed || s.generation !== gen || peer.closed) return;
            return pc.setLocalDescription(offer).then(function() {
              if (s.closed || s.generation !== gen || peer.closed) return;
              sendSignal(s, {
                'type': 'offer',
                'roomId': roomId,
                'fromPeer': localPeerId,
                'toPeer': roomId,
                'sdp': offer.sdp
              });
            });
          }).catch(function() {
            if (!s.closed && s.generation === gen) failSocket(s, 'Failed to create WebRTC SDP offer');
          });
        })) {
          return 0;
        }
        return 1;
      }

      function openHost(handle, roomId, port, maxBacklog) {
        if (!env.RTCPeerConnection) {
          env.log('[WasmWebRTCNet] RTCPeerConnection is unavailable');
          return 0;
        }
        var cfg = getConfig();
        if (cfg && typeof cfg === 'object') {
          cfg['receiveSignal'] = receiveSignal;
        }
        var existing = sockets.get(handle);
        if (existing) disposeSocket(existing);

        var resolvedRoom = roomId || cfg['roomId'] || ('room-' + (port || 7777));
        var localPeerId = typeof cfg['peerId'] === 'string' && cfg['peerId'] ? cfg['peerId'] : ('host-' + resolvedRoom);
        var s = {
          handle: handle,
          isHost: true,
          config: cfg,
          roomId: resolvedRoom,
          localPeerId: localPeerId,
          maxBacklog: Math.max(1, maxBacklog || 64),
          generation: 1,
          closed: false,
          failed: false,
          txBackpressure: false,
          ws: null,
          pendingSignals: [],
          peersByIp: new Map(),
          peersById: new Map(),
          primaryPeer: null
        };
        sockets.set(handle, s);

        var gen = s.generation;
        if (!connectSignaling(s, function() {
          sendSignal(s, {
            'type': 'host-register',
            'roomId': resolvedRoom,
            'peerId': localPeerId,
            'port': port || 7777
          });
          if (!s.closed && s.generation === gen) {
            env.onPeerEvent(s.handle, EVENT_SOCKET_READY, 0, port || 7777, resolvedRoom);
          }
        })) {
          return 0;
        }
        return 1;
      }

      function send(handle, destVirtualIp, data) {
        var s = sockets.get(handle);
        if (!s || s.closed || s.failed) return -1;
        if (!data || !data.length || data.length > MAX_DATAGRAM) return -3;

        var key = destVirtualIp >>> 0;
        var peer = s.peersByIp.get(key) || (!s.isHost ? s.primaryPeer : null);
        if (!peer || peer.closed) {
          // Unknown/gone client in host mode: drop datagram cleanly (-4) without killing listen socket.
          return s.isHost ? -4 : -1;
        }
        if (!peer.dc || !peer.open || peer.dc.readyState !== 'open') {
          s.txBackpressure = true;
          return -2;
        }
        if (peer.dc.bufferedAmount + data.length > HIGH_WATERMARK) {
          s.txBackpressure = true;
          return -2;
        }
        try {
          // Copy out of SharedArrayBuffer before handing to RTCDataChannel.send.
          peer.dc.send(data.slice());
          return data.length;
        } catch (_) {
          if (s.isHost) {
            cleanupPeer(s, peer, true);
            return -4;
          }
          failSocket(s, 'RTCDataChannel send failed');
          return -1;
        }
      }

      function closePeer(handle, peerVirtualIp) {
        var s = sockets.get(handle);
        if (!s || s.closed) return;
        var peer = s.peersByIp.get(peerVirtualIp >>> 0);
        if (peer) cleanupPeer(s, peer, false);
      }

      function close(handle) {
        var s = sockets.get(handle);
        if (!s) return;
        disposeSocket(s);
        sockets.delete(handle);
      }

      function receiveSignal(msg) {
        sockets.forEach(function(s) {
          handleSignalMessage(s, msg, s.generation);
        });
      }

      return {
        openClient: openClient,
        openHost: openHost,
        send: send,
        closePeer: closePeer,
        close: close,
        receiveSignal: receiveSignal
      };
    },
    get: function() {
      if (!WasmWebRTCNet.instance) {
        WasmWebRTCNet.instance = WasmWebRTCNet.factory({
          config: function() { return Module['wasmWebRTC'] || globalThis['UEWasmWebRTC']; },
          log: function(message) { err(message); },
          WebSocket: typeof WebSocket === 'undefined' ? null : WebSocket,
          RTCPeerConnection: typeof RTCPeerConnection === 'undefined' ? null : RTCPeerConnection,
          crypto: typeof crypto === 'undefined' ? null : crypto,
          onPacket: function(handle, sourceVirtualIp, sourcePort, bytes) {
            if (!WasmWebRTCNet.alive()) return;
            var beginRx = WasmWebRTCNet.exportFn('wasm_webrtc_begin_rx');
            var commitRx = WasmWebRTCNet.exportFn('wasm_webrtc_commit_rx');
            if (!beginRx || !commitRx) return;
            var ptr = Number(beginRx(handle, sourceVirtualIp >>> 0, sourcePort | 0, bytes.length));
            if (ptr < 0) return;
            WasmWebRTCNet.heapU8().set(bytes, ptr);
            commitRx(handle);
          },
          onPeerEvent: function(handle, eventKind, peerVirtualIp, peerPort, peerId) {
            if (!WasmWebRTCNet.alive()) return;
            var onEvent = WasmWebRTCNet.exportFn('wasm_webrtc_on_peer_event');
            if (!onEvent) return;
            var ptr = 0;
            var len = 0;
            if (peerId && peerId.length > 0) {
              var getBuf = WasmWebRTCNet.exportFn('wasm_webrtc_peer_id_buf');
              if (getBuf) {
                var encoded = new TextEncoder().encode(peerId);
                var bufPtr = Number(getBuf(handle, encoded.length));
                if (bufPtr >= 0) {
                  WasmWebRTCNet.heapU8().set(encoded, bufPtr);
                  ptr = bufPtr;
                  len = encoded.length;
                }
              }
            }
            onEvent(handle, eventKind | 0, peerVirtualIp >>> 0, peerPort | 0, ptr, len);
          },
          onTxReady: function(handle) {
            if (!WasmWebRTCNet.alive()) return;
            var onTxReady = WasmWebRTCNet.exportFn('wasm_webrtc_on_tx_ready');
            if (onTxReady) onTxReady(handle);
          }
        });
        // Expose signaling injection hook on Module['wasmWebRTC'] so external/OnlineSubsystemWasm signaling can push messages.
        var hostCfg = Module['wasmWebRTC'];
        if (hostCfg && typeof hostCfg === 'object') {
          hostCfg['receiveSignal'] = function(msg) { WasmWebRTCNet.instance.receiveSignal(msg); };
        }
      }
      return WasmWebRTCNet.instance;
    }
  },
  wasm_webrtc_open_client__sig: 'iidii',
  wasm_webrtc_open_client__deps: ['$WasmWebRTCNet'],
  wasm_webrtc_open_client: function(handle, targetPeerPtr, targetVirtualIp, targetPort) {
    return WasmWebRTCNet.get().openClient(handle, WasmWebRTCNet.readUtf8(targetPeerPtr), targetVirtualIp >>> 0, targetPort);
  },
  wasm_webrtc_open_host__sig: 'iidii',
  wasm_webrtc_open_host__deps: ['$WasmWebRTCNet'],
  wasm_webrtc_open_host: function(handle, roomIdPtr, port, maxBacklog) {
    return WasmWebRTCNet.get().openHost(handle, WasmWebRTCNet.readUtf8(roomIdPtr), port, maxBacklog);
  },
  wasm_webrtc_send_direct__sig: 'iiidi',
  wasm_webrtc_send_direct__deps: ['$WasmWebRTCNet'],
  wasm_webrtc_send_direct: function(handle, destVirtualIp, dataPtr, size) {
    var start = Number(dataPtr);
    return WasmWebRTCNet.get().send(handle, destVirtualIp >>> 0, WasmWebRTCNet.heapU8().subarray(start, start + size));
  },
  wasm_webrtc_close_peer__sig: 'vii',
  wasm_webrtc_close_peer__deps: ['$WasmWebRTCNet'],
  wasm_webrtc_close_peer: function(handle, peerVirtualIp) {
    WasmWebRTCNet.get().closePeer(handle, peerVirtualIp >>> 0);
  },
  wasm_webrtc_close_direct__sig: 'vi',
  wasm_webrtc_close_direct__deps: ['$WasmWebRTCNet'],
  wasm_webrtc_close_direct: function(handle) {
    WasmWebRTCNet.get().close(handle);
  }
});
