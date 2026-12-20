#!/usr/bin/env node
'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const vm = require('node:vm');

const bridgePath = path.join(__dirname, 'library_wasm_moviecapture.js');
const bridgeSource = fs.readFileSync(bridgePath, 'utf8');

let capturedLib = null;
const context = {
	LibraryManager: { library: {} },
	mergeInto(target, ext) {
		capturedLib = ext;
		Object.assign(target, ext);
	},
	TextEncoder,
	Uint8Array,
	ArrayBuffer,
	DataView,
	Map,
	Promise,
	setTimeout,
	clearTimeout,
	err() {}
};
vm.runInNewContext(bridgeSource, context);

assert.ok(capturedLib && capturedLib.$WasmMovieCapture, 'Expected $WasmMovieCapture in library');

// Verify Emscripten 6.0.10 rule: zero '_CName' symbols in __deps, and zero __async functions (non-Asyncify WasmForge linker)
for (const [k, v] of Object.entries(capturedLib)) {
	if (k.endsWith('__deps') && Array.isArray(v)) {
		for (const dep of v) {
			assert.ok(!dep.startsWith('_'), `Forbidden leading underscore in __deps for ${k}: ${dep}`);
		}
	}
	if (k.endsWith('__async')) {
		assert.fail(`Forbidden __async symbol in non-Asyncify WasmForge bridge: ${k}`);
	}
}

const factory = capturedLib.$WasmMovieCapture.createContainerFactory();

function concat(arrays) {
	const total = arrays.reduce((n, a) => n + a.byteLength, 0);
	const out = new Uint8Array(total);
	let off = 0;
	for (const a of arrays) {
		out.set(a, off);
		off += a.byteLength;
	}
	return out;
}

function findAscii(bytes, text, start = 0) {
	const needle = Buffer.from(text, 'ascii');
	return Buffer.from(bytes.buffer, bytes.byteOffset, bytes.byteLength).indexOf(needle, start);
}

// 1) Test WebM (EBML/Matroska) muxer with VP9 + Opus
{
	const chunks = [];
	const webm = factory.createWebMMuxer({
		width: 1920,
		height: 1080,
		fps: 30,
		codec: 'vp09.00.10.08',
		hasAudio: true,
		sampleRate: 48000,
		channels: 2,
		onOutput: (b) => chunks.push(b)
	});

	for (let i = 0; i < 65; ++i) {
		const isKey = (i % 30) === 0;
		const payload = new Uint8Array(128).fill((i + 1) & 0xff);
		webm.addVideoChunk({
			type: isKey ? 'key' : 'delta',
			timestamp: Math.round(i * (1000000 / 30)),
			duration: Math.round(1000000 / 30),
			byteLength: payload.byteLength,
			copyTo: (dst) => dst.set(payload)
		}, isKey && i === 0 ? { decoderConfig: { codec: 'vp09.00.10.08' } } : {});
		if (i % 2 === 0) {
			const audioPayload = new Uint8Array(64).fill(0xaa);
			webm.addAudioChunk({
				type: 'key',
				timestamp: Math.round(i * (1000000 / 30)),
				duration: 20000,
				byteLength: audioPayload.byteLength,
				copyTo: (dst) => dst.set(audioPayload)
			}, i === 0 ? { decoderConfig: {} } : {});
		}
	}
	webm.finalize();

	const webmBytes = concat(chunks);
	assert.equal(webmBytes[0], 0x1a);
	assert.equal(webmBytes[1], 0x45);
	assert.equal(webmBytes[2], 0xdf);
	assert.equal(webmBytes[3], 0xa3);
	assert.ok(findAscii(webmBytes, 'webm') > 0, 'WebM DocType missing');
	assert.ok(findAscii(webmBytes, 'V_VP9') > 0, 'V_VP9 Track CodecID missing');
	assert.ok(findAscii(webmBytes, 'A_OPUS') > 0, 'A_OPUS Track CodecID missing');
	assert.ok(findAscii(webmBytes, 'OpusHead') > 0, 'OpusHead CodecPrivate missing');

	// Verify Segment (0x18538067) and at least 3 Clusters (0x1F43B675) for frames 0, 30, 60
	const buf = Buffer.from(webmBytes);
	assert.ok(buf.indexOf(Buffer.from([0x18, 0x53, 0x80, 0x67])) > 0, 'Matroska Segment element missing');
	let clusterCount = 0;
	let idx = 0;
	while ((idx = buf.indexOf(Buffer.from([0x1f, 0x43, 0xb6, 0x75]), idx)) !== -1) {
		++clusterCount;
		idx += 4;
	}
	assert.equal(clusterCount, 3, `Expected 3 Clusters (keyframes 0, 30, 60), got ${clusterCount}`);
	console.log(`PASS WebM muxer (${webmBytes.byteLength} bytes, ${clusterCount} clusters, VP9 + Opus)`);
}

// 2) Test fragmented MP4 (ISO BMFF) muxer with H.264 avc1 + AAC mp4a and validate box tree & trun data_offset
{
	const chunks = [];
	const mp4 = factory.createFMP4Muxer({
		width: 1280,
		height: 720,
		fps: 30,
		codec: 'avc1.640028',
		hasAudio: true,
		sampleRate: 48000,
		channels: 2,
		onOutput: (b) => chunks.push(b)
	});

	const fakeAvcC = new Uint8Array([0x01, 0x64, 0x00, 0x28, 0xff, 0xe1, 0x00, 0x04, 0x67, 0x64, 0x00, 0x28, 0x01, 0x00, 0x02, 0x68, 0xee]);
	const fakeAsc = new Uint8Array([0x11, 0x90]);

	for (let i = 0; i < 65; ++i) {
		const isKey = (i % 30) === 0;
		const payload = new Uint8Array(200);
		// AVCC 4-byte length prefix + NAL byte
		new DataView(payload.buffer).setUint32(0, 196, false);
		payload[4] = isKey ? 0x65 : 0x41;
		mp4.addVideoChunk({
			type: isKey ? 'key' : 'delta',
			timestamp: Math.round(i * (1000000 / 30)),
			duration: Math.round(1000000 / 30),
			byteLength: payload.byteLength,
			copyTo: (dst) => dst.set(payload)
		}, isKey && i === 0 ? { decoderConfig: { description: fakeAvcC } } : {});

		const aacFrame = new Uint8Array(96).fill(0x55);
		mp4.addAudioChunk({
			type: 'key',
			timestamp: i * 20000,
			duration: 20000,
			byteLength: aacFrame.byteLength,
			copyTo: (dst) => dst.set(aacFrame)
		}, i === 0 ? { decoderConfig: { description: fakeAsc } } : {});
	}
	mp4.finalize();

	const mp4Bytes = concat(chunks);
	const dv = new DataView(mp4Bytes.buffer, mp4Bytes.byteOffset, mp4Bytes.byteLength);

	// Walk all top-level ISO BMFF boxes and verify exact length framing + box names
	const topBoxes = [];
	let pos = 0;
	while (pos < mp4Bytes.byteLength) {
		assert.ok(pos + 8 <= mp4Bytes.byteLength, 'Truncated top-level MP4 box header');
		const size = dv.getUint32(pos, false);
		const type = String.fromCharCode(mp4Bytes[pos + 4], mp4Bytes[pos + 5], mp4Bytes[pos + 6], mp4Bytes[pos + 7]);
		assert.ok(size >= 8 && pos + size <= mp4Bytes.byteLength, `Invalid box ${type} size ${size}`);
		topBoxes.push({ type, pos, size });
		pos += size;
	}
	assert.equal(pos, mp4Bytes.byteLength, 'Top-level boxes must sum exactly to file length');
	assert.equal(topBoxes[0].type, 'ftyp');
	assert.equal(topBoxes[1].type, 'moov');
	assert.ok(topBoxes.some(b => b.type === 'moof'), 'Missing moof box');
	assert.ok(topBoxes.some(b => b.type === 'mdat'), 'Missing mdat box');

	const moovSlice = mp4Bytes.subarray(topBoxes[1].pos, topBoxes[1].pos + topBoxes[1].size);
	for (const reqBox of ['mvhd', 'trak', 'tkhd', 'mdia', 'mdhd', 'hdlr', 'minf', 'vmhd', 'smhd', 'stsd', 'avc1', 'avcC', 'mp4a', 'esds', 'mvex', 'trex']) {
		assert.ok(findAscii(moovSlice, reqBox) >= 0, `Missing ${reqBox} inside moov`);
	}

	// Verify every moof's trun data_offset equals moof.size + 8 (exact offset into following mdat payload)
	let moofCount = 0;
	for (let i = 2; i < topBoxes.length; i += 2) {
		const moofBox = topBoxes[i];
		const mdatBox = topBoxes[i + 1];
		assert.equal(moofBox.type, 'moof');
		assert.equal(mdatBox.type, 'mdat');
		++moofCount;
		const trunRel = findAscii(mp4Bytes.subarray(moofBox.pos, moofBox.pos + moofBox.size), 'trun');
		assert.ok(trunRel > 0, 'Missing trun in moof');
		const dataOffset = dv.getUint32(moofBox.pos + trunRel + 12, false);
		assert.equal(dataOffset, moofBox.size + 8, `trun data_offset mismatch: ${dataOffset} !== ${moofBox.size + 8}`);
	}
	assert.ok(moofCount >= 4, `Expected >= 4 moof fragments, got ${moofCount}`);
	console.log(`PASS fMP4 muxer (${mp4Bytes.byteLength} bytes, ${moofCount} moof+mdat fragments, avc1+mp4a verified)`);
}
