// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GaussianSplatRenderPipeline.h"

#include "GaussianSplatCluster.h"
#include "GaussianSplatInverseToneCurveLUT.h"
#include "GaussianSplatRenderStats.h"
#include "GaussianSplatRenderContext.h"
#include "GaussianSplatRenderTile.h"

#include "SceneView.h"
#include "ScreenPass.h"
#include "GPUSort.h"
#include "GlobalShader.h"
#include "ShaderParameterStruct.h"
#include "ShaderCompilerCore.h"
#include "RenderGraphUtils.h"
#include "RenderGraphResources.h"
#include "PixelShaderUtils.h"
#include "RHIStaticStates.h"
#include "CommonRenderResources.h"
#include "DataDrivenShaderPlatformInfo.h"
#include "ProfilingDebugging/RealtimeGPUProfiler.h"
#include "PixelFormat.h"
#include "RHIGlobals.h"
#include "BlueNoise.h"
#include "SystemTextures.h"
#include "SceneRendering.h"
#include "Math/ScaleMatrix.h"
#include "Math/TranslationMatrix.h"

DECLARE_GPU_STAT(GaussianSplat);

static TAutoConsoleVariable<int32> CVarGaussianSplatDebug(
	TEXT("r.GaussianSplat.Debug"),
	0,
	TEXT("Enables debugging environment (default = 0)"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarGaussianSplatTileSize(
	TEXT("r.GaussianSplat.TileSize"),
	8,
	TEXT("The dimension for tiled rasterization (default = 8)"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarGaussianSplatMaxSplatOverlap(
	TEXT("r.GaussianSplat.MaxSplatOverlap"),
	16,
	TEXT("The maximum number of splat overlap to support (default = 16)\n")
	TEXT("Presented as the high-water mark for splat budget allocation: NumSplats * MaxSplatOverlap"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarGaussianSplatHardwareRasterization(
	TEXT("r.GaussianSplat.HardwareRasterization"),
	1,
	TEXT("Use hardware rasterization (VS+PS) instead of tiled compute (default = 1)"),
	ECVF_RenderThreadSafe | ECVF_ReadOnly);

static TAutoConsoleVariable<int32> CVarGaussianSplatGPUDrivenPipeline(
	TEXT("r.GaussianSplat.Debug.GPUDrivenPipeline"),
	1,
	TEXT("Enables GPU-Driven Pipeline (default = 1)\n")
	TEXT("Requires debug mode to toggle"),
	ECVF_RenderThreadSafe | ECVF_ReadOnly);

static TAutoConsoleVariable<int32> CVarGaussianSplatBlueNoise(
	TEXT("r.GaussianSplat.BlueNoise"),
	1,
	TEXT("Determines if Blue Noise is used (default = 1)"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarGaussianSplatDepth(
	TEXT("r.GaussianSplat.Depth"),
	0,
	TEXT("Determines if Gaussian Splats write to the depth buffer:\n")
	TEXT("0 = off (default)\n")
	TEXT("1 = hardware depth\n")
	TEXT("2 = stochastic depth\n")
	TEXT("3 = expected depth"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarGaussianSplatStochasticDepthFormat(
	TEXT("r.GaussianSplat.StochasticDepthFormat"),
	1,
	TEXT("Backing format for depth:\n")
	TEXT("0 = 8-bit unorm\n")
	TEXT("1 = 16-bit unorm (default)\n")
	TEXT("2 = 16-bit floating point\n")
	TEXT("3 = 32-bit floating point\n"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarGaussianSplatVelocity(
	TEXT("r.GaussianSplat.Velocity"),
	0,
	TEXT("Write into the scene velocity buffer (default = 0)\n")
	TEXT("Velocity writes require depth writes to also be enabled"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarGaussianSplatHardwareRasterizationOpacityThreshold(
	TEXT("r.GaussianSplat.HardwareRasterization.OpacityThreshold"),
	0.001f,
	TEXT("Minimum alpha for a fragment to be accepted (default = 0.001)"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarGaussianSplatShadingOpacityThreshold(
	TEXT("r.GaussianSplat.Shading.OpacityThreshold"),
	0.0f,
	TEXT("Minimum alpha for a Gaussian to be shaded (default = 0)"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarGaussianSplatShadingFrustumCull(
	TEXT("r.GaussianSplat.Debug.FrustumCull"),
	1,
	TEXT("Apply frustum culling during shading (default = 1)\n")
	TEXT("Requires debug mode to toggle"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarGaussianSplatClusterCulling(
	TEXT("r.GaussianSplat.Debug.ClusterCulling"),
	1,
	TEXT("Apply view-based culling to clusters (default = 1)\n")
	TEXT("Requires debug mode to toggle"),
	ECVF_RenderThreadSafe | ECVF_ReadOnly);

static TAutoConsoleVariable<float> CVarGaussianSplatExpectedDepthScale(
	TEXT("r.GaussianSplat.ExpectedDepthScale"),
	100.0f,
	TEXT("The scaling divisor when computing expected depth (default = 100)"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarGaussianSplatSortQuality(
	TEXT("r.GaussianSplat.SortQuality"),
	3,
	TEXT("Depth sort precision, lower bit-count leads to faster sorting with less stability\n")
	TEXT("0 = Reference, 32-bit precision \n")
	TEXT("1 = Low, 16-bit precision \n")
	TEXT("2 = Medium, 20-bit precision\n")
	TEXT("3 = High, 24-bit precision (default)"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarGaussianSplatGatherShadedSplats(
	TEXT("r.GaussianSplat.GatherShadedSplats"),
	-1,
	TEXT("Gather shaded splats into sorted order. Required for ES 3.1, optional for SM5\n")
	TEXT("-1 = auto-detect for the current platform (default)\n")
	TEXT(" 0 = off\n")
	TEXT(" 1 = on"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarGaussianSplatVertexAttributeFetch(
	TEXT("r.GaussianSplat.VertexAttributeFetch"),
	-1,
	TEXT("Use per-instance vertex attributes instead of SRV input during hardware rasterization\n")
	TEXT("Required for ES 3.1, optional for SM5\n")
	TEXT("-1 = auto-detect for the current platform (default)\n")
	TEXT(" 0 = off\n")
	TEXT(" 1 = on"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarGaussianSplatEmulateGLES31(
	TEXT("r.GaussianSplat.EmulateGLES31"),
	0,
	TEXT("Emulate execution for GL ES 3.1 (default=0)"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarGaussianSplatLOD(
	TEXT("r.GaussianSplat.LOD"),
	-1,
	TEXT("Determines active LOD setting\n")
	TEXT("-1: Screen-based LOD (default)\n")
	TEXT(" 0: LOD Level 0\n")
	TEXT(" 1: LOD Level 1\n")
	TEXT(" X: LOD Level X"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarGaussianSplatErrorThreshold(
	TEXT("r.GaussianSplat.ErrorThreshold"),
	1.0f,
	TEXT("Error Threshold for LOD in pixels (default=1)"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarGaussianSplatFalloff(
	TEXT("r.GaussianSplat.Falloff"),
	1,
	TEXT("Gaussian falloff function used during rasterization\n")
	TEXT("0: Standard Gaussian falloff, truncated at the boundary\n")
	TEXT("1: C0 continuous, peak normalized. Drives falloff to 0 at the boundary, and normalized based on peak intensity (default)\n")
	TEXT("2: C0 continuous, mass normalized. Drives falloff to 0 at the boundary, and normalized based on integrated energy\n")
	TEXT("3: C1 continuous, peak normalized. Drives falloff and slope to 0 at the boundary, and normalized based on peak intensity\n")
	TEXT("4: C1 continuous, mass normalized. Drives falloff and slope to 0 at the boundary, and normalized based on integrated energy"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarGaussianSplatDownsampleFactor(
	TEXT("r.GaussianSplat.DownsampleFactor"),
	1,
	TEXT("Integer divisor applied to rendered viewport (default = 1)"),
	ECVF_Scalability | ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarGaussianSplatTileRendering(
	TEXT("r.GaussianSplat.TileRendering"),
	0,
	TEXT("Enables tile rendering, which adds support for overlapping splat datasets (default = 0)."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarGaussianSplatTileSubdivisionLevel(
	TEXT("r.GaussianSplat.TileRendering.SubdivisionLevel"),
	1,
	TEXT("Uniformly subdivides tiling parameters\n")
	TEXT("0: 1 global tile\n")
	TEXT("1: 8 tiles (default)\n")
	TEXT("2: 64 tiles"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarGaussianSplatTileSplatBudgetMB(
	TEXT("r.GaussianSplat.TileRendering.SplatBudgetMB"),
	-1,
	TEXT("Determines splat buffer allocation size in MB\n")
	TEXT("When set to -1, the allocation size corresponds the largest data set being rendered (default = -1)"),
	ECVF_RenderThreadSafe);

namespace
{
	int32 GetTileSize()
	{
		return FMath::Max(CVarGaussianSplatTileSize.GetValueOnRenderThread(), 1);
	}

	int32 GetMaxSplatOverlap()
	{
		return FMath::Max(CVarGaussianSplatMaxSplatOverlap.GetValueOnRenderThread(), 1);
	}

	bool IsDebug()
	{
		return CVarGaussianSplatDebug.GetValueOnRenderThread() != 0;
	}

	enum class EGaussianSplatDepthMode : uint8
	{
		Off = 0,
		Hardware = 1,
		Stochastic = 2,
		Expected = 3
	};

	EGaussianSplatDepthMode GetDepthMode()
	{
		return static_cast<EGaussianSplatDepthMode>(FMath::Clamp(CVarGaussianSplatDepth.GetValueOnRenderThread(), 0, 3));
	}

	bool IsBlueNoiseEnabled()
	{
		return CVarGaussianSplatBlueNoise.GetValueOnRenderThread() != 0;
	}

	EPixelFormat GetStochasticDepthFormat()
	{
		switch (CVarGaussianSplatStochasticDepthFormat.GetValueOnRenderThread())
		{
		case 0:  return PF_G8;
		case 1:  return PF_G16;
		case 2:  return PF_R16F;
		default: return PF_R32_FLOAT;
		}
	}

	bool IsVelocityEnabled()
	{
		return CVarGaussianSplatVelocity.GetValueOnRenderThread() != 0;
	}

	float GetHardwareRasterizationOpacityThreshold()
	{
		return FMath::Max(CVarGaussianSplatHardwareRasterizationOpacityThreshold.GetValueOnRenderThread(), 0.0f);
	}

	float GetShadingOpacityThreshold()
	{
		return FMath::Max(CVarGaussianSplatShadingOpacityThreshold.GetValueOnRenderThread(), 0.0f);
	}

	bool IsFrustumCullingEnabledForShading()
	{
		return CVarGaussianSplatShadingFrustumCull.GetValueOnRenderThread() != 0;
	}

	bool IsClusterCullingEnabled()
	{
		return CVarGaussianSplatClusterCulling.GetValueOnRenderThread() != 0;
	}

	bool PlatformSupportsWaveOps(EShaderPlatform ShaderPlatform)
	{
		return FDataDrivenShaderPlatformInfo::GetSupportsWaveOperations(ShaderPlatform) == ERHIFeatureSupport::RuntimeGuaranteed;
	}

	int32 GetSortKeyBits(EShaderPlatform ShaderPlatform)
	{
		int32 SortKeyBits = 32;

		if (GaussianSplat::IsHardwareRasterization(ShaderPlatform))
		{
			int32 SortKeyMode = CVarGaussianSplatSortQuality.GetValueOnRenderThread();
			switch (SortKeyMode)
			{
			case 1:
				SortKeyBits = 16;
				break;
			case 2:
				SortKeyBits = 20;
				break;
			case 3:
				SortKeyBits = 24;
				break;
			//case 0:
			//default:
			//	SortKeyBits = 32;
			}
		}

		return SortKeyBits;
	}

	// Bits set in the radix-sort KeyMask (drives GetGPUSortPassCount): low N bits.
	uint32 GetSortKeyMask(EShaderPlatform ShaderPlatform)
	{
		const int32 Bits = GetSortKeyBits(ShaderPlatform);
		return (Bits >= 32) ? 0xFFFFFFFFu : ((1u << Bits) - 1u);
	}

	float GetExpectedDepthScale()
	{
		return FMath::Max(CVarGaussianSplatExpectedDepthScale.GetValueOnRenderThread(), 0.001f);
	}

	enum class EGaussianSplatFalloff : uint8
	{
		Standard = 0,
		C0_PeakNormalized = 1,
		C0_MassNormalized = 2,
		C1_PeakNormalized = 3,
		C1_MassNormalized = 4
	};

	EGaussianSplatFalloff GetFalloff()
	{
		return static_cast<EGaussianSplatFalloff>(FMath::Clamp(CVarGaussianSplatFalloff.GetValueOnRenderThread(), 0, 4));
	}

	FVector3f GetFalloffParameters()
	{
		const float RadiusSquared = GAUSSIAN_SPLAT_RADIUS_SQUARED;
		const float E = FMath::Exp(-RadiusSquared);

		// Gaussian function falloff applied in the form:
		// A * exp(-r^2) + B * r^2 + C
		// E = exp(-R^2), R = GAUSSIAN_SPLAT_RADIUS
		switch (GetFalloff())
		{
			// (exp(-r^2) - E) / (1 - E)
			case EGaussianSplatFalloff::C0_PeakNormalized:
			{
				const float Scale = 1.0f / (1.0f - E);
				return FVector3f(Scale, 0.0f, -E * Scale);
			}
			// (exp(-r^2) - E) / (1 - E * (1 + R^2))
			case EGaussianSplatFalloff::C0_MassNormalized:
			{
				const float Scale = 1.0f / (1.0f - E * (1.0f + RadiusSquared));
				return FVector3f(Scale, 0.0f, -E * Scale);
			}
			// (exp(-r^2) + E * r^2 - E * (1 + R^2)) / (1 - E * (1 + R^2))
			case EGaussianSplatFalloff::C1_PeakNormalized:
			{
				const float Scale = 1.0f / (1.0f - E * (1.0f + RadiusSquared));
				return FVector3f(Scale, E * Scale, -E * (1.0f + RadiusSquared) * Scale);
			}
			// (exp(-r^2) + E * r^2 - E * (1 + R^2)) / I, with I = (1 - E) + 0.5 * E * R^4 - E * (1 + R^2) * R^2
			case EGaussianSplatFalloff::C1_MassNormalized:
			{
				const float Integral = (1.0f - E) + 0.5f * E * RadiusSquared * RadiusSquared - E * (1.0f + RadiusSquared) * RadiusSquared;
				const float Scale = 1.0f / Integral;
				return FVector3f(Scale, E * Scale, -E * (1.0f + RadiusSquared) * Scale);
			}
			// exp(-r^2)
			default:
				return FVector3f(1.0f, 0.0f, 0.0f);
		}
	}

	bool IsGLES31EmulationEnabled()
	{
		return CVarGaussianSplatEmulateGLES31.GetValueOnRenderThread() != 0;
	}

	int32 GetDownsampleFactor()
	{
		return FMath::Clamp(CVarGaussianSplatDownsampleFactor.GetValueOnRenderThread(), 1, 8);
	}

	bool IsFeatureLevelES31(EShaderPlatform ShaderPlatform)
	{
		return FDataDrivenShaderPlatformInfo::GetMaxFeatureLevel(ShaderPlatform) == ERHIFeatureLevel::ES3_1;
	}

	// ES 3.1 restricts thread group to 128
	constexpr int32 GaussianSplatMaxES31ThreadGroupSize = 128;
	bool PlatformSupportsThreadGroupSize(EShaderPlatform ShaderPlatform, int32 ThreadGroupSize)
	{
		return ThreadGroupSize <= GaussianSplatMaxES31ThreadGroupSize || !IsFeatureLevelES31(ShaderPlatform);
	}

	bool PlatformSupportsSoftwareRasterization(EShaderPlatform ShaderPlatform)
	{
		return !IsFeatureLevelES31(ShaderPlatform);
	}

	bool PlatformSupportsStochasticDepth(EShaderPlatform ShaderPlatform)
	{
		return !IsFeatureLevelES31(ShaderPlatform);
	}

	bool SupportsSplatScratch(bool bHWRaster)
	{
		const EPixelFormatCapabilities RequiredCapabilities = EPixelFormatCapabilities::Texture2D
			| EPixelFormatCapabilities::TextureSample
			| EPixelFormatCapabilities::TextureLoad
			| EPixelFormatCapabilities::RenderTarget
			| (bHWRaster ? EPixelFormatCapabilities::TextureBlendable
				: EPixelFormatCapabilities::UAV | EPixelFormatCapabilities::TypedUAVLoad | EPixelFormatCapabilities::TypedUAVStore);
		
		const bool bSupported = GSupportsRenderTargetFormat_PF_FloatRGBA
			&& GPixelFormats[PF_FloatRGBA].Supported
			&& UE::PixelFormat::HasCapabilities(PF_FloatRGBA, RequiredCapabilities);
		
		static bool bWarnedUnsupportedScratch = false;
		if (!bSupported && !bWarnedUnsupportedScratch)
		{
			UE_LOGF(LogGaussianSplat, Warning, "Gaussian Splat RGBA16F scratch capabilities are unavailable. Inverse tone curve and expected depth are unavailable on unsupported rasterization paths.");
			bWarnedUnsupportedScratch = true;
		}

		return bSupported;
	}

	EGaussianSplatDepthMode GetDepthMode(EShaderPlatform ShaderPlatform)
	{
		const EGaussianSplatDepthMode Mode = GetDepthMode();
		if (Mode == EGaussianSplatDepthMode::Stochastic
			&& (!PlatformSupportsStochasticDepth(ShaderPlatform) || IsGLES31EmulationEnabled()))
		{
			// Degrade to a plain depth write rather than silently rendering without depth.
			return EGaussianSplatDepthMode::Hardware;
		}

		if (Mode == EGaussianSplatDepthMode::Expected
			&& !SupportsSplatScratch(GaussianSplat::IsHardwareRasterization(ShaderPlatform)))
		{
			// Expected depth uses RGBA16F for both color transmittance and depth moments.
			return EGaussianSplatDepthMode::Hardware;
		}

		return Mode;
	}

	// Sorting splats is required if the platform does not support SRVs in Vertex Shading
	bool IsGatherShadedSplatsEnabled(EShaderPlatform ShaderPlatform)
	{
		if (IsGLES31EmulationEnabled())
		{
			return true;
		}

		const int32 Mode = CVarGaussianSplatGatherShadedSplats.GetValueOnRenderThread();
		if (Mode >= 0)
		{
			return Mode != 0;
		}

		// TODO: Confirm that tiled GPUs perform better with the gather stage
		return !FDataDrivenShaderPlatformInfo::GetSupportsVertexShaderSRVs(ShaderPlatform)
			|| FDataDrivenShaderPlatformInfo::GetTargetsTiledGPU(ShaderPlatform);
	}

	// Vertex attribute fetch is required if the platform does not support SRVs in Vertex Shading
	bool IsVertexAttributeFetchEnabled(EShaderPlatform ShaderPlatform)
	{
		if (IsGLES31EmulationEnabled())
		{
			return true;
		}

		if (!FDataDrivenShaderPlatformInfo::GetSupportsVertexShaderSRVs(ShaderPlatform))
		{
			return true;
		}

		const int32 Mode = CVarGaussianSplatVertexAttributeFetch.GetValueOnRenderThread();
		if (Mode >= 0)
		{
			return Mode != 0;
		}

		return false;
	}
}

static FScreenPassTextureViewport GetSplatViewport(const FScreenPassRenderTarget& Output, int32 DownsampleFactor)
{
	if (DownsampleFactor > 1)
	{
		const FIntRect ViewRect(FIntPoint::ZeroValue, FIntPoint::DivideAndRoundUp(Output.ViewRect.Size(), DownsampleFactor));
		return FScreenPassTextureViewport(ViewRect.Size(), ViewRect);
	}
	return FScreenPassTextureViewport(Output);
}

static TUniformBufferRef<FViewUniformShaderParameters> CreateDownsampledViewUniformBuffer(const FSceneView& InView, const FScreenPassTextureViewport& Viewport)
{
	const FViewInfo& View = static_cast<const FViewInfo&>(InView);

	FViewUniformShaderParameters DownsampledViewParameters = *View.CachedViewUniformShaderParameters;
	View.SetupViewRectUniformBufferParameters(DownsampledViewParameters, Viewport.Extent, Viewport.Rect, View.ViewMatrices, View.PrevViewInfo.ViewMatrices);
	return TUniformBufferRef<FViewUniformShaderParameters>::CreateUniformBufferImmediate(DownsampledViewParameters, UniformBuffer_SingleFrame);
}

bool GaussianSplat::IsHardwareRasterization()
{
	return CVarGaussianSplatHardwareRasterization.GetValueOnRenderThread() != 0
		|| IsGLES31EmulationEnabled();
}

bool GaussianSplat::IsHardwareRasterization(EShaderPlatform ShaderPlatform)
{
	return IsHardwareRasterization() || !PlatformSupportsSoftwareRasterization(ShaderPlatform);
}

bool GaussianSplat::IsGPUDrivenPipeline()
{
	return CVarGaussianSplatHardwareRasterization.GetValueOnRenderThread() != 0 &&
		CVarGaussianSplatGPUDrivenPipeline.GetValueOnRenderThread() != 0;
}

struct FShadedGaussianSplatData
{
	FVector4f Position;
	FVector4f Axes;
	FVector4f Color;
};

struct FPackedShadedGaussianSplatData
{
	uint32 Data[6];
};
// Mirrors FPackedShadedGaussianSplatData in GaussianSplatCommon.ush
static_assert(sizeof(FPackedShadedGaussianSplatData) == 24, "Packed shaded splat stride must match the shader layout");

constexpr uint32 GaussianSplatPackedRecordUInt32Count = sizeof(FPackedShadedGaussianSplatData) / sizeof(uint32);

// Attribute layout must match FPackedShadedGaussianSplatData
class FGaussianSplatInstanceVertexDeclaration : public FRenderResource
{
public:
	FVertexDeclarationRHIRef VertexDeclarationRHI;

	virtual ~FGaussianSplatInstanceVertexDeclaration() = default;

	virtual void InitRHI(FRHICommandListBase& RHICmdList) override
	{
		// TODO: Consider VET_Half2 for implicit floating-point conversion if platform supports it
		constexpr uint16 Stride = sizeof(FPackedShadedGaussianSplatData);
		FVertexDeclarationElementList Elements;
		Elements.Add(FVertexElement(0,  0, VET_UInt2, 0, Stride, /*bUseInstanceIndex*/ true)); // ViewZ, NDC
		Elements.Add(FVertexElement(0,  8, VET_UInt2, 1, Stride, /*bUseInstanceIndex*/ true)); // Axes
		Elements.Add(FVertexElement(0, 16, VET_UInt2, 2, Stride, /*bUseInstanceIndex*/ true)); // Color
		VertexDeclarationRHI = PipelineStateCache::GetOrCreateVertexDeclaration(Elements);
	}

	virtual void ReleaseRHI() override
	{
		VertexDeclarationRHI.SafeRelease();
	}
};

static TGlobalResource<FGaussianSplatInstanceVertexDeclaration> GGaussianSplatInstanceVertexDeclaration;

// Mirrors FGaussianSplatCluster in GaussianSplatCommon.ush
static_assert(sizeof(FGaussianSplatCluster) == 48, "Cluster stride must match the shader layout");

class FCullClustersCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FCullClustersCS);
	SHADER_USE_PARAMETER_STRUCT(FCullClustersCS, FGlobalShader);

	// Permutations
	using FPermutationDomain = TShaderPermutationDomain<>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		// Scene data
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)

		// Transform data
		SHADER_PARAMETER(FMatrix44f, LocalToWorld)
		SHADER_PARAMETER(FMatrix44f, TileWorldToClip)
		SHADER_PARAMETER(FMatrix44f, TileViewToClip)

		// Cluster data
		SHADER_PARAMETER(uint32, EnableFrustumCulling)
		SHADER_PARAMETER(uint32, NumSplats)
		SHADER_PARAMETER(uint32, SplatIndexOffset)
		SHADER_PARAMETER(uint32, NumClusters)
		SHADER_PARAMETER(uint32, SplatCapacity)
		SHADER_PARAMETER(float, PointScaleFactor)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FGaussianSplatCluster>, ClusterBuffer)

		// Tile data
		SHADER_PARAMETER(uint32, EnableTile)
		SHADER_PARAMETER(float, TileScaleBound)

		// LOD data
		SHADER_PARAMETER(int32, LOD)
		SHADER_PARAMETER(float, ErrorThreshold)

		// Output
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RWClusterOutputBuffer)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RWClusterCount)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RWReservedSplatCount)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RWRenderOverflow)
	END_SHADER_PARAMETER_STRUCT()

	static int32 GetThreadGroupSize1D() { return 64; }

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE_1D"), GetThreadGroupSize1D());

		// Unconditional, unlike the shading pass this has no non-compacting path to opt out of
		if (PlatformSupportsWaveOps(Parameters.Platform))
		{
			OutEnvironment.SetDefine(TEXT("GAUSSIAN_SPLAT_USE_WAVE_OPS"), 1);
			OutEnvironment.CompilerFlags.Add(CFLAG_WaveOperations);
		}
	}
};

IMPLEMENT_GLOBAL_SHADER(FCullClustersCS, "/Plugin/GaussianSplat/Private/GaussianSplatCullClusters.usf", "MainCS", SF_Compute);

class FGaussianSplatShadeIndirectArgsCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FGaussianSplatShadeIndirectArgsCS);
	SHADER_USE_PARAMETER_STRUCT(FGaussianSplatShadeIndirectArgsCS, FGlobalShader);

	using FPermutationDomain = TShaderPermutationDomain<>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, ClusterCountBuffer)
		SHADER_PARAMETER(FUintVector2, DimensionLimit)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RWShadeIndirectArgs)
	END_SHADER_PARAMETER_STRUCT()
};

IMPLEMENT_GLOBAL_SHADER(FGaussianSplatShadeIndirectArgsCS, "/Plugin/GaussianSplat/Private/GaussianSplatShadeIndirectArgs.usf", "MainCS", SF_Compute);


class FShadeGaussianSplatCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FShadeGaussianSplatCS);
	SHADER_USE_PARAMETER_STRUCT(FShadeGaussianSplatCS, FGlobalShader);

	// Permutations
	class FShaderDebug : SHADER_PERMUTATION_BOOL("SHADER_DEBUG");
	class FSHDegree : SHADER_PERMUTATION_INT ("SH_DEGREE", 4);
	using FPermutationDomain = TShaderPermutationDomain<FShaderDebug, FSHDegree>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		// Scene data
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		// Need private dependency on the Renderer module in your Build.cs:
		// PrivateDependencyModuleNames.Add("Renderer");
		// SHADER_PARAMETER_STRUCT_INCLUDE(FSceneTextureParameters, SceneTextures)

		// Debug pipeline configurations require FShaderDebug=1
		SHADER_PARAMETER(uint32, DebugGpuDrivenPipeline)
		SHADER_PARAMETER(uint32, DebugFrustumCull)
		SHADER_PARAMETER(uint32, DebugWriteSortKeys)

		// Transform data
		SHADER_PARAMETER(FMatrix44f, LocalToWorld)
		SHADER_PARAMETER(FMatrix44f, WorldToLocal)

		// Buffer data
		SHADER_PARAMETER(uint32, EnableTile)
		SHADER_PARAMETER(FVector4f, TilePixelRect)
		SHADER_PARAMETER(FUintVector2, TileSortKeys)
		SHADER_PARAMETER(uint32, NumSplats)
		SHADER_PARAMETER(uint32, SplatIndexOffset)
		SHADER_PARAMETER_RDG_BUFFER_SRV(ByteAddressBuffer, GaussianSplatBuffer)

		// Cluster dispatch
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FGaussianSplatCluster>, ClusterBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, ClusterIndexBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, ClusterCountBuffer)
		RDG_BUFFER_ACCESS(IndirectArgs, ERHIAccess::IndirectArgs)

		// Compression
		SHADER_PARAMETER(uint32, BufferFormat)
		SHADER_PARAMETER(uint32, BufferStride)
		SHADER_PARAMETER(FVector3f, ScaleScale)
		SHADER_PARAMETER(FVector3f, ScaleBias)
		SHADER_PARAMETER(FVector3f, SHScale)
		SHADER_PARAMETER(FVector3f, SHBias)
		SHADER_PARAMETER(FVector4f, ColorScale)
		SHADER_PARAMETER(FVector4f, ColorBias)

		// Spherical harmonics
		SHADER_PARAMETER(uint32, SHCoordinateSpace)

		// Per-component overrides
		SHADER_PARAMETER(float, PointScaleFactor)
		SHADER_PARAMETER(float, OpacityScale)

		SHADER_PARAMETER(float, OpacityThreshold)
		SHADER_PARAMETER(float, CovarianceScale)

		// Output
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FPackedShadedGaussianSplatData>, RWShadedGaussianSplatBuffer)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RWSplatCount)

		// Optional sort-key data
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RWSortKeys)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RWSortValues)
		SHADER_PARAMETER(uint32, SortKeyFrontToBack)
		SHADER_PARAMETER(uint32, SortKeyBits)
	END_SHADER_PARAMETER_STRUCT()

	static int32 GetThreadGroupSize1D() { return 64; }

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE_1D"), GetThreadGroupSize1D());

		if (PlatformSupportsWaveOps(Parameters.Platform))
		{
			OutEnvironment.SetDefine(TEXT("GAUSSIAN_SPLAT_USE_WAVE_OPS"), 1);
			OutEnvironment.CompilerFlags.Add(CFLAG_WaveOperations);
		}
	}
};

IMPLEMENT_GLOBAL_SHADER(FShadeGaussianSplatCS, "/Plugin/GaussianSplat/Private/GaussianSplatShading.usf", "MainCS", SF_Compute);

// Applies the inverse tone curve to the splat scratch, then composites onto SceneColor
// via ROP premultiplied alpha-over with transmittance carried in .a to match UE
// SceneColor convention.
class FInverseToneCurvePostBlendPS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FInverseToneCurvePostBlendPS);
	SHADER_USE_PARAMETER_STRUCT(FInverseToneCurvePostBlendPS, FGlobalShader);

	class FApplyInverseToneCurve : SHADER_PERMUTATION_BOOL("APPLY_INVERSE_TONE_CURVE");
	using FPermutationDomain = TShaderPermutationDomain<FApplyInverseToneCurve>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER_STRUCT(FScreenPassTextureInput, SplatColor)
		SHADER_PARAMETER_TEXTURE(Texture3D, InverseToneCurveLUT)
		SHADER_PARAMETER_SAMPLER(SamplerState, InverseToneCurveLUTSampler)
		SHADER_PARAMETER(FScreenTransform, SvPositionToInputTextureUV)
		SHADER_PARAMETER(float, Strength)
		SHADER_PARAMETER(float, InverseToneCurveLUTEdge)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()
};

IMPLEMENT_GLOBAL_SHADER(FInverseToneCurvePostBlendPS, "/Plugin/GaussianSplat/Private/GaussianSplatInverseToneCurvePostBlend.usf", "MainPS", SF_Pixel);

struct FTileCountDebugData
{
	FIntPoint Tile0;
	FIntPoint Tile1;
};

class FTileCountGaussianSplatCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FTileCountGaussianSplatCS);
	SHADER_USE_PARAMETER_STRUCT(FTileCountGaussianSplatCS, FGlobalShader);

	// Permutations
	class FShaderDebug : SHADER_PERMUTATION_BOOL("SHADER_DEBUG");
	using FPermutationDomain = TShaderPermutationDomain<FShaderDebug>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)

		SHADER_PARAMETER(uint32, NumSplats)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FShadedGaussianSplatData>, ShadedGaussianSplatBuffer)

		SHADER_PARAMETER(FIntPoint, TileSize)
		SHADER_PARAMETER(FIntPoint, TileDimension)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RWTileCountBuffer)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RWMinDepthPerTileBuffer)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RWMaxDepthPerTileBuffer)

		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FTileCountDebugData>, RWTileDebugBuffer)
	END_SHADER_PARAMETER_STRUCT()

	static int32 GetThreadGroupSize1D() { return 64; }

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return PlatformSupportsSoftwareRasterization(Parameters.Platform);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE_1D"), GetThreadGroupSize1D());
	}
};

IMPLEMENT_GLOBAL_SHADER(FTileCountGaussianSplatCS, "/Plugin/GaussianSplat/Private/GaussianSplatTileCount.usf", "MainCS", SF_Compute);

class FPrefixSumGaussianSplatCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FPrefixSumGaussianSplatCS);
	SHADER_USE_PARAMETER_STRUCT(FPrefixSumGaussianSplatCS, FGlobalShader);

	// Permutations
	using FPermutationDomain = TShaderPermutationDomain<>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER(uint32, NumItems)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, ItemBuffer)

		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RWPrefixSumBuffer)
	END_SHADER_PARAMETER_STRUCT()

	static int32 GetThreadGroupSize1D() { return 1024; }

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return PlatformSupportsSoftwareRasterization(Parameters.Platform)
			&& PlatformSupportsThreadGroupSize(Parameters.Platform, GetThreadGroupSize1D());
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE_1D"), GetThreadGroupSize1D());
		OutEnvironment.SetDefine(TEXT("NUM_THREADS_PER_GROUP"), GetThreadGroupSize1D());
	}
};

IMPLEMENT_GLOBAL_SHADER(FPrefixSumGaussianSplatCS, "/Plugin/GaussianSplat/Private/GaussianSplatPrefixSum.usf", "MainCS", SF_Compute);

class FFillSplatIndexListGaussianSplatCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FFillSplatIndexListGaussianSplatCS);
	SHADER_USE_PARAMETER_STRUCT(FFillSplatIndexListGaussianSplatCS, FGlobalShader);

	// Permutations
	using FPermutationDomain = TShaderPermutationDomain<>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)

		// Splat data
		SHADER_PARAMETER(uint32, NumSplats)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FShadedGaussianSplatData>, ShadedGaussianSplatBuffer)

		SHADER_PARAMETER(FIntPoint, TileSize)
		SHADER_PARAMETER(FIntPoint, TileDimension)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, SplatOffsetPerTileBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, MinDepthPerTileBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, MaxDepthPerTileBuffer)

		// Output
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RWNumSplatsPerTileBuffer)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RWSortKeyBuffer)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RWSplatIndexBuffer)
	END_SHADER_PARAMETER_STRUCT()

	static int32 GetThreadGroupSize1D() { return 64; }

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return PlatformSupportsSoftwareRasterization(Parameters.Platform);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE_1D"), GetThreadGroupSize1D());
	}
};

IMPLEMENT_GLOBAL_SHADER(FFillSplatIndexListGaussianSplatCS, "/Plugin/GaussianSplat/Private/GaussianSplatFillSplatIndexBuffer.usf", "MainCS", SF_Compute);

class FGaussianSplatDrawIndirectArgsCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FGaussianSplatDrawIndirectArgsCS);
	SHADER_USE_PARAMETER_STRUCT(FGaussianSplatDrawIndirectArgsCS, FGlobalShader);

	using FPermutationDomain = TShaderPermutationDomain<>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, SplatCountBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, RenderOverflow)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RWDrawIndirectArgs)
		SHADER_PARAMETER_STRUCT_INCLUDE(FGaussianSplatStatsParameters, Stats)
	END_SHADER_PARAMETER_STRUCT()
};

IMPLEMENT_GLOBAL_SHADER(FGaussianSplatDrawIndirectArgsCS, "/Plugin/GaussianSplat/Private/GaussianSplatDrawIndirectArgs.usf", "MainCS", SF_Compute);

BEGIN_SHADER_PARAMETER_STRUCT(FGPUSortPassParameters, )
	SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, RemoteKeySRVs0)
	SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, RemoteKeySRVs1)
	SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RemoteKeyUAVs0)
	SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RemoteKeyUAVs1)

	SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, RemoteValueSRVs0)
	SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, RemoteValueSRVs1)
	SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RemoteValueUAVs0)
	SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RemoteValueUAVs1)

	// Bound only on the indirect path (SortGPUBuffersIndirect); left null for the direct path.
	SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, SplatCountSRV)
END_SHADER_PARAMETER_STRUCT()

class FRasterizeGaussianSplatCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FRasterizeGaussianSplatCS);
	SHADER_USE_PARAMETER_STRUCT(FRasterizeGaussianSplatCS, FGlobalShader);

	// Permutations
	using FPermutationDomain = TShaderPermutationDomain<>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		// Scene data
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		// Need private dependency on the Renderer module in your Build.cs:
		// PrivateDependencyModuleNames.Add("Renderer");
		// SHADER_PARAMETER_STRUCT_INCLUDE(FSceneTextureParameters, SceneTextures)

		// Splat data
		SHADER_PARAMETER(uint32, NumSplats)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FShadedGaussianSplatData>, ShadedGaussianSplatBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint32>, SortedIndexBuffer)
		SHADER_PARAMETER(FVector3f, FalloffParameters)

		// Output
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, RWColorTexture)
	END_SHADER_PARAMETER_STRUCT()

	static int32 GetThreadGroupSize2D() { return 8; }

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return PlatformSupportsSoftwareRasterization(Parameters.Platform);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE_2D"), GetThreadGroupSize2D());
		OutEnvironment.CompilerFlags.Add(CFLAG_AllowTypedUAVLoads);
	}
};

IMPLEMENT_GLOBAL_SHADER(FRasterizeGaussianSplatCS, "/Plugin/GaussianSplat/Private/GaussianSplatRasterization.usf", "MainCS", SF_Compute);

class FTileRasterizeGaussianSplatCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FTileRasterizeGaussianSplatCS);
	SHADER_USE_PARAMETER_STRUCT(FTileRasterizeGaussianSplatCS, FGlobalShader);

	// Permutations
	using FPermutationDomain = TShaderPermutationDomain<>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		// Scene data
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		// Need private dependency on the Renderer module in your Build.cs:
		// PrivateDependencyModuleNames.Add("Renderer");
		// SHADER_PARAMETER_STRUCT_INCLUDE(FSceneTextureParameters, SceneTextures)

		// Splat data
		SHADER_PARAMETER(uint32, NumSplats)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FShadedGaussianSplatData>, ShadedGaussianSplatBuffer)

		SHADER_PARAMETER(FIntPoint, TileSize)
		SHADER_PARAMETER(FIntPoint, TileDimension)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, NumSplatsPerTileBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, SplatOffsetPerTileBuffer)

		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, SplatIndexBuffer)
		SHADER_PARAMETER(FVector3f, FalloffParameters)

		// Output
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, RWColorTexture)
	END_SHADER_PARAMETER_STRUCT()

	static int32 GetThreadGroupSize2D() { return 8; }

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return PlatformSupportsSoftwareRasterization(Parameters.Platform);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE_2D"), GetThreadGroupSize2D());
		OutEnvironment.CompilerFlags.Add(CFLAG_AllowTypedUAVLoads);
	}
};

IMPLEMENT_GLOBAL_SHADER(FTileRasterizeGaussianSplatCS, "/Plugin/GaussianSplat/Private/GaussianSplatTileRasterize.usf", "MainCS", SF_Compute);

class FGatherShadedGaussianSplatCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FGatherShadedGaussianSplatCS);
	SHADER_USE_PARAMETER_STRUCT(FGatherShadedGaussianSplatCS, FGlobalShader);

	class FGpuDrivenPipeline : SHADER_PERMUTATION_BOOL("GAUSSIAN_SPLAT_GPU_DRIVEN_PIPELINE");
	class FVertexAttributeFetch : SHADER_PERMUTATION_BOOL("GAUSSIAN_SPLAT_VERTEX_ATTRIBUTE_FETCH");
	using FPermutationDomain = TShaderPermutationDomain<FGpuDrivenPipeline, FVertexAttributeFetch>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)

		SHADER_PARAMETER(uint32, NumSplats)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FShadedGaussianSplatData>, ShadedGaussianSplatBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, SortedIndexBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, SplatCountBuffer)

		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FPackedShadedGaussianSplatData>, RWGatheredShadedGaussianSplatBuffer)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, RWGatheredShadedGaussianSplatVertexBuffer)
	END_SHADER_PARAMETER_STRUCT()

	static int32 GetThreadGroupSize1D() { return 64; }

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE_1D"), GetThreadGroupSize1D());
	}
};

IMPLEMENT_GLOBAL_SHADER(FGatherShadedGaussianSplatCS, "/Plugin/GaussianSplat/Private/GaussianSplatGatherShadedSplats.usf", "MainCS", SF_Compute);

class FHardwareRasterizeGaussianSplatVS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FHardwareRasterizeGaussianSplatVS);
	SHADER_USE_PARAMETER_STRUCT(FHardwareRasterizeGaussianSplatVS, FGlobalShader);

	class FGatherShadedSplats : SHADER_PERMUTATION_BOOL("GAUSSIAN_SPLAT_GATHER_SHADED_SPLATS");
	class FVertexAttributeFetch : SHADER_PERMUTATION_BOOL("GAUSSIAN_SPLAT_VERTEX_ATTRIBUTE_FETCH");
	using FPermutationDomain = TShaderPermutationDomain<FGatherShadedSplats, FVertexAttributeFetch>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FShadedGaussianSplatData>, ShadedGaussianSplatBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, SortedIndexBuffer)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		const FPermutationDomain PermutationVector(Parameters.PermutationId);

		if (PermutationVector.Get<FVertexAttributeFetch>() && !PermutationVector.Get<FGatherShadedSplats>())
		{
			return false;
		}

		if (!FDataDrivenShaderPlatformInfo::GetSupportsVertexShaderSRVs(Parameters.Platform)
			&& !PermutationVector.Get<FVertexAttributeFetch>())
		{
			return false;
		}

		return true;
	}
};

class FHardwareRasterizeGaussianSplatPS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FHardwareRasterizeGaussianSplatPS);
	SHADER_USE_PARAMETER_STRUCT(FHardwareRasterizeGaussianSplatPS, FGlobalShader);

	class FWriteStochasticDepth : SHADER_PERMUTATION_BOOL("WRITE_STOCHASTIC_DEPTH");
	class FWriteVelocity : SHADER_PERMUTATION_BOOL("WRITE_VELOCITY");
	class FUseBlueNoise : SHADER_PERMUTATION_BOOL("USE_BLUE_NOISE");
	class FWriteExpectedDepth : SHADER_PERMUTATION_BOOL("WRITE_EXPECTED_DEPTH");
	class FSuperSample : SHADER_PERMUTATION_BOOL("GAUSSIAN_SPLAT_SUPERSAMPLE");
	using FPermutationDomain = TShaderPermutationDomain<FWriteStochasticDepth, FWriteVelocity, FUseBlueNoise, FWriteExpectedDepth, FSuperSample>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER_STRUCT_REF(FBlueNoise, BlueNoise)
		SHADER_PARAMETER(float, OpacityThreshold)
		SHADER_PARAMETER(float, ExpectedDepthScale)
		SHADER_PARAMETER(FVector3f, FalloffParameters)
		SHADER_PARAMETER(int32, SuperSampleGrid)
		SHADER_PARAMETER(uint32, StochasticSeedOffset)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		const FPermutationDomain PermutationVector(Parameters.PermutationId);
		// Stochastic depth needs per-render-target blend state
		if (PermutationVector.Get<FWriteStochasticDepth>() && !PlatformSupportsStochasticDepth(Parameters.Platform))
		{
			return false;
		}
		// Blue Noise is only conditionally used when stochastic depth is also active
		if (!PermutationVector.Get<FWriteStochasticDepth>() && PermutationVector.Get<FUseBlueNoise>())
		{
			return false;
		}
		if (PermutationVector.Get<FWriteStochasticDepth>() && PermutationVector.Get<FWriteVelocity>())
		{
			return false;
		}
		if (PermutationVector.Get<FWriteExpectedDepth>() &&
			(PermutationVector.Get<FWriteStochasticDepth>() || PermutationVector.Get<FWriteVelocity>() || PermutationVector.Get<FUseBlueNoise>()))
		{
			return false;
		}
		return true;
	}
};

BEGIN_SHADER_PARAMETER_STRUCT(FHardwareRasterizeGaussianSplatPassParameters, )
	SHADER_PARAMETER_STRUCT_INCLUDE(FHardwareRasterizeGaussianSplatVS::FParameters, VS)
	SHADER_PARAMETER_STRUCT_INCLUDE(FHardwareRasterizeGaussianSplatPS::FParameters, PS)
	RDG_BUFFER_ACCESS(DrawIndirectArgs, ERHIAccess::IndirectArgs)
	RDG_BUFFER_ACCESS(GatheredSplatVertexBuffer, ERHIAccess::VertexOrIndexBuffer)
	RENDER_TARGET_BINDING_SLOTS()
END_SHADER_PARAMETER_STRUCT()

IMPLEMENT_GLOBAL_SHADER(FHardwareRasterizeGaussianSplatVS, "/Plugin/GaussianSplat/Private/GaussianSplatHardwareRasterize.usf", "MainVS", SF_Vertex);
IMPLEMENT_GLOBAL_SHADER(FHardwareRasterizeGaussianSplatPS, "/Plugin/GaussianSplat/Private/GaussianSplatHardwareRasterize.usf", "MainPS", SF_Pixel);

// Resolves the stochastic splat-depth target into scene depth (writes SV_Depth).
class FGaussianSplatResolveDepthPS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FGaussianSplatResolveDepthPS);
	SHADER_USE_PARAMETER_STRUCT(FGaussianSplatResolveDepthPS, FGlobalShader);

	class FWriteVelocity : SHADER_PERMUTATION_BOOL("WRITE_VELOCITY");
	using FPermutationDomain = TShaderPermutationDomain<FWriteVelocity>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float>, DepthTexture)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return PlatformSupportsStochasticDepth(Parameters.Platform);
	}
};

IMPLEMENT_GLOBAL_SHADER(FGaussianSplatResolveDepthPS, "/Plugin/GaussianSplat/Private/GaussianSplatHardwareRasterize.usf", "MainPS_ResolveDepth", SF_Pixel);

class FGaussianSplatExpectedDepthPS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FGaussianSplatExpectedDepthPS);
	SHADER_USE_PARAMETER_STRUCT(FGaussianSplatExpectedDepthPS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, DepthMomentsTexture)
		SHADER_PARAMETER(float, ExpectedDepthScale)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()
};

IMPLEMENT_GLOBAL_SHADER(FGaussianSplatExpectedDepthPS, "/Plugin/GaussianSplat/Private/GaussianSplatHardwareRasterize.usf", "MainPS_ExpectedDepth", SF_Pixel);

class FGaussianSplatResolveVelocityPS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FGaussianSplatResolveVelocityPS);
	SHADER_USE_PARAMETER_STRUCT(FGaussianSplatResolveVelocityPS, FGlobalShader);

	class FUseBlueNoise : SHADER_PERMUTATION_BOOL("USE_BLUE_NOISE");
	using FPermutationDomain = TShaderPermutationDomain<FUseBlueNoise>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER_STRUCT_REF(FBlueNoise, BlueNoise)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, DepthMomentsTexture)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()
};

IMPLEMENT_GLOBAL_SHADER(FGaussianSplatResolveVelocityPS, "/Plugin/GaussianSplat/Private/GaussianSplatHardwareRasterize.usf", "MainPS_ResolveVelocity", SF_Pixel);

class FGaussianSplatDownsampleDepthPS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FGaussianSplatDownsampleDepthPS);
	SHADER_USE_PARAMETER_STRUCT(FGaussianSplatDownsampleDepthPS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float>, SceneDepthTexture)
		SHADER_PARAMETER(FScreenTransform, SvPositionToSourcePixel)
		SHADER_PARAMETER(FIntPoint, SourcePixelMax)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()
};

IMPLEMENT_GLOBAL_SHADER(FGaussianSplatDownsampleDepthPS, "/Plugin/GaussianSplat/Private/GaussianSplatDownsample.usf", "MainPS_DownsampleDepth", SF_Pixel);

class FGaussianSplatUpsampleDepthPS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FGaussianSplatUpsampleDepthPS);
	SHADER_USE_PARAMETER_STRUCT(FGaussianSplatUpsampleDepthPS, FGlobalShader);

	class FWriteVelocity : SHADER_PERMUTATION_BOOL("WRITE_VELOCITY");
	using FPermutationDomain = TShaderPermutationDomain<FWriteVelocity>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float>, SplatDepthTexture)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float>, SceneDepthTexture)
		SHADER_PARAMETER(FScreenTransform, SvPositionToDownsampledPixel)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()
};

IMPLEMENT_GLOBAL_SHADER(FGaussianSplatUpsampleDepthPS, "/Plugin/GaussianSplat/Private/GaussianSplatDownsample.usf", "MainPS_UpsampleDepth", SF_Pixel);

class FHardwareRasterizeStochasticDepthPS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FHardwareRasterizeStochasticDepthPS);
	SHADER_USE_PARAMETER_STRUCT(FHardwareRasterizeStochasticDepthPS, FGlobalShader);

	class FUseBlueNoise : SHADER_PERMUTATION_BOOL("USE_BLUE_NOISE");
	class FWriteVelocity : SHADER_PERMUTATION_BOOL("WRITE_VELOCITY");
	using FPermutationDomain = TShaderPermutationDomain<FUseBlueNoise, FWriteVelocity>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER_STRUCT_REF(FBlueNoise, BlueNoise)
		SHADER_PARAMETER(FVector3f, FalloffParameters)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return PlatformSupportsStochasticDepth(Parameters.Platform);
	}
};

BEGIN_SHADER_PARAMETER_STRUCT(FHardwareRasterizeStochasticDepthPassParameters, )
	SHADER_PARAMETER_STRUCT_INCLUDE(FHardwareRasterizeGaussianSplatVS::FParameters, VS)
	SHADER_PARAMETER_STRUCT_INCLUDE(FHardwareRasterizeStochasticDepthPS::FParameters, PS)
	RDG_BUFFER_ACCESS(DrawIndirectArgs, ERHIAccess::IndirectArgs)
	RENDER_TARGET_BINDING_SLOTS()
END_SHADER_PARAMETER_STRUCT()

IMPLEMENT_GLOBAL_SHADER(FHardwareRasterizeStochasticDepthPS, "/Plugin/GaussianSplat/Private/GaussianSplatHardwareRasterize.usf", "MainPS_StochasticDepth", SF_Pixel);

FIntPoint CalcTileDimension(const FIntRect& ViewRect)
{
	FIntPoint TileDimension = FIntPoint(
		FMath::DivideAndRoundUp(ViewRect.Width(), GetTileSize()),
		FMath::DivideAndRoundUp(ViewRect.Height(), GetTileSize())
	);
	return TileDimension;
}

uint32 CalcTiles(const FIntRect& ViewRect)
{
	const int32 TilesX = FMath::DivideAndRoundUp(ViewRect.Width(), GetTileSize());
	const int32 TilesY = FMath::DivideAndRoundUp(ViewRect.Height(), GetTileSize());
	const uint32 NumTiles = TilesX * TilesY;
	return NumTiles;
}

uint64 GaussianSplat::FRenderBuffers::GetSizeInBytes() const
{
	uint64 SizeInBytes = 0;
	for (FRDGBufferRef Buffer : {
		ClusterIndices, ClusterCount, ReservedSplatCount, ShadedSplats, SplatCount, SortKeys[0], SortKeys[1], SortValues[0], SortValues[1],
		GatheredSplats, ShadeIndirectArgs, DrawIndirectArgs, Overflow })
	{
		if (Buffer != nullptr)
		{
			SizeInBytes += uint64(Buffer->Desc.BytesPerElement) * Buffer->Desc.NumElements;
		}
	}

	return SizeInBytes;
}

static GaussianSplat::FRenderBuffers CreateRenderBuffers(
	FRDGBuilder& GraphBuilder,
	const FSceneView& View,
	const GaussianSplat::FRenderContext& Context,
	bool bHardwareRaster,
	FIntPoint RasterExtent
)
{
	GaussianSplat::FRenderBuffers Buffers;
	Buffers.Overflow = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), 1), TEXT("GaussianSplat.Overflow"));
	Buffers.ClusterIndices = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), Context.ClusterCapacity), TEXT("GaussianSplat.ClusterIndexBuffer"));
	Buffers.ClusterCount = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), 1), TEXT("GaussianSplat.ClusterCount"));
	Buffers.ReservedSplatCount = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), 1), TEXT("GaussianSplat.ReservedSplatCount"));
	Buffers.ShadedSplats = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(FPackedShadedGaussianSplatData), Context.SplatCapacity), TEXT("GaussianSplat.ShadedBuffer"));
	Buffers.ShadeIndirectArgs = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateIndirectDesc<FRHIDispatchIndirectParameters>(1), TEXT("GaussianSplat.ShadeIndirectArgs"));

	if (bHardwareRaster)
	{
		const FRDGBufferDesc SortDesc = FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), Context.SplatCapacity);
		Buffers.SortKeys[0] = GraphBuilder.CreateBuffer(SortDesc, TEXT("GaussianSplat.SortKeyBuffer"));
		Buffers.SortValues[0] = GraphBuilder.CreateBuffer(SortDesc, TEXT("GaussianSplat.SplatIndexBuffer"));

		if (Context.bGPUDriven)
		{
			Buffers.SortKeys[1] = GraphBuilder.RegisterExternalBuffer(AllocatePooledBuffer(SortDesc, TEXT("GaussianSplat.SortKeys1")));
			Buffers.SortValues[1] = GraphBuilder.RegisterExternalBuffer(AllocatePooledBuffer(SortDesc, TEXT("GaussianSplat.SortValues1")));
		}
		else
		{
			Buffers.SortKeys[1] = GraphBuilder.CreateBuffer(SortDesc, TEXT("GaussianSplat.SortKeys1"));
			Buffers.SortValues[1] = GraphBuilder.CreateBuffer(SortDesc, TEXT("GaussianSplat.SortValues1"));
		}

		const bool bVertexAttributeFetch = IsVertexAttributeFetchEnabled(View.GetShaderPlatform());
		if (bVertexAttributeFetch || IsGatherShadedSplatsEnabled(View.GetShaderPlatform()))
		{
			const FRDGBufferDesc GatheredDesc = bVertexAttributeFetch
				? FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), Context.SplatCapacity * GaussianSplatPackedRecordUInt32Count)
				: FRDGBufferDesc::CreateStructuredDesc(sizeof(FPackedShadedGaussianSplatData), Context.SplatCapacity);
			Buffers.GatheredSplats = GraphBuilder.CreateBuffer(GatheredDesc, TEXT("GaussianSplat.GatheredShadedBuffer"));
		}

		if (GetDepthMode(View.GetShaderPlatform()) == EGaussianSplatDepthMode::Stochastic)
		{
			const FRDGTextureDesc StochasticDepthDesc = FRDGTextureDesc::Create2D(
				RasterExtent,
				GetStochasticDepthFormat(),
				FClearValueBinding::Black,
				TexCreate_ShaderResource | TexCreate_RenderTargetable);
			Buffers.StochasticDepth = GraphBuilder.CreateTexture(StochasticDepthDesc, TEXT("GaussianSplat.StochasticDepth"));
			AddClearRenderTargetPass(GraphBuilder, Buffers.StochasticDepth);
		}
	}

	if (Context.bGPUDriven)
	{
		Buffers.SplatCount = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), 1), TEXT("GaussianSplat.SplatCount"));
		Buffers.DrawIndirectArgs = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateIndirectDesc<FRHIDrawIndirectParameters>(1), TEXT("GaussianSplat.DrawIndirectArgs"));
	}

	return Buffers;
}

static bool IsSplatVelocityWritten(EGaussianSplatDepthMode DepthMode, FRDGTextureRef SceneVelocityTexture)
{
	return IsVelocityEnabled()
		&& DepthMode != EGaussianSplatDepthMode::Off
		&& SceneVelocityTexture != nullptr
		&& EnumHasAnyFlags(SceneVelocityTexture->Desc.Flags, TexCreate_RenderTargetable);
}

static void ResolveStochasticDepth(
	FRDGBuilder& GraphBuilder,
	const FSceneView& View,
	FRDGTextureRef StochasticDepthTexture,
	FRDGTextureRef SceneDepthTexture,
	FRDGTextureRef SceneVelocityTexture,
	const FIntRect& ViewRect)
{
	const bool bVelocity = IsSplatVelocityWritten(EGaussianSplatDepthMode::Stochastic, SceneVelocityTexture);

	RDG_EVENT_SCOPE(GraphBuilder, "DepthResolve");
	FGaussianSplatResolveDepthPS::FParameters* PassParameters = GraphBuilder.AllocParameters<FGaussianSplatResolveDepthPS::FParameters>();
	PassParameters->DepthTexture = StochasticDepthTexture;
	if (bVelocity)
	{
		PassParameters->RenderTargets[0] = FRenderTargetBinding(SceneVelocityTexture, ERenderTargetLoadAction::ELoad);
	}
	PassParameters->RenderTargets.DepthStencil = FDepthStencilBinding(SceneDepthTexture, ERenderTargetLoadAction::ELoad, ERenderTargetLoadAction::ENoAction, FExclusiveDepthStencil::DepthWrite_StencilNop);

	FGaussianSplatResolveDepthPS::FPermutationDomain PermutationVector;
	PermutationVector.Set<FGaussianSplatResolveDepthPS::FWriteVelocity>(bVelocity);
	TShaderMapRef<FGaussianSplatResolveDepthPS> PixelShader(GetGlobalShaderMap(View.GetShaderPlatform()), PermutationVector);
	FRHIBlendState* BlendState = nullptr;
	FRHIRasterizerState* RasterizerState = nullptr;
	FPixelShaderUtils::AddFullscreenPass(
		GraphBuilder,
		GetGlobalShaderMap(View.GetShaderPlatform()),
		RDG_EVENT_NAME("GaussianSplat.ResolveDepth"),
		PixelShader,
		PassParameters,
		ViewRect,
		BlendState,
		RasterizerState,
		TStaticDepthStencilState<true, CF_GreaterEqual>::GetRHI());
}

void RasterizeHardware(
	FRDGBuilder& GraphBuilder,
	const FSceneView& View,
	TUniformBufferRef<FViewUniformShaderParameters> ViewUniformBuffer,
	int32 DownsampleFactor,
	FRDGTextureRef SceneDepthTexture,
	FRDGTextureRef SceneVelocityTexture,
	const GaussianSplat::FRenderContext& Context,
	const GaussianSplat::FRenderBuffers& RenderBuffers,
	const FScreenPassRenderTarget& Output,
	GaussianSplat::FRenderStats& RenderStats,
	const GaussianSplat::FStatsSubmission& StatsSubmission,
	ERenderTargetLoadAction ColorLoadAction = ERenderTargetLoadAction::ELoad
)
{
	const uint32 NumSplats = Context.SplatCapacity;
	FRDGBufferRef ShadedGaussianSplatBuffer = RenderBuffers.ShadedSplats;
	FRDGBufferRef SplatCountBuffer = RenderBuffers.SplatCount;
	const bool bGpuDrivenPipeline = Context.bGPUDriven;

	const EGaussianSplatDepthMode DepthMode = GetDepthMode(View.GetShaderPlatform());
	const uint32 SortElementCount = NumSplats;
	FRDGBufferRef DrawIndirectArgs = RenderBuffers.DrawIndirectArgs;

	if (bGpuDrivenPipeline)
	{
		FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(View.GetShaderPlatform());

		FGaussianSplatDrawIndirectArgsCS::FParameters* Parameters = GraphBuilder.AllocParameters<FGaussianSplatDrawIndirectArgsCS::FParameters>();
		Parameters->SplatCountBuffer = GraphBuilder.CreateSRV(SplatCountBuffer, PF_R32_UINT);
		Parameters->RenderOverflow = GraphBuilder.CreateSRV(RenderBuffers.Overflow, PF_R32_UINT);
		Parameters->RWDrawIndirectArgs = GraphBuilder.CreateUAV(DrawIndirectArgs, PF_R32_UINT);
		RenderStats.SetShaderParameters(GraphBuilder, StatsSubmission.NumProxies, StatsSubmission.NumClusters, StatsSubmission.NumSplats, Parameters->Stats);

		TShaderMapRef<FGaussianSplatDrawIndirectArgsCS> SetupCS(ShaderMap);
		FComputeShaderUtils::AddPass(
			GraphBuilder,
			RDG_EVENT_NAME("GaussianSplat.DrawIndirectArgs"),
			SetupCS,
			Parameters,
			FIntVector(1, 1, 1));
	}

	// Back-to-front sort
	const bool bExternalScratch = bGpuDrivenPipeline;
	FRDGBufferRef const* GPUSortKeysBuffer = RenderBuffers.SortKeys;
	FRDGBufferRef const* GPUSortValuesBuffer = RenderBuffers.SortValues;

	if (!bExternalScratch)
	{
		AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(GPUSortKeysBuffer[1], PF_R32_UINT), 0);
		AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(GPUSortValuesBuffer[1], PF_R32_UINT), 0);
	}

	const uint32 KeyMask = GetSortKeyMask(View.GetShaderPlatform());
	const int32 SortedBufferIndex = GetGPUSortPassCount(KeyMask) % 2;

	{
		RDG_EVENT_SCOPE(GraphBuilder, "Sort");
		FGPUSortPassParameters* PassParameters = GraphBuilder.AllocParameters<FGPUSortPassParameters>();
		PassParameters->RemoteKeySRVs0 = GraphBuilder.CreateSRV(GPUSortKeysBuffer[0], PF_R32_UINT);
		PassParameters->RemoteKeySRVs1 = GraphBuilder.CreateSRV(GPUSortKeysBuffer[1], PF_R32_UINT);
		PassParameters->RemoteKeyUAVs0 = GraphBuilder.CreateUAV(GPUSortKeysBuffer[0], PF_R32_UINT);
		PassParameters->RemoteKeyUAVs1 = GraphBuilder.CreateUAV(GPUSortKeysBuffer[1], PF_R32_UINT);
		PassParameters->RemoteValueSRVs0 = GraphBuilder.CreateSRV(GPUSortValuesBuffer[0], PF_R32_UINT);
		PassParameters->RemoteValueSRVs1 = GraphBuilder.CreateSRV(GPUSortValuesBuffer[1], PF_R32_UINT);
		PassParameters->RemoteValueUAVs0 = GraphBuilder.CreateUAV(GPUSortValuesBuffer[0], PF_R32_UINT);
		PassParameters->RemoteValueUAVs1 = GraphBuilder.CreateUAV(GPUSortValuesBuffer[1], PF_R32_UINT);
		PassParameters->SplatCountSRV = SplatCountBuffer ? GraphBuilder.CreateSRV(SplatCountBuffer, PF_R32_UINT) : nullptr;

		GraphBuilder.AddPass(
			RDG_EVENT_NAME("GaussianSplat.SortGPU%s", SplatCountBuffer ? TEXT(".Indirect") : TEXT("")),
			PassParameters,
			ERDGPassFlags::Compute,
			[PassParameters, bGpuDrivenPipeline, SortElementCount, KeyMask, SortedBufferIndex, FeatureLevel = View.GetFeatureLevel()]
			(FRDGAsyncTask, FRHICommandList& RHICmdList)
			{
				FGPUSortBuffers SortBuffers;
				SortBuffers.RemoteKeySRVs[0] = PassParameters->RemoteKeySRVs0->GetRHI();
				SortBuffers.RemoteKeySRVs[1] = PassParameters->RemoteKeySRVs1->GetRHI();
				SortBuffers.RemoteKeyUAVs[0] = PassParameters->RemoteKeyUAVs0->GetRHI();
				SortBuffers.RemoteKeyUAVs[1] = PassParameters->RemoteKeyUAVs1->GetRHI();
				SortBuffers.RemoteValueSRVs[0] = PassParameters->RemoteValueSRVs0->GetRHI();
				SortBuffers.RemoteValueSRVs[1] = PassParameters->RemoteValueSRVs1->GetRHI();
				SortBuffers.RemoteValueUAVs[0] = PassParameters->RemoteValueUAVs0->GetRHI();
				SortBuffers.RemoteValueUAVs[1] = PassParameters->RemoteValueUAVs1->GetRHI();

				const FRHITransitionInfo SortBufferToUAV[] = {
					FRHITransitionInfo(SortBuffers.RemoteKeyUAVs[0],   ERHIAccess::Unknown, ERHIAccess::UAVCompute),
					FRHITransitionInfo(SortBuffers.RemoteKeyUAVs[1],   ERHIAccess::Unknown, ERHIAccess::UAVCompute),
					FRHITransitionInfo(SortBuffers.RemoteValueUAVs[0], ERHIAccess::Unknown, ERHIAccess::UAVCompute),
					FRHITransitionInfo(SortBuffers.RemoteValueUAVs[1], ERHIAccess::Unknown, ERHIAccess::UAVCompute),
				};
				RHICmdList.Transition(MakeArrayView(SortBufferToUAV));

				const int32 ResultIndex = bGpuDrivenPipeline
					? SortGPUBuffersIndirect(RHICmdList, SortBuffers, 0, KeyMask, PassParameters->SplatCountSRV->GetRHI(), FeatureLevel)
					: SortGPUBuffers(RHICmdList, SortBuffers, 0, KeyMask, SortElementCount, FeatureLevel);
				check(ResultIndex == SortedBufferIndex);
				RHICmdList.Transition(MakeArrayView(SortBufferToUAV));
			});
	}

	const bool bVertexAttributeFetch = IsVertexAttributeFetchEnabled(View.GetShaderPlatform());
	const bool bGatherShadedSplats = bVertexAttributeFetch || IsGatherShadedSplatsEnabled(View.GetShaderPlatform());
	if (bGatherShadedSplats)
	{
		RDG_EVENT_SCOPE(GraphBuilder, "Gather");
		FRDGBufferRef GatheredShadedGaussianSplatBuffer = RenderBuffers.GatheredSplats;

		FGatherShadedGaussianSplatCS::FPermutationDomain PermutationVector;
		PermutationVector.Set<FGatherShadedGaussianSplatCS::FGpuDrivenPipeline>(bGpuDrivenPipeline);
		PermutationVector.Set<FGatherShadedGaussianSplatCS::FVertexAttributeFetch>(bVertexAttributeFetch);
		TShaderMapRef<FGatherShadedGaussianSplatCS> ComputeShader(GetGlobalShaderMap(View.GetShaderPlatform()), PermutationVector);

		FGatherShadedGaussianSplatCS::FParameters* PassParameters =
			GraphBuilder.AllocParameters<FGatherShadedGaussianSplatCS::FParameters>();
		PassParameters->View = ViewUniformBuffer;
		PassParameters->NumSplats = NumSplats;
		PassParameters->ShadedGaussianSplatBuffer = GraphBuilder.CreateSRV(ShadedGaussianSplatBuffer);
		PassParameters->SortedIndexBuffer = GraphBuilder.CreateSRV(GPUSortValuesBuffer[SortedBufferIndex], PF_R32_UINT);
		PassParameters->SplatCountBuffer = bGpuDrivenPipeline ? GraphBuilder.CreateSRV(SplatCountBuffer, PF_R32_UINT) : nullptr;
		if (bVertexAttributeFetch)
		{
			PassParameters->RWGatheredShadedGaussianSplatVertexBuffer = GraphBuilder.CreateUAV(GatheredShadedGaussianSplatBuffer, PF_R32_UINT);
		}
		else
		{
			PassParameters->RWGatheredShadedGaussianSplatBuffer = GraphBuilder.CreateUAV(GatheredShadedGaussianSplatBuffer);
		}

		const FIntVector GroupCount = FComputeShaderUtils::GetGroupCountWrapped(NumSplats, FGatherShadedGaussianSplatCS::GetThreadGroupSize1D());
		FComputeShaderUtils::AddPass(
			GraphBuilder,
			RDG_EVENT_NAME("GaussianSplat.GatherShadedSplats"),
			ERDGPassFlags::Compute,
			ComputeShader,
			PassParameters,
			GroupCount);
		ShadedGaussianSplatBuffer = GatheredShadedGaussianSplatBuffer;
	}

	const bool bVelocity = IsSplatVelocityWritten(DepthMode, SceneVelocityTexture);

	const bool bHardwareDepth = (DepthMode == EGaussianSplatDepthMode::Hardware);
	const bool bStochasticDepth = RenderBuffers.StochasticDepth != nullptr;
	const bool bExpectedDepth = (DepthMode == EGaussianSplatDepthMode::Expected);

	FRDGTextureRef DepthTexture = RenderBuffers.StochasticDepth;

	FRDGTextureRef DepthMomentsTexture = nullptr;
	if (bExpectedDepth)
	{
		const FRDGTextureDesc MomentsDesc = FRDGTextureDesc::Create2D(
			Output.Texture->Desc.Extent,
			PF_FloatRGBA,
			FClearValueBinding::Black,
			TexCreate_ShaderResource | TexCreate_RenderTargetable);
		DepthMomentsTexture = GraphBuilder.CreateTexture(MomentsDesc, TEXT("GaussianSplat.DepthMoments"));
	}

	// Rasterization
	{
		RDG_EVENT_SCOPE(GraphBuilder, "Raster");
		FHardwareRasterizeGaussianSplatVS::FPermutationDomain VSPermutationVector;
		VSPermutationVector.Set<FHardwareRasterizeGaussianSplatVS::FGatherShadedSplats>(bGatherShadedSplats);
		VSPermutationVector.Set<FHardwareRasterizeGaussianSplatVS::FVertexAttributeFetch>(bVertexAttributeFetch);
		TShaderMapRef<FHardwareRasterizeGaussianSplatVS> VertexShader(GetGlobalShaderMap(View.GetShaderPlatform()), VSPermutationVector);

		FHardwareRasterizeGaussianSplatPS::FPermutationDomain PermutationVector;
		PermutationVector.Set<FHardwareRasterizeGaussianSplatPS::FWriteStochasticDepth>(bStochasticDepth);
		PermutationVector.Set<FHardwareRasterizeGaussianSplatPS::FWriteVelocity>(bVelocity && bHardwareDepth);
		PermutationVector.Set<FHardwareRasterizeGaussianSplatPS::FUseBlueNoise>(bStochasticDepth && IsBlueNoiseEnabled());
		PermutationVector.Set<FHardwareRasterizeGaussianSplatPS::FWriteExpectedDepth>(bExpectedDepth);
		PermutationVector.Set<FHardwareRasterizeGaussianSplatPS::FSuperSample>(DownsampleFactor > 1);
		TShaderMapRef<FHardwareRasterizeGaussianSplatPS> PixelShader(GetGlobalShaderMap(View.GetShaderPlatform()), PermutationVector);

		FHardwareRasterizeGaussianSplatPassParameters* PassParameters = GraphBuilder.AllocParameters<FHardwareRasterizeGaussianSplatPassParameters>();
		{
			PassParameters->VS.View = ViewUniformBuffer;
			PassParameters->VS.ShadedGaussianSplatBuffer = bVertexAttributeFetch
				? nullptr
				: GraphBuilder.CreateSRV(ShadedGaussianSplatBuffer);
			PassParameters->VS.SortedIndexBuffer = bGatherShadedSplats
				? nullptr
				: GraphBuilder.CreateSRV(GPUSortValuesBuffer[SortedBufferIndex], PF_R32_UINT);
			PassParameters->GatheredSplatVertexBuffer = bVertexAttributeFetch ? ShadedGaussianSplatBuffer : nullptr;
			PassParameters->PS.View = ViewUniformBuffer;
			PassParameters->PS.BlueNoise = CreateUniformBufferImmediate(GetBlueNoiseGlobalParameters(), EUniformBufferUsage::UniformBuffer_SingleDraw);
			PassParameters->PS.OpacityThreshold = GetHardwareRasterizationOpacityThreshold();
			PassParameters->PS.ExpectedDepthScale = GetExpectedDepthScale();
			PassParameters->PS.FalloffParameters = GetFalloffParameters();
			PassParameters->PS.SuperSampleGrid = DownsampleFactor;
			PassParameters->PS.StochasticSeedOffset = Context.Tile.DepthSlice * Context.SplatCapacity;
			PassParameters->RenderTargets[0] = FRenderTargetBinding(Output.Texture, ColorLoadAction);
			if (bStochasticDepth)
			{
				PassParameters->RenderTargets[1] = FRenderTargetBinding(DepthTexture, ERenderTargetLoadAction::ELoad);
			}
			if (bVelocity && bHardwareDepth)
			{
				PassParameters->RenderTargets[1] = FRenderTargetBinding(SceneVelocityTexture, ERenderTargetLoadAction::ELoad);
			}
			if (bExpectedDepth)
			{
				PassParameters->RenderTargets[1] = FRenderTargetBinding(DepthMomentsTexture, ERenderTargetLoadAction::EClear);
			}
			const FExclusiveDepthStencil::Type DepthStencilAccess = bHardwareDepth
				? FExclusiveDepthStencil::DepthWrite_StencilNop
				: FExclusiveDepthStencil::DepthRead_StencilNop;
			PassParameters->RenderTargets.DepthStencil = FDepthStencilBinding(SceneDepthTexture, ERenderTargetLoadAction::ELoad, ERenderTargetLoadAction::ENoAction, DepthStencilAccess);

			// Optional GPU-Driven Pipeline binding
			PassParameters->DrawIndirectArgs = DrawIndirectArgs;
		}

		GraphBuilder.AddPass(
			RDG_EVENT_NAME("GaussianSplat.HardwareRasterize"),
			PassParameters,
			ERDGPassFlags::Raster,
			[PassParameters, bGpuDrivenPipeline, bStochasticDepth, bHardwareDepth, bExpectedDepth, bVertexAttributeFetch, NumSplats, VertexShader, PixelShader, ViewRect = Output.ViewRect, TileRect = Context.Tile.Rect](FRDGAsyncTask, FRHICommandList& RHICmdList)
			{
				FGraphicsPipelineStateInitializer GraphicsPSOInit;
				RHICmdList.ApplyCachedRenderTargets(GraphicsPSOInit);

				// RT0: premultiplied alpha OVER
				// RT1: stochastic depth
				if (bStochasticDepth)
				{
					GraphicsPSOInit.BlendState = TStaticBlendState<
						CW_RGBA, BO_Add, BF_One, BF_InverseSourceAlpha, BO_Add, BF_Zero, BF_InverseSourceAlpha,
						CW_RED,  BO_Max, BF_One, BF_One, BO_Max, BF_One, BF_One
					>::GetRHI();
				}
				else if (bExpectedDepth)
				{
					// UNDER operator:
					// rgb += src * DestAlpha
					// a = (1 - srcAlpha) * DestAlpha
					GraphicsPSOInit.BlendState = TStaticBlendState<
						CW_RGBA, BO_Add, BF_DestAlpha, BF_One, BO_Add, BF_Zero, BF_InverseSourceAlpha,
						CW_RGBA, BO_Add, BF_DestAlpha, BF_One, BO_Add, BF_Zero, BF_InverseSourceAlpha
					>::GetRHI();
				}
				else
				{
					GraphicsPSOInit.BlendState = TStaticBlendState<
						CW_RGBA, BO_Add, BF_One, BF_InverseSourceAlpha, BO_Add, BF_Zero, BF_InverseSourceAlpha
					>::GetRHI();
				}
				GraphicsPSOInit.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
				GraphicsPSOInit.DepthStencilState = bHardwareDepth
					? TStaticDepthStencilState<true, CF_GreaterEqual>::GetRHI()
					: TStaticDepthStencilState<false, CF_GreaterEqual>::GetRHI();
				GraphicsPSOInit.BoundShaderState.VertexDeclarationRHI = bVertexAttributeFetch
					? GGaussianSplatInstanceVertexDeclaration.VertexDeclarationRHI
					: GEmptyVertexDeclaration.VertexDeclarationRHI;
				GraphicsPSOInit.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
				GraphicsPSOInit.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();
				GraphicsPSOInit.PrimitiveType = PT_TriangleStrip;
				SetGraphicsPipelineState(RHICmdList, GraphicsPSOInit, 0);

				RHICmdList.SetViewport(ViewRect.Min.X, ViewRect.Min.Y, 0.0f, ViewRect.Max.X, ViewRect.Max.Y, 1.0f);
				RHICmdList.SetScissorRect(true, TileRect.Min.X, TileRect.Min.Y, TileRect.Max.X, TileRect.Max.Y);

				SetShaderParameters(RHICmdList, VertexShader, VertexShader.GetVertexShader(), PassParameters->VS);
				SetShaderParameters(RHICmdList, PixelShader, PixelShader.GetPixelShader(), PassParameters->PS);

				if (bVertexAttributeFetch)
				{
					PassParameters->GatheredSplatVertexBuffer->MarkResourceAsUsed();
					RHICmdList.SetStreamSource(0, PassParameters->GatheredSplatVertexBuffer->GetRHI(), 0);
				}

				if (PassParameters->DrawIndirectArgs != nullptr)
				{
					PassParameters->DrawIndirectArgs->MarkResourceAsUsed();
					RHICmdList.DrawPrimitiveIndirect(PassParameters->DrawIndirectArgs->GetIndirectRHICallBuffer(), 0);
				}
				else
				{
					// 2 triangles (triangle strip, 4 vertices) per splat instance
					RHICmdList.DrawPrimitive(0, 2, NumSplats);
				}

				RHICmdList.SetScissorRect(false, 0, 0, 0, 0);
			}
		);
	}

	if (bExpectedDepth)
	{
		RDG_EVENT_SCOPE(GraphBuilder, "DepthResolve");
		FGaussianSplatExpectedDepthPS::FParameters* PassParameters = GraphBuilder.AllocParameters<FGaussianSplatExpectedDepthPS::FParameters>();
		PassParameters->View = ViewUniformBuffer;
		PassParameters->DepthMomentsTexture = DepthMomentsTexture;
		PassParameters->ExpectedDepthScale = GetExpectedDepthScale();
		PassParameters->RenderTargets.DepthStencil = FDepthStencilBinding(SceneDepthTexture, ERenderTargetLoadAction::ELoad, ERenderTargetLoadAction::ENoAction, FExclusiveDepthStencil::DepthWrite_StencilNop);

		TShaderMapRef<FGaussianSplatExpectedDepthPS> PixelShader(GetGlobalShaderMap(View.GetShaderPlatform()));
		FPixelShaderUtils::AddFullscreenPass(
			GraphBuilder,
			GetGlobalShaderMap(View.GetShaderPlatform()),
			RDG_EVENT_NAME("GaussianSplat.ExpectedDepth"),
			PixelShader,
			PassParameters,
			Output.ViewRect,
			nullptr,
			nullptr,
			TStaticDepthStencilState<true, CF_GreaterEqual>::GetRHI());

		if (bVelocity)
		{
			FGaussianSplatResolveVelocityPS::FParameters* VelocityParams = GraphBuilder.AllocParameters<FGaussianSplatResolveVelocityPS::FParameters>();
			VelocityParams->View = ViewUniformBuffer;
			VelocityParams->BlueNoise = CreateUniformBufferImmediate(GetBlueNoiseGlobalParameters(), EUniformBufferUsage::UniformBuffer_SingleDraw);
			VelocityParams->DepthMomentsTexture = DepthMomentsTexture;
			VelocityParams->RenderTargets[0] = FRenderTargetBinding(SceneVelocityTexture, ERenderTargetLoadAction::ELoad);

			FGaussianSplatResolveVelocityPS::FPermutationDomain VelocityPermutationVector;
			VelocityPermutationVector.Set<FGaussianSplatResolveVelocityPS::FUseBlueNoise>(IsBlueNoiseEnabled());
			TShaderMapRef<FGaussianSplatResolveVelocityPS> VelocityShader(GetGlobalShaderMap(View.GetShaderPlatform()), VelocityPermutationVector);
			FPixelShaderUtils::AddFullscreenPass(
				GraphBuilder,
				GetGlobalShaderMap(View.GetShaderPlatform()),
				RDG_EVENT_NAME("GaussianSplat.ResolveVelocity"),
				VelocityShader,
				VelocityParams,
				Output.ViewRect);
		}
	}
#if 0
	// TODO: Consider re-enabling two-pass approach for animated splats
	if VelocityMode == 2
	{
		TShaderMapRef<FHardwareRasterizeGaussianSplatVS> VertexShader(GetGlobalShaderMap(View.GetShaderPlatform()));

		FHardwareRasterizeStochasticDepthPS::FPermutationDomain PermutationVector;
		PermutationVector.Set<FHardwareRasterizeStochasticDepthPS::FUseBlueNoise>(IsBlueNoiseEnabled());
		PermutationVector.Set<FHardwareRasterizeStochasticDepthPS::FWriteVelocity>(bVelocity);
		TShaderMapRef<FHardwareRasterizeStochasticDepthPS> PixelShader(GetGlobalShaderMap(View.GetShaderPlatform()), PermutationVector);

		FHardwareRasterizeStochasticDepthPassParameters* PassParameters = GraphBuilder.AllocParameters<FHardwareRasterizeStochasticDepthPassParameters>();
		{
			PassParameters->VS.View = ViewUniformBuffer;
			PassParameters->VS.ShadedGaussianSplatBuffer = GraphBuilder.CreateSRV(ShadedGaussianSplatBuffer);
			PassParameters->VS.SortedIndexBuffer = GraphBuilder.CreateSRV(GPUSortValuesBuffer[SortedBufferIndex], PF_R32_UINT);
			PassParameters->PS.View = ViewUniformBuffer;
			PassParameters->PS.BlueNoise = CreateUniformBufferImmediate(GetBlueNoiseGlobalParameters(), EUniformBufferUsage::UniformBuffer_SingleDraw);
			PassParameters->PS.FalloffParameters = GetFalloffParameters();
			if (bVelocity)
			{
				PassParameters->RenderTargets[0] = FRenderTargetBinding(SceneVelocityTexture, ERenderTargetLoadAction::ELoad);
			}
			PassParameters->RenderTargets.DepthStencil = FDepthStencilBinding(SceneDepthTexture, ERenderTargetLoadAction::ELoad, ERenderTargetLoadAction::ENoAction, FExclusiveDepthStencil::DepthWrite_StencilNop);
			PassParameters->DrawIndirectArgs = DrawIndirectArgs;
		}

		GraphBuilder.AddPass(
			RDG_EVENT_NAME("GaussianSplat.StochasticDepth"),
			PassParameters,
			ERDGPassFlags::Raster,
			[PassParameters, NumSplats, VertexShader, PixelShader, ViewRect = Output.ViewRect](FRDGAsyncTask, FRHICommandList& RHICmdList)
			{
				FGraphicsPipelineStateInitializer GraphicsPSOInit;
				RHICmdList.ApplyCachedRenderTargets(GraphicsPSOInit);

				GraphicsPSOInit.BlendState = TStaticBlendState<>::GetRHI();
				GraphicsPSOInit.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
				GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<true, CF_GreaterEqual>::GetRHI();
				GraphicsPSOInit.BoundShaderState.VertexDeclarationRHI = GEmptyVertexDeclaration.VertexDeclarationRHI;
				GraphicsPSOInit.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
				GraphicsPSOInit.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();
				GraphicsPSOInit.PrimitiveType = PT_TriangleStrip;
				SetGraphicsPipelineState(RHICmdList, GraphicsPSOInit, 0);

				RHICmdList.SetViewport(ViewRect.Min.X, ViewRect.Min.Y, 0.0f, ViewRect.Max.X, ViewRect.Max.Y, 1.0f);

				SetShaderParameters(RHICmdList, VertexShader, VertexShader.GetVertexShader(), PassParameters->VS);
				SetShaderParameters(RHICmdList, PixelShader, PixelShader.GetPixelShader(), PassParameters->PS);

				if (PassParameters->DrawIndirectArgs != nullptr)
				{
					PassParameters->DrawIndirectArgs->MarkResourceAsUsed();
					RHICmdList.DrawPrimitiveIndirect(PassParameters->DrawIndirectArgs->GetIndirectRHICallBuffer(), 0);
				}
				else
				{
					RHICmdList.DrawPrimitive(0, 2, NumSplats);
				}
			}
		);
	}
#endif
}

void RasterizeTiledCompute(
	FRDGBuilder& GraphBuilder,
	const FSceneView& View,
	TUniformBufferRef<FViewUniformShaderParameters> ViewUniformBuffer,
	uint32 NumSplats,
	FRDGBufferRef ShadedGaussianSplatBuffer,
	const FScreenPassRenderTarget& Output
)
{
	FIntPoint TileDimension = CalcTileDimension(Output.ViewRect);
	uint32 NumTiles = TileDimension.X * TileDimension.Y;

	FRDGBufferRef TileCountBuffer = GraphBuilder.CreateBuffer(
		FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), NumTiles),
		TEXT("GaussianSplat.TileCount")
	);
	AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(TileCountBuffer, PF_R32_UINT), 0);

	FRDGBufferRef MinDepthPerTileBuffer = GraphBuilder.CreateBuffer(
		FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), NumTiles),
		TEXT("GaussianSplat.MinDepthPerTile")
	);
	const uint32 asuint_FLOAT_MAX = 0x7F7FFFFF;
	AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(MinDepthPerTileBuffer, PF_R32_UINT), asuint_FLOAT_MAX);

	FRDGBufferRef MaxDepthPerTileBuffer = GraphBuilder.CreateBuffer(
		FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), NumTiles),
		TEXT("GaussianSplat.MaxDepthPerTile")
	);
	AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(MaxDepthPerTileBuffer, PF_R32_UINT), 0);

	FRDGBufferRef TileDebugBuffer = GraphBuilder.CreateBuffer(
		FRDGBufferDesc::CreateStructuredDesc(sizeof(FShadedGaussianSplatData), NumSplats),
		TEXT("GaussianSplat.TileDebugBuffer")
	);

	{
		RDG_EVENT_SCOPE(GraphBuilder, "TileBinning");
		FTileCountGaussianSplatCS::FPermutationDomain PermutationVector;
		PermutationVector.Set<FTileCountGaussianSplatCS::FShaderDebug>(IsDebug());
		TShaderMapRef<FTileCountGaussianSplatCS> ComputeShader(GetGlobalShaderMap(View.GetShaderPlatform()), PermutationVector);

		FTileCountGaussianSplatCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FTileCountGaussianSplatCS::FParameters>();
		{
			PassParameters->View = ViewUniformBuffer;
			PassParameters->NumSplats = NumSplats;
			PassParameters->ShadedGaussianSplatBuffer = GraphBuilder.CreateSRV(ShadedGaussianSplatBuffer);
			PassParameters->TileSize = GetTileSize();
			PassParameters->TileDimension = TileDimension;
			PassParameters->RWTileCountBuffer = GraphBuilder.CreateUAV(TileCountBuffer, PF_R32_UINT);
			PassParameters->RWMinDepthPerTileBuffer = GraphBuilder.CreateUAV(MinDepthPerTileBuffer, PF_R32_UINT);
			PassParameters->RWMaxDepthPerTileBuffer = GraphBuilder.CreateUAV(MaxDepthPerTileBuffer, PF_R32_UINT);
			PassParameters->RWTileDebugBuffer = GraphBuilder.CreateUAV(TileDebugBuffer);
		}

		FIntVector GroupCount = FComputeShaderUtils::GetGroupCountWrapped(PassParameters->NumSplats, FTileCountGaussianSplatCS::GetThreadGroupSize1D());
		FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("GaussianSplat.TileCount"), ERDGPassFlags::Compute, ComputeShader, PassParameters, GroupCount);
	}

	// Prefix sum
	FRDGBufferRef SplatOffsetPerTileBuffer = GraphBuilder.CreateBuffer(
		FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), NumTiles),
		TEXT("GaussianSplat.SplatOffsetPerTileBuffer")
	);

	{
		RDG_EVENT_SCOPE(GraphBuilder, "TileBinning");
		TShaderMapRef<FPrefixSumGaussianSplatCS> ComputeShader(GetGlobalShaderMap(View.GetShaderPlatform()));
		FPrefixSumGaussianSplatCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FPrefixSumGaussianSplatCS::FParameters>();
		{
			PassParameters->NumItems = NumTiles;
			PassParameters->ItemBuffer = GraphBuilder.CreateSRV(TileCountBuffer, PF_R32_UINT);
			PassParameters->RWPrefixSumBuffer = GraphBuilder.CreateUAV(SplatOffsetPerTileBuffer, PF_R32_UINT);
		}

		FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("GaussianSplat.PrefixSum"), ERDGPassFlags::Compute, ComputeShader, PassParameters, FIntVector(1, 1, 1));
	}

	// Allocate and fill sort buffers
	int32 MaxSplatOverlap = GetMaxSplatOverlap();
	FRDGBufferRef SortKeyBuffer = GraphBuilder.CreateBuffer(
		FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), NumSplats * MaxSplatOverlap),
		TEXT("GaussianSplat.SortKeyBuffer")
	);
	FRDGBufferRef SplatIndexBuffer = GraphBuilder.CreateBuffer(
		FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), NumSplats * MaxSplatOverlap),
		TEXT("GaussianSplat.SplatIndexBuffer")
	);
	FRDGBufferRef NumSplatsPerTileBuffer = GraphBuilder.CreateBuffer(
		FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), NumTiles),
		TEXT("GaussianSplat.SplatIndexAllocBuffer")
	);
	const uint32 SortElementCount = NumSplats * MaxSplatOverlap;

	{
		RDG_EVENT_SCOPE(GraphBuilder, "TileBinning");
		AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(SortKeyBuffer, PF_R32_UINT), 0xffffffff);
		AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(NumSplatsPerTileBuffer, PF_R32_UINT), 0);
		AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(SplatIndexBuffer, PF_R32_UINT), 0xffffffff);

		TShaderMapRef<FFillSplatIndexListGaussianSplatCS> ComputeShader(GetGlobalShaderMap(View.GetShaderPlatform()));
		FFillSplatIndexListGaussianSplatCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FFillSplatIndexListGaussianSplatCS::FParameters>();
		{
			PassParameters->View = ViewUniformBuffer;
			PassParameters->NumSplats = NumSplats;
			PassParameters->ShadedGaussianSplatBuffer = GraphBuilder.CreateSRV(ShadedGaussianSplatBuffer);
			PassParameters->TileSize = GetTileSize();
			PassParameters->TileDimension = TileDimension;
			PassParameters->SplatOffsetPerTileBuffer = GraphBuilder.CreateSRV(SplatOffsetPerTileBuffer, PF_R32_UINT);
			PassParameters->MinDepthPerTileBuffer = GraphBuilder.CreateSRV(MinDepthPerTileBuffer, PF_R32_UINT);
			PassParameters->MaxDepthPerTileBuffer = GraphBuilder.CreateSRV(MaxDepthPerTileBuffer, PF_R32_UINT);
			PassParameters->RWNumSplatsPerTileBuffer = GraphBuilder.CreateUAV(NumSplatsPerTileBuffer, PF_R32_UINT);
			PassParameters->RWSortKeyBuffer = GraphBuilder.CreateUAV(SortKeyBuffer, PF_R32_UINT);
			PassParameters->RWSplatIndexBuffer = GraphBuilder.CreateUAV(SplatIndexBuffer, PF_R32_UINT);
		}

		FIntVector GroupCount = FComputeShaderUtils::GetGroupCountWrapped(NumSplats, FFillSplatIndexListGaussianSplatCS::GetThreadGroupSize1D());
		FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("GaussianSplat.FillSplatIndexList"), ERDGPassFlags::Compute, ComputeShader, PassParameters, GroupCount);
	}

	// GPU Radix sort
	FRDGBufferRef GPUSortKeysBuffer[] = {
		SortKeyBuffer,
		GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), SortElementCount), TEXT("GaussianSplat.SortKeys1")),
	};
	FRDGBufferRef GPUSortValuesBuffer[] = {
		SplatIndexBuffer,
		GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), SortElementCount), TEXT("GaussianSplat.SortValues1")),
	};
	AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(GPUSortKeysBuffer[1], PF_R32_UINT), 0);
	AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(GPUSortValuesBuffer[1], PF_R32_UINT), 0);

	const uint32 KeyMask = 0xFFFFFFFF;
	const int32 SortedBufferIndex = GetGPUSortPassCount(KeyMask) % 2;
	{
		RDG_EVENT_SCOPE(GraphBuilder, "Sort");
		FGPUSortPassParameters* PassParameters = GraphBuilder.AllocParameters<FGPUSortPassParameters>();
		{
			PassParameters->RemoteKeySRVs0 = GraphBuilder.CreateSRV(GPUSortKeysBuffer[0], PF_R32_UINT);
			PassParameters->RemoteKeySRVs1 = GraphBuilder.CreateSRV(GPUSortKeysBuffer[1], PF_R32_UINT);
			PassParameters->RemoteKeyUAVs0 = GraphBuilder.CreateUAV(GPUSortKeysBuffer[0], PF_R32_UINT);
			PassParameters->RemoteKeyUAVs1 = GraphBuilder.CreateUAV(GPUSortKeysBuffer[1], PF_R32_UINT);
			PassParameters->RemoteValueSRVs0 = GraphBuilder.CreateSRV(GPUSortValuesBuffer[0], PF_R32_UINT);
			PassParameters->RemoteValueSRVs1 = GraphBuilder.CreateSRV(GPUSortValuesBuffer[1], PF_R32_UINT);
			PassParameters->RemoteValueUAVs0 = GraphBuilder.CreateUAV(GPUSortValuesBuffer[0], PF_R32_UINT);
			PassParameters->RemoteValueUAVs1 = GraphBuilder.CreateUAV(GPUSortValuesBuffer[1], PF_R32_UINT);
		}

		GraphBuilder.AddPass(
			RDG_EVENT_NAME("GaussianSplat.SortGPU"),
			PassParameters,
			ERDGPassFlags::Compute,
			[PassParameters, SortElementCount, KeyMask, SortedBufferIndex, FeatureLevel = View.GetFeatureLevel()](FRDGAsyncTask, FRHICommandList& RHICmdList)
			{
				FGPUSortBuffers SortBuffers;
				SortBuffers.RemoteKeySRVs[0] = PassParameters->RemoteKeySRVs0->GetRHI();
				SortBuffers.RemoteKeySRVs[1] = PassParameters->RemoteKeySRVs1->GetRHI();
				SortBuffers.RemoteKeyUAVs[0] = PassParameters->RemoteKeyUAVs0->GetRHI();
				SortBuffers.RemoteKeyUAVs[1] = PassParameters->RemoteKeyUAVs1->GetRHI();
				SortBuffers.RemoteValueSRVs[0] = PassParameters->RemoteValueSRVs0->GetRHI();
				SortBuffers.RemoteValueSRVs[1] = PassParameters->RemoteValueSRVs1->GetRHI();
				SortBuffers.RemoteValueUAVs[0] = PassParameters->RemoteValueUAVs0->GetRHI();
				SortBuffers.RemoteValueUAVs[1] = PassParameters->RemoteValueUAVs1->GetRHI();

				int RetVal = SortGPUBuffers(RHICmdList, SortBuffers, 0, KeyMask, SortElementCount, FeatureLevel);
				check(RetVal == SortedBufferIndex);
			}
		);
	}

	// Tile rasterize
	{
		RDG_EVENT_SCOPE(GraphBuilder, "Raster");
		TShaderMapRef<FTileRasterizeGaussianSplatCS> ComputeShader(GetGlobalShaderMap(View.GetShaderPlatform()));
		FTileRasterizeGaussianSplatCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FTileRasterizeGaussianSplatCS::FParameters>();
		{
			PassParameters->View = ViewUniformBuffer;
			PassParameters->NumSplats = NumSplats;
			PassParameters->ShadedGaussianSplatBuffer = GraphBuilder.CreateSRV(ShadedGaussianSplatBuffer);
			PassParameters->TileSize = GetTileSize();
			PassParameters->TileDimension = TileDimension;
			PassParameters->NumSplatsPerTileBuffer = GraphBuilder.CreateSRV(NumSplatsPerTileBuffer, PF_R32_UINT);
			PassParameters->SplatOffsetPerTileBuffer = GraphBuilder.CreateSRV(SplatOffsetPerTileBuffer, PF_R32_UINT);
			PassParameters->SplatIndexBuffer = GraphBuilder.CreateSRV(GPUSortValuesBuffer[SortedBufferIndex], PF_R32_UINT);
			PassParameters->FalloffParameters = GetFalloffParameters();
			PassParameters->RWColorTexture = GraphBuilder.CreateUAV(Output.Texture);
		}

		FIntVector GroupCount = FComputeShaderUtils::GetGroupCount(Output.ViewRect.Size(), FTileRasterizeGaussianSplatCS::GetThreadGroupSize2D());
		FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("GaussianSplat.TileRasterize"), ERDGPassFlags::Compute, ComputeShader, PassParameters, GroupCount);
	}
}

static FMatrix44f BuildTileViewToClip(const FSceneView& View, const FIntRect& ViewRect, const GaussianSplat::FRenderTile& Tile)
{
	FMatrix Projection = View.ViewMatrices.GetViewToClip();
	const int32 SortKeyBits = GetSortKeyBits(View.GetShaderPlatform());
	double MinDeviceZ = 0.0;
	double MaxDeviceZ = 1.0;
	if (SortKeyBits < 32)
	{
		const double MaxKey = double((1u << SortKeyBits) - 2u);
		// Applying conservative endpoint rounding
		MinDeviceZ = (double(Tile.MinSortKey) - 4.0) / MaxKey;
		MaxDeviceZ = (double(Tile.MaxSortKey) + 4.0) / MaxKey;
	}
	else
	{
		const uint32 MinKey = Tile.MinSortKey > 0u ? Tile.MinSortKey - 1u : 0u;
		const uint32 MaxKey = Tile.MaxSortKey < MAX_uint32 ? Tile.MaxSortKey + 1u : MAX_uint32;
		MinDeviceZ = 1.0;
		MaxDeviceZ = 0.0;
		const auto IncludeDepthRange = [&](uint32 FirstKey, uint32 LastKey)
		{
			FirstKey = FMath::Max(FirstKey, MinKey);
			LastKey = FMath::Min(LastKey, MaxKey);
			if (FirstKey > LastKey)
			{
				return;
			}

			const FVector4 Clip0 = Projection.TransformFVector4(FVector4(0.0, 0.0, FMath::AsFloat(~FirstKey), 1.0));
			const FVector4 Clip1 = Projection.TransformFVector4(FVector4(0.0, 0.0, FMath::AsFloat(~LastKey), 1.0));
			const double Depth0 = Clip0.W != 0.0 ? Clip0.Z / Clip0.W : 1.0;
			const double Depth1 = Clip1.W != 0.0 ? Clip1.Z / Clip1.W : 1.0;
			MinDeviceZ = FMath::Min3(MinDeviceZ, Depth0, Depth1);
			MaxDeviceZ = FMath::Max3(MaxDeviceZ, Depth0, Depth1);
		};

		// Finite positive depths, plus finite negative depths for orthographic views.
		IncludeDepthRange(0x80800000u, MAX_uint32);
		if (!View.IsPerspectiveProjection())
		{
			IncludeDepthRange(0x00800000u, 0x7fffffffu);
		}
	}

	MinDeviceZ = FMath::Clamp(MinDeviceZ, 0.0, 1.0);
	MaxDeviceZ = FMath::Clamp(MaxDeviceZ, 0.0, 1.0);
	if (MaxDeviceZ <= MinDeviceZ)
	{
		for (int32 Row = 0; Row < 4; ++Row)
		{
			Projection.M[Row][2] = Row == 3 ? -1.0 : 0.0;
		}
		return FMatrix44f(Projection);
	}

	// TODO: Confirm PixelPadding is necessary
	const double PixelPadding = 8.0;
	FVector2D CenterNDC;
	CenterNDC.X = double(Tile.Rect.Min.X + Tile.Rect.Max.X - 2 * ViewRect.Min.X) / ViewRect.Width() - 1.0;
	CenterNDC.Y = 1.0 - double(Tile.Rect.Min.Y + Tile.Rect.Max.Y - 2 * ViewRect.Min.Y) / ViewRect.Height();

	FVector2D ClipScale;
	ClipScale.X = ViewRect.Width() / (Tile.Rect.Width() + 2.0 * PixelPadding);
	ClipScale.Y = ViewRect.Height() / (Tile.Rect.Height() + 2.0 * PixelPadding);

	const FVector ClipOffset(-CenterNDC.X, -CenterNDC.Y, -MinDeviceZ);
	const FVector TileClipScale(ClipScale.X, ClipScale.Y, 1.0 / (MaxDeviceZ - MinDeviceZ));
	const FMatrix TileViewToClip = Projection * FTranslationMatrix(ClipOffset) * FScaleMatrix(TileClipScale);

	return FMatrix44f(TileViewToClip);
}

struct FTileRenderState
{
	GaussianSplat::FRenderContext& Context;
	const GaussianSplat::FRenderBuffers& RenderBuffers;
	const FScreenPassRenderTarget& RasterTarget;
	GaussianSplat::FRenderTile Tile;
	GaussianSplat::FStatsSubmission StatsSubmission;
	bool bFirstProxy;
	bool bLastProxy;
	FMatrix44f TileWorldToClip;
	FMatrix44f TileViewToClip;
};

static FScreenPassRenderTarget CreateSplatScratchTarget(FRDGBuilder& GraphBuilder, const FScreenPassRenderTarget& Output, int32 DownsampleFactor, bool bHWRaster)
{
	const FScreenPassTextureViewport ScratchViewport = GetSplatViewport(Output, DownsampleFactor);
	ETextureCreateFlags ScratchFlags = TexCreate_ShaderResource | TexCreate_RenderTargetable;
	if (!bHWRaster)
	{
		ScratchFlags |= TexCreate_UAV;
	}
	const FRDGTextureDesc ScratchDesc = FRDGTextureDesc::Create2D(
		ScratchViewport.Extent,
		// Transmittance in alpha is required even when SceneColor is RGB-only (eg: lower effects scalability).
		PF_FloatRGBA,
		FClearValueBinding::Black,
		ScratchFlags);
	FRDGTextureRef ScratchTexture = GraphBuilder.CreateTexture(ScratchDesc, TEXT("GaussianSplat.SplatScratch"));

	if (!bHWRaster)
	{
		AddClearRenderTargetPass(GraphBuilder, ScratchTexture);
	}
	return FScreenPassRenderTarget(ScratchTexture, ScratchViewport.Rect, ERenderTargetLoadAction::ELoad);
}

static void AddSplatScratchCompositePass(
	FRDGBuilder& GraphBuilder,
	const FSceneView& View,
	const FScreenPassRenderTarget& Output,
	const FScreenPassRenderTarget& ScratchRT,
	bool bBilinear,
	FRHITexture* InverseToneCurveLUTRHI,
	const FGaussianSplatRenderProxy* RenderProxy)
{
	const bool bApplyInverseTC = InverseToneCurveLUTRHI != nullptr;
	check(!bApplyInverseTC || RenderProxy != nullptr);

	RDG_EVENT_SCOPE(GraphBuilder, "Composite");
	FInverseToneCurvePostBlendPS::FParameters* Params = GraphBuilder.AllocParameters<FInverseToneCurvePostBlendPS::FParameters>();
	Params->RenderTargets[0]           = FRenderTargetBinding(Output.Texture, ERenderTargetLoadAction::ELoad);
	Params->View                       = View.ViewUniformBuffer;
	Params->SplatColor                 = GetScreenPassTextureInput(
		FScreenPassTexture(ScratchRT.Texture, ScratchRT.ViewRect),
		bBilinear ? TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI() : TStaticSamplerState<SF_Point, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI());
	Params->SvPositionToInputTextureUV =
		FScreenTransform::ChangeTextureBasisFromTo(FScreenPassTextureViewport(Output), FScreenTransform::ETextureBasis::TexelPosition, FScreenTransform::ETextureBasis::ViewportUV) *
		FScreenTransform::ChangeTextureBasisFromTo(FScreenPassTextureViewport(ScratchRT.Texture, ScratchRT.ViewRect), FScreenTransform::ETextureBasis::ViewportUV, FScreenTransform::ETextureBasis::TextureUV);
	if (bApplyInverseTC)
	{
		Params->InverseToneCurveLUT        = InverseToneCurveLUTRHI;
		Params->InverseToneCurveLUTSampler = TStaticSamplerState<SF_Trilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
		Params->Strength                   = RenderProxy->InverseToneCurveStrength;
		Params->InverseToneCurveLUTEdge    = static_cast<float>(InverseToneCurveLUTRHI->GetSizeX());
	}

	FInverseToneCurvePostBlendPS::FPermutationDomain PermutationVector;
	PermutationVector.Set<FInverseToneCurvePostBlendPS::FApplyInverseToneCurve>(bApplyInverseTC);
	TShaderMapRef<FInverseToneCurvePostBlendPS> PixelShader(GetGlobalShaderMap(View.GetShaderPlatform()), PermutationVector);
	FPixelShaderUtils::AddFullscreenPass(
		GraphBuilder,
		GetGlobalShaderMap(View.GetShaderPlatform()),
		RDG_EVENT_NAME("GaussianSplat.InverseToneCurvePostBlend.%s",
			bApplyInverseTC ? (RenderProxy->bInvertExpandGamutLUT ? TEXT(".FilmicTC_Full") : TEXT(".FilmicTC")) : TEXT("")),
		PixelShader,
		Params,
		Output.ViewRect,
		TStaticBlendState<CW_RGBA, BO_Add, BF_One, BF_SourceAlpha, BO_Add, BF_Zero, BF_SourceAlpha>::GetRHI());
}

static void RenderProxyInternal(
	FRDGBuilder& GraphBuilder,
	const FSceneView& View,
	TUniformBufferRef<FViewUniformShaderParameters> ViewUniformBuffer,
	int32 DownsampleFactor,
	const FGaussianSplatRenderProxy& RenderProxy,
	FRHITexture* ProxyLUTRHI,
	GaussianSplat::FRenderStats& RenderStats,
	const FScreenPassRenderTarget& Output,
	FRDGTextureRef SceneDepthTexture,
	FRDGTextureRef SceneVelocityTexture,
	const FTileRenderState* TileState = nullptr)
{
	if (RenderProxy.NumSplats == 0)
	{
		return;
	}
	if (!ensureMsgf(RenderProxy.HasClusters(), TEXT("Nonempty Gaussian Splat proxies require clusters.")))
	{
		return;
	}

	const bool bHWRaster = GaussianSplat::IsHardwareRasterization(View.GetShaderPlatform());
	const bool bProxyUsesInverseTC = ProxyLUTRHI != nullptr && SupportsSplatScratch(bHWRaster);
	const bool bExpectedDepth = (GetDepthMode(View.GetShaderPlatform()) == EGaussianSplatDepthMode::Expected);
	const bool bDownsampled = DownsampleFactor > 1;
	const bool bTiledRendering = TileState != nullptr;
	const bool bUsesScratch = !bTiledRendering && (bProxyUsesInverseTC || bExpectedDepth || bDownsampled);

	FScreenPassRenderTarget ProxyScratchRT;
	if (bUsesScratch)
	{
		// TODO: scissor the scratch + post-blend to the proxy's screen-space bounds
		// rather than the full SceneColor extent. Currently this is one full-screen RT
		// and one full-screen pass per inverse-TC proxy.
		ProxyScratchRT = CreateSplatScratchTarget(GraphBuilder, Output, DownsampleFactor, bHWRaster);
	}

	const FScreenPassRenderTarget& RasterTarget = bTiledRendering ? TileState->RasterTarget : (bUsesScratch ? ProxyScratchRT : Output);

	FRDGBufferRef GaussianSplatBuffer = GraphBuilder.RegisterExternalBuffer(RenderProxy.GpuBuffer);
	uint32 NumSplats = RenderProxy.NumSplats;

	// Debug pipeline configurations
	const bool bDebug = IsDebug();
	const bool bShadeDebug = bDebug || !bHWRaster;
	const bool bGpuDrivenPipeline = bHWRaster && (!bDebug || GaussianSplat::IsGPUDrivenPipeline());
	const bool bClusterFrustumCull = bGpuDrivenPipeline && (!bDebug || IsClusterCullingEnabled());
	const bool bShadeFrustumCull = !bDebug || IsFrustumCullingEnabledForShading();
	if (!bGpuDrivenPipeline)
	{
		NumSplats = RenderProxy.GetNumSplats(RenderProxy.GetFinestLODLevel());
	}

	const uint32 SplatIndexOffset = NumSplats <= RenderProxy.GetNumSplats(RenderProxy.GetFinestLODLevel()) ? RenderProxy.FinestResidentSplatOffset : 0;
	GaussianSplat::FRenderContext LocalContext = { NumSplats, RenderProxy.NumClusters, NumSplats, RenderProxy.NumClusters, SplatIndexOffset, bGpuDrivenPipeline };
	GaussianSplat::FRenderContext& Context = bTiledRendering ? TileState->Context : LocalContext;
	Context.SourceSplatCount = NumSplats;
	Context.SourceClusterCount = RenderProxy.NumClusters;
	Context.SplatIndexOffset = SplatIndexOffset;
	Context.bGPUDriven = bGpuDrivenPipeline;
	Context.Tile = bTiledRendering
		? TileState->Tile
		: GaussianSplat::FRenderTile{ RasterTarget.ViewRect, 0, GetSortKeyMask(View.GetShaderPlatform()) };

	GaussianSplat::FRenderBuffers LocalRenderBuffers;
	if (!bTiledRendering)
	{
		LocalRenderBuffers = CreateRenderBuffers(GraphBuilder, View, Context, bHWRaster, RasterTarget.Texture->Desc.Extent);
	}
	const GaussianSplat::FRenderBuffers& RenderBuffers = bTiledRendering ? TileState->RenderBuffers : LocalRenderBuffers;
	RDG_EVENT_SCOPE(GraphBuilder, "Context(SplatCapacity=%u, ClusterCapacity=%u, BufferBytes=%llu)",
		Context.SplatCapacity, Context.ClusterCapacity, RenderBuffers.GetSizeInBytes());

	FRDGBufferRef ShadedGaussianSplatBuffer = RenderBuffers.ShadedSplats;
	FRDGBufferRef SplatCountBuffer = RenderBuffers.SplatCount;
	FRDGBufferRef SortKeyBuffer = RenderBuffers.SortKeys[0];
	FRDGBufferRef SplatIndexBuffer = RenderBuffers.SortValues[0];

	// Cluster culling
	check(uint64(Context.SplatCapacity) + Context.SourceSplatCount <= MAX_uint32);
	FRDGBufferRef ClusterCountBuffer = RenderBuffers.ClusterCount;
	FRDGBufferRef ClusterIndexBuffer = RenderBuffers.ClusterIndices;
	FRDGBufferRef ClusterBuffer = GraphBuilder.RegisterExternalBuffer(RenderProxy.ClusterBuffer);

	if (bTiledRendering || !RasterTarget.ViewRect.IsEmpty())
	{
		RDG_EVENT_SCOPE(GraphBuilder, "Tile");
		if (!bTiledRendering || TileState->bFirstProxy)
		{
			AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(RenderBuffers.Overflow, PF_R32_UINT), 0u);
			AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(RenderBuffers.ReservedSplatCount, PF_R32_UINT), 0u);
		}
		else
		{
			// Rebase on compacted output so attempted reservations cannot accumulate across proxies.
			AddCopyBufferPass(GraphBuilder, RenderBuffers.ReservedSplatCount, SplatCountBuffer);
		}

		AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(ClusterCountBuffer, PF_R32_UINT), 0u);

		{
			RDG_EVENT_SCOPE(GraphBuilder, "Cull");
			TShaderMapRef<FCullClustersCS> ComputeShader(GetGlobalShaderMap(View.GetShaderPlatform()));
			FCullClustersCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FCullClustersCS::FParameters>();
			{
				// Scene
				PassParameters->View = ViewUniformBuffer;
				PassParameters->LocalToWorld = RenderProxy.LocalToWorld;
				if (bTiledRendering)
				{
					PassParameters->TileWorldToClip = TileState->TileWorldToClip;
					PassParameters->TileViewToClip = TileState->TileViewToClip;
				}

				// Cluster info
				PassParameters->EnableFrustumCulling = bClusterFrustumCull ? 1u : 0u;
				PassParameters->NumSplats = Context.SourceSplatCount;
				PassParameters->SplatIndexOffset = Context.SplatIndexOffset;
				PassParameters->NumClusters = Context.SourceClusterCount;
				PassParameters->SplatCapacity = Context.SplatCapacity;
				PassParameters->PointScaleFactor = RenderProxy.PointScaleFactor;
				PassParameters->ClusterBuffer = GraphBuilder.CreateSRV(ClusterBuffer);

				// Tile info
				PassParameters->EnableTile = bTiledRendering ? 1u : 0u;
				// Quantized log-scale rounding and the non-unit decoded quaternion can enlarge the footprint.
				const float QuantizedScaleBound = (RenderProxy.BufferFormat != 0) ? FMath::Exp(0.5f * RenderProxy.ScaleScale.GetAbsMax()) * 1.01f : 1.0f;
				PassParameters->TileScaleBound = FMath::Abs(RenderProxy.PointScaleFactor) * QuantizedScaleBound;

				PassParameters->LOD = !Context.bGPUDriven || RenderProxy.GetNumSplats(RenderProxy.GetFinestLODLevel()) == RenderProxy.NumSplats ? 0 : CVarGaussianSplatLOD.GetValueOnRenderThread();
				PassParameters->ErrorThreshold = CVarGaussianSplatErrorThreshold.GetValueOnRenderThread();

				// Output
				PassParameters->RWClusterOutputBuffer = GraphBuilder.CreateUAV(ClusterIndexBuffer, PF_R32_UINT);
				PassParameters->RWClusterCount = GraphBuilder.CreateUAV(ClusterCountBuffer, PF_R32_UINT);
				PassParameters->RWReservedSplatCount = GraphBuilder.CreateUAV(RenderBuffers.ReservedSplatCount, PF_R32_UINT);
				PassParameters->RWRenderOverflow = GraphBuilder.CreateUAV(RenderBuffers.Overflow, PF_R32_UINT);
			}

			const FIntVector GroupCount = FComputeShaderUtils::GetGroupCountWrapped(Context.SourceClusterCount, FCullClustersCS::GetThreadGroupSize1D());

			FComputeShaderUtils::AddPass(
				GraphBuilder,
				RDG_EVENT_NAME("GaussianSplat.CullClusters"),
				ERDGPassFlags::Compute,
				ComputeShader,
				PassParameters,
				GroupCount);
		}

		// Shade splats
		{
			RDG_EVENT_SCOPE(GraphBuilder, "Shade");
			FRDGBufferRef ShadeIndirectArgs = RenderBuffers.ShadeIndirectArgs;

			{
				FGaussianSplatShadeIndirectArgsCS::FParameters* Parameters = GraphBuilder.AllocParameters<FGaussianSplatShadeIndirectArgsCS::FParameters>();
				Parameters->ClusterCountBuffer = GraphBuilder.CreateSRV(ClusterCountBuffer, PF_R32_UINT);
				Parameters->DimensionLimit = FUintVector2(GRHIMaxDispatchThreadGroupsPerDimension.X, GRHIMaxDispatchThreadGroupsPerDimension.Y);
				Parameters->RWShadeIndirectArgs = GraphBuilder.CreateUAV(ShadeIndirectArgs, PF_R32_UINT);

				TShaderMapRef<FGaussianSplatShadeIndirectArgsCS> ComputeShader(GetGlobalShaderMap(View.GetShaderPlatform()));
				FComputeShaderUtils::AddPass(
					GraphBuilder,
					RDG_EVENT_NAME("GaussianSplat.ShadeIndirectArgs"),
					ComputeShader,
					Parameters,
					FIntVector(1, 1, 1));
			}

			if (Context.bGPUDriven && (!bTiledRendering || TileState->bFirstProxy))
			{
				const uint32 SplatCount = 0u;
				AddClearUAVPass(GraphBuilder, GraphBuilder.CreateUAV(SplatCountBuffer, PF_R32_UINT), SplatCount);
			}

			FShadeGaussianSplatCS::FPermutationDomain PermutationVector;
			PermutationVector.Set<FShadeGaussianSplatCS::FShaderDebug>(bShadeDebug);
			PermutationVector.Set<FShadeGaussianSplatCS::FSHDegree>(FMath::Clamp(RenderProxy.SHDegree, 0, 3));
			TShaderMapRef<FShadeGaussianSplatCS> ComputeShader(GetGlobalShaderMap(View.GetShaderPlatform()), PermutationVector);
			FShadeGaussianSplatCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FShadeGaussianSplatCS::FParameters>();

			auto CreateDummyUAV = [&GraphBuilder](const TCHAR* Name)
			{
				return GraphBuilder.CreateUAV(GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), 1), Name), PF_R32_UINT);
			};
			{
				// Scene
				PassParameters->View = ViewUniformBuffer;

				// Debug pipeline configurations
				PassParameters->DebugGpuDrivenPipeline = Context.bGPUDriven ? 1u : 0u;
				PassParameters->DebugFrustumCull = bShadeFrustumCull ? 1u : 0u;
				PassParameters->DebugWriteSortKeys = bHWRaster ? 1u : 0u;

				// Transform
				PassParameters->LocalToWorld = RenderProxy.LocalToWorld;
				PassParameters->WorldToLocal = RenderProxy.WorldToLocal;

				// Splats: scan the source range independently of output capacity.
				PassParameters->NumSplats = Context.SourceSplatCount;
				PassParameters->EnableTile = bTiledRendering ? 1u : 0u;
				PassParameters->TilePixelRect = FVector4f(Context.Tile.Rect.Min.X, Context.Tile.Rect.Min.Y,
					Context.Tile.Rect.Max.X, Context.Tile.Rect.Max.Y);
				PassParameters->TileSortKeys = FUintVector2(Context.Tile.MinSortKey, Context.Tile.MaxSortKey);
				PassParameters->SplatIndexOffset = Context.SplatIndexOffset;
				PassParameters->GaussianSplatBuffer = GraphBuilder.CreateSRV(GaussianSplatBuffer);

				// Cluster dispatch
				PassParameters->ClusterBuffer = GraphBuilder.CreateSRV(ClusterBuffer);
				PassParameters->ClusterIndexBuffer = GraphBuilder.CreateSRV(ClusterIndexBuffer, PF_R32_UINT);
				PassParameters->ClusterCountBuffer = GraphBuilder.CreateSRV(ClusterCountBuffer, PF_R32_UINT);
				PassParameters->IndirectArgs = ShadeIndirectArgs;

				// Compression
				PassParameters->BufferFormat = RenderProxy.BufferFormat;
				PassParameters->BufferStride = RenderProxy.GpuDataStride;
				PassParameters->ScaleScale = RenderProxy.ScaleScale;
				PassParameters->ScaleBias = RenderProxy.ScaleBias;
				PassParameters->ColorScale = RenderProxy.ColorScale;
				PassParameters->ColorBias = RenderProxy.ColorBias;
				PassParameters->SHScale = RenderProxy.SHScale;
				PassParameters->SHBias = RenderProxy.SHBias;

				// Spherical harmonics
				PassParameters->SHCoordinateSpace = static_cast<uint32>(RenderProxy.SHCoordinateSpace);

				// Per-component overrides
				PassParameters->PointScaleFactor = RenderProxy.PointScaleFactor;
				PassParameters->OpacityScale     = RenderProxy.OpacityScale;

				PassParameters->OpacityThreshold = GetShadingOpacityThreshold();
				PassParameters->CovarianceScale = bHWRaster ? 1.0f / float(DownsampleFactor * DownsampleFactor) : 1.0f;

				// Output
				PassParameters->RWShadedGaussianSplatBuffer = GraphBuilder.CreateUAV(ShadedGaussianSplatBuffer);
				PassParameters->RWSplatCount = SplatCountBuffer
					? GraphBuilder.CreateUAV(SplatCountBuffer, PF_R32_UINT)
					: CreateDummyUAV(TEXT("GaussianSplat.SplatCount.Dummy"));

				PassParameters->RWSortKeys   = bHWRaster ? GraphBuilder.CreateUAV(SortKeyBuffer, PF_R32_UINT)    : CreateDummyUAV(TEXT("GaussianSplat.SortKeyBuffer.Dummy"));
				PassParameters->RWSortValues = bHWRaster ? GraphBuilder.CreateUAV(SplatIndexBuffer, PF_R32_UINT) : CreateDummyUAV(TEXT("GaussianSplat.SplatIndexBuffer.Dummy"));
				PassParameters->SortKeyFrontToBack = bExpectedDepth ? 1u : 0u;
				PassParameters->SortKeyBits        = GetSortKeyBits(View.GetShaderPlatform());
			}

			FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("GaussianSplat.Shade(Clusters)"), ERDGPassFlags::Compute, ComputeShader, PassParameters, ShadeIndirectArgs, 0);
		}

		// Rasterization
		if (bHWRaster && (!bTiledRendering || TileState->bLastProxy))
		{
			const GaussianSplat::FStatsSubmission StatsSubmission = bTiledRendering
				? TileState->StatsSubmission
				: GaussianSplat::FStatsSubmission{ 1u, Context.SourceClusterCount, Context.SourceSplatCount };
			const ERenderTargetLoadAction ColorLoadAction = bUsesScratch ? ERenderTargetLoadAction::EClear : ERenderTargetLoadAction::ELoad;
			RasterizeHardware(GraphBuilder, View, ViewUniformBuffer, DownsampleFactor, SceneDepthTexture, SceneVelocityTexture,
				Context, RenderBuffers, RasterTarget, RenderStats, StatsSubmission, ColorLoadAction);

			const bool bStochasticDepth = RenderBuffers.StochasticDepth != nullptr;
			if (!bTiledRendering && bStochasticDepth)
			{
				ResolveStochasticDepth(GraphBuilder, View, RenderBuffers.StochasticDepth, SceneDepthTexture, SceneVelocityTexture, RasterTarget.ViewRect);
			}
		}
		else if (!bHWRaster)
		{
			// TODO: Missing indirect dispatch and depth + velocity support
			RasterizeTiledCompute(GraphBuilder, View, ViewUniformBuffer, Context.SplatCapacity, RenderBuffers.ShadedSplats, RasterTarget);
		}

	}

	// Post-processing
	if (bUsesScratch)
	{
		AddSplatScratchCompositePass(GraphBuilder, View, Output, ProxyScratchRT, bDownsampled, bProxyUsesInverseTC ? ProxyLUTRHI : nullptr, &RenderProxy);
	}
}

void GaussianSplat::Render(
	FRDGBuilder& GraphBuilder,
	const FSceneView& View,
	TConstArrayView<FGaussianSplatRenderItem> RenderItems,
	GaussianSplat::FRenderStats& RenderStats,
	const FScreenPassRenderTarget& Output,
	FRDGTextureRef SceneDepthTexture,
	FRDGTextureRef SceneVelocityTexture)
{
	RDG_EVENT_SCOPE_STAT(GraphBuilder, GaussianSplat, "GaussianSplat");

	if (View.Family == nullptr || View.Family->Scene == nullptr || RenderItems.IsEmpty())
	{
		return;
	}

	TUniformBufferRef<FViewUniformShaderParameters> ViewUniformBuffer = View.ViewUniformBuffer;
	FRDGTextureRef DepthTexture = SceneDepthTexture;
	FRDGTextureRef VelocityTexture = SceneVelocityTexture;
	FRDGTextureRef DownsampledSceneDepthTexture = nullptr;

	const int32 DownsampleFactor = View.bIsViewInfo ? GetDownsampleFactor() : 1;
	if (DownsampleFactor > 1)
	{
		const FScreenPassTextureViewport DownsampledViewport = GetSplatViewport(Output, DownsampleFactor);
		ViewUniformBuffer = CreateDownsampledViewUniformBuffer(View, DownsampledViewport);
		DepthTexture = nullptr;
		VelocityTexture = nullptr;

		if (SceneDepthTexture != nullptr && GaussianSplat::IsHardwareRasterization(View.GetShaderPlatform()))
		{
			RDG_EVENT_SCOPE(GraphBuilder, "Composite");
			const FRDGTextureDesc DepthDesc = FRDGTextureDesc::Create2D(
				DownsampledViewport.Extent,
				SceneDepthTexture->Desc.Format,
				FClearValueBinding::DepthFar,
				TexCreate_DepthStencilTargetable | TexCreate_ShaderResource);
			DepthTexture = GraphBuilder.CreateTexture(DepthDesc, TEXT("GaussianSplat.DownsampledDepth"));

			FGaussianSplatDownsampleDepthPS::FParameters* PassParameters = GraphBuilder.AllocParameters<FGaussianSplatDownsampleDepthPS::FParameters>();
			PassParameters->SceneDepthTexture = SceneDepthTexture;
			PassParameters->SvPositionToSourcePixel = FScreenTransform(FVector2f(Output.ViewRect.Size()) / FVector2f(DownsampledViewport.Extent), FVector2f(Output.ViewRect.Min));
			PassParameters->SourcePixelMax = Output.ViewRect.Max - FIntPoint(1, 1);
			PassParameters->RenderTargets.DepthStencil = FDepthStencilBinding(DepthTexture, ERenderTargetLoadAction::ENoAction, ERenderTargetLoadAction::ENoAction, FExclusiveDepthStencil::DepthWrite_StencilNop);

			TShaderMapRef<FGaussianSplatDownsampleDepthPS> PixelShader(GetGlobalShaderMap(View.GetShaderPlatform()));
			FPixelShaderUtils::AddFullscreenPass(
				GraphBuilder,
				GetGlobalShaderMap(View.GetShaderPlatform()),
				RDG_EVENT_NAME("GaussianSplat.DownsampleDepth(%dx)", DownsampleFactor),
				PixelShader,
				PassParameters,
				DownsampledViewport.Rect,
				nullptr,
				nullptr,
				TStaticDepthStencilState<true, CF_Always>::GetRHI());

			if (GetDepthMode(View.GetShaderPlatform()) != EGaussianSplatDepthMode::Off)
			{
				DownsampledSceneDepthTexture = GraphBuilder.CreateTexture(DepthDesc, TEXT("GaussianSplat.DownsampledSceneDepth"));
				AddCopyTexturePass(GraphBuilder, DepthTexture, DownsampledSceneDepthTexture);
			}
		}
	}

	const bool bRequestTiles = CVarGaussianSplatTileRendering.GetValueOnRenderThread() != 0;
	const bool bHardwareRaster = GaussianSplat::IsHardwareRasterization(View.GetShaderPlatform());
	const bool bDebug = IsDebug();
	const bool bGPUDriven = bHardwareRaster && (!bDebug || GaussianSplat::IsGPUDrivenPipeline());
	const EGaussianSplatDepthMode DepthMode = GetDepthMode(View.GetShaderPlatform());
	// Splat covariance projection assumes a perspective view, so orthographic footprints can exceed the tile cull bounds.
	bool bTiledRendering = bRequestTiles && bGPUDriven && (DepthMode != EGaussianSplatDepthMode::Expected) && View.IsPerspectiveProjection();

	TArray<const FGaussianSplatRenderItem*> TileRenderItems;
	uint32 LargestClusterCount = 0;
	uint32 LargestSplatCount = 0;
	uint64 SubmittedSplatCount = 0;
	uint64 SubmittedClusterCount = 0;
	if (bTiledRendering)
	{
		for (const FGaussianSplatRenderItem& Item : RenderItems)
		{
			if (Item.Proxy->NumSplats == 0)
			{
				continue;
			}
			if (!ensureMsgf(Item.Proxy->HasClusters(), TEXT("Nonempty Gaussian Splat proxies require clusters.")))
			{
				continue;
			}
			if (Item.InverseToneCurveLUTRHI != nullptr)
			{
				bTiledRendering = false;
				break;
			}

			TileRenderItems.Add(&Item);
			LargestClusterCount = FMath::Max(LargestClusterCount, Item.Proxy->NumClusters);
			LargestSplatCount = FMath::Max(LargestSplatCount, Item.Proxy->GetNumSplats(Item.Proxy->GetFinestLODLevel()));
			SubmittedSplatCount += Item.Proxy->NumSplats;
			SubmittedClusterCount += Item.Proxy->NumClusters;
		}
		bTiledRendering = bTiledRendering && !TileRenderItems.IsEmpty();
	}

	if (bRequestTiles && !bTiledRendering)
	{
		static bool bWarnedUnsupportedTiles = false;
		if (!bWarnedUnsupportedTiles)
		{
			UE_LOGF(LogGaussianSplat, Warning, "Tile-based rendering is not supported with the current configuration");
			bWarnedUnsupportedTiles = true;
		}
	}

	if (bTiledRendering)
	{
		const int32 SplatBudgetMB = CVarGaussianSplatTileSplatBudgetMB.GetValueOnRenderThread();
		const bool bBudgetFromLargestDataSet = SplatBudgetMB < 0;

		constexpr int32 MaxTileSplatBudgetMB = 4096;
		const int32 EffectiveBudgetMB = bBudgetFromLargestDataSet ? MaxTileSplatBudgetMB : FMath::Clamp(SplatBudgetMB, 1, MaxTileSplatBudgetMB);
		const uint64 SplatBudget = uint64(EffectiveBudgetMB) * 1024 * 1024;

		const uint64 SplatCountLimit = bBudgetFromLargestDataSet ? LargestSplatCount : SubmittedSplatCount;
		// Structured shaded records bound the non-typed views; typed uint views (sort pairs, vertex-attribute records) bound the element count.
		const uint64 TypedElementsPerSplat = IsVertexAttributeFetchEnabled(View.GetShaderPlatform()) ? GaussianSplatPackedRecordUInt32Count : 1;
		const uint64 MaxSplatsPerBuffer = FMath::Min(
			FMath::Min<uint64>(GRHIGlobals.MaxViewSizeBytesForNonTypedBuffer, MAX_uint32) / sizeof(FPackedShadedGaussianSplatData),
			FMath::Min<uint64>(GRHIGlobals.MaxViewDimensionForTypedBuffer, MAX_uint32) / TypedElementsPerSplat);

		const bool bGather = IsVertexAttributeFetchEnabled(View.GetShaderPlatform()) || IsGatherShadedSplatsEnabled(View.GetShaderPlatform());
		const uint32 SplatCapacity = GaussianSplat::CalcTileSplatCapacity(SplatBudget, SplatCountLimit, MaxSplatsPerBuffer, bGather);
		const uint32 ClusterCapacity = LargestClusterCount;
		GaussianSplat::FRenderContext Context = { 0, 0, SplatCapacity, ClusterCapacity, 0, true };

		const GaussianSplat::FStatsSubmission FirstTileStats = {
			uint32(TileRenderItems.Num()),
			uint32(FMath::Min<uint64>(SubmittedClusterCount, MAX_uint32)),
			uint32(FMath::Min<uint64>(SubmittedSplatCount, MAX_uint32)) };

		// Downsampled tiles share one low-res scratch target, composited once after the last tile.
		const bool bDownsampled = DownsampleFactor > 1;
		FScreenPassRenderTarget TileScratchRT;
		if (bDownsampled)
		{
			TileScratchRT = CreateSplatScratchTarget(GraphBuilder, Output, DownsampleFactor, true);
			AddClearRenderTargetPass(GraphBuilder, TileScratchRT.Texture);
		}
		const FScreenPassRenderTarget& RasterTarget = bDownsampled ? TileScratchRT : Output;

		const TArray<GaussianSplat::FRenderTile> Tiles = GaussianSplat::BuildRenderTiles(RasterTarget.ViewRect, CVarGaussianSplatTileSubdivisionLevel.GetValueOnRenderThread(), GetSortKeyMask(View.GetShaderPlatform()));
		const GaussianSplat::FRenderBuffers RenderBuffers = CreateRenderBuffers(GraphBuilder, View, Context, true, RasterTarget.Texture->Desc.Extent);
		RDG_EVENT_SCOPE(GraphBuilder, "SharedContext(Proxies=%d, SplatCapacity=%u, ClusterCapacity=%u, BufferBytes=%llu)",
			TileRenderItems.Num(), Context.SplatCapacity, Context.ClusterCapacity, RenderBuffers.GetSizeInBytes());

		for (int32 TileIndex = 0; TileIndex < Tiles.Num(); ++TileIndex)
		{
			RDG_EVENT_SCOPE(GraphBuilder, "SharedTile(%d/%d)", TileIndex + 1, Tiles.Num());
			const FMatrix44f TileViewToClip = BuildTileViewToClip(View, RasterTarget.ViewRect, Tiles[TileIndex]);
			const FMatrix44f TileWorldToClip = FMatrix44f(View.ViewMatrices.GetTranslatedViewMatrix()) * TileViewToClip;
			for (int32 ProxyIndex = 0; ProxyIndex < TileRenderItems.Num(); ++ProxyIndex)
			{
				const FGaussianSplatRenderItem& Item = *TileRenderItems[ProxyIndex];
				const FTileRenderState TileState = {
					Context,
					RenderBuffers,
					RasterTarget,
					Tiles[TileIndex],
					TileIndex == 0 ? FirstTileStats : GaussianSplat::FStatsSubmission(),
					ProxyIndex == 0,
					ProxyIndex + 1 == TileRenderItems.Num(),
					TileWorldToClip,
					TileViewToClip };
				RenderProxyInternal(GraphBuilder, View, ViewUniformBuffer, DownsampleFactor, *Item.Proxy, Item.InverseToneCurveLUTRHI,
					RenderStats, Output, DepthTexture, VelocityTexture, &TileState);
			}
		}

		const bool bStochasticDepth = RenderBuffers.StochasticDepth != nullptr;
		if (bStochasticDepth && !Tiles.IsEmpty())
		{
			ResolveStochasticDepth(GraphBuilder, View, RenderBuffers.StochasticDepth, DepthTexture, VelocityTexture, RasterTarget.ViewRect);
		}

		if (bDownsampled)
		{
			AddSplatScratchCompositePass(GraphBuilder, View, Output, TileScratchRT, true, nullptr, nullptr);
		}
	}
	else
	{
		for (const FGaussianSplatRenderItem& Item : RenderItems)
		{
			RenderProxyInternal(GraphBuilder, View, ViewUniformBuffer, DownsampleFactor, *Item.Proxy, Item.InverseToneCurveLUTRHI,
				RenderStats, Output, DepthTexture, VelocityTexture);
		}
	}

	if (DownsampledSceneDepthTexture != nullptr)
	{
		RDG_EVENT_SCOPE(GraphBuilder, "Composite");
		const bool bVelocity = IsVelocityEnabled()
			&& SceneVelocityTexture != nullptr
			&& EnumHasAnyFlags(SceneVelocityTexture->Desc.Flags, TexCreate_RenderTargetable);

		FGaussianSplatUpsampleDepthPS::FParameters* PassParameters = GraphBuilder.AllocParameters<FGaussianSplatUpsampleDepthPS::FParameters>();
		PassParameters->SplatDepthTexture = DepthTexture;
		PassParameters->SceneDepthTexture = DownsampledSceneDepthTexture;
		PassParameters->SvPositionToDownsampledPixel = (FScreenTransform::Identity - Output.ViewRect.Min) * (FVector2f(DepthTexture->Desc.Extent) / FVector2f(Output.ViewRect.Size()));
		if (bVelocity)
		{
			PassParameters->RenderTargets[0] = FRenderTargetBinding(SceneVelocityTexture, ERenderTargetLoadAction::ELoad);
		}
		PassParameters->RenderTargets.DepthStencil = FDepthStencilBinding(SceneDepthTexture, ERenderTargetLoadAction::ELoad, ERenderTargetLoadAction::ENoAction, FExclusiveDepthStencil::DepthWrite_StencilNop);

		FGaussianSplatUpsampleDepthPS::FPermutationDomain PermutationVector;
		PermutationVector.Set<FGaussianSplatUpsampleDepthPS::FWriteVelocity>(bVelocity);
		TShaderMapRef<FGaussianSplatUpsampleDepthPS> PixelShader(GetGlobalShaderMap(View.GetShaderPlatform()), PermutationVector);
		FPixelShaderUtils::AddFullscreenPass(
			GraphBuilder,
			GetGlobalShaderMap(View.GetShaderPlatform()),
			RDG_EVENT_NAME("GaussianSplat.UpsampleDepth(%dx)", DownsampleFactor),
			PixelShader,
			PassParameters,
			Output.ViewRect,
			nullptr,
			nullptr,
			TStaticDepthStencilState<true, CF_GreaterEqual>::GetRHI());
	}
}
