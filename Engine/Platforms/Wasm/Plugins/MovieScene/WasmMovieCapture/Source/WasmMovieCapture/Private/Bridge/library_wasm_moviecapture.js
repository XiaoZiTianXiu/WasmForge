// Copyright Epic Games, Inc. All Rights Reserved.
// Zero-readback WebGPU -> OffscreenCanvas -> VideoFrame -> WebCodecs VideoEncoder/AudioEncoder
// + self-contained streaming WebM (EBML/Matroska) and fragmented MP4 (fMP4 ISO BMFF) muxers.

mergeInto(LibraryManager.library, {
	$WasmMovieCapture__deps: ['$WebGPU', '$UTF8ToString'],
	$WasmMovieCapture: {
		'sessions': new Map(),
		'nextSessionId': 1,
		'lastOpenError': '',

		'heap32': function() {
			if (typeof wasmMemory !== 'undefined' && typeof HEAP32 !== 'undefined' && HEAP32.buffer !== wasmMemory.buffer) {
				return new Int32Array(wasmMemory.buffer);
			}
			return HEAP32;
		},

		'heapF32': function() {
			if (typeof wasmMemory !== 'undefined' && typeof HEAPF32 !== 'undefined' && HEAPF32.buffer !== wasmMemory.buffer) {
				return new Float32Array(wasmMemory.buffer);
			}
			return HEAPF32;
		},

		'proxyFinish': function(ctxPtr) {
			try {
				_emscripten_proxy_finish(ctxPtr);
			} catch (errObj) {
				if (typeof BigInt === 'function' && typeof ctxPtr === 'number') {
					_emscripten_proxy_finish(BigInt(ctxPtr));
				} else {
					throw errObj;
				}
			}
		},

		'createContainerFactory': function() {
			var textEncoder = new TextEncoder();

			function concatBytes(parts) {
				var total = 0;
				for (var i = 0; i < parts.length; ++i) total += parts[i].byteLength;
				var out = new Uint8Array(total);
				var offset = 0;
				for (var j = 0; j < parts.length; ++j) {
					var p = parts[j];
					out.set(p instanceof Uint8Array ? p : new Uint8Array(p), offset);
					offset += p.byteLength;
				}
				return out;
			}

			function u16be(v) {
				return new Uint8Array([(v >>> 8) & 0xff, v & 0xff]);
			}

			function u32be(v) {
				return new Uint8Array([(v >>> 24) & 0xff, (v >>> 16) & 0xff, (v >>> 8) & 0xff, v & 0xff]);
			}

			function i16be(v) {
				var n = v | 0;
				return new Uint8Array([(n >> 8) & 0xff, n & 0xff]);
			}

			function u64be(v) {
				var hi = Math.floor(v / 4294967296);
				var lo = v >>> 0;
				return new Uint8Array([
					(hi >>> 24) & 0xff, (hi >>> 16) & 0xff, (hi >>> 8) & 0xff, hi & 0xff,
					(lo >>> 24) & 0xff, (lo >>> 16) & 0xff, (lo >>> 8) & 0xff, lo & 0xff
				]);
			}

			function f64be(v) {
				var buf = new ArrayBuffer(8);
				new DataView(buf).setFloat64(0, v, false);
				return new Uint8Array(buf);
			}

			function fourcc(str) {
				return new Uint8Array([str.charCodeAt(0), str.charCodeAt(1), str.charCodeAt(2), str.charCodeAt(3)]);
			}

			function mp4Box(type) {
				var parts = [u32be(0), fourcc(type)];
				for (var i = 1; i < arguments.length; ++i) {
					if (arguments[i] && arguments[i].byteLength > 0) parts.push(arguments[i]);
				}
				var out = concatBytes(parts);
				var len = out.byteLength;
				out[0] = (len >>> 24) & 0xff;
				out[1] = (len >>> 16) & 0xff;
				out[2] = (len >>> 8) & 0xff;
				out[3] = len & 0xff;
				return out;
			}

			function mp4FullBox(type, version, flags) {
				var vf = new Uint8Array([version & 0xff, (flags >>> 16) & 0xff, (flags >>> 8) & 0xff, flags & 0xff]);
				var args = [type, vf];
				for (var i = 3; i < arguments.length; ++i) args.push(arguments[i]);
				return mp4Box.apply(null, args);
			}

			function ebmlVintSize(size) {
				var width = 1;
				while (width < 8) {
					var maxVal = Math.pow(2, 7 * width) - 2;
					if (size <= maxVal) break;
					++width;
				}
				var out = new Uint8Array(width);
				var rem = size;
				for (var i = width - 1; i >= 0; --i) {
					out[i] = rem % 256;
					rem = Math.floor(rem / 256);
				}
				out[0] |= (1 << (8 - width));
				return out;
			}

			function ebmlUintBytes(val) {
				var bytes = [];
				var v = Math.max(0, Math.floor(val));
				do {
					bytes.unshift(v % 256);
					v = Math.floor(v / 256);
				} while (v > 0);
				return new Uint8Array(bytes);
			}

			function ebmlElem(idArr, payload) {
				var idBytes = idArr instanceof Uint8Array ? idArr : new Uint8Array(idArr);
				var body = payload instanceof Uint8Array ? payload : new Uint8Array(payload);
				return concatBytes([idBytes, ebmlVintSize(body.byteLength), body]);
			}

			function ebmlUint(idArr, val) {
				return ebmlElem(idArr, ebmlUintBytes(val));
			}

			function ebmlStr(idArr, str) {
				return ebmlElem(idArr, textEncoder.encode(str));
			}

			function ebmlFloat(idArr, val) {
				return ebmlElem(idArr, f64be(val));
			}

			function buildOpusHead(channels, sampleRate) {
				var out = new Uint8Array(19);
				out.set(textEncoder.encode('OpusHead'), 0);
				out[8] = 1; // version
				out[9] = channels & 0xff;
				out[10] = 0x38; out[11] = 0x01; // pre-skip 312 LE
				var sr = sampleRate >>> 0;
				out[12] = sr & 0xff; out[13] = (sr >>> 8) & 0xff; out[14] = (sr >>> 16) & 0xff; out[15] = (sr >>> 24) & 0xff;
				out[16] = 0; out[17] = 0; // output gain 0
				out[18] = 0; // channel mapping family 0
				return out;
			}

			function buildAudioSpecificConfig(sampleRate, channels) {
				var rates = [96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000, 11025, 8000, 7350];
				var srIdx = rates.indexOf(sampleRate);
				if (srIdx < 0) srIdx = 3; // 48000
				var objType = 2; // AAC-LC
				var b0 = ((objType << 3) | (srIdx >>> 1)) & 0xff;
				var b1 = (((srIdx & 1) << 7) | ((channels & 0x0f) << 3)) & 0xff;
				return new Uint8Array([b0, b1]);
			}

			function buildEsdsBox(ascBytes) {
				var decSpecific = concatBytes([new Uint8Array([0x05, ascBytes.byteLength]), ascBytes]);
				var decConfig = concatBytes([
					new Uint8Array([0x04, 13 + decSpecific.byteLength, 0x40, 0x15, 0x00, 0x00, 0x00, 0x00, 0x01, 0xf4, 0x00, 0x00, 0x01, 0xf4, 0x00]),
					decSpecific
				]);
				var slConfig = new Uint8Array([0x06, 0x01, 0x02]);
				var esDesc = concatBytes([
					new Uint8Array([0x03, 3 + decConfig.byteLength + slConfig.byteLength, 0x00, 0x02, 0x00]),
					decConfig,
					slConfig
				]);
				return mp4FullBox('esds', 0, 0, esDesc);
			}

			function createWebMMuxer(opts) {
				var width = opts['width'] | 0;
				var height = opts['height'] | 0;
				var fps = Math.max(1, Number(opts['fps']) || 30);
				var codec = String(opts['codec'] || 'vp09.00.10.08');
				var hasAudio = !!opts['hasAudio'];
				var sampleRate = Number(opts['sampleRate']) || 48000;
				var channels = Number(opts['channels']) || 2;
				var onOutput = opts['onOutput'];
				var headerWritten = false;
				var finalized = false;
				var clusterStartMs = 0;
				var clusterBlocks = [];
				var videoDesc = null;
				var audioDesc = null;

				function mapVideoCodecId(c) {
					if (c.indexOf('vp8') === 0) return 'V_VP8';
					if (c.indexOf('av01') === 0) return 'V_AV1';
					if (c.indexOf('avc1') === 0 || c.indexOf('avc3') === 0) return 'V_MPEG4/ISO/AVC';
					return 'V_VP9';
				}

				function writeHeader() {
					if (headerWritten) return;
					headerWritten = true;
					var ebmlHeader = ebmlElem([0x1a, 0x45, 0xdf, 0xa3], concatBytes([
						ebmlUint([0x42, 0x86], 1),
						ebmlUint([0x42, 0xf7], 1),
						ebmlUint([0x42, 0xf2], 4),
						ebmlUint([0x42, 0xf3], 8),
						ebmlStr([0x42, 0x82], 'webm'),
						ebmlUint([0x42, 0x87], 4),
						ebmlUint([0x42, 0x85], 2)
					]));
					var segHeader = new Uint8Array([0x18, 0x53, 0x80, 0x67, 0x01, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff]);
					var info = ebmlElem([0x15, 0x49, 0xa9, 0x66], concatBytes([
						ebmlUint([0x2a, 0xd7, 0xb1], 1000000),
						ebmlStr([0x4d, 0x80], 'WasmForgeMovieCapture'),
						ebmlStr([0x57, 0x41], 'WasmForgeMovieCapture')
					]));
					var videoParts = [
						ebmlUint([0xd7], 1),
						ebmlUint([0x73, 0xc5], 1),
						ebmlUint([0x83], 1),
						ebmlUint([0x9c], 0),
						ebmlStr([0x86], mapVideoCodecId(codec)),
						ebmlUint([0x23, 0xe3, 0x83], Math.round(1000000000 / fps)),
						ebmlElem([0xe0], concatBytes([
							ebmlUint([0xb0], width),
							ebmlUint([0xba], height)
						]))
					];
					if (videoDesc && videoDesc.byteLength > 0) {
						videoParts.push(ebmlElem([0x63, 0xa2], videoDesc));
					}
					var trackEntries = [ebmlElem([0xae], concatBytes(videoParts))];
					if (hasAudio) {
						var opusHead = (audioDesc && audioDesc.byteLength > 0) ? audioDesc : buildOpusHead(channels, sampleRate);
						trackEntries.push(ebmlElem([0xae], concatBytes([
							ebmlUint([0xd7], 2),
							ebmlUint([0x73, 0xc5], 2),
							ebmlUint([0x83], 2),
							ebmlStr([0x86], 'A_OPUS'),
							ebmlElem([0x63, 0xa2], opusHead),
							ebmlUint([0x56, 0xaa], 6500000),
							ebmlUint([0x56, 0xbb], 80000000),
							ebmlElem([0xe1], concatBytes([
								ebmlFloat([0xb5], sampleRate),
								ebmlUint([0x9f], channels)
							]))
						])));
					}
					var tracks = ebmlElem([0x16, 0x54, 0xae, 0x6b], concatBytes(trackEntries));
					onOutput(concatBytes([ebmlHeader, segHeader, info, tracks]));
				}

				function flushCluster() {
					if (clusterBlocks.length === 0) return;
					if (!headerWritten) writeHeader();
					var parts = [ebmlUint([0xe7], clusterStartMs)];
					for (var i = 0; i < clusterBlocks.length; ++i) {
						parts.push(clusterBlocks[i]);
					}
					clusterBlocks.length = 0;
					onOutput(ebmlElem([0x1f, 0x43, 0xb6, 0x75], concatBytes(parts)));
				}

				function copyChunkBytes(chunk) {
					if (chunk['data'] instanceof Uint8Array) return chunk['data'];
					var buf = new Uint8Array(chunk['byteLength']);
					chunk['copyTo'](buf);
					return buf;
				}

				function addBlock(trackNum, timestampUs, isKey, payload) {
					var timeMs = Math.max(0, Math.round(timestampUs / 1000));
					if (clusterBlocks.length === 0) {
						clusterStartMs = timeMs;
					} else {
						var rel = timeMs - clusterStartMs;
						if ((trackNum === 1 && isKey) || rel > 30000 || rel < 0) {
							flushCluster();
							clusterStartMs = timeMs;
						}
					}
					var relMs = Math.max(-32768, Math.min(32767, timeMs - clusterStartMs));
					var header = concatBytes([
						new Uint8Array([0x80 | trackNum]),
						i16be(relMs),
						new Uint8Array([isKey ? 0x80 : 0x00])
					]);
					clusterBlocks.push(ebmlElem([0xa3], concatBytes([header, payload])));
				}

				return {
					'addVideoChunk': function(chunk, meta) {
						if (finalized) return;
						var dec = meta && meta['decoderConfig'];
						if (dec && dec['description'] && !videoDesc) {
							videoDesc = new Uint8Array(dec['description']);
						}
						if (!headerWritten) writeHeader();
						var bytes = copyChunkBytes(chunk);
						addBlock(1, chunk['timestamp'], chunk['type'] === 'key', bytes);
					},
					'addAudioChunk': function(chunk, meta) {
						if (finalized || !hasAudio) return;
						var dec = meta && meta['decoderConfig'];
						if (dec && dec['description'] && !audioDesc) {
							audioDesc = new Uint8Array(dec['description']);
						}
						if (!headerWritten) writeHeader();
						var bytes = copyChunkBytes(chunk);
						addBlock(2, chunk['timestamp'], true, bytes);
					},
					'finalize': function() {
						if (finalized) return;
						finalized = true;
						if (!headerWritten) writeHeader();
						flushCluster();
					}
				};
			}

			function createFMP4Muxer(opts) {
				var width = opts['width'] | 0;
				var height = opts['height'] | 0;
				var fps = Math.max(1, Number(opts['fps']) || 30);
				var codec = String(opts['codec'] || 'avc1.640028');
				var hasAudio = !!opts['hasAudio'];
				var sampleRate = Number(opts['sampleRate']) || 48000;
				var channels = Number(opts['channels']) || 2;
				var onOutput = opts['onOutput'];

				var moovWritten = false;
				var finalized = false;
				var sequenceNumber = 1;
				var videoDesc = null;
				var audioDesc = null;
				var pendingVideo = [];
				var pendingAudio = [];
				var defaultVideoDurationUs = Math.max(1, Math.round(1000000 / fps));
				var defaultAudioDurationTicks = Math.max(1, Math.round(sampleRate * 0.02));

				function copyChunkBytes(chunk) {
					if (chunk['data'] instanceof Uint8Array) return chunk['data'];
					var buf = new Uint8Array(chunk['byteLength']);
					chunk['copyTo'](buf);
					return buf;
				}

				function buildFallbackAvcC() {
					return new Uint8Array([0x01, 0x64, 0x00, 0x28, 0xff, 0xe0, 0x00]);
				}

				function buildVideoSampleEntry() {
					var entryName = codec.indexOf('vp09') === 0 ? 'vp09' : codec.indexOf('av01') === 0 ? 'av01' : codec.indexOf('hvc1') === 0 ? 'hvc1' : 'avc1';
					var codecBoxName = entryName === 'vp09' ? 'vpcC' : entryName === 'av01' ? 'av1C' : entryName === 'hvc1' ? 'hvcC' : 'avcC';
					var descBytes = (videoDesc && videoDesc.byteLength > 0) ? videoDesc : (entryName === 'avc1' ? buildFallbackAvcC() : new Uint8Array([1, 0, 0, 0]));
					var configBox = codecBoxName === 'vpcC' ? mp4FullBox(codecBoxName, 1, 0, descBytes) : mp4Box(codecBoxName, descBytes);

					var compressor = new Uint8Array(32);
					var head = new Uint8Array(78);
					head[7] = 1; // data_reference_index = 1
					var dv = new DataView(head.buffer);
					dv.setUint16(24, width, false);
					dv.setUint16(26, height, false);
					dv.setUint32(28, 0x00480000, false); // 72 dpi
					dv.setUint32(32, 0x00480000, false);
					dv.setUint16(40, 1, false); // frame_count
					head.set(compressor, 42);
					dv.setUint16(74, 24, false); // depth
					dv.setInt16(76, -1, false);
					return mp4Box(entryName, head, configBox);
				}

				function buildAudioSampleEntry() {
					var head = new Uint8Array(28);
					var dv = new DataView(head.buffer);
					dv.setUint16(6, 1, false); // data_reference_index
					dv.setUint16(16, channels, false);
					dv.setUint16(18, 16, false); // sampleSize
					dv.setUint32(24, (sampleRate >>> 0) * 65536, false);
					var asc = (audioDesc && audioDesc.byteLength > 0) ? audioDesc : buildAudioSpecificConfig(sampleRate, channels);
					return mp4Box('mp4a', head, buildEsdsBox(asc));
				}

				function buildIdentityMatrix() {
					var m = new Uint8Array(36);
					var dv = new DataView(m.buffer);
					dv.setUint32(0, 0x00010000, false);
					dv.setUint32(16, 0x00010000, false);
					dv.setUint32(32, 0x40000000, false);
					return m;
				}

				function buildMvhd() {
					var body = concatBytes([
						u32be(0), u32be(0), // creation, mod
						u32be(1000), // timescale
						u32be(0), // duration
						u32be(0x00010000), // rate
						u16be(0x0100), // volume
						new Uint8Array(10),
						buildIdentityMatrix(),
						new Uint8Array(24),
						u32be(hasAudio ? 3 : 2)
					]);
					return mp4FullBox('mvhd', 0, 0, body);
				}

				function buildTrak(trackId, isVideo) {
					var tkhdBody = concatBytes([
						u32be(0), u32be(0),
						u32be(trackId),
						u32be(0),
						u32be(0),
						new Uint8Array(8),
						u16be(0), u16be(0),
						u16be(isVideo ? 0 : 0x0100), u16be(0),
						buildIdentityMatrix(),
						u32be(isVideo ? ((width & 0xffff) << 16) : 0),
						u32be(isVideo ? ((height & 0xffff) << 16) : 0)
					]);
					var tkhd = mp4FullBox('tkhd', 0, 3, tkhdBody);
					var mdhd = mp4FullBox('mdhd', 0, 0, concatBytes([
						u32be(0), u32be(0),
						u32be(isVideo ? 1000000 : sampleRate),
						u32be(0),
						u16be(0x55c4), u16be(0)
					]));
					var hdlr = mp4FullBox('hdlr', 0, 0, concatBytes([
						u32be(0),
						fourcc(isVideo ? 'vide' : 'soun'),
						new Uint8Array(12),
						textEncoder.encode(isVideo ? 'VideoHandler\0' : 'SoundHandler\0')
					]));
					var mediaHeader = isVideo
						? mp4FullBox('vmhd', 0, 1, new Uint8Array(8))
						: mp4FullBox('smhd', 0, 0, new Uint8Array(4));
					var dref = mp4FullBox('dref', 0, 0, u32be(1), mp4FullBox('url ', 0, 1));
					var dinf = mp4Box('dinf', dref);
					var stsd = mp4FullBox('stsd', 0, 0, u32be(1), isVideo ? buildVideoSampleEntry() : buildAudioSampleEntry());
					var emptyTable = mp4FullBox('stts', 0, 0, u32be(0));
					var stsc = mp4FullBox('stsc', 0, 0, u32be(0));
					var stsz = mp4FullBox('stsz', 0, 0, u32be(0), u32be(0));
					var stco = mp4FullBox('stco', 0, 0, u32be(0));
					var stbl = mp4Box('stbl', stsd, emptyTable, stsc, stsz, stco);
					var minf = mp4Box('minf', mediaHeader, dinf, stbl);
					var mdia = mp4Box('mdia', mdhd, hdlr, minf);
					return mp4Box('trak', tkhd, mdia);
				}

				function buildTrex(trackId, defaultFlags) {
					return mp4FullBox('trex', 0, 0, concatBytes([
						u32be(trackId),
						u32be(1),
						u32be(0),
						u32be(0),
						u32be(defaultFlags)
					]));
				}

				function writeInitSegment() {
					if (moovWritten) return;
					moovWritten = true;
					var ftyp = mp4Box('ftyp', fourcc('isom'), u32be(0x200), fourcc('isom'), fourcc('iso2'), fourcc('avc1'), fourcc('mp41'), fourcc('iso6'));
					var mvexParts = [buildTrex(1, 0x01010000)];
					if (hasAudio) mvexParts.push(buildTrex(2, 0x02000000));
					var mvex = mp4Box.apply(null, ['mvex'].concat(mvexParts));
					var moovParts = ['moov', buildMvhd(), buildTrak(1, true)];
					if (hasAudio) moovParts.push(buildTrak(2, false));
					moovParts.push(mvex);
					var moov = mp4Box.apply(null, moovParts);
					onOutput(concatBytes([ftyp, moov]));
				}

				function flushFragment(trackId, samples, defaultDur) {
					if (!samples.length) return;
					if (!moovWritten) writeInitSegment();
					var baseDecodeTime = samples[0]['decodeTime'];
					var mfhd = mp4FullBox('mfhd', 0, 0, u32be(sequenceNumber++));
					var tfhd = mp4FullBox('tfhd', 0, 0x020000, u32be(trackId)); // default-base-is-moof
					var tfdt = mp4FullBox('tfdt', 1, 0, u64be(baseDecodeTime));

					var trunEntries = [];
					var payloads = [];
					for (var i = 0; i < samples.length; ++i) {
						var s = samples[i];
						var dur = s['duration'] > 0 ? s['duration'] : defaultDur;
						var sz = s['bytes'].byteLength;
						var sFlags = s['isKey'] ? 0x02000000 : 0x01010000;
						trunEntries.push(u32be(dur), u32be(sz), u32be(sFlags));
						payloads.push(s['bytes']);
					}
					var trun = mp4FullBox('trun', 0, 0x000f01, u32be(samples.length), u32be(0), concatBytes(trunEntries));
					var traf = mp4Box('traf', tfhd, tfdt, trun);
					var moof = mp4Box('moof', mfhd, traf);

					// Patch trun data_offset = moof.byteLength + 8 (mdat header size)
					var dataOffset = moof.byteLength + 8;
					for (var pos = 8; pos + 20 <= moof.byteLength; ++pos) {
						if (moof[pos] === 0x74 && moof[pos + 1] === 0x72 && moof[pos + 2] === 0x75 && moof[pos + 3] === 0x6e) {
							var offPos = pos + 12; // after size(4)+type(4)+ver/flags(4)+sample_count(4)
							moof[offPos] = (dataOffset >>> 24) & 0xff;
							moof[offPos + 1] = (dataOffset >>> 16) & 0xff;
							moof[offPos + 2] = (dataOffset >>> 8) & 0xff;
							moof[offPos + 3] = dataOffset & 0xff;
							break;
						}
					}
					var mdat = mp4Box.apply(null, ['mdat'].concat(payloads));
					onOutput(concatBytes([moof, mdat]));
					samples.length = 0;
				}

				return {
					'addVideoChunk': function(chunk, meta) {
						if (finalized) return;
						var dec = meta && meta['decoderConfig'];
						if (dec && dec['description'] && !videoDesc) {
							videoDesc = new Uint8Array(dec['description']);
						}
						var isKey = chunk['type'] === 'key';
						if (pendingVideo.length > 0 && (isKey || pendingVideo.length >= 60)) {
							flushFragment(1, pendingVideo, defaultVideoDurationUs);
						}
						var bytes = copyChunkBytes(chunk);
						var dur = (typeof chunk['duration'] === 'number' && chunk['duration'] > 0) ? Math.round(chunk['duration']) : defaultVideoDurationUs;
						pendingVideo.push({
							'decodeTime': Math.max(0, Math.round(chunk['timestamp'])),
							'duration': dur,
							'isKey': isKey,
							'bytes': bytes
						});
					},
					'addAudioChunk': function(chunk, meta) {
						if (finalized || !hasAudio) return;
						var dec = meta && meta['decoderConfig'];
						if (dec && dec['description'] && !audioDesc) {
							audioDesc = new Uint8Array(dec['description']);
						}
						var bytes = copyChunkBytes(chunk);
						var decodeTime = Math.max(0, Math.round((chunk['timestamp'] * sampleRate) / 1000000));
						var dur = (typeof chunk['duration'] === 'number' && chunk['duration'] > 0)
							? Math.max(1, Math.round((chunk['duration'] * sampleRate) / 1000000))
							: defaultAudioDurationTicks;
						pendingAudio.push({
							'decodeTime': decodeTime,
							'duration': dur,
							'isKey': true,
							'bytes': bytes
						});
						if (moovWritten && pendingAudio.length >= 24) {
							flushFragment(2, pendingAudio, defaultAudioDurationTicks);
						}
					},
					'finalize': function() {
						if (finalized) return;
						finalized = true;
						if (!moovWritten) writeInitSegment();
						flushFragment(1, pendingVideo, defaultVideoDurationUs);
						if (hasAudio) flushFragment(2, pendingAudio, defaultAudioDurationTicks);
					}
				};
			}

			return {
				'createWebMMuxer': createWebMMuxer,
				'createFMP4Muxer': createFMP4Muxer
			};
		},

		'getContainerFactory': function() {
			if (!WasmMovieCapture['containerFactory']) {
				WasmMovieCapture['containerFactory'] = WasmMovieCapture['createContainerFactory']();
			}
			return WasmMovieCapture['containerFactory'];
		},

		'queueWrite': function(session, bytes) {
			var chunk = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes);
			session['writeChain'] = session['writeChain'].then(function() {
				if (session['aborted']) return;
				if (session['writer']) return session['writer']['write'](chunk);
				session['blobChunks'].push(chunk);
			}).catch(function(errObj) {
				if (!session['error']) {
					session['error'] = (errObj && errObj.message) ? errObj.message : 'File write failed';
				}
			});
		},

		'openSession': async function(ctxPtr, configJsonPtr, resultPtr) {
			var proxyFinished = false;
			function finishProxy(sessionIdOut, errMessage) {
				if (proxyFinished) return;
				proxyFinished = true;
				try { WasmMovieCapture['heap32']()[Number(resultPtr) / 4] = sessionIdOut; } catch (_) {}
				WasmMovieCapture['lastOpenError'] = errMessage ? String(errMessage) : '';
				WasmMovieCapture['proxyFinish'](ctxPtr);
			}

			var writer = null;
			try {
				var VideoEncCtor = globalThis['VideoEncoder'];
				var VideoFrameCtor = globalThis['VideoFrame'];
				var AudioEncCtor = globalThis['AudioEncoder'];
				var AudioDataCtor = globalThis['AudioData'];
				if (typeof VideoEncCtor === 'undefined' || typeof VideoFrameCtor === 'undefined' || typeof OffscreenCanvas === 'undefined') {
					finishProxy(0, 'WebCodecs VideoEncoder / OffscreenCanvas unsupported in this browser');
					return;
				}

				var cfg = JSON.parse(UTF8ToString(Number(configJsonPtr)));
				var width = Math.max(2, (Number(cfg['width']) || 1920) & ~1);
				var height = Math.max(2, (Number(cfg['height']) || 1080) & ~1);
				var fps = Math.max(1, Math.min(120, Number(cfg['fps']) || 30));
				var bitrateBps = Math.max(100000, Math.round((Number(cfg['bitrateMbps']) || 12) * 1000000));
				var container = String(cfg['container'] || 'mp4').toLowerCase() === 'webm' ? 'webm' : 'mp4';
				var ext = container === 'webm' ? '.webm' : '.mp4';
				var mimeType = container === 'webm' ? 'video/webm' : 'video/mp4';
				var codec = String(cfg['codec'] || (container === 'webm' ? 'vp09.00.10.08' : 'avc1.640028'));
				if (container === 'webm' && codec.indexOf('avc1') === 0) codec = 'vp09.00.10.08';
				var keyframeInterval = Math.max(1, Number(cfg['keyframeInterval']) || (fps * 2));
				var wantAudio = !!cfg['captureAudio'] && typeof AudioEncCtor !== 'undefined' && typeof AudioDataCtor !== 'undefined';
				var sampleRate = Math.max(8000, Number(cfg['sampleRate']) || 48000);
				var channels = Math.max(1, Math.min(2, Number(cfg['channels']) || 2));
				var baseName = String(cfg['suggestedName'] || 'Capture').replace(/[^a-zA-Z0-9._-]/g, '_') || 'Capture';
				if (baseName.toLowerCase().slice(-ext.length) !== ext) baseName += ext;

				var encoderCfg = {
					'codec': codec,
					'width': width,
					'height': height,
					'bitrate': bitrateBps,
					'framerate': fps,
					'latencyMode': 'quality'
				};
				if (codec.indexOf('avc1') === 0 || codec.indexOf('avc3') === 0) {
					encoderCfg['avc'] = { 'format': 'avc' };
				}
				var videoSupport = await VideoEncCtor['isConfigSupported'](encoderCfg);
				if (!videoSupport || !videoSupport['supported']) {
					finishProxy(0, 'VideoEncoder codec unsupported: ' + codec);
					return;
				}

				var audioSupported = false;
				var audioCodec = container === 'webm' ? 'opus' : 'mp4a.40.2';
				if (wantAudio) {
					try {
						var audioCheck = await AudioEncCtor['isConfigSupported']({
							'codec': audioCodec,
							'sampleRate': sampleRate,
							'numberOfChannels': channels,
							'bitrate': 128000
						});
						audioSupported = !!(audioCheck && audioCheck['supported']);
					} catch (_) {
						audioSupported = false;
					}
				}

				var fileName = baseName;
				if (cfg['useSaveFilePicker'] && typeof window !== 'undefined' && typeof window['showSaveFilePicker'] === 'function') {
					var hasActivation = !navigator['userActivation'] || navigator['userActivation']['isActive'];
					if (hasActivation) {
						try {
							var acceptObj = {};
							acceptObj[mimeType] = [ext];
							var pickerOpts = {
								'suggestedName': baseName,
								'types': [{ 'description': container.toUpperCase() + ' Video', 'accept': acceptObj }]
							};
							var handle = await window['showSaveFilePicker'](pickerOpts);
							fileName = handle['name'] || baseName;
							writer = await handle['createWritable']();
						} catch (pickerErr) {
							if (pickerErr && pickerErr['name'] === 'AbortError') {
								finishProxy(0, 'Save file picker cancelled');
								return;
							}
							// SecurityError / NotAllowedError falls back gracefully to Blob + <a download>.
						}
					}
				}

				var canvas = new OffscreenCanvas(width, height);
				var ctx = canvas.getContext('webgpu');
				if (!ctx) {
					if (writer) { try { await writer['abort'](); } catch (_) {} }
					finishProxy(0, 'Failed to acquire WebGPU OffscreenCanvas context');
					return;
				}

				var sessionId = WasmMovieCapture['nextSessionId']++;
				var session = {
					'id': sessionId,
					'width': width,
					'height': height,
					'fps': fps,
					'codec': codec,
					'container': container,
					'fileName': fileName,
					'mimeType': mimeType,
					'keyframeInterval': keyframeInterval,
					'maxQueueDepth': 4,
					'canvas': canvas,
					'ctx': ctx,
					'configuredDevice': null,
					'configuredFormat': '',
					'blitPipeline': null,
					'blitBindGroupLayout': null,
					'blitSampler': null,
					'blitFormat': '',
					'blitDevice': null,
					'videoEncoder': null,
					'audioEncoder': null,
					'muxer': null,
					'writer': writer,
					'blobChunks': [],
					'writeChain': Promise.resolve(),
					'frameCount': 0,
					'completed': false,
					'aborted': false,
					'error': '',
					'dequeueWaiters': []
				};

				var factory = WasmMovieCapture['getContainerFactory']();
				var muxerOpts = {
					'width': width,
					'height': height,
					'fps': fps,
					'codec': codec,
					'hasAudio': audioSupported,
					'sampleRate': sampleRate,
					'channels': channels,
					'onOutput': function(bytes) {
						WasmMovieCapture['queueWrite'](session, bytes);
					}
				};
				session['muxer'] = container === 'webm' ? factory['createWebMMuxer'](muxerOpts) : factory['createFMP4Muxer'](muxerOpts);

				session['videoEncoder'] = new VideoEncCtor({
					'output': function(chunk, meta) {
						try { session['muxer']['addVideoChunk'](chunk, meta); } catch (e) { session['error'] = String(e && e.message || e); }
					},
					'error': function(e) {
						session['error'] = String(e && e.message || 'VideoEncoder error');
						var waiters = session['dequeueWaiters'].splice(0);
						for (var i = 0; i < waiters.length; ++i) waiters[i]();
					}
				});
				session['videoEncoder']['ondequeue'] = function() {
					var waiters = session['dequeueWaiters'].splice(0);
					for (var i = 0; i < waiters.length; ++i) waiters[i]();
				};
				session['videoEncoder']['configure'](encoderCfg);

				if (audioSupported) {
					session['audioEncoder'] = new AudioEncCtor({
						'output': function(chunk, meta) {
							try { session['muxer']['addAudioChunk'](chunk, meta); } catch (e) { session['error'] = String(e && e.message || e); }
						},
						'error': function(e) {
							session['error'] = String(e && e.message || 'AudioEncoder error');
						}
					});
					session['audioEncoder']['configure']({
						'codec': audioCodec,
						'sampleRate': sampleRate,
						'numberOfChannels': channels,
						'bitrate': 128000
					});
				}

				WasmMovieCapture['sessions'].set(sessionId, session);
				finishProxy(sessionId, '');
			} catch (errObj) {
				if (writer) { try { await writer['abort'](); } catch (_) {} }
				finishProxy(0, (errObj && errObj['message']) ? errObj['message'] : 'Failed to initialize movie capture');
			}
		},

		'ensureBlitPipeline': function(session, device, targetFormat) {
			if (session['blitPipeline'] && session['blitFormat'] === targetFormat && session['blitDevice'] === device) return;
			var wgsl = [
				'struct VSOut { @builtin(position) pos: vec4<f32>, @location(0) uv: vec2<f32> };',
				'@vertex fn vs(@builtin(vertex_index) vid: u32) -> VSOut {',
				'  var pts = array<vec2<f32>, 3>(vec2<f32>(-1.0, -1.0), vec2<f32>(3.0, -1.0), vec2<f32>(-1.0, 3.0));',
				'  var o: VSOut;',
				'  o.pos = vec4<f32>(pts[vid], 0.0, 1.0);',
				'  o.uv = vec2<f32>((pts[vid].x + 1.0) * 0.5, 1.0 - (pts[vid].y + 1.0) * 0.5);',
				'  return o;',
				'}',
				'@group(0) @binding(0) var srcTex: texture_2d<f32>;',
				'@group(0) @binding(1) var srcSampler: sampler;',
				'@fragment fn fs(in: VSOut) -> @location(0) vec4<f32> {',
				'  return textureSample(srcTex, srcSampler, in.uv);',
				'}'
			].join('\n');
			var fragStage = typeof GPUShaderStage !== 'undefined' ? GPUShaderStage.FRAGMENT : 0x2;
			var mod = device.createShaderModule({ 'label': 'WasmMovieCaptureBlit', 'code': wgsl });
			var bgl = device.createBindGroupLayout({
				'entries': [
					{ 'binding': 0, 'visibility': fragStage, 'texture': { 'sampleType': 'float' } },
					{ 'binding': 1, 'visibility': fragStage, 'sampler': { 'type': 'filtering' } }
				]
			});
			var plLayout = device.createPipelineLayout({ 'bindGroupLayouts': [bgl] });
			session['blitPipeline'] = device.createRenderPipeline({
				'label': 'WasmMovieCaptureBlitPipeline',
				'layout': plLayout,
				'vertex': { 'module': mod, 'entryPoint': 'vs' },
				'fragment': { 'module': mod, 'entryPoint': 'fs', 'targets': [{ 'format': targetFormat }] },
				'primitive': { 'topology': 'triangle-list' }
			});
			session['blitBindGroupLayout'] = bgl;
			session['blitSampler'] = device.createSampler({ 'minFilter': 'linear', 'magFilter': 'linear' });
			session['blitFormat'] = targetFormat;
			session['blitDevice'] = device;
		},

		'submitFrame': function(sessionId, devicePtr, queuePtr, texturePtr, frameIndex) {
			var session = WasmMovieCapture['sessions'].get(sessionId);
			if (!session || session['error'] || session['aborted']) return 0;
			var encoder = session['videoEncoder'];
			if (!encoder || encoder['state'] !== 'configured') return 0;
			try {
				var device = WebGPU.getJsObject(Number(devicePtr));
				var queue = WebGPU.getJsObject(Number(queuePtr));
				var srcTex = WebGPU.getJsObject(Number(texturePtr));
				if (!device || !queue || !srcTex) return 0;

				var directCopy = (srcTex['width'] === session['width'] && srcTex['height'] === session['height'] &&
					(srcTex['format'] === 'bgra8unorm' || srcTex['format'] === 'rgba8unorm'));
				var targetFormat = directCopy ? srcTex['format'] : 'rgba8unorm';
				if (session['configuredDevice'] !== device || session['configuredFormat'] !== targetFormat) {
					var canvasUsage = typeof GPUTextureUsage !== 'undefined'
						? (GPUTextureUsage.RENDER_ATTACHMENT | GPUTextureUsage.COPY_DST)
						: (0x10 | 0x08);
					session['ctx'].configure({
						'device': device,
						'format': targetFormat,
						'usage': canvasUsage,
						'alphaMode': 'opaque'
					});
					session['configuredDevice'] = device;
					session['configuredFormat'] = targetFormat;
				}

				var dstTex = session['ctx'].getCurrentTexture();
				var cmd = device.createCommandEncoder({ 'label': 'WasmMovieCaptureFrame' });
				if (directCopy) {
					cmd.copyTextureToTexture({ 'texture': srcTex }, { 'texture': dstTex }, [session['width'], session['height'], 1]);
				} else {
					WasmMovieCapture['ensureBlitPipeline'](session, device, targetFormat);
					var bg = device.createBindGroup({
						'layout': session['blitBindGroupLayout'],
						'entries': [
							{ 'binding': 0, 'resource': srcTex.createView() },
							{ 'binding': 1, 'resource': session['blitSampler'] }
						]
					});
					var pass = cmd.beginRenderPass({
						'colorAttachments': [{
							'view': dstTex.createView(),
							'clearValue': { 'r': 0, 'g': 0, 'b': 0, 'a': 1 },
							'loadOp': 'clear',
							'storeOp': 'store'
						}]
					});
					pass.setPipeline(session['blitPipeline']);
					pass.setBindGroup(0, bg);
					pass.draw(3);
					pass.end();
				}
				queue.submit([cmd.finish()]);

				var timestampUs = Math.round(frameIndex * (1000000 / session['fps']));
				var durationUs = Math.round(1000000 / session['fps']);
				var VideoFrameCtor = globalThis['VideoFrame'];
				var vf = new VideoFrameCtor(session['canvas'], { 'timestamp': timestampUs, 'duration': durationUs });
				var isKey = (frameIndex % session['keyframeInterval']) === 0;
				encoder['encode'](vf, { 'keyFrame': isKey });
				vf.close();
				session['frameCount']++;
				return 1;
			} catch (errObj) {
				session['error'] = String(errObj && errObj.message || errObj);
				if (typeof err === 'function') {
					err('[WasmMovieCapture] Frame submit failed: ' + (errObj && errObj.message || errObj));
				} else if (typeof console !== 'undefined' && console.error) {
					console.error('[WasmMovieCapture] Frame submit failed:', errObj);
				}
				return 0;
			}
		},

		'submitAudio': function(sessionId, floatPtr, numFrames, channels, sampleRate, timestampUs) {
			var session = WasmMovieCapture['sessions'].get(sessionId);
			if (!session || session['error'] || session['aborted']) return 0;
			var audioEnc = session['audioEncoder'];
			var AudioDataCtor = globalThis['AudioData'];
			if (!audioEnc || audioEnc['state'] !== 'configured' || numFrames <= 0 || typeof AudioDataCtor === 'undefined') return 0;
			try {
				var totalSamples = numFrames * channels;
				var startIdx = Number(floatPtr) / 4;
				var copy = WasmMovieCapture['heapF32']().slice(startIdx, startIdx + totalSamples);
				var audioData = new AudioDataCtor({
					'format': 'f32',
					'sampleRate': sampleRate,
					'numberOfFrames': numFrames,
					'numberOfChannels': channels,
					'timestamp': timestampUs,
					'data': copy
				});
				audioEnc['encode'](audioData);
				audioData.close();
				return 1;
			} catch (_) {
				return 0;
			}
		},

		'waitBackpressure': function(ctxPtr, sessionId) {
			var session = WasmMovieCapture['sessions'].get(sessionId);
			var encoder = session && session['videoEncoder'];
			if (!session || session['aborted'] || session['error'] || !encoder ||
				encoder['state'] !== 'configured' || encoder['encodeQueueSize'] <= session['maxQueueDepth']) {
				WasmMovieCapture['proxyFinish'](ctxPtr);
				return;
			}
			var finished = false;
			var timer = 0;
			var done = function() {
				if (finished) return;
				finished = true;
				if (timer) clearTimeout(timer);
				WasmMovieCapture['proxyFinish'](ctxPtr);
			};
			session['dequeueWaiters'].push(done);
			timer = setTimeout(done, 100);
		},

		'finishSession': function(sessionId) {
			var session = WasmMovieCapture['sessions'].get(sessionId);
			if (!session) return 0;
			(async function() {
				try {
					if (session['videoEncoder'] && session['videoEncoder']['state'] === 'configured') {
						await session['videoEncoder']['flush']();
						session['videoEncoder']['close']();
					}
					if (session['audioEncoder'] && session['audioEncoder']['state'] === 'configured') {
						await session['audioEncoder']['flush']();
						session['audioEncoder']['close']();
					}
					if (session['muxer']) {
						session['muxer']['finalize']();
					}
					await session['writeChain'];
					if (session['aborted']) return;
					if (session['writer']) {
						await session['writer']['close']();
						session['writer'] = null;
					} else if ((session['blobChunks'].length > 0 || session['frameCount'] > 0) && typeof Blob !== 'undefined' && typeof document !== 'undefined') {
						var blob = new Blob(session['blobChunks'], { 'type': session['mimeType'] });
						session['blobChunks'] = [];
						var url = URL.createObjectURL(blob);
						var a = document.createElement('a');
						a.href = url;
						a.download = session['fileName'];
						a.style.display = 'none';
						if (document.body) {
							document.body.appendChild(a);
							a.click();
							a.remove();
						}
						setTimeout(function() { try { URL.revokeObjectURL(url); } catch (_) {} }, 60000);
					} else if (session['frameCount'] === 0 && !session['error']) {
						session['error'] = 'No frames captured';
					}
				} catch (errObj) {
					if (!session['error']) {
						session['error'] = String(errObj && errObj.message || 'Finalize failed');
					}
				}
				session['completed'] = true;
			})();
			return 1;
		}
	},

	wasm_moviecapture_is_supported__proxy: 'sync',
	wasm_moviecapture_is_supported__sig: 'i',
	wasm_moviecapture_is_supported: function() {
		return (typeof globalThis['VideoEncoder'] !== 'undefined' &&
			typeof globalThis['VideoFrame'] !== 'undefined' &&
			typeof OffscreenCanvas !== 'undefined') ? 1 : 0;
	},

	wasm_moviecapture_open_session__deps: ['$WasmMovieCapture', 'emscripten_proxy_finish'],
	wasm_moviecapture_open_session__sig: 'vpdd',
	wasm_moviecapture_open_session: function(ctxPtr, cfgJsonPtr, resultPtr) {
		WasmMovieCapture['openSession'](ctxPtr, cfgJsonPtr, resultPtr);
	},

	wasm_moviecapture_get_last_error__proxy: 'sync',
	wasm_moviecapture_get_last_error__deps: ['$WasmMovieCapture', '$stringToUTF8'],
	wasm_moviecapture_get_last_error__sig: 'vdi',
	wasm_moviecapture_get_last_error: function(outPtr, capacity) {
		stringToUTF8(WasmMovieCapture['lastOpenError'] || '', Number(outPtr), capacity);
	},

	wasm_moviecapture_submit_frame__deps: ['$WasmMovieCapture'],
	wasm_moviecapture_submit_frame__sig: 'iidddd',
	wasm_moviecapture_submit_frame: function(sessionId, devicePtr, queuePtr, texturePtr, frameIndex) {
		return WasmMovieCapture['submitFrame'](sessionId, devicePtr, queuePtr, texturePtr, Number(frameIndex));
	},

	wasm_moviecapture_submit_audio__deps: ['$WasmMovieCapture'],
	wasm_moviecapture_submit_audio__sig: 'iidiiid',
	wasm_moviecapture_submit_audio: function(sessionId, floatPtr, numFrames, channels, sampleRate, timestampUs) {
		return WasmMovieCapture['submitAudio'](sessionId, floatPtr, numFrames, channels, sampleRate, Number(timestampUs));
	},

	wasm_moviecapture_get_queue_depth__proxy: 'sync',
	wasm_moviecapture_get_queue_depth__deps: ['$WasmMovieCapture'],
	wasm_moviecapture_get_queue_depth__sig: 'ii',
	wasm_moviecapture_get_queue_depth: function(sessionId) {
		var session = WasmMovieCapture['sessions'].get(sessionId);
		var encoder = session && session['videoEncoder'];
		return (encoder && encoder['state'] === 'configured') ? (encoder['encodeQueueSize'] | 0) : 0;
	},

	wasm_moviecapture_wait_backpressure__deps: ['$WasmMovieCapture', 'emscripten_proxy_finish'],
	wasm_moviecapture_wait_backpressure__sig: 'vpi',
	wasm_moviecapture_wait_backpressure: function(ctxPtr, sessionId) {
		WasmMovieCapture['waitBackpressure'](ctxPtr, sessionId);
	},

	wasm_moviecapture_finish__proxy: 'sync',
	wasm_moviecapture_finish__deps: ['$WasmMovieCapture'],
	wasm_moviecapture_finish__sig: 'ii',
	wasm_moviecapture_finish: function(sessionId) {
		return WasmMovieCapture['finishSession'](sessionId);
	},

	wasm_moviecapture_poll_status__proxy: 'sync',
	wasm_moviecapture_poll_status__deps: ['$WasmMovieCapture', '$stringToUTF8'],
	wasm_moviecapture_poll_status__sig: 'iidi',
	wasm_moviecapture_poll_status: function(sessionId, outJsonPtr, capacity) {
		var session = WasmMovieCapture['sessions'].get(sessionId);
		if (!session) return 0;
		var payload = JSON.stringify({
			'completed': !!session['completed'],
			'error': String(session['error'] || ''),
			'fileName': String(session['fileName'] || ''),
			'totalFrames': Number(session['frameCount'] || 0)
		});
		stringToUTF8(payload, Number(outJsonPtr), capacity);
		if (session['completed']) {
			WasmMovieCapture['sessions'].delete(sessionId);
		}
		return 1;
	},

	wasm_moviecapture_abort__proxy: 'sync',
	wasm_moviecapture_abort__deps: ['$WasmMovieCapture'],
	wasm_moviecapture_abort__sig: 'vi',
	wasm_moviecapture_abort: function(sessionId) {
		var session = WasmMovieCapture['sessions'].get(sessionId);
		if (!session) return;
		session['aborted'] = true;
		var waiters = session['dequeueWaiters'].splice(0);
		for (var i = 0; i < waiters.length; ++i) waiters[i]();
		try { if (session['videoEncoder'] && session['videoEncoder']['state'] !== 'closed') session['videoEncoder']['close'](); } catch (_) {}
		try { if (session['audioEncoder'] && session['audioEncoder']['state'] !== 'closed') session['audioEncoder']['close'](); } catch (_) {}
		if (session['writer']) { try { session['writer']['abort'](); } catch (_) {} }
		WasmMovieCapture['sessions'].delete(sessionId);
	}
});
