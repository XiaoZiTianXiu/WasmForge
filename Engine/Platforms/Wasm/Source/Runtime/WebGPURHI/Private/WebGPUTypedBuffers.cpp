// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// typed buffer views of formats narrower than 32 bits per component.
//
// WebGPU has no typed buffers: ShaderFormatWGSL turns Buffer<T> / RWBuffer<T> into structured buffers of T, so a shader reads
// every component as a 32-bit word. A view of a narrower format (R8G8B8A8_SNORM mesh tangents, FloatRGBA colours, R16F) read
// the packed bytes as floats: garbage (the desktop tier's GPU skin cache made Third Person's character black).
// Such a view binds the buffer's expanded twin instead: one 32-bit word per component, filled from the packed bytes by a
// compute pass whenever the CPU wrote the buffer since the last fill. Typed UAVs of the same format write the twin, so
// writers and readers through typed views agree (the skin cache's output tangents). A GPU copy into the buffer refills the
// twin in the copy's order; copies out of the buffer and readbacks first pack the twin writes not yet packed (a pixel
// shader's); a clear through such a view writes the twin's elements and their packed bytes. A pack writes back only the
// bytes of the view's elements: the words they share with other elements keep those elements' bytes.

#include "WebGPUPrivate.h"
#include "WebGPUBindGroups.h"

// Debug switch: refill every twin from its packed bytes at every bind of a typed view (each bind re-resolves its views), so a
// twin that misses a write shows as a difference with the switch on. The refill runs in a submission of its own, so it sees
// the uploads and earlier submissions, not writes recorded in the command buffer being built
static TAutoConsoleVariable<int32> CVarWebGPUTwinAlwaysExpand(TEXT("r.WebGPU.TwinAlwaysExpand"), 0,
	TEXT("1: typed views of narrow buffer formats refill their expanded copy at every bind (debug; slow)"), ECVF_RenderThreadSafe);

#if !UE_BUILD_SHIPPING
// Test only: makes one create of a buffer mapped at creation fail as when the browser cannot allocate its mapping, to drive
// the out-of-memory stop of both helpers below on the web and natively
static TAutoConsoleVariable<int32> CVarWebGPUTestFailMappedCreate(TEXT("r.WebGPU.Test.FailMappedCreate"), 0,
	TEXT("Test only (not in Shipping). N > 0: fires once, at the N-th buffer created mapped at creation after the value changes to N, ")
	TEXT("which is treated as one that could not be created (out of memory) and ends the program; setting the same value again does ")
	TEXT("not re-arm it. 0: off"), ECVF_Default);
#endif

#if PLATFORM_WASM
#include <emscripten/em_js.h>
// UE-416157: Data's Size bytes into the mapping of a buffer the RHI created mapped at creation, at Offset, as the bindings'
// wgpuBufferWriteMappedRange does, but with the mapped range's length checked before the write. WebKit (iOS, the GPU process
// under memory pressure) can give a buffer mapped at creation a mapping shorter than the range asked for, or an empty one,
// instead of failing the create: the bindings' TypedArray.set then threw a RangeError ("Range consisting of offset and length
// are out of bounds") on the browser main thread, which ended as an escaped exception instead of the out-of-memory stop.
// 1: written; 0: the mapping is short (nothing written; the caller stops as out of memory); -1: getMappedRange threw (nothing
// written; a line with the browser's text is printed first). EM_JS passes pointers and size_t as a BigInt on wasm64, so they
// are made Numbers. No backslashes in this body (EM_JS's JavaScript is a C string literal)
EM_JS(int, WebGPUWriteCreatedMapping, (WGPUBuffer Buffer, size_t Offset, const void* Data, size_t Size), {
	var At = Number(Offset), Bytes = Number(Size), From = Number(Data);
	var Mapped;
	try {
		Mapped = WebGPU.getJsObject(Number(Buffer)).getMappedRange(At, Bytes);
	} catch (Ex) {
		var Text;
		try {
			Text = (Ex && typeof Ex === 'object' && 'message' in Ex) ? String(Ex.name || 'Error') + ': ' + String(Ex.message) : String(Ex);
		} catch (Unprintable) {
			Text = 'an exception that cannot be printed';
		}
		err('WebGPU: getMappedRange(' + At + ', ' + Bytes + ') of a buffer mapped at creation threw: ' + Text);
		return -1;
	}
	var Got = (Mapped && typeof Mapped.byteLength === 'number') ? Mapped.byteLength : 0;
	if (Got < Bytes) {
		err('WebGPU: the browser mapped ' + Got + ' of ' + Bytes + ' bytes at offset ' + At + ' of a buffer mapped at creation (a short mapping: no memory for it)');
		return 0;
	}
	new Uint8Array(Mapped, 0, Bytes).set(HEAPU8.subarray(From, From + Bytes));
	return 1;
});
#endif

namespace UE::WebGPU
{
namespace
{
	enum class EPacked : uint32
	{
		None = 0, RGBA8Unorm, BGRA8Unorm, RGBA8Snorm, RGBA8Uint, R8Unorm, R8Uint, RG8Unorm,
		R16Float, RG16Float, RGBA16Float, R16Uint, R16Sint, RG16Uint, RG16Sint, RGBA16Uint, RGBA16Sint, RGBA16Snorm,
		RGBA16Unorm, RG16Unorm, R16Unorm,
	};

	EPacked PackedKind(EPixelFormat Format)
	{
		switch (Format)
		{
		case PF_R8G8B8A8: return EPacked::RGBA8Unorm;
		case PF_B8G8R8A8: return EPacked::BGRA8Unorm;
		case PF_R8G8B8A8_SNORM: return EPacked::RGBA8Snorm;
		case PF_R8G8B8A8_UINT: return EPacked::RGBA8Uint;
		case PF_G8: case PF_R8: case PF_L8: case PF_A8: return EPacked::R8Unorm;
		case PF_R8_UINT: return EPacked::R8Uint;
		case PF_R8G8: return EPacked::RG8Unorm;
		case PF_R16F: case PF_R16F_FILTER: return EPacked::R16Float;
		case PF_G16R16F: case PF_G16R16F_FILTER: return EPacked::RG16Float;
		case PF_FloatRGBA: return EPacked::RGBA16Float;
		case PF_R16_UINT: return EPacked::R16Uint;
		case PF_R16_SINT: return EPacked::R16Sint;
		case PF_R16G16_UINT: return EPacked::RG16Uint;
		case PF_R16G16_SINT: return EPacked::RG16Sint;
		case PF_R16G16B16A16_UINT: return EPacked::RGBA16Uint;
		case PF_R16G16B16A16_SINT: return EPacked::RGBA16Sint;
		case PF_R16G16B16A16_SNORM: return EPacked::RGBA16Snorm;
		case PF_A16B16G16R16: case PF_R16G16B16A16_UNORM: return EPacked::RGBA16Unorm;
		case PF_G16R16: return EPacked::RG16Unorm;
		case PF_G16: return EPacked::R16Unorm;
		default: return EPacked::None;
		}
	}

	// One invocation per element: decodes element i of the packed words into NumComponents 32-bit words
	const char* ExpandWGSL = R"WGSL(
struct Params { count: u32, kind: u32, comps: u32, srcWord: u32, rowElems: u32, pad0: u32, pad1: u32, pad2: u32 }
@group(0) @binding(0) var<storage, read> src: array<u32>;
@group(0) @binding(1) var<storage, read_write> dst: array<u32>;
@group(0) @binding(2) var<uniform> p: Params;

fn w(i: u32) -> u32 { return src[p.srcWord + i]; }
fn byteAt(i: u32) -> u32 { return extractBits(w(i / 4u), (i % 4u) * 8u, 8u); }
fn halfAt(i: u32) -> u32 { return extractBits(w(i / 2u), (i % 2u) * 16u, 16u); }
fn sext16(v: u32) -> i32 { return bitcast<i32>(v << 16u) >> 16u; }
fn unorm16(v: u32) -> f32 { return f32(v) / 65535.0; }
fn snorm16(v: u32) -> f32 { return max(f32(sext16(v)) / 32767.0, -1.0); }
fn f16(v: u32) -> f32 { return unpack2x16float(v).x; }

@compute @workgroup_size(64)
fn main(@builtin(global_invocation_id) id: vec3<u32>) {
	let i = id.y * p.rowElems + id.x;
	if (i >= p.count) { return; }
	var o = vec4<u32>(0u);
	switch p.kind {
		case 1u: { o = bitcast<vec4<u32>>(unpack4x8unorm(w(i))); }
		case 2u: { o = bitcast<vec4<u32>>(unpack4x8unorm(w(i)).zyxw); }
		case 3u: { o = bitcast<vec4<u32>>(unpack4x8snorm(w(i))); }
		case 4u: { let v = w(i); o = vec4<u32>(extractBits(v, 0u, 8u), extractBits(v, 8u, 8u), extractBits(v, 16u, 8u), extractBits(v, 24u, 8u)); }
		case 5u: { o.x = bitcast<u32>(f32(byteAt(i)) / 255.0); }
		case 6u: { o.x = byteAt(i); }
		case 7u: { let v = halfAt(i); o = vec4<u32>(bitcast<u32>(f32(extractBits(v, 0u, 8u)) / 255.0), bitcast<u32>(f32(extractBits(v, 8u, 8u)) / 255.0), 0u, 0u); }
		case 8u: { o.x = bitcast<u32>(f16(halfAt(i))); }
		case 9u: { o = vec4<u32>(bitcast<vec2<u32>>(unpack2x16float(w(i))), 0u, 0u); }
		case 10u: { o = bitcast<vec4<u32>>(vec4<f32>(unpack2x16float(w(2u * i)), unpack2x16float(w(2u * i + 1u)))); }
		case 11u: { o.x = halfAt(i); }
		case 12u: { o.x = bitcast<u32>(sext16(halfAt(i))); }
		case 13u: { let v = w(i); o = vec4<u32>(extractBits(v, 0u, 16u), extractBits(v, 16u, 16u), 0u, 0u); }
		case 14u: { let v = w(i); o = vec4<u32>(bitcast<u32>(sext16(v & 0xffffu)), bitcast<u32>(sext16(v >> 16u)), 0u, 0u); }
		case 15u: { let a = w(2u * i); let b = w(2u * i + 1u); o = vec4<u32>(a & 0xffffu, a >> 16u, b & 0xffffu, b >> 16u); }
		case 16u: { let a = w(2u * i); let b = w(2u * i + 1u); o = bitcast<vec4<u32>>(vec4<i32>(sext16(a & 0xffffu), sext16(a >> 16u), sext16(b & 0xffffu), sext16(b >> 16u))); }
		case 17u: { let a = w(2u * i); let b = w(2u * i + 1u); o = bitcast<vec4<u32>>(vec4<f32>(snorm16(a & 0xffffu), snorm16(a >> 16u), snorm16(b & 0xffffu), snorm16(b >> 16u))); }
		case 18u: { o = bitcast<vec4<u32>>(vec4<f32>(unpack2x16unorm(w(2u * i)), unpack2x16unorm(w(2u * i + 1u)))); }
		case 19u: { o = bitcast<vec4<u32>>(vec4<f32>(unpack2x16unorm(w(i)), 0.0, 0.0)); }
		case 20u: { o.x = bitcast<u32>(unorm16(halfAt(i))); }
		default: { }
	}
	for (var c = 0u; c < p.comps; c++) { dst[i * p.comps + c] = o[c]; }
}
)WGSL";


	// The reverse, after a dispatch wrote a twin through a typed UAV: the packed buffer gets the twin's values, so a reader of
	// the packed bytes (a vertex stream: the skin cache's output tangents are the passthrough vertex factory's tangent stream)
	// sees them. One invocation per packed word (formats with several elements per word) or per element (the others), from
	// first to count. mode 1 writes only the bytes of elements elemFirst to elemEnd (a view's range: the words it shares with
	// other elements keep their bytes); mode 2 fills those bytes of words first to count with raw0/raw1 (a clear that keeps its
	// bits as they are), without the twin
	const char* PackWGSL = R"WGSL(
struct Params { count: u32, kind: u32, comps: u32, dstWord: u32, rowElems: u32, elems: u32, first: u32, mode: u32,
	elemFirst: u32, elemEnd: u32, raw0: u32, raw1: u32, pad0: u32, pad1: u32, pad2: u32, pad3: u32 }
@group(0) @binding(0) var<storage, read> src: array<u32>;
@group(0) @binding(1) var<storage, read_write> dst: array<u32>;
@group(0) @binding(2) var<uniform> p: Params;

fn f(e: u32, c: u32) -> f32 { if (e >= p.elems) { return 0.0; } return bitcast<f32>(src[e * p.comps + c]); }
fn u(e: u32, c: u32) -> u32 { if (e >= p.elems) { return 0u; } return src[e * p.comps + c]; }
fn v4(e: u32) -> vec4<f32> { return vec4<f32>(f(e, 0u), f(e, 1u), f(e, 2u), f(e, 3u)); }
fn un8(x: f32) -> u32 { return u32(round(clamp(x, 0.0, 1.0) * 255.0)); }
fn un16(x: f32) -> u32 { return u32(round(clamp(x, 0.0, 1.0) * 65535.0)); }
fn sn16(x: f32) -> u32 { return bitcast<u32>(i32(round(clamp(x, -1.0, 1.0) * 32767.0))) & 0xffffu; }
fn h(x: f32) -> u32 { return pack2x16float(vec2<f32>(x, 0.0)) & 0xffffu; }
fn elemBytes() -> u32 {
	switch p.kind {
		case 5u, 6u: { return 1u; }
		case 7u, 8u, 11u, 12u, 20u: { return 2u; }
		case 10u, 15u, 16u, 17u, 18u: { return 8u; }
		default: { return 4u; }
	}
}
fn mask(k: u32) -> u32 {
	if (p.mode == 0u) { return 0xffffffffu; }
	let eb = elemBytes();
	if (eb >= 4u) { let e = (k * 4u) / eb; return select(0u, 0xffffffffu, e >= p.elemFirst && e < p.elemEnd); }
	var m = 0u;
	for (var b = 0u; b < 4u; b = b + eb) {
		let e = (k * 4u + b) / eb;
		if (e >= p.elemFirst && e < p.elemEnd) { m = m | (((1u << (eb * 8u)) - 1u) << (b * 8u)); }
	}
	return m;
}
fn put(j: u32, v: u32) {
	let m = mask(j);
	let i = p.dstWord + j;
	if (m == 0xffffffffu) { dst[i] = v; return; }
	if (m != 0u) { dst[i] = (dst[i] & ~m) | (v & m); }
}

@compute @workgroup_size(64)
fn main(@builtin(global_invocation_id) id: vec3<u32>) {
	let j = p.first + id.y * p.rowElems + id.x;
	if (j >= p.count) { return; }
	if (p.mode == 2u) { put(j, select(p.raw0, p.raw1, (j & 1u) == 1u)); return; }
	switch p.kind {
		case 1u: { put(j, pack4x8unorm(v4(j))); }
		case 2u: { put(j, pack4x8unorm(v4(j).zyxw)); }
		case 3u: { put(j, pack4x8snorm(v4(j))); }
		case 4u: { put(j, (u(j, 0u) & 0xffu) | ((u(j, 1u) & 0xffu) << 8u) | ((u(j, 2u) & 0xffu) << 16u) | ((u(j, 3u) & 0xffu) << 24u)); }
		case 5u: { put(j, un8(f(4u * j, 0u)) | (un8(f(4u * j + 1u, 0u)) << 8u) | (un8(f(4u * j + 2u, 0u)) << 16u) | (un8(f(4u * j + 3u, 0u)) << 24u)); }
		case 6u: { put(j, (u(4u * j, 0u) & 0xffu) | ((u(4u * j + 1u, 0u) & 0xffu) << 8u) | ((u(4u * j + 2u, 0u) & 0xffu) << 16u) | ((u(4u * j + 3u, 0u) & 0xffu) << 24u)); }
		case 7u: { put(j, un8(f(2u * j, 0u)) | (un8(f(2u * j, 1u)) << 8u) | (un8(f(2u * j + 1u, 0u)) << 16u) | (un8(f(2u * j + 1u, 1u)) << 24u)); }
		case 8u: { put(j, h(f(2u * j, 0u)) | (h(f(2u * j + 1u, 0u)) << 16u)); }
		case 9u: { put(j, pack2x16float(vec2<f32>(f(j, 0u), f(j, 1u)))); }
		case 10u: { put(2u * j, pack2x16float(vec2<f32>(f(j, 0u), f(j, 1u)))); put(2u * j + 1u, pack2x16float(vec2<f32>(f(j, 2u), f(j, 3u)))); }
		case 11u, 12u: { put(j, (u(2u * j, 0u) & 0xffffu) | ((u(2u * j + 1u, 0u) & 0xffffu) << 16u)); }
		case 13u, 14u: { put(j, (u(j, 0u) & 0xffffu) | ((u(j, 1u) & 0xffffu) << 16u)); }
		case 15u, 16u: { put(2u * j, (u(j, 0u) & 0xffffu) | ((u(j, 1u) & 0xffffu) << 16u)); put(2u * j + 1u, (u(j, 2u) & 0xffffu) | ((u(j, 3u) & 0xffffu) << 16u)); }
		case 17u: { put(2u * j, sn16(f(j, 0u)) | (sn16(f(j, 1u)) << 16u)); put(2u * j + 1u, sn16(f(j, 2u)) | (sn16(f(j, 3u)) << 16u)); }
		case 18u: { put(2u * j, un16(f(j, 0u)) | (un16(f(j, 1u)) << 16u)); put(2u * j + 1u, un16(f(j, 2u)) | (un16(f(j, 3u)) << 16u)); }
		case 19u: { put(j, un16(f(j, 0u)) | (un16(f(j, 1u)) << 16u)); }
		case 20u: { put(j, un16(f(2u * j, 0u)) | (un16(f(2u * j + 1u, 0u)) << 16u)); }
		default: { }
	}
}
)WGSL";

	struct FExpander
	{
		WGPUComputePipeline Pipeline = nullptr;
		WGPUBindGroupLayout Layout = nullptr;
		WGPUBuffer Params = nullptr;
		WGPUComputePipeline PackPipeline = nullptr;
		WGPUBindGroupLayout PackLayout = nullptr;
	};

	WGPUComputePipeline MakePipeline(const char* Source, const char* Label, WGPUBindGroupLayout& OutLayout)
	{
		WGPUShaderSourceWGSL Code = WGPU_SHADER_SOURCE_WGSL_INIT;
		Code.code = WebGPUString(Source);
		WGPUShaderModuleDescriptor ModuleDesc = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
		ModuleDesc.nextInChain = &Code.chain;
		WGPUShaderModule Module = wgpuDeviceCreateShaderModule(GWebGPU.Device, &ModuleDesc);
		WGPUComputePipelineDescriptor Desc = WGPU_COMPUTE_PIPELINE_DESCRIPTOR_INIT;
		Desc.label = WebGPUString(Label);
		Desc.compute.module = Module;
		Desc.compute.entryPoint = WebGPUString("main");
		WGPUComputePipeline Pipeline = wgpuDeviceCreateComputePipeline(GWebGPU.Device, &Desc);
		OutLayout = wgpuComputePipelineGetBindGroupLayout(Pipeline, 0);
		wgpuShaderModuleRelease(Module);
		return Pipeline;
	}

	FExpander& Expander()
	{
		static FExpander E;
		if (!E.Pipeline)
		{
			E.Pipeline = MakePipeline(ExpandWGSL, "UE59TypedBufferExpand", E.Layout);
			E.PackPipeline = MakePipeline(PackWGSL, "UE59TypedBufferPack", E.PackLayout);
			WGPUBufferDescriptor ParamsDesc = WGPU_BUFFER_DESCRIPTOR_INIT;
			ParamsDesc.label = WebGPUString("UE59TypedBufferExpandParams");
			ParamsDesc.size = 32;
			ParamsDesc.usage = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
			E.Params = wgpuDeviceCreateBuffer(GWebGPU.Device, &ParamsDesc);
		}
		return E;
	}

	/** Fills Buffer's twin from its packed bytes in a command buffer of its own, submitted now: after every queue write so far
	 *  (the uploads) and before the command buffer being recorded (the draws and dispatches that read the twin). With
	 *  InEncoder (no pass open), recorded there instead, after an in-order upload */
	void Expand(FWebGPUBuffer* Buffer, EPacked Kind, uint32 Comps, uint32 BlockBytes, WGPUCommandEncoder InEncoder = nullptr)
	{
		const uint64 Base = Buffer->bArena ? Buffer->ArenaOffset : 0;
		const uint64 BoundStart = Base & ~uint64(255);
		const uint64 PackedBytes = Align(uint64(Buffer->GetSize()), 4);
		const uint32 Count = uint32(uint64(Buffer->GetSize()) / BlockBytes);
		if (Count == 0)
		{
			return;
		}
		FExpander& E = Expander();
		const uint32 RowElems = 64 * 65535;
		const uint32 Params[8] = { Count, uint32(Kind), Comps, uint32((Base - BoundStart) / 4), RowElems, 0, 0, 0 };
		WGPUBuffer ParamsBuffer = E.Params;
		if (InEncoder)
		{
			// in the encoder's order: a parameter buffer of its own (a queue write to the shared one would land first), written
			// without the web bindings' wasm-heap copy of the mapping
			ParamsBuffer = WebGPUCreateBufferWithData(WGPUBufferUsage_Uniform, 32, 0, Params, sizeof(Params));
		}
		else
		{
			wgpuQueueWriteBuffer(GWebGPU.Queue, E.Params, 0, Params, sizeof(Params));
		}
		WGPUBindGroupEntry Entries[3] = { WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT };
		Entries[0].binding = 0; Entries[0].buffer = Buffer->Buffer; Entries[0].offset = BoundStart; Entries[0].size = Align(Base - BoundStart + PackedBytes, 4);
		Entries[1].binding = 1; Entries[1].buffer = Buffer->Expanded; Entries[1].offset = 0; Entries[1].size = Buffer->ExpandedSize;
		Entries[2].binding = 2; Entries[2].buffer = ParamsBuffer; Entries[2].offset = 0; Entries[2].size = 32;
		WGPUBindGroupDescriptor GroupDesc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
		GroupDesc.layout = E.Layout;
		GroupDesc.entryCount = 3;
		GroupDesc.entries = Entries;
		WGPUBindGroup Group = wgpuDeviceCreateBindGroup(GWebGPU.Device, &GroupDesc);
		WGPUCommandEncoder Encoder = InEncoder ? InEncoder : wgpuDeviceCreateCommandEncoder(GWebGPU.Device, nullptr);
		WGPUComputePassEncoder Pass = wgpuCommandEncoderBeginComputePass(Encoder, nullptr);
		wgpuComputePassEncoderSetPipeline(Pass, E.Pipeline);
		wgpuComputePassEncoderSetBindGroup(Pass, 0, Group, 0, nullptr);
		const uint32 Groups = (Count + 63) / 64;
		wgpuComputePassEncoderDispatchWorkgroups(Pass, FMath::Min<uint32>(Groups, 65535), (Count + RowElems - 1) / RowElems, 1);
		wgpuComputePassEncoderEnd(Pass);
		wgpuComputePassEncoderRelease(Pass);
		if (!InEncoder)
		{
			WGPUCommandBuffer Commands = wgpuCommandEncoderFinish(Encoder, nullptr);
			wgpuQueueSubmit(GWebGPU.Queue, 1, &Commands);
			wgpuCommandBufferRelease(Commands);
			wgpuCommandEncoderRelease(Encoder);
		}
		else
		{
			wgpuBufferRelease(ParamsBuffer);   // the encoder keeps it until the pass ran
		}
		wgpuBindGroupRelease(Group);
	}

	/** What one pack dispatch writes. First to End (End 0: to the buffer's end) are pack units: packed words for formats with
	 *  several elements per word, else elements. Mode 0 writes every byte of them; 1 only the bytes of elements ElemFirst to
	 *  ElemEnd; 2 fills those bytes with Raw (alternating for 8-byte elements) instead of packing the twin, and First and End
	 *  are packed words */
	struct FPackRange
	{
		uint32 First = 0;
		uint32 End = 0;
		uint32 Mode = 0;
		uint32 ElemFirst = 0;
		uint32 ElemEnd = 0;
		uint32 Raw[2] = { 0, 0 };
	};

	/** The pack of elements FirstElem to EndElem only: the words they share with other elements keep those elements' bytes */
	FPackRange ElementRange(EPixelFormat Format, uint64 FirstElem, uint64 EndElem)
	{
		const uint64 BlockBytes = GPixelFormats[Format].BlockBytes;
		FPackRange Range;
		Range.First = BlockBytes < 4 ? uint32(FirstElem * BlockBytes / 4) : uint32(FirstElem);
		Range.End = BlockBytes < 4 ? uint32((EndElem * BlockBytes + 3) / 4) : uint32(EndElem);
		Range.Mode = 1;
		Range.ElemFirst = uint32(FirstElem);
		Range.ElemEnd = uint32(EndElem);
		return Range;
	}

	/** Packs Buffer's twin (of Format) into its packed bytes as Range says, in Pass. Returns the elements of the buffer */
	uint32 DispatchPack(WGPUComputePassEncoder Pass, FWebGPUBuffer* Buffer, EPixelFormat Format, const FPackRange& Range = FPackRange())
	{
		FExpander& E = Expander();
		const EPacked Kind = PackedKind(Format);
		const uint32 BlockBytes = GPixelFormats[Format].BlockBytes;
		const uint32 Comps = GPixelFormats[Format].NumComponents;
		const uint32 Elems = uint32(uint64(Buffer->GetSize()) / BlockBytes);
		const uint32 Words = uint32(Align(uint64(Buffer->GetSize()), 4) / 4);
		// several elements per packed word (8-bit and single 16-bit formats): one invocation per word, else per element
		const uint32 Units = (BlockBytes < 4 || Range.Mode == 2) ? Words : Elems;
		const uint32 Count = FMath::Min(Range.End ? Range.End : ~0u, Units);
		if (Count <= Range.First)
		{
			return Elems;
		}
		const uint64 Base = Buffer->bArena ? Buffer->ArenaOffset : 0;
		const uint64 BoundStart = Base & ~uint64(255);
		const uint32 RowElems = 64 * 65535;
		const uint32 Values[16] = { Count, uint32(Kind), Comps, uint32((Base - BoundStart) / 4), RowElems, Elems, Range.First, Range.Mode,
			Range.ElemFirst, Range.ElemEnd, Range.Raw[0], Range.Raw[1], 0, 0, 0, 0 };
		// written without the web bindings' wasm-heap copy of the mapping
		WGPUBuffer Params = WebGPUCreateBufferWithData(WGPUBufferUsage_Uniform, 64, 0, Values, sizeof(Values));
		WGPUBindGroupEntry Entries[3] = { WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT };
		Entries[0].binding = 0; Entries[0].buffer = Buffer->Expanded; Entries[0].offset = 0; Entries[0].size = Buffer->ExpandedSize;
		Entries[1].binding = 1; Entries[1].buffer = Buffer->Buffer; Entries[1].offset = BoundStart; Entries[1].size = Base - BoundStart + uint64(Words) * 4;
		Entries[2].binding = 2; Entries[2].buffer = Params; Entries[2].offset = 0; Entries[2].size = 64;
		WGPUBindGroupDescriptor GroupDesc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
		GroupDesc.layout = E.PackLayout;
		GroupDesc.entryCount = 3;
		GroupDesc.entries = Entries;
		WGPUBindGroup Group = wgpuDeviceCreateBindGroup(GWebGPU.Device, &GroupDesc);
		wgpuComputePassEncoderSetBindGroup(Pass, 0, Group, 0, nullptr);
		const uint32 Invocations = Count - Range.First;
		wgpuComputePassEncoderDispatchWorkgroups(Pass, FMath::Min<uint32>((Invocations + 63) / 64, 65535), (Invocations + RowElems - 1) / RowElems, 1);
		wgpuBindGroupRelease(Group);
		wgpuBufferRelease(Params);   // the encoder keeps both until the pass ran
		return Elems;
	}

	/** The twin's words (one per component, as the expand shader decodes them) for a clear value of a narrow format (D3D
	 *  semantics, as RHITests checks them): a uint clear saturates to an unsigned format's range and clamps a signed one, and
	 *  writes the low bits of a float or normalized format; a float clear converts (to half toward zero, scale and round to
	 *  normalized, truncate and clamp to integers) */
	enum class EType { Unorm, Snorm, Uint, Sint, Half };

	/** The component type of a narrow format and its bits per component */
	EType ComponentType(EPacked Kind, uint32& OutBits)
	{
		switch (Kind)
		{
		case EPacked::RGBA8Unorm: case EPacked::BGRA8Unorm: case EPacked::R8Unorm: case EPacked::RG8Unorm: OutBits = 8; return EType::Unorm;
		case EPacked::RGBA8Snorm: OutBits = 8; return EType::Snorm;
		case EPacked::RGBA8Uint: case EPacked::R8Uint: OutBits = 8; return EType::Uint;
		case EPacked::R16Float: case EPacked::RG16Float: case EPacked::RGBA16Float: OutBits = 16; return EType::Half;
		case EPacked::R16Uint: case EPacked::RG16Uint: case EPacked::RGBA16Uint: OutBits = 16; return EType::Uint;
		case EPacked::R16Sint: case EPacked::RG16Sint: case EPacked::RGBA16Sint: OutBits = 16; return EType::Sint;
		case EPacked::RGBA16Snorm: OutBits = 16; return EType::Snorm;
		default: OutBits = 16; return EType::Unorm;   // RGBA16Unorm, RG16Unorm, R16Unorm
		}
	}

	/** Clears whose packed bytes are written as they are, not re-encoded from the twin: a uint clear of a normalized or half
	 *  format (each value's low bits, D3D), and any clear of a half format (the bits of the half it converts to: a re-encode
	 *  of a subnormal half from the twin's float is not exact everywhere) */
	bool ClearWritesRawBits(EPacked Kind, bool bFloat)
	{
		uint32 Bits = 0;
		const EType Type = ComponentType(Kind, Bits);
		return Type == EType::Half || (!bFloat && Type != EType::Uint && Type != EType::Sint);
	}

	/** The packed bytes of one element for a raw-bits clear: each component's low bits, in the format's memory order */
	void RawClearElement(EPacked Kind, uint32 Comps, const uint32 (&Values)[4], uint8 (&Out)[8])
	{
		uint32 Bits = 0;
		ComponentType(Kind, Bits);
		const uint32 Mask = (1u << Bits) - 1;
		FMemory::Memzero(Out, sizeof(Out));
		for (uint32 C = 0; C < Comps && C < 4; ++C)
		{
			const uint32 Position = Kind == EPacked::BGRA8Unorm ? (C == 3 ? 3 : 2 - C) : C;   // B, G, R, A in memory
			const uint32 Value = Values[C] & Mask;
			for (uint32 Byte = 0; Byte < Bits / 8; ++Byte)
			{
				Out[Position * (Bits / 8) + Byte] = uint8(Value >> (8 * Byte));
			}
		}
	}

	/** A float as a half, rounded toward zero as D3D clears do (RHITests: 0.8499 is 0x3acc), subnormal halves included;
	 *  beyond the half range the largest finite half, infinities stay infinite and NaNs stay (quiet) NaNs */
	uint16 HalfTowardZero(float F)
	{
		const uint32 Bits = FMath::AsUInt(F);
		const uint32 Sign = (Bits >> 16) & 0x8000;
		const uint32 Exponent = (Bits >> 23) & 0xff;
		const uint32 Mantissa = Bits & 0x7fffff;
		if (Exponent == 0xff)
		{
			return uint16(Sign | 0x7c00 | (Mantissa ? 0x200 | (Mantissa >> 13) : 0));
		}
		const int32 HalfExponent = int32(Exponent) - 127 + 15;
		if (HalfExponent >= 31)
		{
			return uint16(Sign | 0x7bff);
		}
		if (HalfExponent <= 0)
		{
			// subnormal half: the mantissa with its hidden bit, shifted down and truncated
			return HalfExponent < -10 || Exponent == 0 ? uint16(Sign) : uint16(Sign | ((Mantissa | 0x800000) >> (14 - HalfExponent)));
		}
		return uint16(Sign | (uint32(HalfExponent) << 10) | (Mantissa >> 13));
	}

	void TwinClearWords(EPacked Kind, const uint32 (&Values)[4], bool bFloat, uint32 (&Out)[4])
	{
		uint32 Bits = 8;
		const EType Type = ComponentType(Kind, Bits);
		const uint32 Mask = (1u << Bits) - 1;
		const int64 SignedMax = (int64(1) << (Bits - 1)) - 1;
		for (int32 C = 0; C < 4; ++C)
		{
			const float F = FMath::AsFloat(Values[C]);
			switch (Type)
			{
			case EType::Unorm:
			{
				const uint32 V = bFloat ? uint32(FMath::RoundToInt(FMath::Clamp(F, 0.0f, 1.0f) * float(Mask))) : (Values[C] & Mask);
				Out[C] = FMath::AsUInt(float(V) / float(Mask));
				break;
			}
			case EType::Snorm:
			{
				int64 V = 0;
				if (bFloat)
				{
					V = FMath::RoundToInt(FMath::Clamp(F, -1.0f, 1.0f) * float(SignedMax));
				}
				else
				{
					const uint32 Low = Values[C] & Mask;
					V = (Low & (1u << (Bits - 1))) ? int64(Low) - int64(Mask) - 1 : int64(Low);
				}
				Out[C] = FMath::AsUInt(FMath::Max(float(V) / float(SignedMax), -1.0f));
				break;
			}
			case EType::Uint:
				Out[C] = bFloat ? uint32(FMath::Clamp<int64>(FMath::TruncToInt64(FMath::Clamp(F, -1.0f, 4294967040.0f)), 0, Mask)) : FMath::Min(Values[C], Mask);
				break;
			case EType::Sint:
			{
				const int64 V = bFloat ? FMath::TruncToInt64(FMath::Clamp(F, -2147483648.0f, 2147483520.0f)) : int64(int32(Values[C]));
				Out[C] = uint32(int32(FMath::Clamp<int64>(V, -SignedMax - 1, SignedMax)));
				break;
			}
			case EType::Half:
			{
				FFloat16 Half;
				Half.Encoded = bFloat ? HalfTowardZero(F) : uint16(Values[C]);
				Out[C] = FMath::AsUInt(Half.GetFloat());
				break;
			}
			}
		}
	}
}

bool WebGPUFormatUsesTwin(EPixelFormat Format)
{
	return PackedKind(Format) != EPacked::None;
}

bool WebGPUExpandedTypedView(FWebGPUBuffer* Buffer, EPixelFormat Format, uint64 OffsetInBytes, uint64 SizeInBytes,
	WGPUBuffer& OutBuffer, uint64& OutOffset, uint64& OutSize, WGPUCommandEncoder InOrder)
{
	const EPacked Kind = PackedKind(Format);
	if (Kind == EPacked::None || !Buffer || !Buffer->Buffer)
	{
		return false;
	}
	const uint32 BlockBytes = GPixelFormats[Format].BlockBytes;
	const uint32 Comps = GPixelFormats[Format].NumComponents;
	const uint64 Count = uint64(Buffer->GetSize()) / BlockBytes;
	const uint64 Needed = FMath::Max<uint64>(Count * Comps * 4, 16);
	if (Needed > GWebGPU.Limits.maxStorageBufferBindingSize)
	{
		static int32 Logged = 0;
		if (Logged++ < 8)
		{
			UE_LOGF(LogWebGPU, Warning, "Typed view of %ls on %ls: its expanded size %llu exceeds the storage binding limit; read as 32-bit words",
				GPixelFormats[Format].Name, *Buffer->GetName().ToString(), (unsigned long long)Needed);
		}
		return false;
	}
	if (Buffer->Expanded && (Buffer->ExpandedFormat != uint8(Format) || Buffer->ExpandedSize < Needed))
	{
		ForgetBindGroupsUsing(Buffer->Expanded);
		WebGPUDeferDestroy(Buffer->Expanded);
		Buffer->Expanded = nullptr;
	}
	if (!Buffer->Expanded)
	{
		WGPUBufferDescriptor Desc = WGPU_BUFFER_DESCRIPTOR_INIT;
		const FAnsiString Label(TCHAR_TO_ANSI(*(Buffer->GetName().ToString() + TEXT(" (expanded)"))));
		Desc.label = WebGPUString(*Label);
		Desc.size = Needed;
		Desc.usage = WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst | WGPUBufferUsage_CopySrc;
		Buffer->Expanded = wgpuDeviceCreateBuffer(GWebGPU.Device, &Desc);
		Buffer->ExpandedSize = Needed;
		Buffer->ExpandedFormat = uint8(Format);
		Buffer->ExpandedGeneration = Buffer->WriteGeneration - 1;
		static int32 Logged = 0;
		if (Logged++ < 16)
		{
			UE_LOGF(LogWebGPU, Display, "Typed view of %ls on %ls reads an expanded copy (%llu -> %llu bytes; WebGPU has no typed buffers)",
				GPixelFormats[Format].Name, *Buffer->GetName().ToString(), (unsigned long long)Buffer->GetSize(), (unsigned long long)Needed);
		}
	}
	// not while typed UAV writes wait to be packed: the refill reads the packed bytes and would drop them
	const bool bAlwaysExpand = CVarWebGPUTwinAlwaysExpand.GetValueOnAnyThread() != 0 && !WebGPUHasTwinWrites();
	if (Buffer->ExpandedGeneration != Buffer->WriteGeneration || bAlwaysExpand)
	{
		Expand(Buffer, Kind, Comps, BlockBytes, InOrder);
		Buffer->ExpandedGeneration = Buffer->WriteGeneration;
		if (bAlwaysExpand)
		{
			BumpBindings();   // the next draw or dispatch resolves its views again, so it refills too
		}
	}
	const uint64 Stride = uint64(Comps) * 4;
	OutBuffer = Buffer->Expanded;
	OutOffset = OffsetInBytes / BlockBytes * Stride;
	OutSize = FMath::Min<uint64>(FMath::Max<uint64>(SizeInBytes / BlockBytes * Stride, 16), Buffer->ExpandedSize - FMath::Min(OutOffset, Buffer->ExpandedSize));
	return true;
}

namespace
{
	/** A typed UAV view that wrote a twin: its elements FirstElem to EndElem are what the pack writes back */
	struct FTwinWrite { TRefCountPtr<FWebGPUBuffer> Buffer; EPixelFormat Format; uint64 FirstElem; uint64 EndElem; };
	TArray<FTwinWrite> GTwinWrites;   // executor
}

void WebGPUNoteTwinWrite(FWebGPUBuffer* Buffer, EPixelFormat Format, uint64 OffsetInBytes, uint64 SizeInBytes)
{
	const uint64 BlockBytes = GPixelFormats[Format].BlockBytes;
	const uint64 Elems = uint64(Buffer->GetSize()) / BlockBytes;
	const uint64 FirstElem = FMath::Min(OffsetInBytes / BlockBytes, Elems);
	const uint64 EndElem = FMath::Min(SizeInBytes == ~uint64(0) ? Elems : (OffsetInBytes + SizeInBytes) / BlockBytes, Elems);
	for (const FTwinWrite& Write : GTwinWrites)
	{
		if (Write.Buffer.GetReference() == Buffer && Write.Format == Format && Write.FirstElem == FirstElem && Write.EndElem == EndElem)
		{
			return;
		}
	}
	GTwinWrites.Add({ TRefCountPtr<FWebGPUBuffer>(Buffer), Format, FirstElem, EndElem });
}

bool WebGPUHasTwinWrites()
{
	return !GTwinWrites.IsEmpty();
}

void WebGPUPackTwinWrites(WGPUCommandEncoder Encoder)
{
	if (GTwinWrites.IsEmpty() || !Encoder)
	{
		GTwinWrites.Reset();
		return;
	}
	FExpander& E = Expander();
	WGPUComputePassDescriptor PassDesc = WGPU_COMPUTE_PASS_DESCRIPTOR_INIT;
	PassDesc.label = WebGPUString("UE59TypedBufferPack");
	WGPUComputePassEncoder Pass = wgpuCommandEncoderBeginComputePass(Encoder, &PassDesc);
	wgpuComputePassEncoderSetPipeline(Pass, E.PackPipeline);
	for (const FTwinWrite& Write : GTwinWrites)
	{
		FWebGPUBuffer* Buffer = Write.Buffer.GetReference();
		if (!Buffer || !Buffer->Expanded || Buffer->ExpandedFormat != uint8(Write.Format) || PackedKind(Write.Format) == EPacked::None || !Buffer->Buffer)
		{
			continue;
		}
		// only the view's elements: the rest of the buffer keeps its bytes (a re-encode through the twin can change bit patterns
		// with no exact twin value, such as a raw-cleared most negative SNORM or a half NaN payload)
		DispatchPack(Pass, Buffer, Write.Format, ElementRange(Write.Format, Write.FirstElem, Write.EndElem));
		static int32 Logged = 0;
		if (Logged++ < 8)
		{
			UE_LOGF(LogWebGPU, Display, "Typed UAV writes of %ls on %ls packed back from the expanded copy (elements %llu to %llu)",
				GPixelFormats[Write.Format].Name, *Buffer->GetName().ToString(), (unsigned long long)Write.FirstElem, (unsigned long long)Write.EndElem);
		}
	}
	wgpuComputePassEncoderEnd(Pass);
	wgpuComputePassEncoderRelease(Pass);
	GTwinWrites.Reset();
}

void WebGPURefillTwinInOrder(FWebGPUBuffer* Buffer, WGPUCommandEncoder Encoder)
{
	if (!Buffer || !Buffer->Buffer || !Encoder)
	{
		return;
	}
	// a buffer with a narrow typed view gets its twin now, made and filled in Encoder's order: made at its first bind instead,
	// it would be filled in a submission of its own that runs before this command buffer, from the bytes before this write,
	// and keep them (the distance field brick uploads: an 8-bit view of a buffer re-locked every frame lost their first bricks)
	if (!Buffer->Expanded && Buffer->TwinFormatHint)
	{
		WGPUBuffer Twin = nullptr;
		uint64 TwinOffset = 0, TwinSize = 0;
		WebGPUExpandedTypedView(Buffer, EPixelFormat(Buffer->TwinFormatHint), 0, Buffer->GetSize(), Twin, TwinOffset, TwinSize, Encoder);
		return;
	}
	// the twin refills right after the write, in the same order (a refill at the next bind would run before it)
	if (Buffer->Expanded)
	{
		const EPixelFormat Format = EPixelFormat(Buffer->ExpandedFormat);
		Expand(Buffer, PackedKind(Format), GPixelFormats[Format].NumComponents, GPixelFormats[Format].BlockBytes, Encoder);
		Buffer->ExpandedGeneration = Buffer->WriteGeneration;
	}
}

// The mapped-at-creation writes below (WriteCreatedMapping: wgpuBufferWriteMappedRange's write with the mapped length checked)
// use ranges that must start at a multiple of 8, be a multiple of 4 long and not overlap another range of the mapping; WebGPU
// zero-fills a buffer mapped at creation

/** A buffer mapped at creation must be a multiple of 4 bytes (WebGPU refuses others: the browser throws a RangeError and the
 *  create returns no buffer), and these helpers take no empty buffer. Checked in every configuration, so that no buffer can
 *  only mean that the mapping could not be allocated: a wrong size is a programming error, not out of memory */
static void CheckMappedAtCreationSize(uint64 Size)
{
	if (Size == 0 || Size % 4 != 0)
	{
		LowLevelFatalError(TEXT("WebGPU: a buffer mapped at creation of %llu bytes (it must be a non-zero multiple of 4)"), Size);
	}
}

/** Test only (r.WebGPU.Test.FailMappedCreate): true for the create the test picked, after releasing the real Buffer, so the
 *  caller stops as when the browser could not allocate the mapping. Executor only. Always false in Shipping */
static bool TestFailsMappedCreate(WGPUBuffer& Buffer)
{
#if !UE_BUILD_SHIPPING
	static int32 Armed = 0, Seen = 0;
	const int32 Nth = CVarWebGPUTestFailMappedCreate.GetValueOnAnyThread();
	if (Nth != Armed)
	{
		Armed = Nth;
		Seen = 0;
	}
	if (Armed > 0 && Seen >= 0 && ++Seen == Armed)
	{
		Seen = -1;   // fired: off until the value changes
		wgpuBufferRelease(Buffer);
		Buffer = nullptr;
		return true;
	}
#endif
	return false;
}

/** Size bytes of Data into the mapping of Buffer, a buffer of BufferSize bytes this file created mapped at creation, at Offset
 *  (UE-416157). A mapping shorter than the range (or none: the browser could not back it) is the same failure as a create that
 *  returned no buffer, so the program stops as out of memory (WebGPUBufferOutOfMemory), before anything is written; a write
 *  the browser refuses otherwise is a fatal error. The range follows wgpuBufferWriteMappedRange's rules (see above) */
static void WriteCreatedMapping(WGPUBuffer Buffer, uint64 BufferSize, uint64 Offset, const void* Data, uint64 Size)
{
#if PLATFORM_WASM
	const int Written = WebGPUWriteCreatedMapping(Buffer, size_t(Offset), Data, size_t(Size));
	if (Written == 0)
	{
		WebGPUBufferOutOfMemory(BufferSize);
	}
#else
	const int Written = wgpuBufferWriteMappedRange(Buffer, size_t(Offset), Data, size_t(Size)) == WGPUStatus_Success ? 1 : -1;
#endif
	if (Written != 1)
	{
		LowLevelFatalError(TEXT("WebGPU: writing %llu bytes at offset %llu of a buffer mapped at creation (%llu bytes) failed"),
			(unsigned long long)Size, (unsigned long long)Offset, (unsigned long long)BufferSize);
	}
}

WGPUBuffer WebGPUCreateBufferWithData(WGPUBufferUsage Usage, uint64 Size, uint64 DataOffset, const void* Data, uint64 DataSize)
{
	CheckMappedAtCreationSize(Size);
	check(DataOffset + DataSize <= Size && (Size <= 16 || (DataOffset <= 8 && DataOffset + DataSize + 8 >= Size)));
	WGPUBufferDescriptor Desc = WGPU_BUFFER_DESCRIPTOR_INIT;
	Desc.size = Size;
	Desc.usage = Usage;
	Desc.mappedAtCreation = true;
	WGPUBuffer Buffer = wgpuDeviceCreateBuffer(GWebGPU.Device, &Desc);
	if (!Buffer || TestFailsMappedCreate(Buffer))
	{
		WebGPUBufferOutOfMemory(Size);
	}
	const uint8* Bytes = static_cast<const uint8*>(Data);
	if (DataOffset == 0 && DataSize == Size)
	{
		WriteCreatedMapping(Buffer, Size, 0, Bytes, Size);
	}
	else
	{
		// an image of [Begin, End) of the buffer: zeros with the data's bytes in it
		auto WriteImage = [Buffer, Size, Bytes, DataOffset, DataSize](uint64 Begin, uint64 End)
		{
			uint8 Image[16] = {};
			const uint64 From = FMath::Max(Begin, DataOffset), To = FMath::Min(End, DataOffset + DataSize);
			if (From < To)
			{
				FMemory::Memcpy(Image + (From - Begin), Bytes + (From - DataOffset), size_t(To - From));
			}
			WriteCreatedMapping(Buffer, Size, Begin, Image, End - Begin);
		};
		if (Size <= 16)
		{
			WriteImage(0, Size);
		}
		else
		{
			// a head [0, 8) and a tail of 8 or 12 bytes from images, the body between them straight from Data
			const uint64 TailStart = (Size - 8) & ~uint64(7);
			WriteImage(0, 8);
			if (TailStart > 8)
			{
				WriteCreatedMapping(Buffer, Size, 8, Bytes + (8 - DataOffset), TailStart - 8);
			}
			WriteImage(TailStart, Size);
		}
	}
	wgpuBufferUnmap(Buffer);
	return Buffer;
}

WGPUBuffer WebGPUCreateBufferWithPattern(WGPUBufferUsage Usage, uint64 Size, const void* Pattern, uint32 PatternBytes, uint32 RowBytes, uint32 RowPitch)
{
	CheckMappedAtCreationSize(Size);
	check(PatternBytes >= 1 && PatternBytes <= 16 && (PatternBytes <= 4 ? 4 % PatternBytes == 0 : PatternBytes % 4 == 0)
		&& (RowPitch == 0 || (RowPitch % 256 == 0 && RowBytes <= RowPitch)));
	WGPUBufferDescriptor Desc = WGPU_BUFFER_DESCRIPTOR_INIT;
	Desc.size = Size;
	Desc.usage = Usage;
	Desc.mappedAtCreation = true;
	WGPUBuffer Buffer = wgpuDeviceCreateBuffer(GWebGPU.Device, &Desc);
	if (!Buffer || TestFailsMappedCreate(Buffer))
	{
		WebGPUBufferOutOfMemory(Size);
	}
	// One image of the pattern, cached between calls (static: only the executor writes buffers), its length a multiple of
	// 8 and of the pattern's period (4, 8, 12 or 16 bytes once repeated to whole words), so every write starts in phase. A
	// call fills only as much of the image as it writes (one unit, then doubling copies) and extends it later when a larger
	// fill needs more; 256 KiB keeps a 32 MiB fill at 128 writes
	static uint8 Image[256 * 1024];
	static uint8 ImagePattern[16];
	static uint32 ImagePatternBytes = 0, ImageValid = 0;
	const uint32 Period = PatternBytes <= 4 ? 4u : PatternBytes;
	const uint32 Unit = Period % 8 == 0 ? Period : Period * 2;
	const uint32 ImageBytes = uint32(sizeof(Image)) / Unit * Unit;
	// Rows start at multiples of 256: when the period divides 256 every row starts in phase, so the whole buffer is filled
	// in one run (the rows' padding holds pattern bytes the copy never reads); otherwise each row is filled from its start
	const bool bByRow = RowPitch != 0 && 256 % Period != 0;
	const uint64 Needed = bByRow ? Align(uint64(RowBytes), uint64(4)) : Size;
	const uint32 Want = uint32(FMath::Min<uint64>(ImageBytes, AlignArbitrary(Needed, uint64(Unit))));   // Unit can be 24
	if (ImagePatternBytes != PatternBytes || FMemory::Memcmp(ImagePattern, Pattern, PatternBytes) != 0)
	{
		for (uint32 At = 0; At < Unit; ++At)
		{
			Image[At] = static_cast<const uint8*>(Pattern)[At % PatternBytes];
		}
		FMemory::Memcpy(ImagePattern, Pattern, PatternBytes);
		ImagePatternBytes = PatternBytes;
		ImageValid = Unit;
	}
	while (ImageValid < Want)
	{
		const uint32 Copy = FMath::Min(ImageValid, Want - ImageValid);   // whole units: both are multiples of Unit
		FMemory::Memcpy(Image + ImageValid, Image, Copy);
		ImageValid += Copy;
	}
	// [Begin, Begin + Bytes) of the pattern, Begin in phase, Bytes rounded up to 4 (the round-up stays in a row's padding)
	const uint32 Step = ImageValid;
	auto Fill = [Buffer, Size, Step](uint64 Begin, uint64 Bytes)
	{
		for (uint64 Done = 0; Done < Bytes; Done += Step)
		{
			const uint64 Chunk = FMath::Min<uint64>(Step, Align(Bytes - Done, uint64(4)));
			WriteCreatedMapping(Buffer, Size, Begin + Done, Image, Chunk);
		}
	};
	if (!bByRow)
	{
		Fill(0, Size);
	}
	else
	{
		for (uint64 Row = 0; Row + RowPitch <= Size; Row += RowPitch)
		{
			Fill(Row, RowBytes);
		}
	}
	wgpuBufferUnmap(Buffer);
	return Buffer;
}

namespace
{
	/** The edge words of a sub-word write (WebGPUCopyWordsInOrder): t[0], t[1] the destination's first and last word (copied
	 *  in), t[2], t[3] the written image's, t[4], t[5] the masks of the written bytes; the merged words go to t[0], t[1] */
	const char* MergeWordsWGSL = R"WGSL(
@group(0) @binding(0) var<storage, read_write> t : array<u32, 8>;
@compute @workgroup_size(1)
fn main() {
	t[0] = (t[0] & ~t[4]) | (t[2] & t[4]);
	t[1] = (t[1] & ~t[5]) | (t[3] & t[5]);
}
)WGSL";
}

void WebGPUCopyWordsInOrder(WGPUBuffer Buffer, WGPUCommandEncoder Encoder, uint64 Offset, const void* Data, uint64 Size, uint64 KeepEnd)
{
	if (Size == 0 || !Buffer)
	{
		return;
	}
	// whole 4-byte words, the data at its own offset in them (as WriteBufferPadded)
	const uint64 Start = Offset & ~uint64(3);
	const uint64 End = Offset + Size;
	const uint64 Bytes = Align(End, 4) - Start;
	// the data written straight from the caller's memory (no wasm-heap copy of the mapping on the web); the words' other bytes zero
	WGPUBuffer Staging = WebGPUCreateBufferWithData(WGPUBufferUsage_CopySrc, Bytes, Offset - Start, Data, Size);
	if (!WebGPUWriteSharesWords(Offset, Size, KeepEnd))
	{
		wgpuCommandEncoderCopyBufferToBuffer(Encoder, Staging, 0, Buffer, Start, Bytes);
		wgpuBufferRelease(Staging);   // the encoder keeps it until the copy ran
		return;
	}
	// UE-413119: the edge words hold bytes of other elements. Merged on the GPU, in the encoder's order: a word's bytes the write
	// covers come from the data, the others from the buffer. The last word is merged too when it is also the first, or when its
	// bytes past the write are below KeepEnd (from KeepEnd on they are the buffer's own padding, written as zero)
	const uint64 Last = Start + Bytes - 4;
	const bool bOneWord = Bytes == 4;
	const bool bHead = (Offset & 3) != 0 || bOneWord;
	const bool bTail = !bOneWord && (End & 3) != 0 && End < KeepEnd;
	auto ByteMask = [](uint64 From, uint64 To) { uint32 Mask = 0; for (uint64 At = From; At < To; ++At) { Mask |= 0xFFu << (At * 8); } return Mask; };
	auto ImageWord = [Data, Offset, Size](uint64 WordStart)
	{
		uint32 Word = 0;
		for (uint64 At = FMath::Max(WordStart, Offset); At < FMath::Min(WordStart + 4, Offset + Size); ++At)
		{
			Word |= uint32(static_cast<const uint8*>(Data)[At - Offset]) << ((At - WordStart) * 8);
		}
		return Word;
	};
	const uint32 Words[8] = { 0, 0, ImageWord(Start), ImageWord(Last),
		ByteMask(Offset - Start, FMath::Min<uint64>(End - Start, 4)), ByteMask(0, End - Last), 0, 0 };
	WGPUBuffer Edges = WebGPUCreateBufferWithData(WGPUBufferUsage_Storage | WGPUBufferUsage_CopySrc | WGPUBufferUsage_CopyDst, 32, 0, Words, sizeof(Words));
	if (bHead)
	{
		wgpuCommandEncoderCopyBufferToBuffer(Encoder, Buffer, Start, Edges, 0, 4);
	}
	if (bTail)
	{
		wgpuCommandEncoderCopyBufferToBuffer(Encoder, Buffer, Last, Edges, 4, 4);
	}
	static WGPUComputePipeline Pipeline = nullptr;   // executor only
	static WGPUBindGroupLayout Layout = nullptr;
	if (!Pipeline)
	{
		Pipeline = MakePipeline(MergeWordsWGSL, "UE59MergeEdgeWords", Layout);
	}
	WGPUBindGroupEntry Entry = WGPU_BIND_GROUP_ENTRY_INIT;
	Entry.binding = 0; Entry.buffer = Edges; Entry.offset = 0; Entry.size = 32;
	WGPUBindGroupDescriptor GroupDesc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
	GroupDesc.layout = Layout;
	GroupDesc.entryCount = 1;
	GroupDesc.entries = &Entry;
	WGPUBindGroup Group = wgpuDeviceCreateBindGroup(GWebGPU.Device, &GroupDesc);
	WGPUComputePassEncoder Pass = wgpuCommandEncoderBeginComputePass(Encoder, nullptr);
	wgpuComputePassEncoderSetPipeline(Pass, Pipeline);
	wgpuComputePassEncoderSetBindGroup(Pass, 0, Group, 0, nullptr);
	wgpuComputePassEncoderDispatchWorkgroups(Pass, 1, 1, 1);
	wgpuComputePassEncoderEnd(Pass);
	wgpuComputePassEncoderRelease(Pass);
	wgpuBindGroupRelease(Group);
	// the words between the merged ones from the staging image, then the merged words
	const uint64 InnerStart = Start + (bHead ? 4 : 0);
	const uint64 InnerEnd = Start + Bytes - (bTail ? 4 : 0);
	if (InnerEnd > InnerStart)
	{
		wgpuCommandEncoderCopyBufferToBuffer(Encoder, Staging, InnerStart - Start, Buffer, InnerStart, InnerEnd - InnerStart);
	}
	if (bHead)
	{
		wgpuCommandEncoderCopyBufferToBuffer(Encoder, Edges, 0, Buffer, Start, 4);
	}
	if (bTail)
	{
		wgpuCommandEncoderCopyBufferToBuffer(Encoder, Edges, 4, Buffer, Last, 4);
	}
	wgpuBufferRelease(Edges);     // the encoder keeps them until the copies ran
	wgpuBufferRelease(Staging);
}

void WebGPUWriteBufferInOrder(FWebGPUBuffer* Buffer, WGPUCommandEncoder Encoder, uint64 Offset, const void* Data, uint64 Size, uint64 BufferSize)
{
	if (Size == 0 || !Buffer->Buffer)
	{
		return;
	}
	// the buffer's own bytes end at its size (from its arena range's start for a volatile buffer): past it, padding
	WebGPUCopyWordsInOrder(Buffer->Buffer, Encoder, Offset, Data, Size, Buffer->ArenaOffset + BufferSize);
	WebGPURefillTwinInOrder(Buffer, Encoder);
}

bool WebGPUClearTypedTwin(FWebGPUBuffer* Buffer, EPixelFormat Format, uint64 OffsetInBytes, uint64 SizeInBytes, const uint32 (&Values)[4],
	bool bFloat, WGPUCommandEncoder Encoder)
{
	const EPacked Kind = PackedKind(Format);
	if (Kind == EPacked::None || !Buffer || !Buffer->Buffer || !Encoder)
	{
		return false;
	}
	const uint32 BlockBytes = GPixelFormats[Format].BlockBytes;
	const uint32 Comps = GPixelFormats[Format].NumComponents;
	const uint64 Elems = uint64(Buffer->GetSize()) / BlockBytes;
	const uint64 FirstElem = OffsetInBytes / BlockBytes;
	const uint64 EndElem = FMath::Min(Elems, (OffsetInBytes + SizeInBytes) / BlockBytes);
	if (EndElem <= FirstElem)
	{
		return true;
	}
	// the packed bytes first hold every write so far (twin writes not packed yet: a pixel shader's), then the twin is filled
	// from them in this encoder's order: the packed words at the range's edges take their other elements from the twin
	if (WebGPUHasTwinWrites())
	{
		WebGPUPackTwinWrites(Encoder);
	}
	const bool bWillExpand = !Buffer->Expanded || Buffer->ExpandedFormat != uint8(Format) || Buffer->ExpandedGeneration != Buffer->WriteGeneration;
	WGPUBuffer Twin = nullptr;
	uint64 TwinOffset = 0, TwinSize = 0;
	if (!WebGPUExpandedTypedView(Buffer, Format, 0, Buffer->GetSize(), Twin, TwinOffset, TwinSize, Encoder))
	{
		return false;
	}
	if (!bWillExpand)
	{
		Expand(Buffer, Kind, Comps, BlockBytes, Encoder);   // GPU writes to the packed bytes leave no generation behind
	}
	// the view's elements of the twin get the clear value, as the expand shader would decode it from the packed bytes
	uint32 Words[4] = {};
	TwinClearWords(Kind, Values, bFloat, Words);
	const uint64 Stride = uint64(Comps) * 4;
	const uint64 Bytes = (EndElem - FirstElem) * Stride;
	bool bZero = true;
	for (uint32 C = 0; C < Comps; ++C) { bZero &= Words[C] == 0; }
	if (bZero)
	{
		wgpuCommandEncoderClearBuffer(Encoder, Buffer->Expanded, FirstElem * Stride, Bytes);
	}
	else
	{
		WGPUBuffer Source = WebGPUCreateBufferWithPattern(WGPUBufferUsage_CopySrc, Bytes, Words, Comps * 4);
		wgpuCommandEncoderCopyBufferToBuffer(Encoder, Source, 0, Buffer->Expanded, FirstElem * Stride, Bytes);
		wgpuBufferRelease(Source);   // the encoder keeps it until the copy ran
	}
	// then the packed bytes of the range's elements; the words the range shares with other elements keep their bytes. A uint
	// clear of a normalized or half format, and any clear of a half format, keep their bits: the pack shader fills the range
	// with the element's bytes as they are (re-encoded from the twin, the most negative SNORM patterns 0x80 and 0x8000 would
	// come back as 0x81 and 0x8001, and half NaN payloads and subnormals could change)
	FPackRange Range = ElementRange(Format, FirstElem, EndElem);
	if (ClearWritesRawBits(Kind, bFloat))
	{
		uint32 RawValues[4] = { Values[0], Values[1], Values[2], Values[3] };
		uint32 Bits = 0;
		for (uint32 C = 0; C < 4 && bFloat && ComponentType(Kind, Bits) == EType::Half; ++C)
		{
			RawValues[C] = HalfTowardZero(FMath::AsFloat(Values[C]));
		}
		uint8 Element[8];
		RawClearElement(Kind, Comps, RawValues, Element);
		uint8 Pattern[8];
		for (uint32 Byte = 0; Byte < 8; ++Byte)
		{
			Pattern[Byte] = Element[Byte % BlockBytes];   // every element starts on a multiple of its size
		}
		FMemory::Memcpy(Range.Raw, Pattern, sizeof(Pattern));
		Range.Mode = 2;
		Range.First = uint32(FirstElem * BlockBytes / 4);
		Range.End = uint32((EndElem * BlockBytes + 3) / 4);
	}
	FExpander& E = Expander();
	WGPUComputePassDescriptor PassDesc = WGPU_COMPUTE_PASS_DESCRIPTOR_INIT;
	PassDesc.label = WebGPUString("UE59TypedBufferClear");
	WGPUComputePassEncoder Pass = wgpuCommandEncoderBeginComputePass(Encoder, &PassDesc);
	wgpuComputePassEncoderSetPipeline(Pass, E.PackPipeline);
	DispatchPack(Pass, Buffer, Format, Range);
	wgpuComputePassEncoderEnd(Pass);
	wgpuComputePassEncoderRelease(Pass);
	return true;
}

void WebGPUNoteBufferWrite(FWebGPUBuffer* Buffer)
{
	++Buffer->WriteGeneration;
	if (Buffer->Expanded)
	{
		BumpBindings();
	}
}

void WebGPUReleaseExpanded(WGPUBuffer Expanded)
{
	if (Expanded)
	{
		ForgetBindGroupsUsing(Expanded);
		WebGPUDeferDestroy(Expanded);
	}
}

namespace
{
	/** A typed-view window from a twin (one 32-bit word per format component) at the shader's stride: element i of the window
	 *  is element first + i of the twin, the components the format lacks 0 and alpha one (1.0, or 1 for integer formats), and an
	 *  alpha-only format's value in alpha, as typed loads give them on other platforms */
	const char* RestrideWGSL = R"WGSL(
struct Params { count: u32, srcComps: u32, dstWords: u32, srcFirst: u32, one: u32, rowElems: u32, alphaOnly: u32, channels: u32 }
@group(0) @binding(0) var<storage, read> src: array<u32>;
@group(0) @binding(1) var<storage, read_write> dst: array<u32>;
@group(0) @binding(2) var<uniform> p: Params;

@compute @workgroup_size(64)
fn main(@builtin(global_invocation_id) id: vec3<u32>) {
	let i = id.y * p.rowElems + id.x;
	if (i >= p.count) { return; }
	let s = (p.srcFirst + i) * p.srcComps;
	for (var c = 0u; c < p.dstWords; c++) {
		var v = 0u;
		if (p.alphaOnly != 0u) {
			if (c == 3u) { v = src[s]; }
		} else if (c < p.channels) {
			v = src[s + c];
		} else if (c == 3u) {
			v = p.one;
		}
		dst[i * p.dstWords + c] = v;
	}
}
)WGSL";

	struct FRestrider
	{
		WGPUComputePipeline Pipeline = nullptr;
		WGPUBindGroupLayout Layout = nullptr;
	};

	FRestrider& Restrider()
	{
		static FRestrider R;
		if (!R.Pipeline)
		{
			R.Pipeline = MakePipeline(RestrideWGSL, "UE59TypedBufferWindow", R.Layout);
		}
		return R;
	}

	/** The channels a narrow format really has (the pixel format table counts 4 for R16G16_UINT and R16G16_SINT, whose twins
	 *  therefore hold 4 words per element: twin stride and channel count differ there) */
	uint32 KindChannels(EPacked Kind)
	{
		switch (Kind)
		{
		case EPacked::R8Unorm: case EPacked::R8Uint: case EPacked::R16Float: case EPacked::R16Uint: case EPacked::R16Sint:
		case EPacked::R16Unorm:
			return 1;
		case EPacked::RG8Unorm: case EPacked::RG16Float: case EPacked::RG16Uint: case EPacked::RG16Sint: case EPacked::RG16Unorm:
			return 2;
		default:
			return 4;   // RGBA8 unorm/snorm/uint, BGRA8, RGBA16 float/uint/sint/snorm/unorm
		}
	}

	/** The words per element of a shader element of Components (a vec3 array has a 16-byte stride) */
	uint32 ShaderWords(uint32 Components)
	{
		return Components == 3 ? 4u : Components;
	}
}

bool WebGPUComputeTypedWindow(FWebGPUBuffer* Buffer, EPixelFormat Format, uint64 OffsetInBytes, uint64 SizeInBytes,
	uint32 ShaderComponents, FWebGPUTypedWindow& OutWindow, WGPUBuffer& OutBuffer, uint64& OutOffset, uint64& OutSize)
{
	const EPacked Kind = PackedKind(Format);
	const uint32 FormatComps = GPixelFormats[Format].NumComponents;   // the twin's words per element
	const uint32 Words = ShaderWords(ShaderComponents);
	// the twin path as before when the shader's width is the twin's stride or the format's real channel count (a Buffer<uint2>
	// of an R16G16_UINT view, whose twin the shaders that write it also use at their own width), or the element is unknown
	if (Kind == EPacked::None || !Buffer || !Buffer->Buffer || ShaderComponents == 0 || ShaderComponents > 4 || Words == FormatComps
		|| Words == KindChannels(Kind))
	{
		return false;
	}
	const uint32 BlockBytes = GPixelFormats[Format].BlockBytes;
	const uint64 Elems = uint64(Buffer->GetSize()) / BlockBytes;
	const uint64 FirstElem = FMath::Min<uint64>(OffsetInBytes / BlockBytes, Elems);
	const uint64 NumElems = FMath::Min<uint64>(SizeInBytes / BlockBytes, Elems - FirstElem);
	const uint64 WindowBytes = FMath::Max<uint64>(NumElems * Words * 4, 16);
	const uint64 TwinBytes = FMath::Max<uint64>(Elems * FormatComps * 4, 16);
	// both the window and the twin it is filled from are storage bindings: either over the limit keeps the twin path
	if (NumElems == 0 || WindowBytes > GWebGPU.Limits.maxStorageBufferBindingSize || TwinBytes > GWebGPU.Limits.maxStorageBufferBindingSize)
	{
		return false;
	}
	WGPUBufferDescriptor Desc = WGPU_BUFFER_DESCRIPTOR_INIT;
	const FAnsiString Label(TCHAR_TO_ANSI(*(Buffer->GetName().ToString() + TEXT(" (typed window)"))));
	Desc.label = WebGPUString(*Label);
	Desc.size = WindowBytes;
	Desc.usage = WGPUBufferUsage_Storage | WGPUBufferUsage_CopyDst;   // CopyDst: a fill that cannot run clears it
	OutWindow.Source = Buffer;
	OutWindow.Format = Format;
	OutWindow.FirstElem = uint32(FirstElem);
	OutWindow.NumElems = uint32(NumElems);
	OutWindow.Words = Words;
	OutWindow.Window = wgpuDeviceCreateBuffer(GWebGPU.Device, &Desc);
	OutBuffer = OutWindow.Window;
	OutOffset = 0;   // the view's first element is the window's first: no offset to align
	OutSize = WindowBytes;
	static int32 Logged = 0;
	if (Logged++ < 16)
	{
		UE_LOGF(LogWebGPU, Display, "Typed view of %ls on %ls read as %u words per element in a compute dispatch: a window of %llu elements",
			GPixelFormats[Format].Name, *Buffer->GetName().ToString(), Words, (unsigned long long)NumElems);
	}
	return true;
}

void WebGPUFillTypedWindow(const FWebGPUTypedWindow& Window, WGPUCommandEncoder Encoder)
{
	FWebGPUBuffer* Buffer = Window.Source.GetReference();
	if (!Buffer || !Window.Window || !Encoder)
	{
		return;
	}
	// the source: the buffer's twin of this format, made current in this encoder's order (it holds the CPU writes and the typed
	// UAV writes, as the twin path reads them); when the buffer's twin is of another format (another view's, possibly bound in
	// this dispatch), a decode of the packed bytes of its own instead, so that twin is never replaced here
	WGPUBuffer Twin = nullptr;
	uint64 TwinOffset = 0, TwinSize = 0;
	WGPUBuffer Decoded = nullptr;
	if (Buffer->Expanded && Buffer->ExpandedFormat != uint8(Window.Format))
	{
		const uint32 BlockBytes = GPixelFormats[Window.Format].BlockBytes;
		const uint32 FormatComps = GPixelFormats[Window.Format].NumComponents;
		WGPUBufferDescriptor DecodedDesc = WGPU_BUFFER_DESCRIPTOR_INIT;
		DecodedDesc.size = FMath::Max<uint64>(uint64(Buffer->GetSize()) / BlockBytes * FormatComps * 4, 16);
		DecodedDesc.usage = WGPUBufferUsage_Storage;
		Decoded = wgpuDeviceCreateBuffer(GWebGPU.Device, &DecodedDesc);
		// Expand writes the buffer's twin: it decodes into this one for the call, the buffer's own twin and state as they were
		const WGPUBuffer KeptTwin = Buffer->Expanded;
		const uint64 KeptSize = Buffer->ExpandedSize;
		const uint8 KeptFormat = Buffer->ExpandedFormat;
		Buffer->Expanded = Decoded;
		Buffer->ExpandedSize = DecodedDesc.size;
		Buffer->ExpandedFormat = uint8(Window.Format);
		Expand(Buffer, PackedKind(Window.Format), FormatComps, BlockBytes, Encoder);
		Buffer->Expanded = KeptTwin;
		Buffer->ExpandedSize = KeptSize;
		Buffer->ExpandedFormat = KeptFormat;
		Twin = Decoded;
		TwinSize = DecodedDesc.size;
	}
	else if (!WebGPUExpandedTypedView(Buffer, Window.Format, 0, Buffer->GetSize(), Twin, TwinOffset, TwinSize, Encoder) || !Twin)
	{
		wgpuCommandEncoderClearBuffer(Encoder, Window.Window, 0, WGPU_WHOLE_SIZE);
		return;
	}
	ON_SCOPE_EXIT
	{
		if (Decoded)
		{
			WebGPUDeferDestroy(Decoded);   // after the submission that reads it
		}
	};
	uint32 Bits = 0;
	const EType Type = ComponentType(PackedKind(Window.Format), Bits);
	const uint32 RowElems = 64 * 65535;
	const uint32 Params[8] = { Window.NumElems, GPixelFormats[Window.Format].NumComponents, Window.Words, Window.FirstElem,
		(Type == EType::Uint || Type == EType::Sint) ? 1u : 0x3f800000u, RowElems, Window.Format == PF_A8 ? 1u : 0u,
		KindChannels(PackedKind(Window.Format)) };
	WGPUBuffer ParamsBuffer = WebGPUCreateBufferWithData(WGPUBufferUsage_Uniform, sizeof(Params), 0, Params, sizeof(Params));
	FRestrider& R = Restrider();
	WGPUBindGroupEntry Entries[3] = { WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT };
	Entries[0].binding = 0; Entries[0].buffer = Twin; Entries[0].offset = 0; Entries[0].size = TwinSize;
	Entries[1].binding = 1; Entries[1].buffer = Window.Window; Entries[1].offset = 0; Entries[1].size = WGPU_WHOLE_SIZE;
	Entries[2].binding = 2; Entries[2].buffer = ParamsBuffer; Entries[2].offset = 0; Entries[2].size = sizeof(Params);
	WGPUBindGroupDescriptor GroupDesc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
	GroupDesc.layout = R.Layout;
	GroupDesc.entryCount = 3;
	GroupDesc.entries = Entries;
	WGPUBindGroup Group = wgpuDeviceCreateBindGroup(GWebGPU.Device, &GroupDesc);
	WGPUComputePassDescriptor PassDesc = WGPU_COMPUTE_PASS_DESCRIPTOR_INIT;
	PassDesc.label = WebGPUString("UE59TypedBufferWindow");
	WGPUComputePassEncoder Pass = wgpuCommandEncoderBeginComputePass(Encoder, &PassDesc);
	wgpuComputePassEncoderSetPipeline(Pass, R.Pipeline);
	wgpuComputePassEncoderSetBindGroup(Pass, 0, Group, 0, nullptr);
	const uint32 Groups = (Window.NumElems + 63) / 64;
	wgpuComputePassEncoderDispatchWorkgroups(Pass, FMath::Min<uint32>(Groups, 65535), (Window.NumElems + RowElems - 1) / RowElems, 1);
	wgpuComputePassEncoderEnd(Pass);
	wgpuComputePassEncoderRelease(Pass);
	wgpuBindGroupRelease(Group);
	wgpuBufferRelease(ParamsBuffer);   // the encoder keeps both until the pass ran
}

void WebGPUReleaseTypedWindow(FWebGPUTypedWindow& Window)
{
	WebGPUReleaseExpanded(Window.Window);   // forgets the bind groups that used it; destroyed after the submission that uses it
	Window.Window = nullptr;
	Window.Source = nullptr;
}

uint32 WebGPUShaderElementComponents(FWebGPUShaderData* Shader, uint32 Group, uint32 Binding)
{
	if (!Shader)
	{
		return 0;
	}
	if (Shader->ElementCompsState == 0)
	{
		// Tint's declaration of a storage buffer: `@group(G) @binding(B) var<storage, ...> Name : Type;`, Type a struct whose
		// one member is the runtime array (`struct Type {\n  member : array<vec4<f32>>,\n}`) or the array itself. Read by the
		// declaration's group and binding, never by a symbol name (minified modules rename them)
		Shader->ElementCompsState = 1;
		TArray<ANSICHAR> Scratch;
		const FAnsiString Source(Shader->Wgsl(Scratch, TEXT("element types")));
		const ANSICHAR* Code = *Source;
		auto IsIdent = [](ANSICHAR C) { return FCharAnsi::IsAlnum(C) || C == '_'; };
		auto SkipSpace = [](const ANSICHAR* P) { while (*P == ' ' || *P == '\t' || *P == '\n' || *P == '\r') { ++P; } return P; };
		// the components of a WGSL element type at P (f32, u32, i32, vecN<T> of those, vecNf/u/i); 0 for anything else
		auto ComponentsOf = [&IsIdent](const ANSICHAR* P) -> uint32
		{
			const ANSICHAR* End = P;
			while (IsIdent(*End)) { ++End; }
			const FAnsiStringView Name(P, int32(End - P));
			if (Name == "f32" || Name == "u32" || Name == "i32")   // 32-bit scalars only: the twin holds 32-bit words
			{
				return 1;
			}
			const bool bHalf = Name.EndsWith("h") || FCStringAnsi::Strncmp(End, "<f16", 4) == 0;   // 16-bit vectors: not 32-bit words
			if (Name.Len() >= 4 && Name.StartsWith("vec") && Name[3] >= '2' && Name[3] <= '4' && !bHalf)
			{
				return uint32(Name[3] - '0');
			}
			return 0;
		};
		for (const ANSICHAR* At = FCStringAnsi::Strstr(Code, "@group("); At; At = FCStringAnsi::Strstr(At + 1, "@group("))
		{
			const int32 DeclGroup = FCStringAnsi::Atoi(At + 7);
			const ANSICHAR* BindingAt = FCStringAnsi::Strstr(At, "@binding(");
			const ANSICHAR* End = FCStringAnsi::Strchr(At, ';');
			if (!BindingAt || !End || BindingAt > End)
			{
				continue;
			}
			const int32 DeclBinding = FCStringAnsi::Atoi(BindingAt + 9);
			const ANSICHAR* Storage = FCStringAnsi::Strstr(BindingAt, "var<storage");
			if (!Storage || Storage > End)
			{
				continue;   // not a storage buffer
			}
			const ANSICHAR* Colon = FCStringAnsi::Strchr(Storage, ':');
			if (!Colon || Colon > End)
			{
				continue;
			}
			const ANSICHAR* Type = SkipSpace(Colon + 1);
			uint32 Components = 0;
			if (FCStringAnsi::Strncmp(Type, "array<", 6) == 0)
			{
				Components = ComponentsOf(SkipSpace(Type + 6));
			}
			else
			{
				const ANSICHAR* TypeEnd = Type;
				while (IsIdent(*TypeEnd)) { ++TypeEnd; }
				const FAnsiString StructHead = FAnsiString("struct ") + FAnsiString::ConstructFromPtrSize(Type, int32(TypeEnd - Type));
				for (const ANSICHAR* S = FCStringAnsi::Strstr(Code, *StructHead); S; S = FCStringAnsi::Strstr(S + 1, *StructHead))
				{
					const ANSICHAR* Brace = SkipSpace(S + StructHead.Len());
					if (*Brace != '{' || (S > Code && IsIdent(S[-1])))
					{
						continue;   // a longer struct name with this one as its prefix
					}
					const ANSICHAR* Close = FCStringAnsi::Strchr(Brace, '}');
					const ANSICHAR* Array = FCStringAnsi::Strstr(Brace, "array<");
					if (Close && Array && Array < Close)
					{
						Components = ComponentsOf(SkipSpace(Array + 6));
					}
					break;
				}
			}
			if (Components > 0 && DeclGroup >= 0 && DeclGroup < 256 && DeclBinding >= 0 && DeclBinding < 65536)
			{
				Shader->ElementComps.Add((uint32(DeclGroup) << 24) | (uint32(DeclBinding) << 8) | Components);
			}
		}
	}
	for (uint32 Entry : Shader->ElementComps)
	{
		if ((Entry >> 24) == Group && ((Entry >> 8) & 0xffff) == Binding)
		{
			return Entry & 0xff;
		}
	}
	// once per binding: an entry of 0 components answers the next binds
	UE_LOGF(LogWebGPU, Verbose, "Shader %hs: no element type found for storage binding @group(%u) @binding(%u); its typed views keep the format's component count",
		*Shader->EntryPoint, Group, Binding);
	Shader->ElementComps.Add(((Group & 0xff) << 24) | ((Binding & 0xffff) << 8));
	return 0;
}

}
