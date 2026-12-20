// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// Pixel, vertex and state mappings.

#include "WebGPUPrivate.h"

static FWebGPUFormatInfo GWebGPUFormats[PF_MAX];

// The mobile tier (ES3_1) runs compute too: GPU particle simulation, grid and render-target data interfaces write storage
// textures there. 0 keeps the older behaviour (storage capabilities reported on the desktop tier only).
static TAutoConsoleVariable<int32> CVarWebGPUMobileStorageFormats(
	TEXT("r.WebGPU.MobileStorageFormats"), 1,
	TEXT("1: report the UAV, typed UAV store and typed UAV load capabilities of the storage texture formats on the mobile ")
	TEXT("tier as on the desktop tier. 0: report them on the desktop tier only. Read at RHI start."),
	ECVF_ReadOnly | ECVF_RenderThreadSafe);

// Storing 16-bit formats as 32-bit floats doubles their memory, and an iOS tab is killed by the browser at about 2 GB
// (iPhone 15 Pro Max, Lyra's L_Expanse), so the iOS device profile turns those promotions off.
static TAutoConsoleVariable<int32> CVarWebGPUUnorm16AsFloat32(
	TEXT("r.WebGPU.Unorm16AsFloat32"), 1,
	TEXT("Without 16-bit normalized texture formats: 1: store PF_R16G16B16A16_UNORM and PF_R16G16B16A16_SNORM as 32-bit ")
	TEXT("floats on the mobile tier where the device can filter and blend them, so 16-bit data reads back exactly. 0: keep ")
	TEXT("them half floats on the mobile tier (half the memory). The desktop tier is unchanged (iOS never runs it). ")
	TEXT("Read at RHI start."),
	ECVF_ReadOnly | ECVF_RenderThreadSafe);

const FWebGPUFormatInfo& WebGPUGetFormat(EPixelFormat Format)
{
	return GWebGPUFormats[FMath::Clamp<int32>(Format, 0, PF_MAX - 1)];
}

void WebGPUSetupPixelFormats()
{
	auto Set = [](EPixelFormat Pixel, WGPUTextureFormat Format, WGPUTextureFormat Srgb, EWebGPUSampleType Sample, bool bRenderable, bool bDepth = false, bool bStencil = false, bool bCompressed = false)
	{
		FWebGPUFormatInfo& Info = GWebGPUFormats[Pixel];
		Info.Format = Format;
		Info.SrgbFormat = Srgb;
		Info.SampleType = Sample;
		Info.bRenderable = bRenderable;
		Info.bDepth = bDepth;
		Info.bStencil = bStencil;
		Info.bCompressed = bCompressed;
	};
	using S = EWebGPUSampleType;
	const S Float32Sample = GWebGPU.bFloat32Filterable ? S::Float : S::UnfilterableFloat;
	Set(PF_B8G8R8A8, WGPUTextureFormat_BGRA8Unorm, WGPUTextureFormat_BGRA8UnormSrgb, S::Float, true);
	Set(PF_R8G8B8A8, WGPUTextureFormat_RGBA8Unorm, WGPUTextureFormat_RGBA8UnormSrgb, S::Float, true);
	Set(PF_R8G8B8A8_UINT, WGPUTextureFormat_RGBA8Uint, WGPUTextureFormat_Undefined, S::Uint, true);
	Set(PF_R8G8B8A8_SNORM, WGPUTextureFormat_RGBA8Snorm, WGPUTextureFormat_Undefined, S::Float, false);
	Set(PF_FloatRGBA, WGPUTextureFormat_RGBA16Float, WGPUTextureFormat_Undefined, S::Float, true);
	Set(PF_A32B32G32R32F, WGPUTextureFormat_RGBA32Float, WGPUTextureFormat_Undefined, Float32Sample, true);
	Set(PF_FloatR11G11B10, WGPUTextureFormat_RG11B10Ufloat, WGPUTextureFormat_Undefined, S::Float, GWebGPU.bRG11B10Renderable);
	if (GWebGPU.bSM5)
	{
		// The desktop renderer's PF_FloatRGB targets (sky LUTs, scene color, Lumen) are R11G11B10, as on D3D
		Set(PF_FloatRGB, WGPUTextureFormat_RG11B10Ufloat, WGPUTextureFormat_Undefined, S::Float, GWebGPU.bRG11B10Renderable);
	}
	Set(PF_A2B10G10R10, WGPUTextureFormat_RGB10A2Unorm, WGPUTextureFormat_Undefined, S::Float, true);
	Set(PF_R32_FLOAT, WGPUTextureFormat_R32Float, WGPUTextureFormat_Undefined, Float32Sample, true);
	Set(PF_G32R32F, WGPUTextureFormat_RG32Float, WGPUTextureFormat_Undefined, Float32Sample, true);
	Set(PF_G16R16F, WGPUTextureFormat_RG16Float, WGPUTextureFormat_Undefined, S::Float, true);
	Set(PF_G16R16F_FILTER, WGPUTextureFormat_RG16Float, WGPUTextureFormat_Undefined, S::Float, true);
	Set(PF_R16F, WGPUTextureFormat_R16Float, WGPUTextureFormat_Undefined, S::Float, true);
	Set(PF_R16F_FILTER, WGPUTextureFormat_R16Float, WGPUTextureFormat_Undefined, S::Float, true);
	Set(PF_G8, WGPUTextureFormat_R8Unorm, WGPUTextureFormat_Undefined, S::Float, true);
	// No alpha-only format in WebGPU (and no view swizzle in browsers yet): A8 lives in RGBA8's alpha
	Set(PF_A8, WGPUTextureFormat_RGBA8Unorm, WGPUTextureFormat_Undefined, S::Float, true);
	GWebGPUFormats[PF_A8].bA8AsRGBA = true;
	Set(PF_L8, WGPUTextureFormat_R8Unorm, WGPUTextureFormat_Undefined, S::Float, true);
	Set(PF_R8, WGPUTextureFormat_R8Unorm, WGPUTextureFormat_Undefined, S::Float, true);
	Set(PF_R8G8, WGPUTextureFormat_RG8Unorm, WGPUTextureFormat_Undefined, S::Float, true);
	Set(PF_R8_UINT, WGPUTextureFormat_R8Uint, WGPUTextureFormat_Undefined, S::Uint, true);
	// TSR's rejection anti-aliasing texture (TemporalSuperResolution.cpp, SRV and UAV); unmapped, RDG asserted on it
	Set(PF_R8G8_UINT, WGPUTextureFormat_RG8Uint, WGPUTextureFormat_Undefined, S::Uint, true);
	Set(PF_R16_UINT, WGPUTextureFormat_R16Uint, WGPUTextureFormat_Undefined, S::Uint, true);
	if (GWebGPU.bUnorm16Formats)
	{
		// 16-bit normalized formats (UE's subsurface profile, some lookup tables): WebGPU core lacks them
		Set(PF_A16B16G16R16, WGPUTextureFormat_RGBA16Unorm, WGPUTextureFormat_Undefined, S::Float, true);
		Set(PF_G16R16, WGPUTextureFormat_RG16Unorm, WGPUTextureFormat_Undefined, S::Float, true);
		Set(PF_G16, WGPUTextureFormat_R16Unorm, WGPUTextureFormat_Undefined, S::Float, true);
		Set(PF_R16G16B16A16_UNORM, WGPUTextureFormat_RGBA16Unorm, WGPUTextureFormat_Undefined, S::Float, true);
		Set(PF_R16G16B16A16_SNORM, WGPUTextureFormat_RGBA16Snorm, WGPUTextureFormat_Undefined, S::Float, true);
	}
	else
	{
		// Without unorm16 formats: 16-bit floats hold [0, 1] with 11 bits of mantissa (UE's subsurface profile and lookup tables
		// fit); uploads convert, render targets of these formats render as float
		Set(PF_A16B16G16R16, WGPUTextureFormat_RGBA16Float, WGPUTextureFormat_Undefined, S::Float, true);
		Set(PF_G16R16, WGPUTextureFormat_RG16Float, WGPUTextureFormat_Undefined, S::Float, true);
		Set(PF_G16, WGPUTextureFormat_R16Float, WGPUTextureFormat_Undefined, S::Float, true);
		Set(PF_R16G16B16A16_UNORM, WGPUTextureFormat_RGBA16Float, WGPUTextureFormat_Undefined, S::Float, true);
		for (EPixelFormat Format : { PF_A16B16G16R16, PF_G16R16, PF_G16, PF_R16G16B16A16_UNORM })
		{
			GWebGPUFormats[Format].bUnorm16AsHalf = true;
		}
		// the GPU skin cache's tangent buffer views are R16G16B16A16_SNORM (GPUSkinCache.cpp, 8-byte tangents);
		// without a mapping RHIResources.cpp's view check asserted and ended the run (96 EngineTest tests). Buffer views do not
		// use the texture format (typed views read as 32-bit components); textures store half floats, uploads convert
		Set(PF_R16G16B16A16_SNORM, WGPUTextureFormat_RGBA16Float, WGPUTextureFormat_Undefined, S::Float, true);
		GWebGPUFormats[PF_R16G16B16A16_SNORM].bSnorm16AsHalf = true;
		// PF_G16R16 is the mobile velocity target (FVelocityRendering::GetFormat). Its encoding is laid out for 16-bit
		// unorm (zero velocity is 32767/65535); as a half float it is stored 0x37ff, which decodes 0.6 px off at 1280 px in
		// every pixel, so TAA's reprojection missed by that much each frame and its clamp threw the history away (the web
		// shimmer). 32-bit floats keep the encoding exact; the velocity pass writes it without blending. Uploads convert.
		// Without float32-filterable (many mobile GPUs) it stays RG32Float too, typed unfilterable-float (Float32Sample: the bind
		// path makes its samplers non-filtering), rather than the half-float fallback above and its 0.6 px error
		Set(PF_G16R16, WGPUTextureFormat_RG32Float, WGPUTextureFormat_Undefined, Float32Sample, true);
		GWebGPUFormats[PF_G16R16].bUnorm16AsHalf = false;
		GWebGPUFormats[PF_G16R16].bUnorm16AsFloat = true;
		if (GWebGPU.bFloat32Filterable)
		{
			// PF_A16B16G16R16 is the desktop tier's velocity target when Lumen or distance fields need the depth velocity
			// (FVelocityRendering::GetFormat): EncodeVelocityToTexture splits the 32-bit depth velocity and the pixel animation
			// and temporal responsiveness bits across z and w as 16-bit unorm. A half float keeps 11 bits of mantissa, so those
			// bits came back wrong every frame and TSR and Lumen discarded their history. 32-bit floats keep the encoding exact,
			// as for PF_G16R16 above. Uploads convert.
			if (GWebGPU.bSM5)
			{
				Set(PF_A16B16G16R16, WGPUTextureFormat_RGBA32Float, WGPUTextureFormat_Undefined, S::Float, true);
				GWebGPUFormats[PF_A16B16G16R16].bUnorm16AsHalf = false;
				GWebGPUFormats[PF_A16B16G16R16].bUnorm16AsFloat = true;
			}
			// Every 16-bit unorm and snorm value is exact in a 32-bit float, not in a half float (11 bits of mantissa): data
			// uploaded to these formats read back changed. They can be blended into, so only where the device can also blend
			// into 32-bit float targets; elsewhere they stay half floats. PF_G16 stays a half float everywhere: runtime virtual
			// texture pools (WorldHeight) are budgeted from its 2-byte block size, and a 4-byte texel overruns that budget.
			// r.WebGPU.Unorm16AsFloat32=0 keeps them half floats on the mobile tier (iOS tab memory limit).
			// WasmForge: On domestic GPUs, prefer 64-bit RGBA16Float over 128-bit RGBA32Float (unless explicitly forced via
			// project ini / command line) to preserve memory bandwidth and ROP throughput.
			const bool bForcedUnorm16Float32 = (uint32(CVarWebGPUUnorm16AsFloat32.AsVariable()->GetFlags()) & ECVF_SetByMask) > uint32(ECVF_SetByDeviceProfile)
				&& CVarWebGPUUnorm16AsFloat32.GetValueOnAnyThread() != 0;
			const bool bDomesticKeepHalf = GWebGPU.DomesticProfile == FWebGPUDeviceState::EDomesticGPUProfile::Conservative
				|| (GWebGPU.DomesticProfile == FWebGPUDeviceState::EDomesticGPUProfile::Performance && !GWebGPU.bSM5);
			const bool bUnorm16AsFloat32 = bForcedUnorm16Float32
				|| (!bDomesticKeepHalf && (GWebGPU.bSM5 || CVarWebGPUUnorm16AsFloat32.GetValueOnAnyThread() != 0));
			if (GWebGPU.bFloat32Blendable && bUnorm16AsFloat32)
			{
				Set(PF_R16G16B16A16_UNORM, WGPUTextureFormat_RGBA32Float, WGPUTextureFormat_Undefined, S::Float, true);
				GWebGPUFormats[PF_R16G16B16A16_UNORM].bUnorm16AsHalf = false;
				GWebGPUFormats[PF_R16G16B16A16_UNORM].bUnorm16AsFloat = true;
				Set(PF_R16G16B16A16_SNORM, WGPUTextureFormat_RGBA32Float, WGPUTextureFormat_Undefined, S::Float, true);
				GWebGPUFormats[PF_R16G16B16A16_SNORM].bSnorm16AsHalf = false;
				GWebGPUFormats[PF_R16G16B16A16_SNORM].bSnorm16AsFloat = true;
			}
		}
	}
	Set(PF_R16_SINT, WGPUTextureFormat_R16Sint, WGPUTextureFormat_Undefined, S::Sint, true);
	Set(PF_R32_UINT, WGPUTextureFormat_R32Uint, WGPUTextureFormat_Undefined, S::Uint, true);
	Set(PF_R32_SINT, WGPUTextureFormat_R32Sint, WGPUTextureFormat_Undefined, S::Sint, true);
	Set(PF_R32G32_UINT, WGPUTextureFormat_RG32Uint, WGPUTextureFormat_Undefined, S::Uint, true);
	Set(PF_R32G32B32A32_UINT, WGPUTextureFormat_RGBA32Uint, WGPUTextureFormat_Undefined, S::Uint, true);
	Set(PF_R16G16B16A16_UINT, WGPUTextureFormat_RGBA16Uint, WGPUTextureFormat_Undefined, S::Uint, true);
	Set(PF_R16G16_UINT, WGPUTextureFormat_RG16Uint, WGPUTextureFormat_Undefined, S::Uint, true);
	// the signed integer formats of WebGPU core (OpenGL-style skin cache tangents are R16G16B16A16_SINT)
	Set(PF_R16G16B16A16_SINT, WGPUTextureFormat_RGBA16Sint, WGPUTextureFormat_Undefined, S::Sint, true);
	Set(PF_R16G16_SINT, WGPUTextureFormat_RG16Sint, WGPUTextureFormat_Undefined, S::Sint, true);
	Set(PF_R8_SINT, WGPUTextureFormat_R8Sint, WGPUTextureFormat_Undefined, S::Sint, true);
	Set(PF_DepthStencil, GWebGPU.bDepth32Stencil8 ? WGPUTextureFormat_Depth32FloatStencil8 : WGPUTextureFormat_Depth24PlusStencil8, WGPUTextureFormat_Undefined, S::Depth, true, true, true);
	Set(PF_ShadowDepth, WGPUTextureFormat_Depth32Float, WGPUTextureFormat_Undefined, S::Depth, true, true);
	Set(PF_D24, WGPUTextureFormat_Depth32Float, WGPUTextureFormat_Undefined, S::Depth, true, true);
	Set(PF_X24_G8, WGPUTextureFormat_Stencil8, WGPUTextureFormat_Undefined, S::Uint, false, false, true);
	if (GWebGPU.bBC)
	{
		Set(PF_DXT1, WGPUTextureFormat_BC1RGBAUnorm, WGPUTextureFormat_BC1RGBAUnormSrgb, S::Float, false, false, false, true);
		Set(PF_DXT3, WGPUTextureFormat_BC2RGBAUnorm, WGPUTextureFormat_BC2RGBAUnormSrgb, S::Float, false, false, false, true);
		Set(PF_DXT5, WGPUTextureFormat_BC3RGBAUnorm, WGPUTextureFormat_BC3RGBAUnormSrgb, S::Float, false, false, false, true);
		Set(PF_BC4, WGPUTextureFormat_BC4RUnorm, WGPUTextureFormat_Undefined, S::Float, false, false, false, true);
		Set(PF_BC5, WGPUTextureFormat_BC5RGUnorm, WGPUTextureFormat_Undefined, S::Float, false, false, false, true);
		Set(PF_BC6H, WGPUTextureFormat_BC6HRGBUfloat, WGPUTextureFormat_Undefined, S::Float, false, false, false, true);
		Set(PF_BC7, WGPUTextureFormat_BC7RGBAUnorm, WGPUTextureFormat_BC7RGBAUnormSrgb, S::Float, false, false, false, true);
	}
	// ASTC for adapters without BC (most mobile GPUs), behind texture-compression-astc. LDR only: WebGPU has no ASTC HDR feature,
	// so PF_ASTC_*_HDR stay unsupported, and the _NORM_RG variants are left out (they need a texture view swizzle, which WebGPU core lacks). WebGPU
	// needs a compressed texture's size in whole blocks, which 6x6, 10x10 and 12x12 meet only at multiples of their block size;
	// copies and readbacks round extents with AlignArbitrary for them
	if (GWebGPU.bASTC)
	{
		Set(PF_ASTC_4x4, WGPUTextureFormat_ASTC4x4Unorm, WGPUTextureFormat_ASTC4x4UnormSrgb, S::Float, false, false, false, true);
		Set(PF_ASTC_6x6, WGPUTextureFormat_ASTC6x6Unorm, WGPUTextureFormat_ASTC6x6UnormSrgb, S::Float, false, false, false, true);
		Set(PF_ASTC_8x8, WGPUTextureFormat_ASTC8x8Unorm, WGPUTextureFormat_ASTC8x8UnormSrgb, S::Float, false, false, false, true);
		Set(PF_ASTC_10x10, WGPUTextureFormat_ASTC10x10Unorm, WGPUTextureFormat_ASTC10x10UnormSrgb, S::Float, false, false, false, true);
		Set(PF_ASTC_12x12, WGPUTextureFormat_ASTC12x12Unorm, WGPUTextureFormat_ASTC12x12UnormSrgb, S::Float, false, false, false, true);
	}
	// WasmForge Wave 3: ETC2 compressed texture fallback for legacy/domestic OpenGL ES / Compatibility Mode GPUs lacking BC and ASTC.
	if (GWebGPU.bETC2)
	{
		Set(PF_ETC2_RGB, WGPUTextureFormat_ETC2RGB8Unorm, WGPUTextureFormat_ETC2RGB8UnormSrgb, S::Float, false, false, false, true);
		Set(PF_ETC2_RGBA, WGPUTextureFormat_ETC2RGBA8Unorm, WGPUTextureFormat_ETC2RGBA8UnormSrgb, S::Float, false, false, false, true);
		Set(PF_ETC2_R11_EAC, WGPUTextureFormat_EACR11Unorm, WGPUTextureFormat_Undefined, S::Float, false, false, false, true);
		Set(PF_ETC2_RG11_EAC, WGPUTextureFormat_EACRG11Unorm, WGPUTextureFormat_Undefined, S::Float, false, false, false, true);
	}

	for (int32 Index = 0; Index < PF_MAX; ++Index)
	{
		FPixelFormatInfo& Info = GPixelFormats[Index];
		const FWebGPUFormatInfo& WebGPU = GWebGPUFormats[Index];
		Info.Supported = WebGPU.Format != WGPUTextureFormat_Undefined;
		// A 16-bit normalized format stored as half or 32-bit floats keeps a platform format of its own: the engine compares
		// platform formats to pick its upload encoding (SubsurfaceProfile.cpp writes half floats when PF_A16B16G16R16 and
		// PF_FloatRGBA share one) and the upload here converts unorm16 data, so a shared value converted the profile twice
		const bool bConvertedUnorm16 = WebGPU.bUnorm16AsHalf || WebGPU.bUnorm16AsFloat || WebGPU.bSnorm16AsHalf || WebGPU.bSnorm16AsFloat;
		Info.PlatformFormat = uint32(WebGPU.Format) | (bConvertedUnorm16 ? 0x80000000u : 0u);
		if (Info.Supported)
		{
			EPixelFormatCapabilities Caps = EPixelFormatCapabilities::Texture2D | EPixelFormatCapabilities::Texture3D | EPixelFormatCapabilities::TextureCube
				| EPixelFormatCapabilities::TextureMipmaps | EPixelFormatCapabilities::TextureLoad | EPixelFormatCapabilities::TextureSample
				| EPixelFormatCapabilities::TextureGather | EPixelFormatCapabilities::TextureFilterable;
			if (WebGPU.bRenderable && !WebGPU.bDepth)
			{
				Caps |= EPixelFormatCapabilities::RenderTarget | EPixelFormatCapabilities::TextureBlendable;
			}
			if (WebGPU.bDepth || WebGPU.bStencil)
			{
				Caps |= EPixelFormatCapabilities::DepthStencil;
			}
			if (!WebGPU.bCompressed)
			{
				Caps |= EPixelFormatCapabilities::Buffer | EPixelFormatCapabilities::VertexBuffer | EPixelFormatCapabilities::IndexBuffer
					| EPixelFormatCapabilities::BufferLoad | EPixelFormatCapabilities::BufferStore;
			}
			// The one storage format a typed UAV check asks about on this RHI (RHIIsTypedUAVStoreSupported, a game's
			// uncompressed targets: two of its textures kept their flat placeholders in the browser without it)
			if (Index == PF_B8G8R8A8 && GWebGPU.bBGRA8Storage)
			{
				Caps |= EPixelFormatCapabilities::UAV | EPixelFormatCapabilities::TypedUAVStore;
			}
			// The desktop tier writes most of its targets from compute. WebGPU's storage formats (core, plus
			// texture-formats-tier1's) take typed stores; loads need read-write storage, which tier 2 gives these formats (r32
			// always). Both tiers: the mobile renderer's compute users (GPU particles' grids and render targets) check these caps too
			const bool bStorageCaps = GWebGPU.bSM5 || CVarWebGPUMobileStorageFormats.GetValueOnAnyThread() != 0;
			if (bStorageCaps && !WebGPU.bDepth && !WebGPU.bCompressed)
			{
				const WGPUTextureFormat F = WebGPU.Format;
				const bool bR32 = F == WGPUTextureFormat_R32Float || F == WGPUTextureFormat_R32Uint || F == WGPUTextureFormat_R32Sint;
				const bool bCore = bR32 || F == WGPUTextureFormat_RGBA8Unorm || F == WGPUTextureFormat_RGBA8Snorm || F == WGPUTextureFormat_RGBA8Uint
					|| F == WGPUTextureFormat_RGBA8Sint || F == WGPUTextureFormat_RGBA16Uint || F == WGPUTextureFormat_RGBA16Sint
					|| F == WGPUTextureFormat_RGBA16Float || F == WGPUTextureFormat_RG32Float || F == WGPUTextureFormat_RG32Uint
					|| F == WGPUTextureFormat_RG32Sint || F == WGPUTextureFormat_RGBA32Float || F == WGPUTextureFormat_RGBA32Uint
					|| F == WGPUTextureFormat_RGBA32Sint;
				const bool bTier1 = GWebGPU.bTier1Formats && (F == WGPUTextureFormat_R8Unorm || F == WGPUTextureFormat_RG8Unorm
					|| F == WGPUTextureFormat_R16Float || F == WGPUTextureFormat_RG16Float || F == WGPUTextureFormat_R16Uint
					|| F == WGPUTextureFormat_RG11B10Ufloat || F == WGPUTextureFormat_RGB10A2Unorm || F == WGPUTextureFormat_R8Uint
					|| F == WGPUTextureFormat_RG16Uint
					// tier 1 stores to the 16-bit normalized formats too (the render-target data interfaces' empty UAV is
					// PF_A16B16G16R16, rgba16unorm where the device has it)
					|| F == WGPUTextureFormat_R16Unorm || F == WGPUTextureFormat_RG16Unorm || F == WGPUTextureFormat_RGBA16Unorm);
				if (bCore || bTier1)
				{
					Caps |= EPixelFormatCapabilities::UAV | EPixelFormatCapabilities::TypedUAVStore;
					// Tier 2 gives read-write storage to these formats only (not rg*, rg11b10ufloat, rgb10a2unorm or
					// rgba8snorm): a typed UAV load on another one failed its bind group layout (Lumen radiosity's temporal
					// accumulation on its R11G11B10 atlas), and UE checks TypedUAVLoad before it reads a UAV
					const bool bTier2ReadWrite = GWebGPU.bTier2Formats && (F == WGPUTextureFormat_R8Unorm || F == WGPUTextureFormat_R8Uint
						|| F == WGPUTextureFormat_R8Sint || F == WGPUTextureFormat_RGBA8Unorm || F == WGPUTextureFormat_RGBA8Uint
						|| F == WGPUTextureFormat_RGBA8Sint || F == WGPUTextureFormat_R16Uint || F == WGPUTextureFormat_R16Sint
						|| F == WGPUTextureFormat_R16Float || F == WGPUTextureFormat_RGBA16Uint || F == WGPUTextureFormat_RGBA16Sint
						|| F == WGPUTextureFormat_RGBA16Float || F == WGPUTextureFormat_RGBA32Uint || F == WGPUTextureFormat_RGBA32Sint
						|| F == WGPUTextureFormat_RGBA32Float);
					if (bR32 || bTier2ReadWrite)
					{
						Caps |= EPixelFormatCapabilities::TypedUAVLoad;
					}
				}
				// storage buffer atomics on 32-bit integers are core
				if (F == WGPUTextureFormat_R32Uint || F == WGPUTextureFormat_R32Sint)
				{
					Caps |= EPixelFormatCapabilities::BufferAtomics;
				}
			}
			Info.Capabilities = Caps;
		}
		else
		{
			Info.Capabilities = EPixelFormatCapabilities::None;
		}
	}
}

WGPUVertexFormat WebGPUVertexFormat(EVertexElementType Type)
{
	switch (Type)
	{
	case VET_Float1: return WGPUVertexFormat_Float32;
	case VET_Float2: return WGPUVertexFormat_Float32x2;
	case VET_Float3: return WGPUVertexFormat_Float32x3;
	case VET_Float4: return WGPUVertexFormat_Float32x4;
	case VET_PackedNormal: return WGPUVertexFormat_Snorm8x4;
	case VET_UByte4: return WGPUVertexFormat_Uint8x4;
	case VET_UByte4N: return WGPUVertexFormat_Unorm8x4;
	case VET_Color: return GWebGPU.bSupportsBgraVertexFormat ? WGPUVertexFormat_Unorm8x4BGRA : WGPUVertexFormat_Unorm8x4;
	case VET_Short2: return WGPUVertexFormat_Sint16x2;
	case VET_Short4: return WGPUVertexFormat_Sint16x4;
	case VET_Short2N: return WGPUVertexFormat_Snorm16x2;
	case VET_Half2: return WGPUVertexFormat_Float16x2;
	case VET_Half4: return WGPUVertexFormat_Float16x4;
	case VET_Short4N: return WGPUVertexFormat_Snorm16x4;
	case VET_UShort2: return WGPUVertexFormat_Uint16x2;
	case VET_UShort4: return WGPUVertexFormat_Uint16x4;
	case VET_UShort2N: return WGPUVertexFormat_Unorm16x2;
	case VET_UShort4N: return WGPUVertexFormat_Unorm16x4;
	case VET_URGB10A2N: return WGPUVertexFormat_Unorm10_10_10_2;
	case VET_UInt: return WGPUVertexFormat_Uint32;
	default: return WGPUVertexFormat_Float32x4;
	}
}

WGPUCompareFunction WebGPUCompare(ECompareFunction Function)
{
	switch (Function)
	{
	case CF_Less: return WGPUCompareFunction_Less;
	case CF_LessEqual: return WGPUCompareFunction_LessEqual;
	case CF_Greater: return WGPUCompareFunction_Greater;
	case CF_GreaterEqual: return WGPUCompareFunction_GreaterEqual;
	case CF_Equal: return WGPUCompareFunction_Equal;
	case CF_NotEqual: return WGPUCompareFunction_NotEqual;
	case CF_Never: return WGPUCompareFunction_Never;
	default: return WGPUCompareFunction_Always;
	}
}

WGPUBlendFactor WebGPUBlendFactor(EBlendFactor Factor)
{
	switch (Factor)
	{
	case BF_Zero: return WGPUBlendFactor_Zero;
	case BF_One: return WGPUBlendFactor_One;
	case BF_SourceColor: return WGPUBlendFactor_Src;
	case BF_InverseSourceColor: return WGPUBlendFactor_OneMinusSrc;
	case BF_SourceAlpha: return WGPUBlendFactor_SrcAlpha;
	case BF_InverseSourceAlpha: return WGPUBlendFactor_OneMinusSrcAlpha;
	case BF_DestAlpha: return WGPUBlendFactor_DstAlpha;
	case BF_InverseDestAlpha: return WGPUBlendFactor_OneMinusDstAlpha;
	case BF_DestColor: return WGPUBlendFactor_Dst;
	case BF_InverseDestColor: return WGPUBlendFactor_OneMinusDst;
	case BF_ConstantBlendFactor: return WGPUBlendFactor_Constant;
	case BF_InverseConstantBlendFactor: return WGPUBlendFactor_OneMinusConstant;
	case BF_Source1Color: return WGPUBlendFactor_Src1;
	case BF_InverseSource1Color: return WGPUBlendFactor_OneMinusSrc1;
	case BF_Source1Alpha: return WGPUBlendFactor_Src1Alpha;
	case BF_InverseSource1Alpha: return WGPUBlendFactor_OneMinusSrc1Alpha;
	default: return WGPUBlendFactor_One;
	}
}

WGPUBlendOperation WebGPUBlendOp(EBlendOperation Op)
{
	switch (Op)
	{
	case BO_Subtract: return WGPUBlendOperation_Subtract;
	case BO_Min: return WGPUBlendOperation_Min;
	case BO_Max: return WGPUBlendOperation_Max;
	case BO_ReverseSubtract: return WGPUBlendOperation_ReverseSubtract;
	default: return WGPUBlendOperation_Add;
	}
}

WGPUStencilOperation WebGPUStencilOp(EStencilOp Op)
{
	switch (Op)
	{
	case SO_Zero: return WGPUStencilOperation_Zero;
	case SO_Replace: return WGPUStencilOperation_Replace;
	case SO_SaturatedIncrement: return WGPUStencilOperation_IncrementClamp;
	case SO_SaturatedDecrement: return WGPUStencilOperation_DecrementClamp;
	case SO_Invert: return WGPUStencilOperation_Invert;
	case SO_Increment: return WGPUStencilOperation_IncrementWrap;
	case SO_Decrement: return WGPUStencilOperation_DecrementWrap;
	default: return WGPUStencilOperation_Keep;
	}
}

WGPUAddressMode WebGPUAddressMode(ESamplerAddressMode Mode)
{
	switch (Mode)
	{
	case AM_Clamp: return WGPUAddressMode_ClampToEdge;
	case AM_Mirror: return WGPUAddressMode_MirrorRepeat;
	case AM_Border: return WGPUAddressMode_ClampToEdge; // no border color in WebGPU
	default: return WGPUAddressMode_Repeat;
	}
}
