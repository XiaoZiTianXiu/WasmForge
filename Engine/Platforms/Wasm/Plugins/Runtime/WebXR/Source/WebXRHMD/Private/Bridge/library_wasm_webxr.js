// Copyright Epic Games, Inc. All Rights Reserved.
// Browser main-thread WebXR session, pose/controller/hand snapshot writer, and WebGPU stereo frame submitter for Wasm.
// Memory64-safe (addresses cross as IEEE-754 doubles), Closure-safe, zero JSPI/Asyncify dependency.

mergeInto(LibraryManager.library, {
	$UEWasmWebXR: {
		'isAlive': function() {
			return !(typeof ABORT !== 'undefined' && ABORT) && !(typeof runtimeExited !== 'undefined' && runtimeExited);
		},
		'getHostConfig': function() {
			return (typeof Module !== 'undefined' && Module && Module['wasmWebXR']) ? Module['wasmWebXR'] : null;
		},
		'getViews': function() {
			var buf = (typeof wasmMemory !== 'undefined' && wasmMemory && wasmMemory.buffer) ? wasmMemory.buffer : HEAPU8.buffer;
			var cache = UEWasmWebXR['_viewsCache'];
			if (cache && cache['buf'] === buf) return cache;
			cache = UEWasmWebXR['_viewsCache'] = {
				'buf': buf,
				'u32': new Uint32Array(buf),
				'i32': new Int32Array(buf),
				'f32': new Float32Array(buf),
				'f64': new Float64Array(buf)
			};
			return cache;
		},
		'JOINT_NAMES': [
			'wrist',
			'thumb-metacarpal', 'thumb-phalanx-proximal', 'thumb-phalanx-distal', 'thumb-tip',
			'index-finger-metacarpal', 'index-finger-phalanx-proximal', 'index-finger-phalanx-intermediate', 'index-finger-phalanx-distal', 'index-finger-tip',
			'middle-finger-metacarpal', 'middle-finger-phalanx-proximal', 'middle-finger-phalanx-intermediate', 'middle-finger-phalanx-distal', 'middle-finger-tip',
			'ring-finger-metacarpal', 'ring-finger-phalanx-proximal', 'ring-finger-phalanx-intermediate', 'ring-finger-phalanx-distal', 'ring-finger-tip',
			'pinky-finger-metacarpal', 'pinky-finger-phalanx-proximal', 'pinky-finger-phalanx-intermediate', 'pinky-finger-phalanx-distal', 'pinky-finger-tip'
		],
		'ensureMainState': function() {
			var rt = globalThis['__ueWasmWebXRMain'];
			if (rt) return rt;
			rt = globalThis['__ueWasmWebXRMain'] = {
				'sharedPtr': 0,
				'probed': false,
				'vrSupported': false,
				'arSupported': false,
				'session': null,
				'sessionMode': 'immersive-vr',
				'isAR': false,
				'requestInFlight': false,
				'refSpace': null,
				'refSpaceType': 0,
				'gl': null,
				'glCanvas': null,
				'baseLayer': null,
				'glSrcTex': null,
				'glReadFbo': null,
				'glTexWidth': 0,
				'glTexHeight': 0,
				'hasValidGlFrame': false,
				'pendingBitmap': null,
				'offscreenCanvas': null,
				'offscreenCtx': null,
				'offscreenDevice': null,
				'offscreenFormat': '',
				'offscreenWidth': 0,
				'offscreenHeight': 0,
				'offscreenAlphaMode': 'opaque',
				'offscreenBlitPipeline': null,
				'offscreenBlitFormat': '',
				'offscreenBlitDevice': null,
				'gpuBinding': null,
				'gpuProjLayer': null,
				'gpuDevice': null,
				'gpuLatestTex': null,
				'gpuLatestWidth': 0,
				'gpuLatestHeight': 0,
				'gpuBlitPipelines': new Map(),
				'useNativeGpuBinding': false,
				'frameCounter': 0,
				'slotSeq': [0, 0],
				'buttonEl': null,
				'armed': false,
				'armedMode': 0,
				'armedFeatures': 5,
				'armedScale': 1.0,
				'selectPressed': { 'left': false, 'right': false },
				'squeezePressed': { 'left': false, 'right': false },
				'handMatricesBuf': new Float32Array(25 * 16),
				'handRadiiBuf': new Float32Array(25),
				'handSpacesBuf': new Array(25)
			};
			return rt;
		},
		'orCapBits': function(rt, bits) {
			if (!rt['sharedPtr']) return;
			var views = UEWasmWebXR['getViews']();
			var capIdx = (rt['sharedPtr'] / 4) + 2;
			Atomics.or(views['u32'], capIdx, bits >>> 0);
		},
		'storeHeaderU32': function(rt, wordOffset, val) {
			if (!rt['sharedPtr']) return;
			var views = UEWasmWebXR['getViews']();
			Atomics.store(views['u32'], (rt['sharedPtr'] / 4) + wordOffset, val >>> 0);
		},
		'notifyFrameSerial': function(rt) {
			if (!rt['sharedPtr']) return;
			var views = UEWasmWebXR['getViews']();
			var serialIdx = (rt['sharedPtr'] / 4) + 7;
			Atomics.add(views['i32'], serialIdx, 1);
			try { Atomics.notify(views['i32'], serialIdx); } catch (_) {}
		},
		'probeCapabilities': function(rt) {
			var xr = (typeof navigator !== 'undefined' && navigator) ? navigator['xr'] : null;
			if (!xr || typeof xr['isSessionSupported'] !== 'function') {
				UEWasmWebXR['orCapBits'](rt, 2 | 8);
				return;
			}
			var bits = 1;
			if (typeof globalThis['XRGPUBinding'] === 'function') {
				bits |= 32;
			}
			UEWasmWebXR['orCapBits'](rt, bits);
			if (rt['probed']) {
				var cached = 2 | 8 | (rt['vrSupported'] ? 4 : 0) | (rt['arSupported'] ? 16 : 0);
				UEWasmWebXR['orCapBits'](rt, cached);
				UEWasmWebXR['refreshButtonVisibility'](rt);
				return;
			}
			rt['probed'] = true;
			Promise.resolve(xr['isSessionSupported']('immersive-vr')).then(function(ok) {
				rt['vrSupported'] = !!ok;
				UEWasmWebXR['orCapBits'](rt, 2 | (ok ? 4 : 0));
				UEWasmWebXR['refreshButtonVisibility'](rt);
			}).catch(function() {
				UEWasmWebXR['orCapBits'](rt, 2);
			});
			Promise.resolve(xr['isSessionSupported']('immersive-ar')).then(function(ok) {
				rt['arSupported'] = !!ok;
				UEWasmWebXR['orCapBits'](rt, 8 | (ok ? 16 : 0));
				UEWasmWebXR['refreshButtonVisibility'](rt);
			}).catch(function() {
				UEWasmWebXR['orCapBits'](rt, 8);
			});
		},
		'classifyProfile': function(profiles) {
			if (!profiles || !profiles.length) return 0;
			for (var i = 0; i < profiles.length; ++i) {
				var p = String(profiles[i] || '').toLowerCase();
				if (p.indexOf('oculus-touch') >= 0 || p.indexOf('meta-quest-touch') >= 0) return 1;
				if (p.indexOf('valve-index') >= 0) return 2;
				if (p.indexOf('htc-vive') >= 0) return 3;
				if (p.indexOf('microsoft-mixed-reality') >= 0 || p.indexOf('windows-mixed-reality') >= 0) return 4;
				if (p.indexOf('hand') >= 0 || p.indexOf('pinch') >= 0) return 5;
			}
			return 0;
		},
		'writePose': function(views, wordIdx, transform, validFlags) {
			var f32 = views['f32'];
			var u32 = views['u32'];
			if (!transform) {
				f32[wordIdx] = 0;
				f32[wordIdx + 1] = 0;
				f32[wordIdx + 2] = 0;
				f32[wordIdx + 3] = 0;
				f32[wordIdx + 4] = 0;
				f32[wordIdx + 5] = 0;
				f32[wordIdx + 6] = 1;
				u32[wordIdx + 7] = 0;
				return;
			}
			var pos = transform['position'];
			var ori = transform['orientation'];
			f32[wordIdx] = pos ? Number(pos['x']) : 0;
			f32[wordIdx + 1] = pos ? Number(pos['y']) : 0;
			f32[wordIdx + 2] = pos ? Number(pos['z']) : 0;
			f32[wordIdx + 3] = ori ? Number(ori['x']) : 0;
			f32[wordIdx + 4] = ori ? Number(ori['y']) : 0;
			f32[wordIdx + 5] = ori ? Number(ori['z']) : 0;
			f32[wordIdx + 6] = ori ? Number(ori['w']) : 1;
			u32[wordIdx + 7] = validFlags >>> 0;
		},
		'writeMat4ToJoint': function(views, wordIdx, m, offset, radius) {
			var f32 = views['f32'];
			var m00 = m[offset], m10 = m[offset + 1], m20 = m[offset + 2];
			var m01 = m[offset + 4], m11 = m[offset + 5], m21 = m[offset + 6];
			var m02 = m[offset + 8], m12 = m[offset + 9], m22 = m[offset + 10];
			var px = m[offset + 12], py = m[offset + 13], pz = m[offset + 14];
			var qx = 0, qy = 0, qz = 0, qw = 1;
			var trace = m00 + m11 + m22;
			if (trace > 0) {
				var s = Math.sqrt(trace + 1.0) * 2.0;
				qw = 0.25 * s;
				qx = (m21 - m12) / s;
				qy = (m02 - m20) / s;
				qz = (m10 - m01) / s;
			} else if (m00 > m11 && m00 > m22) {
				var s1 = Math.sqrt(1.0 + m00 - m11 - m22) * 2.0;
				qw = (m21 - m12) / s1;
				qx = 0.25 * s1;
				qy = (m01 + m10) / s1;
				qz = (m02 + m20) / s1;
			} else if (m11 > m22) {
				var s2 = Math.sqrt(1.0 + m11 - m00 - m22) * 2.0;
				qw = (m02 - m20) / s2;
				qx = (m01 + m10) / s2;
				qy = 0.25 * s2;
				qz = (m12 + m21) / s2;
			} else {
				var s3 = Math.sqrt(1.0 + m22 - m00 - m11) * 2.0;
				qw = (m10 - m01) / s3;
				qx = (m02 + m20) / s3;
				qy = (m12 + m21) / s3;
				qz = 0.25 * s3;
			}
			f32[wordIdx] = px;
			f32[wordIdx + 1] = py;
			f32[wordIdx + 2] = pz;
			f32[wordIdx + 3] = Number.isFinite(radius) ? radius : 0.01;
			f32[wordIdx + 4] = qx;
			f32[wordIdx + 5] = qy;
			f32[wordIdx + 6] = qz;
			f32[wordIdx + 7] = qw;
		},
		'extractFovTangents': function(views, projMat, outFovWordIdx) {
			var f32 = views['f32'];
			if (projMat && projMat.length >= 10 && Math.abs(projMat[0]) > 1e-6 && Math.abs(projMat[5]) > 1e-6) {
				var m0 = projMat[0];
				var m5 = projMat[5];
				var m8 = projMat[8];
				var m9 = projMat[9];
				f32[outFovWordIdx] = (m8 - 1.0) / m0;
				f32[outFovWordIdx + 1] = (m8 + 1.0) / m0;
				f32[outFovWordIdx + 2] = (m9 + 1.0) / m5;
				f32[outFovWordIdx + 3] = (m9 - 1.0) / m5;
			} else {
				f32[outFovWordIdx] = -1.0;
				f32[outFovWordIdx + 1] = 1.0;
				f32[outFovWordIdx + 2] = 1.0;
				f32[outFovWordIdx + 3] = -1.0;
			}
		},
		'computeBoundsExtent': function(views, refSpace, outWordIdx) {
			var f32 = views['f32'];
			var geom = refSpace ? refSpace['boundsGeometry'] : null;
			if (!geom || !geom.length || geom.length < 3) {
				f32[outWordIdx] = 0;
				f32[outWordIdx + 1] = 0;
				return false;
			}
			var minX = Infinity, maxX = -Infinity, minZ = Infinity, maxZ = -Infinity;
			for (var i = 0; i < geom.length; ++i) {
				var pt = geom[i];
				if (!pt) continue;
				var x = Number(pt['x']), z = Number(pt['z']);
				if (x < minX) minX = x;
				if (x > maxX) maxX = x;
				if (z < minZ) minZ = z;
				if (z > maxZ) maxZ = z;
			}
			if (!Number.isFinite(minX) || !Number.isFinite(minZ)) {
				f32[outWordIdx] = 0;
				f32[outWordIdx + 1] = 0;
				return false;
			}
			f32[outWordIdx] = Math.max(0, maxX - minX);
			f32[outWordIdx + 1] = Math.max(0, maxZ - minZ);
			return true;
		},
		'ensureBlitPipeline': function(device, dstFormat, cacheMap) {
			var cached = cacheMap.get(dstFormat);
			if (cached) return cached;
			var wgsl = [
				'@group(0) @binding(0) var srcTex: texture_2d<f32>;',
				'@group(0) @binding(1) var srcSamp: sampler;',
				'struct VSOut { @builtin(position) pos: vec4<f32>, @location(0) uv: vec2<f32> };',
				'@vertex fn vs(@builtin(vertex_index) vid: u32) -> VSOut {',
				'  var out: VSOut;',
				'  let x = f32((vid << 1u) & 2u);',
				'  let y = f32(vid & 2u);',
				'  out.pos = vec4<f32>(x * 2.0 - 1.0, 1.0 - y * 2.0, 0.0, 1.0);',
				'  out.uv = vec2<f32>(x, y);',
				'  return out;',
				'}',
				'@fragment fn fs(in: VSOut) -> @location(0) vec4<f32> {',
				'  return textureSampleLevel(srcTex, srcSamp, in.uv, 0.0);',
				'}'
			].join('\n');
			var shaderModule = device['createShaderModule']({ 'code': wgsl });
			var sampler = device['createSampler']({ 'magFilter': 'linear', 'minFilter': 'linear' });
			var pipeline = device['createRenderPipeline']({
				'layout': 'auto',
				'vertex': { 'module': shaderModule, 'entryPoint': 'vs' },
				'fragment': {
					'module': shaderModule,
					'entryPoint': 'fs',
					'targets': [{ 'format': dstFormat }]
				},
				'primitive': { 'topology': 'triangle-list' }
			});
			cached = { 'pipeline': pipeline, 'sampler': sampler };
			cacheMap.set(dstFormat, cached);
			return cached;
		},
		'stripSrgb': function(fmt) {
			var s = String(fmt || 'bgra8unorm');
			return s.endsWith('-srgb') ? s.slice(0, -5) : s;
		},
		'blitGlLayer': function(rt, viewerPose) {
			var gl = rt['gl'];
			var baseLayer = rt['baseLayer'];
			if (!gl || !baseLayer) return;
			if (rt['pendingBitmap']) {
				var bmp = rt['pendingBitmap'];
				rt['pendingBitmap'] = null;
				var bw = bmp.width | 0;
				var bh = bmp.height | 0;
				if (bw > 0 && bh > 0) {
					if (!rt['glSrcTex']) {
						rt['glSrcTex'] = gl.createTexture();
						gl.bindTexture(gl.TEXTURE_2D, rt['glSrcTex']);
						gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
						gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
						gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
						gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
					} else {
						gl.bindTexture(gl.TEXTURE_2D, rt['glSrcTex']);
					}
					gl.pixelStorei(gl.UNPACK_FLIP_Y_WEBGL, 0);
					gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, 0);
					if (rt['glTexWidth'] !== bw || rt['glTexHeight'] !== bh) {
						gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, bw, bh, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
						rt['glTexWidth'] = bw;
						rt['glTexHeight'] = bh;
					}
					gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, gl.RGBA, gl.UNSIGNED_BYTE, bmp);
					if (!rt['glReadFbo']) {
						rt['glReadFbo'] = gl.createFramebuffer();
						gl.bindFramebuffer(gl.READ_FRAMEBUFFER, rt['glReadFbo']);
						gl.framebufferTexture2D(gl.READ_FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, rt['glSrcTex'], 0);
					}
					rt['hasValidGlFrame'] = true;
				}
				try { bmp.close(); } catch (_) {}
			}
			if (!rt['hasValidGlFrame'] || !viewerPose) return;
			var views = viewerPose['views'];
			if (!views || !views.length) return;
			gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, baseLayer['framebuffer']);
			gl.bindFramebuffer(gl.READ_FRAMEBUFFER, rt['glReadFbo']);
			var totalW = rt['glTexWidth'];
			var totalH = rt['glTexHeight'];
			var eyeW = views.length > 1 ? (totalW >> 1) : totalW;
			for (var i = 0; i < views.length; ++i) {
				var view = views[i];
				var vp = baseLayer['getViewport'](view);
				if (!vp || vp['width'] <= 0 || vp['height'] <= 0) continue;
				var isRight = (view['eye'] === 'right') || (views.length > 1 && i === 1);
				var srcX0 = isRight ? eyeW : 0;
				var srcX1 = srcX0 + eyeW;
				// Hardware Y-flip during blitFramebuffer keeps texSubImage2D(ImageBitmap) on zero-copy GPU path.
				gl.blitFramebuffer(
					srcX0, totalH, srcX1, 0,
					vp['x'], vp['y'], vp['x'] + vp['width'], vp['y'] + vp['height'],
					gl.COLOR_BUFFER_BIT, gl.LINEAR
				);
			}
			gl.bindFramebuffer(gl.READ_FRAMEBUFFER, null);
		},
		'blitGpuBindingLayer': function(rt, xrFrame, viewerPose) {
			var binding = rt['gpuBinding'];
			var projLayer = rt['gpuProjLayer'];
			var device = rt['gpuDevice'];
			var srcTex = rt['gpuLatestTex'];
			if (!binding || !projLayer || !device || !srcTex || !viewerPose) return;
			var views = viewerPose['views'];
			if (!views || !views.length) return;
			var srcW = rt['gpuLatestWidth'] | 0;
			var srcH = rt['gpuLatestHeight'] | 0;
			if (srcW <= 0 || srcH <= 0) return;
			var eyeW = views.length > 1 ? (srcW >> 1) : srcW;
			var srcBaseFmt = UEWasmWebXR['stripSrgb'](srcTex['format']);
			var encoder = device['createCommandEncoder']({ 'label': 'UE_WebXR_GPUBinding' });
			for (var i = 0; i < views.length; ++i) {
				var view = views[i];
				var subImage = binding['getViewSubImage'](projLayer, view);
				if (!subImage || !subImage['colorTexture']) continue;
				var dstTex = subImage['colorTexture'];
				var vp = subImage['viewport'];
				var layerIdx = subImage['imageIndex'] || 0;
				var isRight = (view['eye'] === 'right') || (views.length > 1 && i === 1);
				var srcX0 = isRight ? eyeW : 0;
				var dstBaseFmt = UEWasmWebXR['stripSrgb'](dstTex['format']);
				if (srcBaseFmt === dstBaseFmt && vp['width'] === eyeW && vp['height'] === srcH) {
					encoder['copyTextureToTexture'](
						{ 'texture': srcTex, 'origin': { 'x': srcX0, 'y': 0, 'z': 0 } },
						{ 'texture': dstTex, 'origin': { 'x': vp['x'], 'y': vp['y'], 'z': layerIdx } },
						[eyeW, srcH, 1]
					);
				} else {
					var dstFmt = dstTex['format'];
					var helper = UEWasmWebXR['ensureBlitPipeline'](device, dstFmt, rt['gpuBlitPipelines']);
					var srcView = srcTex['createView']({ 'format': srcBaseFmt });
					var isArray = (dstTex['depthOrArrayLayers'] || 1) > 1;
					var dstView = dstTex['createView'](isArray
						? { 'dimension': '2d', 'baseMipLevel': 0, 'mipLevelCount': 1, 'baseArrayLayer': layerIdx, 'arrayLayerCount': 1 }
						: { 'dimension': '2d', 'baseMipLevel': 0, 'mipLevelCount': 1 });
					var bindGroup = device['createBindGroup']({
						'layout': helper['pipeline']['getBindGroupLayout'](0),
						'entries': [
							{ 'binding': 0, 'resource': srcView },
							{ 'binding': 1, 'resource': helper['sampler'] }
						]
					});
					var pass = encoder['beginRenderPass']({
						'colorAttachments': [{
							'view': dstView,
							'loadOp': 'load',
							'storeOp': 'store'
						}]
					});
					pass['setPipeline'](helper['pipeline']);
					pass['setBindGroup'](0, bindGroup);
					// Map full UV [0..1] across both eyes onto viewport so left/right eye halves align cleanly with scissor.
					var fullScaledW = views.length > 1 ? (vp['width'] * 2) : vp['width'];
					var vpOriginX = isRight ? (vp['x'] - vp['width']) : vp['x'];
					pass['setViewport'](vpOriginX, vp['y'], fullScaledW, vp['height'], 0, 1);
					pass['setScissorRect'](vp['x'], vp['y'], vp['width'], vp['height']);
					pass['draw'](3, 1, 0, 0);
					pass['end']();
				}
			}
			device['queue']['submit']([encoder['finish']()]);
		},
		'onXRFrame': function(rt, time, xrFrame) {
			var session = rt['session'];
			if (!session || !UEWasmWebXR['isAlive']()) return;
			session['requestAnimationFrame'](function(t, f) { UEWasmWebXR['onXRFrame'](rt, t, f); });

			try {
				var sharedPtr = rt['sharedPtr'];
				var refSpace = rt['refSpace'];
				var viewerPose = (refSpace && xrFrame) ? xrFrame['getViewerPose'](refSpace) : null;

				if (sharedPtr) {
					var views = UEWasmWebXR['getViews']();
					var u32 = views['u32'];
					var i32 = views['i32'];
					var f32 = views['f32'];
					var f64 = views['f64'];

					var base32 = sharedPtr / 4;
					var nextSlot = (Atomics.load(u32, base32 + 6) ^ 1) & 1;
					var slotByte = sharedPtr + 64 + nextSlot * 2128;
					var slot32 = slotByte / 4;
					var slot64 = slotByte / 8;

					var oddSeq = ((rt['slotSeq'][nextSlot] + 1) | 1) >>> 0;
					Atomics.store(u32, slot32, oddSeq);

					var frameNum = (++rt['frameCounter']) >>> 0;
					var baseLayer = rt['baseLayer'];
					var gpuProjLayer = rt['gpuProjLayer'];
					var eyeW = 1440;
					var eyeH = 1584;
					var viewCount = 2;
					var frameFlags = rt['isAR'] ? 8 : 0;
					if (rt['refSpaceType'] >= 1) frameFlags |= 16;

					if (viewerPose) {
						var xrViews = viewerPose['views'] || [];
						viewCount = Math.max(1, Math.min(2, xrViews.length));
						var vValid = 3 | (viewerPose['emulatedPosition'] ? 4 : 0);
						UEWasmWebXR['writePose'](views, slot32 + 10, viewerPose['transform'], vValid);
						frameFlags |= 1;

						if (xrViews.length > 0) {
							frameFlags |= 2;
							for (var vi = 0; vi < 2; ++vi) {
								var view = xrViews[Math.min(vi, xrViews.length - 1)];
								var eyeWord = slot32 + 18 + vi * 16;
								UEWasmWebXR['writePose'](views, eyeWord, view ? view['transform'] : null, vValid);
								UEWasmWebXR['extractFovTangents'](views, view ? view['projectionMatrix'] : null, eyeWord + 8);
								var vpX = 0, vpY = 0, vpW = eyeW, vpH = eyeH;
								if (gpuProjLayer && rt['gpuBinding'] && view) {
									vpW = gpuProjLayer['textureWidth'] | 0;
									vpH = gpuProjLayer['textureHeight'] | 0;
									if ((gpuProjLayer['textureArrayLength'] || 1) === 1 && xrViews.length > 1) {
										vpW = vpW >> 1;
										vpX = vi * vpW;
									}
								} else if (baseLayer && view) {
									var lvp = baseLayer['getViewport'](view);
									if (lvp) {
										vpX = lvp['x'] | 0;
										vpY = lvp['y'] | 0;
										vpW = lvp['width'] | 0;
										vpH = lvp['height'] | 0;
									}
								}
								if (vi === 0 && vpW > 0 && vpH > 0) {
									eyeW = vpW;
									eyeH = vpH;
								}
								i32[eyeWord + 12] = vpX;
								i32[eyeWord + 13] = vpY;
								i32[eyeWord + 14] = vpW;
								i32[eyeWord + 15] = vpH;
							}
						}
					} else if (baseLayer) {
						var fbW = baseLayer['framebufferWidth'] | 0;
						var fbH = baseLayer['framebufferHeight'] | 0;
						if (fbW > 0 && fbH > 0) {
							eyeW = fbW >> 1;
							eyeH = fbH;
						}
						UEWasmWebXR['writePose'](views, slot32 + 10, null, 0);
					}

					if (eyeW > 0 && eyeH > 0) {
						Atomics.store(u32, base32 + 9, eyeW >>> 0);
						Atomics.store(u32, base32 + 10, eyeH >>> 0);
					}

					f64[slot64 + 1] = Number(time);
					u32[slot32 + 4] = frameNum;
					u32[slot32 + 5] = eyeW >>> 0;
					u32[slot32 + 6] = eyeH >>> 0;
					u32[slot32 + 7] = viewCount >>> 0;

					if (UEWasmWebXR['computeBoundsExtent'](views, refSpace, slot32 + 50)) {
						frameFlags |= 4;
					}
					u32[slot32 + 8] = frameFlags >>> 0;
					u32[slot32 + 9] = rt['refSpaceType'] >>> 0;

					// Clear both controllers and both hands before populating active inputSources.
					for (var ci = 0; ci < 2; ++ci) {
						var cClear = slot32 + 54 + ci * 36;
						u32[cClear] = 0;
						u32[cClear + 22] = 0;
						u32[cClear + 23] = 0;
						for (var bi = 0; bi < 8; ++bi) f32[cClear + 24 + bi] = 0;
						for (var ai = 0; ai < 4; ++ai) f32[cClear + 32 + ai] = 0;
						var hClear = slot32 + 126 + ci * 202;
						u32[hClear] = 0;
						u32[hClear + 1] = 0;
					}

					var activeProfile = 0;
					var anyHand = false;
					var sources = session['inputSources'];
					if (sources && refSpace) {
						for (var si = 0; si < sources.length; ++si) {
							var src = sources[si];
							if (!src) continue;
							var handed = src['handedness'];
							var handIdx = handed === 'right' ? 1 : (handed === 'left' ? 0 : (si < 2 ? si : -1));
							if (handIdx < 0 || handIdx > 1) continue;

							var cWord = slot32 + 54 + handIdx * 36;
							var prof = UEWasmWebXR['classifyProfile'](src['profiles']);
							if (prof !== 0) activeProfile = prof;

							var rayModeStr = src['targetRayMode'];
							var rayMode = rayModeStr === 'gaze' ? 1 : (rayModeStr === 'screen' ? 2 : (rayModeStr === 'transient-pointer' ? 3 : 0));

							u32[cWord] = 1;
							u32[cWord + 1] = (handIdx + 1) >>> 0;
							u32[cWord + 2] = rayMode >>> 0;
							u32[cWord + 3] = prof >>> 0;

							var gripPose = src['gripSpace'] ? xrFrame['getPose'](src['gripSpace'], refSpace) : null;
							var aimPose = src['targetRaySpace'] ? xrFrame['getPose'](src['targetRaySpace'], refSpace) : null;
							if (!gripPose && aimPose) gripPose = aimPose;

							UEWasmWebXR['writePose'](views, cWord + 4, gripPose ? gripPose['transform'] : null, gripPose ? (3 | (gripPose['emulatedPosition'] ? 4 : 0)) : 0);
							UEWasmWebXR['writePose'](views, cWord + 12, aimPose ? aimPose['transform'] : null, aimPose ? (3 | (aimPose['emulatedPosition'] ? 4 : 0)) : 0);

							var gp = src['gamepad'];
							var pressedMask = 0;
							var touchedMask = 0;
							var numBtns = 0;
							var numAxes = 0;
							var sideKey = handIdx === 1 ? 'right' : 'left';
							if (gp) {
								var btns = gp['buttons'] || [];
								numBtns = Math.min(7, btns.length);
								for (var b = 0; b < numBtns; ++b) {
									var btn = btns[b];
									if (!btn) continue;
									if (btn['pressed']) pressedMask |= (1 << b);
									if (btn['touched'] || btn['pressed']) touchedMask |= (1 << b);
									var bval = Number(btn['value']);
									f32[cWord + 24 + b] = Number.isFinite(bval) ? Math.max(0, Math.min(1, bval)) : (btn['pressed'] ? 1 : 0);
								}
								var axes = gp['axes'] || [];
								numAxes = Math.min(4, axes.length);
								if (axes.length >= 4) {
									// xr-standard: [0,1] = touchpad, [2,3] = thumbstick.
									for (var a = 0; a < 4; ++a) {
										var av = Number(axes[a]);
										f32[cWord + 32 + a] = Number.isFinite(av) ? Math.max(-1, Math.min(1, av)) : 0;
									}
								} else if (axes.length >= 2) {
									// 2-axis controller: map directly to primary thumbstick slots [2,3].
									var ax0 = Number(axes[0]), ax1 = Number(axes[1]);
									f32[cWord + 32] = 0;
									f32[cWord + 33] = 0;
									f32[cWord + 34] = Number.isFinite(ax0) ? Math.max(-1, Math.min(1, ax0)) : 0;
									f32[cWord + 35] = Number.isFinite(ax1) ? Math.max(-1, Math.min(1, ax1)) : 0;
									numAxes = 4;
								}
							}
							// Synthesize primary select/squeeze from WebXR session events for hand-pinch / VisionOS transient-pointer inputs.
							if (rt['selectPressed'][sideKey]) {
								pressedMask |= 1;
								touchedMask |= 1;
								if (f32[cWord + 24] < 1.0) f32[cWord + 24] = 1.0;
								if (numBtns < 1) numBtns = 1;
							}
							if (rt['squeezePressed'][sideKey]) {
								pressedMask |= 2;
								touchedMask |= 2;
								if (f32[cWord + 25] < 1.0) f32[cWord + 25] = 1.0;
								if (numBtns < 2) numBtns = 2;
							}
							u32[cWord + 20] = numBtns >>> 0;
							u32[cWord + 21] = numAxes >>> 0;
							u32[cWord + 22] = pressedMask >>> 0;
							u32[cWord + 23] = touchedMask >>> 0;

							var xrHand = src['hand'];
							if (xrHand) {
								var hWord = slot32 + 126 + handIdx * 202;
								var validMask = 0;
								var jNames = UEWasmWebXR['JOINT_NAMES'];
								var usedBatch = false;
								if (typeof xrFrame['fillPoses'] === 'function' && typeof xrFrame['fillJointRadii'] === 'function' && typeof xrHand['get'] === 'function') {
									try {
										var spaces = rt['handSpacesBuf'];
										var allSpacesPresent = true;
										for (var spIdx = 0; spIdx < 25; ++spIdx) {
											var sp = xrHand['get'](jNames[spIdx]);
											if (!sp) { allSpacesPresent = false; break; }
											spaces[spIdx] = sp;
										}
										if (allSpacesPresent) {
											xrFrame['fillJointRadii'](spaces, rt['handRadiiBuf']);
											xrFrame['fillPoses'](spaces, refSpace, rt['handMatricesBuf']);
											for (var ji = 0; ji < 25; ++ji) {
												var mBase = ji * 16;
												if (!Number.isNaN(rt['handMatricesBuf'][mBase])) {
													UEWasmWebXR['writeMat4ToJoint'](views, hWord + 2 + ji * 8, rt['handMatricesBuf'], mBase, rt['handRadiiBuf'][ji]);
													validMask |= (1 << ji);
												}
											}
											usedBatch = true;
										}
									} catch (_) {
										usedBatch = false;
									}
								}
								if (!usedBatch && typeof xrFrame['getJointPose'] === 'function') {
									for (var jIdx = 0; jIdx < 25; ++jIdx) {
										var jSpace = typeof xrHand['get'] === 'function' ? xrHand['get'](jNames[jIdx]) : null;
										if (!jSpace) continue;
										var jp = xrFrame['getJointPose'](jSpace, refSpace);
										if (!jp || !jp['transform']) continue;
										var jw = hWord + 2 + jIdx * 8;
										var jPos = jp['transform']['position'];
										var jOri = jp['transform']['orientation'];
										f32[jw] = jPos ? Number(jPos['x']) : 0;
										f32[jw + 1] = jPos ? Number(jPos['y']) : 0;
										f32[jw + 2] = jPos ? Number(jPos['z']) : 0;
										f32[jw + 3] = Number.isFinite(jp['radius']) ? Number(jp['radius']) : 0.01;
										f32[jw + 4] = jOri ? Number(jOri['x']) : 0;
										f32[jw + 5] = jOri ? Number(jOri['y']) : 0;
										f32[jw + 6] = jOri ? Number(jOri['z']) : 0;
										f32[jw + 7] = jOri ? Number(jOri['w']) : 1;
										validMask |= (1 << jIdx);
									}
								}
								if (validMask !== 0) {
									u32[hWord] = 1;
									u32[hWord + 1] = validMask >>> 0;
									anyHand = true;
								}
							}
						}
					}
					u32[slot32 + 52] = activeProfile >>> 0;
					if (anyHand) UEWasmWebXR['orCapBits'](rt, 64);

					var evenSeq = ((oddSeq + 1) & ~1) >>> 0;
					if (evenSeq === 0) evenSeq = 2;
					rt['slotSeq'][nextSlot] = evenSeq;
					Atomics.store(u32, slot32 + 530, evenSeq);
					Atomics.store(u32, slot32, evenSeq);
					Atomics.store(u32, base32 + 6, nextSlot >>> 0);
					UEWasmWebXR['notifyFrameSerial'](rt);
				}

				if (rt['useNativeGpuBinding'] && rt['gpuBinding'] && rt['gpuProjLayer']) {
					UEWasmWebXR['blitGpuBindingLayer'](rt, xrFrame, viewerPose);
				} else {
					UEWasmWebXR['blitGlLayer'](rt, viewerPose);
				}
			} catch (_) {}
		},
		'teardownSessionResources': function(rt) {
			if (rt['pendingBitmap']) {
				try { rt['pendingBitmap'].close(); } catch (_) {}
				rt['pendingBitmap'] = null;
			}
			var gl = rt['gl'];
			if (gl) {
				if (rt['glReadFbo']) { try { gl.deleteFramebuffer(rt['glReadFbo']); } catch (_) {} rt['glReadFbo'] = null; }
				if (rt['glSrcTex']) { try { gl.deleteTexture(rt['glSrcTex']); } catch (_) {} rt['glSrcTex'] = null; }
			}
			rt['glTexWidth'] = 0;
			rt['glTexHeight'] = 0;
			rt['hasValidGlFrame'] = false;
			rt['baseLayer'] = null;
			rt['offscreenCtx'] = null;
			rt['offscreenCanvas'] = null;
			rt['offscreenDevice'] = null;
			rt['offscreenFormat'] = '';
			rt['offscreenWidth'] = 0;
			rt['offscreenHeight'] = 0;
			rt['offscreenBlitPipeline'] = null;
			rt['offscreenBlitFormat'] = '';
			rt['offscreenBlitDevice'] = null;
			rt['gpuBinding'] = null;
			rt['gpuProjLayer'] = null;
			rt['gpuLatestTex'] = null;
			rt['useNativeGpuBinding'] = false;
			rt['refSpace'] = null;
			rt['session'] = null;
			rt['selectPressed']['left'] = false;
			rt['selectPressed']['right'] = false;
			rt['squeezePressed']['left'] = false;
			rt['squeezePressed']['right'] = false;
			UEWasmWebXR['storeHeaderU32'](rt, 4, 0);
			UEWasmWebXR['storeHeaderU32'](rt, 3, 0);
			UEWasmWebXR['storeHeaderU32'](rt, 5, 0);
			UEWasmWebXR['storeHeaderU32'](rt, 11, 0);
			UEWasmWebXR['notifyFrameSerial'](rt);
			UEWasmWebXR['refreshButtonVisibility'](rt);
		},
		'tryBindNativeGpuLayer': function(rt, gpuDevice) {
			if (!rt['session'] || !gpuDevice || typeof globalThis['XRGPUBinding'] !== 'function') return false;
			if (rt['gpuBinding'] && rt['gpuProjLayer'] && rt['gpuDevice'] === gpuDevice) return true;
			try {
				var BindingCtor = globalThis['XRGPUBinding'];
				var binding = new BindingCtor(rt['session'], gpuDevice);
				var fmt = typeof binding['getPreferredColorFormat'] === 'function' ? binding['getPreferredColorFormat']() : 'bgra8unorm-srgb';
				var projLayer = null;
				try {
					projLayer = binding['createProjectionLayer']({ 'colorFormat': fmt, 'textureType': 'texture-array' });
				} catch (_) {
					projLayer = binding['createProjectionLayer']({ 'colorFormat': fmt });
				}
				rt['session']['updateRenderState']({ 'layers': [projLayer] });
				rt['gpuDevice'] = gpuDevice;
				rt['gpuBinding'] = binding;
				rt['gpuProjLayer'] = projLayer;
				rt['useNativeGpuBinding'] = true;
				UEWasmWebXR['storeHeaderU32'](rt, 11, 1);
				return true;
			} catch (_) {
				return false;
			}
		},
		'startSessionAsync': function(rt, modeInt, featureFlags, framebufferScale) {
			if (rt['session'] || rt['requestInFlight']) return;
			var xr = (typeof navigator !== 'undefined' && navigator) ? navigator['xr'] : null;
			if (!xr || typeof xr['requestSession'] !== 'function') {
				UEWasmWebXR['storeHeaderU32'](rt, 12, 1);
				return;
			}
			var mode = modeInt === 1 ? 'immersive-ar' : 'immersive-vr';
			var optionalFeatures = ['local-floor'];
			if (featureFlags & 2) optionalFeatures.push('bounded-floor');
			if (featureFlags & 4) optionalFeatures.push('hand-tracking');
			if (featureFlags & 8) optionalFeatures.push('layers');
			if (featureFlags & 16) optionalFeatures.push('webgpu');

			rt['requestInFlight'] = true;
			UEWasmWebXR['storeHeaderU32'](rt, 3, 1);
			UEWasmWebXR['storeHeaderU32'](rt, 12, 0);

			Promise.resolve(xr['requestSession'](mode, {
				'optionalFeatures': optionalFeatures
			})).then(async function(session) {
				if (!UEWasmWebXR['isAlive']()) {
					try { await session['end'](); } catch (_) {}
					return;
				}
				rt['session'] = session;
				rt['sessionMode'] = mode;
				var envBlend = session['environmentBlendMode'];
				rt['isAR'] = (mode === 'immersive-ar') || (envBlend === 'alpha-blend') || (envBlend === 'additive');

				var refSpace = null;
				var spaceType = 0;
				if (featureFlags & 2) {
					try { refSpace = await session['requestReferenceSpace']('bounded-floor'); spaceType = 2; } catch (_) {}
				}
				if (!refSpace) {
					try { refSpace = await session['requestReferenceSpace']('local-floor'); spaceType = 1; } catch (_) {}
				}
				if (!refSpace) {
					refSpace = await session['requestReferenceSpace']('local');
					spaceType = 0;
				}
				rt['refSpace'] = refSpace;
				rt['refSpaceType'] = spaceType;

				// Set up Universal XRWebGLLayer baseLayer by default (Native XRGPUBinding upgrades via updateRenderState if opted in).
				if (!rt['gl']) {
					var glCanvas = document.createElement('canvas');
					var gl = glCanvas.getContext('webgl2', {
						'xrCompatible': true,
						'alpha': true,
						'antialias': false,
						'depth': false,
						'stencil': false,
						'preserveDrawingBuffer': false,
						'powerPreference': 'high-performance'
					});
					if (!gl) {
						UEWasmWebXR['storeHeaderU32'](rt, 12, 4);
						try { await session['end'](); } catch (_) {}
						UEWasmWebXR['teardownSessionResources'](rt);
						return;
					}
					rt['glCanvas'] = glCanvas;
					rt['gl'] = gl;
				}
				if (typeof rt['gl']['makeXRCompatible'] === 'function') {
					await rt['gl']['makeXRCompatible']();
				}
				var LayerCtor = globalThis['XRWebGLLayer'];
				var scale = (Number.isFinite(framebufferScale) && framebufferScale >= 0.25 && framebufferScale <= 2.0) ? framebufferScale : 1.0;
				if (typeof LayerCtor['getNativeFramebufferScaleFactor'] === 'function') {
					var nativeScale = Number(LayerCtor['getNativeFramebufferScaleFactor'](session));
					if (Number.isFinite(nativeScale) && nativeScale > 0) {
						scale = scale * nativeScale;
					}
				}
				var baseLayer = new LayerCtor(session, rt['gl'], {
					'antialias': false,
					'depth': false,
					'stencil': false,
					'alpha': rt['isAR'],
					'framebufferScaleFactor': scale
				});
				session['updateRenderState']({ 'baseLayer': baseLayer });
				rt['baseLayer'] = baseLayer;
				if (baseLayer['framebufferWidth'] > 0 && baseLayer['framebufferHeight'] > 0) {
					UEWasmWebXR['storeHeaderU32'](rt, 9, (baseLayer['framebufferWidth'] >> 1) >>> 0);
					UEWasmWebXR['storeHeaderU32'](rt, 10, baseLayer['framebufferHeight'] >>> 0);
				}

				var bindActionEvent = function(table, evName, down) {
					session.addEventListener(evName, function(ev) {
						var s = ev && ev['inputSource'];
						var h = s && s['handedness'] === 'right' ? 'right' : 'left';
						table[h] = down;
					});
				};
				bindActionEvent(rt['selectPressed'], 'selectstart', true);
				bindActionEvent(rt['selectPressed'], 'selectend', false);
				bindActionEvent(rt['squeezePressed'], 'squeezestart', true);
				bindActionEvent(rt['squeezePressed'], 'squeezeend', false);

				session.addEventListener('visibilitychange', function() {
					if (rt['session'] !== session) return;
					var vis = session['visibilityState'];
					var stateCode = vis === 'hidden' ? 4 : (vis === 'visible-blurred' ? 3 : 2);
					UEWasmWebXR['storeHeaderU32'](rt, 3, stateCode);
					UEWasmWebXR['notifyFrameSerial'](rt);
				});
				session.addEventListener('end', function() {
					if (rt['session'] !== session) return;
					UEWasmWebXR['teardownSessionResources'](rt);
					var cfg = UEWasmWebXR['getHostConfig']();
					if (cfg && typeof cfg['onSessionEnded'] === 'function') {
						try { cfg['onSessionEnded'](); } catch (_) {}
					}
				});

				UEWasmWebXR['storeHeaderU32'](rt, 5, rt['isAR'] ? 1 : 0);
				UEWasmWebXR['storeHeaderU32'](rt, 11, 0);
				UEWasmWebXR['storeHeaderU32'](rt, 3, 2);
				UEWasmWebXR['storeHeaderU32'](rt, 4, 1);
				rt['requestInFlight'] = false;
				UEWasmWebXR['refreshButtonVisibility'](rt);
				UEWasmWebXR['notifyFrameSerial'](rt);

				var cfg = UEWasmWebXR['getHostConfig']();
				if (cfg && typeof cfg['onSessionStarted'] === 'function') {
					try { cfg['onSessionStarted']({ 'mode': mode, 'isAR': rt['isAR'] }); } catch (_) {}
				}
				session['requestAnimationFrame'](function(t, f) { UEWasmWebXR['onXRFrame'](rt, t, f); });
			}).catch(function(errObj) {
				rt['requestInFlight'] = false;
				var name = errObj && errObj['name'] ? String(errObj['name']) : '';
				var code = (name === 'SecurityError' || name === 'NotAllowedError') ? 2 : 3;
				UEWasmWebXR['storeHeaderU32'](rt, 12, code);
				UEWasmWebXR['storeHeaderU32'](rt, 3, 0);
				// Re-arm the DOM user-gesture launcher automatically if transient activation was missing.
				if (code === 2) {
					rt['armed'] = true;
					UEWasmWebXR['storeHeaderU32'](rt, 13, 1);
					UEWasmWebXR['ensureDomButton'](rt);
					UEWasmWebXR['refreshButtonVisibility'](rt);
				}
			});
		},
		'refreshButtonVisibility': function(rt) {
			var btn = rt['buttonEl'];
			if (!btn) return;
			var cfg = UEWasmWebXR['getHostConfig']();
			if (cfg && cfg['hideDefaultButton']) {
				btn.style.display = 'none';
				return;
			}
			var supported = rt['armedMode'] === 1 ? (rt['arSupported'] || rt['vrSupported']) : (rt['vrSupported'] || rt['arSupported']);
			var show = rt['armed'] && supported && !rt['session'] && !rt['requestInFlight'];
			btn.textContent = (rt['armedMode'] === 1 && rt['arSupported']) ? 'Enter AR' : 'Enter VR';
			btn.style.display = show ? 'block' : 'none';
		},
		'ensureDomButton': function(rt) {
			if (typeof document === 'undefined' || !document.body) return;
			if (rt['buttonEl']) {
				UEWasmWebXR['refreshButtonVisibility'](rt);
				return;
			}
			var btn = document.createElement('button');
			btn.id = 'ue-webxr-enter-button';
			btn.type = 'button';
			btn.textContent = rt['armedMode'] === 1 ? 'Enter AR' : 'Enter VR';
			btn.style.cssText = [
				'position:fixed',
				'right:20px',
				'bottom:20px',
				'z-index:2147483646',
				'padding:12px 22px',
				'border:1px solid rgba(255,255,255,0.35)',
				'border-radius:8px',
				'background:rgba(15,18,26,0.88)',
				'color:#ffffff',
				'font:600 14px/1.2 system-ui,-apple-system,Segoe UI,Roboto,sans-serif',
				'letter-spacing:0.03em',
				'cursor:pointer',
				'box-shadow:0 6px 20px rgba(0,0,0,0.45)',
				'backdrop-filter:blur(8px)',
				'display:none'
			].join(';');
			btn.addEventListener('click', function() {
				var useAr = (rt['armedMode'] === 1 && rt['arSupported']) || (!rt['vrSupported'] && rt['arSupported']);
				UEWasmWebXR['startSessionAsync'](rt, useAr ? 1 : 0, rt['armedFeatures'], rt['armedScale']);
			});
			document.body.appendChild(btn);
			rt['buttonEl'] = btn;
			UEWasmWebXR['refreshButtonVisibility'](rt);
		},
		'receiveBitmapOnMain': function(bmp) {
			var rt = UEWasmWebXR['ensureMainState']();
			if (!rt['session']) {
				if (bmp) { try { bmp.close(); } catch (_) {} }
				return;
			}
			if (rt['pendingBitmap']) {
				try { rt['pendingBitmap'].close(); } catch (_) {}
			}
			rt['pendingBitmap'] = bmp;
		}
	},

	wasm_webxr_init__sig: 'vd',
	wasm_webxr_init__deps: ['$UEWasmWebXR'],
	wasm_webxr_init: function(sharedStatePtr) {
		try {
			var rt = UEWasmWebXR['ensureMainState']();
			rt['sharedPtr'] = Number(sharedStatePtr);
			UEWasmWebXR['probeCapabilities'](rt);
			var cfg = UEWasmWebXR['getHostConfig']();
			if (cfg) {
				cfg['enterVR'] = function() { UEWasmWebXR['startSessionAsync'](rt, 0, rt['armedFeatures'], rt['armedScale']); };
				cfg['enterAR'] = function() { UEWasmWebXR['startSessionAsync'](rt, 1, rt['armedFeatures'], rt['armedScale']); };
				cfg['exitXR'] = function() { if (rt['session']) Promise.resolve(rt['session']['end']()).catch(function() {}); };
			}
		} catch (_) {}
	},

	wasm_webxr_shutdown__sig: 'v',
	wasm_webxr_shutdown__deps: ['$UEWasmWebXR'],
	wasm_webxr_shutdown: function() {
		try {
			var rt = globalThis['__ueWasmWebXRMain'];
			if (!rt) return;
			rt['armed'] = false;
			if (rt['buttonEl']) {
				try { rt['buttonEl'].remove(); } catch (_) {}
				rt['buttonEl'] = null;
			}
			var sess = rt['session'];
			UEWasmWebXR['teardownSessionResources'](rt);
			rt['sharedPtr'] = 0;
			if (sess) {
				Promise.resolve(sess['end']()).catch(function() {});
			}
		} catch (_) {}
	},

	wasm_webxr_arm_button__sig: 'viid',
	wasm_webxr_arm_button__deps: ['$UEWasmWebXR'],
	wasm_webxr_arm_button: function(mode, featureFlags, framebufferScale) {
		try {
			var rt = UEWasmWebXR['ensureMainState']();
			rt['armed'] = true;
			rt['armedMode'] = mode | 0;
			rt['armedFeatures'] = featureFlags | 0;
			rt['armedScale'] = Number(framebufferScale) || 1.0;
			UEWasmWebXR['storeHeaderU32'](rt, 13, 1);
			UEWasmWebXR['ensureDomButton'](rt);
			UEWasmWebXR['refreshButtonVisibility'](rt);
		} catch (_) {}
	},

	wasm_webxr_disarm_button__sig: 'v',
	wasm_webxr_disarm_button__deps: ['$UEWasmWebXR'],
	wasm_webxr_disarm_button: function() {
		try {
			var rt = UEWasmWebXR['ensureMainState']();
			rt['armed'] = false;
			UEWasmWebXR['storeHeaderU32'](rt, 13, 0);
			UEWasmWebXR['refreshButtonVisibility'](rt);
		} catch (_) {}
	},

	wasm_webxr_request_session__sig: 'iiid',
	wasm_webxr_request_session__deps: ['$UEWasmWebXR'],
	wasm_webxr_request_session: function(mode, featureFlags, framebufferScale) {
		try {
			var rt = UEWasmWebXR['ensureMainState']();
			var xr = (typeof navigator !== 'undefined' && navigator) ? navigator['xr'] : null;
			if (!xr) return 0;
			rt['armedMode'] = mode | 0;
			rt['armedFeatures'] = featureFlags | 0;
			rt['armedScale'] = Number(framebufferScale) || 1.0;
			rt['armed'] = true;
			UEWasmWebXR['storeHeaderU32'](rt, 13, 1);
			UEWasmWebXR['ensureDomButton'](rt);

			var ua = (typeof navigator !== 'undefined' && navigator) ? navigator['userActivation'] : null;
			if (ua && ua['isActive']) {
				UEWasmWebXR['startSessionAsync'](rt, mode | 0, featureFlags | 0, rt['armedScale']);
			} else {
				UEWasmWebXR['refreshButtonVisibility'](rt);
			}
			return 1;
		} catch (_) {
			return 0;
		}
	},

	wasm_webxr_end_session__sig: 'v',
	wasm_webxr_end_session__deps: ['$UEWasmWebXR'],
	wasm_webxr_end_session: function() {
		try {
			var rt = globalThis['__ueWasmWebXRMain'];
			if (!rt || !rt['session']) return;
			UEWasmWebXR['storeHeaderU32'](rt, 3, 5);
			var sess = rt['session'];
			Promise.resolve(sess['end']()).catch(function() {
				UEWasmWebXR['teardownSessionResources'](rt);
			});
		} catch (_) {}
	},

	wasm_webxr_haptic_pulse__sig: 'vidd',
	wasm_webxr_haptic_pulse__deps: ['$UEWasmWebXR'],
	wasm_webxr_haptic_pulse: function(hand, intensity, durationMs) {
		try {
			var rt = globalThis['__ueWasmWebXRMain'];
			if (!rt || !rt['session']) return;
			var targetHand = hand === 1 ? 'right' : 'left';
			var sources = rt['session']['inputSources'];
			if (!sources) return;
			var amp = Math.max(0, Math.min(1, Number(intensity) || 0));
			var dur = Math.max(1, Math.min(2000, Number(durationMs) || 32));
			for (var i = 0; i < sources.length; ++i) {
				var src = sources[i];
				if (!src || src['handedness'] !== targetHand) continue;
				var gp = src['gamepad'];
				if (!gp) continue;
				var actuators = gp['hapticActuators'];
				if (actuators && actuators.length > 0 && actuators[0] && typeof actuators[0]['pulse'] === 'function') {
					try { Promise.resolve(actuators[0]['pulse'](amp, dur)).catch(function() {}); } catch (_) {}
					return;
				}
				var vib = gp['vibrationActuator'];
				if (vib && typeof vib['playEffect'] === 'function') {
					try {
						Promise.resolve(vib['playEffect']('dual-rumble', {
							'startDelay': 0,
							'duration': dur,
							'weakMagnitude': amp,
							'strongMagnitude': amp
						})).catch(function() {});
					} catch (_) {}
					return;
				}
			}
		} catch (_) {}
	},

	wasm_webxr_submit_frame__sig: 'idddiii',
	wasm_webxr_submit_frame__deps: ['$UEWasmWebXR', '$WebGPU'],
	wasm_webxr_submit_frame: function(sharedStatePtr, devicePtr, texturePtr, width, height, useNativeGpuBinding) {
		try {
			var sharedAddr = Number(sharedStatePtr);
			if (!sharedAddr || !devicePtr || !texturePtr || width <= 0 || height <= 0) return 0;
			var views = UEWasmWebXR['getViews']();
			var u32 = views['u32'];
			var base32 = sharedAddr / 4;
			if (!Atomics.load(u32, base32 + 4)) return 0;

			if (typeof WebGPU === 'undefined' || typeof WebGPU.getJsObject !== 'function') return 0;
			var device = WebGPU.getJsObject(Number(devicePtr));
			var srcTex = WebGPU.getJsObject(Number(texturePtr));
			if (!device || !srcTex) return 0;

			var rt = UEWasmWebXR['ensureMainState']();

			// Path 2: Native XRGPUBinding Direct WebGPU ProjectionLayer (opt-in CVar on browser main thread).
			if (useNativeGpuBinding) {
				if (UEWasmWebXR['tryBindNativeGpuLayer'](rt, device)) {
					rt['gpuLatestTex'] = srcTex;
					rt['gpuLatestWidth'] = width | 0;
					rt['gpuLatestHeight'] = height | 0;
					Atomics.add(u32, base32 + 8, 1);
					return 1;
				}
			}

			// Path 1: Universal OffscreenCanvas WebGPU -> GPU-resident ImageBitmap -> main-thread XRWebGLLayer.
			if (typeof OffscreenCanvas === 'undefined') return 0;
			var isAR = Atomics.load(u32, base32 + 5) !== 0;
			var wantAlpha = isAR ? 'premultiplied' : 'opaque';
			var prefFmt = (typeof navigator !== 'undefined' && navigator['gpu'] && typeof navigator['gpu']['getPreferredCanvasFormat'] === 'function')
				? navigator['gpu']['getPreferredCanvasFormat']()
				: 'bgra8unorm';

			if (!rt['offscreenCanvas'] || rt['offscreenWidth'] !== width || rt['offscreenHeight'] !== height || rt['offscreenDevice'] !== device || rt['offscreenFormat'] !== prefFmt || rt['offscreenAlphaMode'] !== wantAlpha) {
				if (!rt['offscreenCanvas']) {
					rt['offscreenCanvas'] = new OffscreenCanvas(width, height);
					rt['offscreenCtx'] = rt['offscreenCanvas'].getContext('webgpu');
				} else {
					rt['offscreenCanvas'].width = width;
					rt['offscreenCanvas'].height = height;
				}
				if (!rt['offscreenCtx']) return 0;
				rt['offscreenCtx']['configure']({
					'device': device,
					'format': prefFmt,
					'usage': 0x08 | 0x10, // GPUTextureUsage.COPY_DST (0x08) | RENDER_ATTACHMENT (0x10)
					'alphaMode': wantAlpha
				});
				rt['offscreenDevice'] = device;
				rt['offscreenFormat'] = prefFmt;
				rt['offscreenWidth'] = width;
				rt['offscreenHeight'] = height;
				rt['offscreenAlphaMode'] = wantAlpha;
			}

			var dstCanvasTex = rt['offscreenCtx']['getCurrentTexture']();
			var srcBaseFmt = UEWasmWebXR['stripSrgb'](srcTex['format']);
			var encoder = device['createCommandEncoder']({ 'label': 'UE_WebXR_OffscreenBlit' });
			if (srcBaseFmt === prefFmt) {
				encoder['copyTextureToTexture'](
					{ 'texture': srcTex },
					{ 'texture': dstCanvasTex },
					[width, height, 1]
				);
			} else {
				if (!rt['offscreenBlitPipeline'] || rt['offscreenBlitFormat'] !== prefFmt || rt['offscreenBlitDevice'] !== device) {
					var map = new Map();
					rt['offscreenBlitPipeline'] = UEWasmWebXR['ensureBlitPipeline'](device, prefFmt, map);
					rt['offscreenBlitFormat'] = prefFmt;
					rt['offscreenBlitDevice'] = device;
				}
				var srcLinearView = srcTex['createView']({ 'format': srcBaseFmt });
				var dstView = dstCanvasTex['createView']();
				var bg = device['createBindGroup']({
					'layout': rt['offscreenBlitPipeline']['pipeline']['getBindGroupLayout'](0),
					'entries': [
						{ 'binding': 0, 'resource': srcLinearView },
						{ 'binding': 1, 'resource': rt['offscreenBlitPipeline']['sampler'] }
					]
				});
				var pass = encoder['beginRenderPass']({
					'colorAttachments': [{
						'view': dstView,
						'loadOp': 'clear',
						'clearValue': { 'r': 0, 'g': 0, 'b': 0, 'a': isAR ? 0 : 1 },
						'storeOp': 'store'
					}]
				});
				pass['setPipeline'](rt['offscreenBlitPipeline']['pipeline']);
				pass['setBindGroup'](0, bg);
				pass['draw'](3, 1, 0, 0);
				pass['end']();
			}
			device['queue']['submit']([encoder['finish']()]);

			var bitmap = rt['offscreenCanvas']['transferToImageBitmap']();
			UEWasmWebXR['receiveBitmapOnMain'](bitmap);
			Atomics.add(u32, base32 + 8, 1);
			return 1;
		} catch (_) {
			return 0;
		}
	}
});
