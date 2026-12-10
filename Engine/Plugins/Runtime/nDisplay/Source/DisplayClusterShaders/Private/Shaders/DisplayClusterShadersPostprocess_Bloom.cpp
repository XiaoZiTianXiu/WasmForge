// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Shaders/DisplayClusterShadersPostprocess_Bloom.h"
#include "ShaderParameters/DisplayClusterShaderParameters_Bloom.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "Engine/Texture2D.h"
#include "GlobalShader.h"
#include "PixelFormat.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RHIGlobals.h"
#include "RHIStaticStates.h"
#include "SceneManagement.h"
#include "SceneView.h"
#include "ScreenPass.h"
#include "ShaderParameterStruct.h"
#include "SystemTextures.h"
#include "TextureResource.h"

#include "PostProcess/PostProcessMaterialInputs.h"

namespace UE::DisplayClusterShaders::Private::Bloom
{
	static constexpr int32 GroupSize = 8;

	// The engine weights a Gaussian bloom tap X pixels away by exp(-16.7 (X / R)^2), with R = width * Size * SizeScale * 0.005.
	static constexpr float EngineGaussianExponent = 16.7f;

	// Bloom1..6. A stage whose sigma is under two map texels blurs each view's own image; the others read the shared map.
	static constexpr int32 NumStages = FDisplayClusterShadersBloomState::NumBloomStages;
	static constexpr float MinMapTexelsPerSigma = 2.f;

	// A narrow stage's result sits at the pyramid level where its kernel's minor axis is at least this many texels
	// everywhere in the view, and the apply pass reads it back with a cubic B-spline. Fewer texels would leave more of the
	// kernel to the pyramid's and the reads' own blur, which is only estimated.
	static constexpr float MinNarrowOutputTexelsPerSigma = 1.25f;

	// Most taps on each side of a narrow stage's one dimensional pass, a bound on its cost in very oblique views.
	static constexpr int32 NarrowMaxHalfTaps = 256;

	// A kernel ends sqrt(12) sigmas from its center (BLOOM_CUTOFF_SQ in BloomShaders.usf).
	static constexpr float KernelCutoffSigmas = 3.4641016f;

	// A map blur sits at the map level where its kernel is 1.5 to 3 texels at the center of a face.
	static constexpr float MinBlurTexelsPerSigma = 1.5f;

	// Blur of the map's own filtering (about a quarter texel squared) and of the apply pass's B-spline read (a third).
	static constexpr float MapPrefilterTexelsSq = 0.25f + 1.f / 3.f;

	// Blur of the B-spline upsample (a third of a texel squared) and, on average, of bilinear taps off the grid (a twelfth).
	static constexpr float NarrowUpsampleTexelsSq = 1.f / 3.f;
	static constexpr float NarrowTapTexelsSq = 1.f / 12.f;

	// The stages above the first pyramid level are summed at that level and read back once with a B-spline, which blurs
	// them by a third of a texel squared there. A narrow stage blurs that much less on its own; a wide stage, whose map
	// blur views share, joins the sum only where that adds under this share of its variance.
	static constexpr int32 CoarseLevel = 1;

	// Texels the coarse sum reaches past the view on each side: the B-spline read-back's reach, so it never stops at an edge.
	static constexpr int32 CoarseBorder = 2;
	static constexpr float CoarseUpsamplePixelsSq = NarrowUpsampleTexelsSq * static_cast<float>(1 << (2 * CoarseLevel));
	static constexpr float MaxCoarseWideVarianceShare = 0.01f;

	class FBloomCS : public FGlobalShader
	{
	public:
		FBloomCS() = default;
		FBloomCS(const ShaderMetaType::CompiledShaderInitializerType& Initializer)
			: FGlobalShader(Initializer)
		{ }

		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
		{
			return IsPCPlatform(Parameters.Platform) && IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
		}

		static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
		{
			FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
			OutEnvironment.SetDefine(TEXT("THREADGROUP_SIZE"), GroupSize);
			OutEnvironment.SetDefine(TEXT("COARSE_BORDER"), CoarseBorder);
		}
	};

	/** The engine's bloom threshold, applied to the view's image and to the map before they are blurred. */
	BEGIN_SHADER_PARAMETER_STRUCT(FThresholdParameters, )
		SHADER_PARAMETER(float, BloomThreshold)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, EyeAdaptationBuffer)
	END_SHADER_PARAMETER_STRUCT()

	class FCopyRectCS : public FBloomCS
	{
		DECLARE_GLOBAL_SHADER(FCopyRectCS);
		SHADER_USE_PARAMETER_STRUCT(FCopyRectCS, FBloomCS);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
			SHADER_PARAMETER_STRUCT_INCLUDE(FThresholdParameters, Threshold)
			SHADER_PARAMETER_RDG_TEXTURE(Texture2D, InputTexture)
			SHADER_PARAMETER(FIntPoint, InputRectMin)
			SHADER_PARAMETER(FIntPoint, OutputSize)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutputMip)
		END_SHADER_PARAMETER_STRUCT()
	};
	IMPLEMENT_GLOBAL_SHADER(FCopyRectCS, "/Plugin/nDisplay/Private/BloomShaders.usf", "CopyRectCS", SF_Compute);

	class FDownsampleCS : public FBloomCS
	{
		DECLARE_GLOBAL_SHADER(FDownsampleCS);
		SHADER_USE_PARAMETER_STRUCT(FDownsampleCS, FBloomCS);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<float4>, SourceMip)
			SHADER_PARAMETER_SAMPLER(SamplerState, SourceSampler)
			SHADER_PARAMETER(FIntPoint, SourceSize)
			SHADER_PARAMETER(FIntPoint, DestSize)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, DestMip)
		END_SHADER_PARAMETER_STRUCT()
	};
	IMPLEMENT_GLOBAL_SHADER(FDownsampleCS, "/Plugin/nDisplay/Private/BloomShaders.usf", "DownsampleCS", SF_Compute);

	class FMapResampleCS : public FBloomCS
	{
		DECLARE_GLOBAL_SHADER(FMapResampleCS);
		SHADER_USE_PARAMETER_STRUCT(FMapResampleCS, FBloomCS);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_STRUCT_INCLUDE(FThresholdParameters, Threshold)
			SHADER_PARAMETER_RDG_TEXTURE(TextureCube, CaptureTexture)
			SHADER_PARAMETER_SAMPLER(SamplerState, CaptureSampler)
			SHADER_PARAMETER(uint32, CaptureSize)
			SHADER_PARAMETER(uint32, MapSize)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2DArray<float4>, MapOutput)
		END_SHADER_PARAMETER_STRUCT()
	};
	IMPLEMENT_GLOBAL_SHADER(FMapResampleCS, "/Plugin/nDisplay/Private/BloomShaders.usf", "MapResampleCS", SF_Compute);

	class FMapHistoryCS : public FBloomCS
	{
		DECLARE_GLOBAL_SHADER(FMapHistoryCS);
		SHADER_USE_PARAMETER_STRUCT(FMapHistoryCS, FBloomCS);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_RDG_TEXTURE(TextureCube, CaptureTexture)
			SHADER_PARAMETER_SAMPLER(SamplerState, CaptureSampler)
			SHADER_PARAMETER(uint32, CaptureSize)
			SHADER_PARAMETER(uint32, MapSize)
			SHADER_PARAMETER(FMatrix44f, WorldToCapture)
			SHADER_PARAMETER(uint32, HistorySlot)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2DArray<float4>, HistoryOutput)
		END_SHADER_PARAMETER_STRUCT()
	};
	IMPLEMENT_GLOBAL_SHADER(FMapHistoryCS, "/Plugin/nDisplay/Private/BloomShaders.usf", "MapHistoryCS", SF_Compute);

	class FMapPackCS : public FBloomCS
	{
		DECLARE_GLOBAL_SHADER(FMapPackCS);
		SHADER_USE_PARAMETER_STRUCT(FMapPackCS, FBloomCS);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_RDG_TEXTURE(Texture2DArray, HistoryTexture)
			SHADER_PARAMETER(uint32, NumHistorySlots)
			SHADER_PARAMETER(uint32, MapSize)
			SHADER_PARAMETER(float, PackScale)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, PackedOutput)
		END_SHADER_PARAMETER_STRUCT()
	};
	IMPLEMENT_GLOBAL_SHADER(FMapPackCS, "/Plugin/nDisplay/Private/BloomShaders.usf", "MapPackCS", SF_Compute);

	class FMapAverageCS : public FBloomCS
	{
		DECLARE_GLOBAL_SHADER(FMapAverageCS);
		SHADER_USE_PARAMETER_STRUCT(FMapAverageCS, FBloomCS);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_RDG_TEXTURE(Texture2DArray, HistoryTexture)
			SHADER_PARAMETER(uint32, NumHistorySlots)
			SHADER_PARAMETER(uint32, MapSize)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2DArray<float4>, MapOutput)
		END_SHADER_PARAMETER_STRUCT()
	};
	IMPLEMENT_GLOBAL_SHADER(FMapAverageCS, "/Plugin/nDisplay/Private/BloomShaders.usf", "MapAverageCS", SF_Compute);

	class FMapUnpackCS : public FBloomCS
	{
		DECLARE_GLOBAL_SHADER(FMapUnpackCS);
		SHADER_USE_PARAMETER_STRUCT(FMapUnpackCS, FBloomCS);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_RDG_TEXTURE(Texture2D, PackedTexture)
			SHADER_PARAMETER(uint32, MapSize)
			SHADER_PARAMETER(float, PackScale)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2DArray<float4>, MapOutput)
		END_SHADER_PARAMETER_STRUCT()
	};
	IMPLEMENT_GLOBAL_SHADER(FMapUnpackCS, "/Plugin/nDisplay/Private/BloomShaders.usf", "MapUnpackCS", SF_Compute);

	class FCubeDownsampleCS : public FBloomCS
	{
		DECLARE_GLOBAL_SHADER(FCubeDownsampleCS);
		SHADER_USE_PARAMETER_STRUCT(FCubeDownsampleCS, FBloomCS);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_RDG_TEXTURE_SRV(TextureCube, SourceCube)
			SHADER_PARAMETER_SAMPLER(SamplerState, SourceSampler)
			SHADER_PARAMETER(uint32, DestCubeSize)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2DArray<float4>, DestCube)
		END_SHADER_PARAMETER_STRUCT()
	};
	IMPLEMENT_GLOBAL_SHADER(FCubeDownsampleCS, "/Plugin/nDisplay/Private/BloomShaders.usf", "CubeDownsampleCS", SF_Compute);

	class FMapBlurCS : public FBloomCS
	{
		DECLARE_GLOBAL_SHADER(FMapBlurCS);
		SHADER_USE_PARAMETER_STRUCT(FMapBlurCS, FBloomCS);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_RDG_TEXTURE(TextureCube, MapTexture)
			SHADER_PARAMETER_SAMPLER(SamplerState, MapSampler)
			SHADER_PARAMETER(uint32, MapLevel)
			SHADER_PARAMETER(uint32, BlurSize)
			SHADER_PARAMETER(float, KernelAngle)
			SHADER_PARAMETER(float, PrefilterTexelsSq)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2DArray<float4>, BlurOutput)
		END_SHADER_PARAMETER_STRUCT()
	};
	IMPLEMENT_GLOBAL_SHADER(FMapBlurCS, "/Plugin/nDisplay/Private/BloomShaders.usf", "MapBlurCS", SF_Compute);

	class FNarrowPassCS : public FBloomCS
	{
		DECLARE_GLOBAL_SHADER(FNarrowPassCS);
		SHADER_USE_PARAMETER_STRUCT(FNarrowPassCS, FBloomCS);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, NarrowSource)
			SHADER_PARAMETER_SAMPLER(SamplerState, NarrowSampler)
			SHADER_PARAMETER(float, NarrowSourceMip)
			SHADER_PARAMETER(FVector2f, NarrowSourceSize)
			SHADER_PARAMETER(uint32, NarrowPassDirection)
			SHADER_PARAMETER(FUintVector2, RectSize)
			SHADER_PARAMETER(FVector4f, ProjParams)
			SHADER_PARAMETER(float, KernelAngle)
			SHADER_PARAMETER(float, PrefilterTexelsSq)
			SHADER_PARAMETER(uint32, OutputLevel)
			SHADER_PARAMETER(FUintVector2, NarrowOutputSize)
			SHADER_PARAMETER(uint32, MaxHalfTaps)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, NarrowOutput)
		END_SHADER_PARAMETER_STRUCT()
	};
	IMPLEMENT_GLOBAL_SHADER(FNarrowPassCS, "/Plugin/nDisplay/Private/BloomShaders.usf", "NarrowPassCS", SF_Compute);

	/** The narrow results and map blurs, their tints and where they lie: what CoarseCS and ApplyCS sum, each for its stages. */
	BEGIN_SHADER_PARAMETER_STRUCT(FStageParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER(FUintVector2, RectSize)
		SHADER_PARAMETER(FVector4f, ProjParams)
		SHADER_PARAMETER(FMatrix44f, ViewDirToWorld)
		SHADER_PARAMETER_ARRAY(FVector4f, KernelTints, [NumStages])
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, NarrowTexture0)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, NarrowTexture1)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, NarrowTexture2)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, NarrowTexture3)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, NarrowTexture4)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, NarrowTexture5)
		SHADER_PARAMETER_SAMPLER(SamplerState, NarrowSampler)
		SHADER_PARAMETER(uint32, NarrowLevels)
		SHADER_PARAMETER_RDG_TEXTURE(TextureCube, BlurTexture0)
		SHADER_PARAMETER_RDG_TEXTURE(TextureCube, BlurTexture1)
		SHADER_PARAMETER_RDG_TEXTURE(TextureCube, BlurTexture2)
		SHADER_PARAMETER_RDG_TEXTURE(TextureCube, BlurTexture3)
		SHADER_PARAMETER_RDG_TEXTURE(TextureCube, BlurTexture4)
		SHADER_PARAMETER_RDG_TEXTURE(TextureCube, BlurTexture5)
		SHADER_PARAMETER_SAMPLER(SamplerState, BlurSampler)
		SHADER_PARAMETER(uint32, NarrowMask)
		SHADER_PARAMETER(uint32, WideMask)
	END_SHADER_PARAMETER_STRUCT()

	class FCoarseCS : public FBloomCS
	{
		DECLARE_GLOBAL_SHADER(FCoarseCS);
		SHADER_USE_PARAMETER_STRUCT(FCoarseCS, FBloomCS);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_STRUCT_INCLUDE(FStageParameters, Stages)
			SHADER_PARAMETER(FUintVector2, CoarseSize)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, CoarseOutput)
		END_SHADER_PARAMETER_STRUCT()
	};
	IMPLEMENT_GLOBAL_SHADER(FCoarseCS, "/Plugin/nDisplay/Private/BloomShaders.usf", "CoarseCS", SF_Compute);

	class FApplyCS : public FBloomCS
	{
		DECLARE_GLOBAL_SHADER(FApplyCS);
		SHADER_USE_PARAMETER_STRUCT(FApplyCS, FBloomCS);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_STRUCT_INCLUDE(FStageParameters, Stages)
			SHADER_PARAMETER_RDG_TEXTURE(Texture2D, InputTexture)
			SHADER_PARAMETER(FIntPoint, InputRectMin)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutputTexture)
			SHADER_PARAMETER(FIntPoint, OutputRectMin)
			SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, CoarseTexture)
			SHADER_PARAMETER(FUintVector2, CoarseSize)
		END_SHADER_PARAMETER_STRUCT()
	};
	IMPLEMENT_GLOBAL_SHADER(FApplyCS, "/Plugin/nDisplay/Private/BloomShaders.usf", "ApplyCS", SF_Compute);

	/** Gaussian sigma of a bloom stage in radians at the center of the ViewPoint's frame. */
	static float GetKernelAngle(const FFinalPostProcessSettings& Settings, const float StageSize, const float LensProjectionM00)
	{
		const float SigmaOverFrameWidth = StageSize * Settings.BloomSizeScale * 0.01f * 0.5f / FMath::Sqrt(2.f * EngineGaussianExponent);
		const float FrameWidthInTangent = 2.f / LensProjectionM00;
		return SigmaOverFrameWidth * FrameWidthInTangent;
	}

	static FVector4f ToVector(const FLinearColor& Color, const float Scale)
	{
		return FVector4f(Color.R * Scale, Color.G * Scale, Color.B * Scale, 0.f);
	}

	/**
	 * The view's eye adaptation buffer, as the renderer's GetEyeAdaptationBuffer (a private header) returns it. The bloom
	 * pass runs before the frame's eye adaptation, so it holds last frame's exposure.
	 */
	static FRDGBufferRef RegisterEyeAdaptationBuffer(FRDGBuilder& GraphBuilder, const FSceneView& View)
	{
		if (View.HasValidEyeAdaptationBuffer())
		{
			return GraphBuilder.RegisterExternalBuffer(View.GetEyeAdaptationBuffer(), ERDGBufferFlags::MultiFrame);
		}
		return GSystemTextures.GetDefaultStructuredBuffer(GraphBuilder, sizeof(FVector4f), FVector4f::One());
	}

	/**
	 * Copies the map into the state with the bloom threshold, builds its mips and blurs it once for each bloom stage in
	 * InMapStageMask. Called by the first view of a frame, and by any later view whose kernel angles or threshold differ;
	 * views with the same settings read the same blurs, made at the exposure of the view that made them.
	 */
	static void BlurMap(FRDGBuilder& GraphBuilder, FGlobalShaderMap* ShaderMap, FRHITexture* InMapCube, const FThresholdParameters& InThreshold, const float (&InStageAngles)[NumStages], const uint32 InMapStageMask, FDisplayClusterShadersBloomState& InOutState, FRDGTextureRef (&OutBlurs)[NumStages])
	{
		FRHISamplerState* PointClamp = TStaticSamplerState<SF_Point, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
		FRHISamplerState* BilinearClamp = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();

		FRDGTextureRef Received = RegisterExternalTexture(GraphBuilder, InMapCube, TEXT("nDisplay.Bloom.ReceivedMap"));
		const int32 MapSize = Received->Desc.Extent.X;
		const int32 MapMips = static_cast<int32>(FMath::FloorLog2(static_cast<uint32>(MapSize))) + 1;

		FRDGTextureRef Map = nullptr;
		if (InOutState.Map.IsValid() && InOutState.Map->GetDesc().Extent.X == MapSize)
		{
			Map = GraphBuilder.RegisterExternalTexture(InOutState.Map);
		}
		else
		{
			Map = GraphBuilder.CreateTexture(
				FRDGTextureDesc::CreateCube(MapSize, PF_FloatRGBA, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV, MapMips),
				TEXT("nDisplay.Bloom.Map"));
		}

		{
			FMapResampleCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FMapResampleCS::FParameters>();
			PassParameters->Threshold = InThreshold;
			PassParameters->CaptureTexture = Received;
			PassParameters->CaptureSampler = PointClamp;
			PassParameters->CaptureSize = static_cast<uint32>(MapSize);
			PassParameters->MapSize = static_cast<uint32>(MapSize);
			PassParameters->MapOutput = GraphBuilder.CreateUAV(FRDGTextureUAVDesc(Map, 0));
			FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("MapCopy %d", MapSize), TShaderMapRef<FMapResampleCS>(ShaderMap), PassParameters,
				FComputeShaderUtils::GetGroupCount(FIntVector(MapSize, MapSize, 6), FIntVector(GroupSize, GroupSize, 1)));
		}

		for (int32 MipIndex = 1; MipIndex < MapMips; ++MipIndex)
		{
			const int32 DestSize = FMath::Max(MapSize >> MipIndex, 1);
			FCubeDownsampleCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FCubeDownsampleCS::FParameters>();
			PassParameters->SourceCube = GraphBuilder.CreateSRV(FRDGTextureSRVDesc::CreateForMipLevel(Map, MipIndex - 1));
			PassParameters->SourceSampler = BilinearClamp;
			PassParameters->DestCubeSize = static_cast<uint32>(DestSize);
			PassParameters->DestCube = GraphBuilder.CreateUAV(FRDGTextureUAVDesc(Map, MipIndex));
			FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("MapMip %d", MipIndex), TShaderMapRef<FCubeDownsampleCS>(ShaderMap), PassParameters,
				FComputeShaderUtils::GetGroupCount(FIntVector(DestSize, DestSize, 6), FIntVector(GroupSize, GroupSize, 1)));
		}
		GraphBuilder.QueueTextureExtraction(Map, &InOutState.Map);

		for (int32 StageIndex = 0; StageIndex < NumStages; ++StageIndex)
		{
			InOutState.Blurs[StageIndex].SafeRelease();
			if ((InMapStageMask & (1u << StageIndex)) == 0)
			{
				continue;
			}

			// On the grid of the map level of that size; the face texel is about 2 / size radians.
			const float KernelAngle = InStageAngles[StageIndex];
			const int32 BlurSize = FMath::Clamp(static_cast<int32>(FMath::RoundUpToPowerOfTwo(static_cast<uint32>(FMath::CeilToInt(2.f * MinBlurTexelsPerSigma / KernelAngle)))), 4, MapSize);
			const int32 MapLevel = static_cast<int32>(FMath::FloorLog2(static_cast<uint32>(MapSize / BlurSize)));

			FRDGTextureRef Blur = GraphBuilder.CreateTexture(
				FRDGTextureDesc::CreateCube(BlurSize, PF_FloatRGBA, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV),
				TEXT("nDisplay.Bloom.MapBlur"));

			FMapBlurCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FMapBlurCS::FParameters>();
			PassParameters->MapTexture = Map;
			PassParameters->MapSampler = PointClamp;
			PassParameters->MapLevel = static_cast<uint32>(MapLevel);
			PassParameters->BlurSize = static_cast<uint32>(BlurSize);
			PassParameters->KernelAngle = KernelAngle;
			PassParameters->PrefilterTexelsSq = MapPrefilterTexelsSq;
			PassParameters->BlurOutput = GraphBuilder.CreateUAV(FRDGTextureUAVDesc(Blur, 0));
			FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("MapBlur Bloom%d %d", StageIndex + 1, BlurSize), TShaderMapRef<FMapBlurCS>(ShaderMap), PassParameters,
				FComputeShaderUtils::GetGroupCount(FIntVector(BlurSize, BlurSize, 6), FIntVector(GroupSize, GroupSize, 1)));

			OutBlurs[StageIndex] = Blur;
			GraphBuilder.QueueTextureExtraction(Blur, &InOutState.Blurs[StageIndex]);
		}
	}

	// Convolution bloom: the whole kernel is convolved from the map on a coarse grid of directions, and each view adds the
	// detail that grid blurs away within a radius R of the kernel's center, from its own image on a fine patch of the grid.
	// A light smaller than a map texel lands up to half a texel away from where its view sees it, so the coarse glare is
	// blurred to CoarseBlurMapTexels map texels, which turns that offset into a slight lean of its glow rather than a dark
	// crescent beside the light where the detail takes the blur away. A wider blur would also spread further the part of a
	// light the map holds and its view does not, such as the edges of a bright light that temporal anti-aliasing dims. R is
	// CoreRadiusShare of the kernel's width and at least MinCoreRadiusPerCoarseBlur times that blur, so the detail keeps all
	// of the kernel's sharp center. The coarse grid has at least MinFarTexelsPerCoreRadius texels across R, within the FFT's
	// sizes (FFT_MAX_SIZE in BloomShaders.usf).
	static constexpr float CoarseBlurMapTexels = 3.f;
	static constexpr float MinCoreRadiusPerCoarseBlur = 5.f;
	static constexpr float CoreRadiusShare = 0.05f;
	static constexpr float MinFarTexelsPerCoreRadius = 4.f;
	static constexpr int32 MinConvolutionGridSize = 256;
	static constexpr int32 MaxConvolutionGridSize = 2048;

	// The fine patch is at the kernel texture's resolution, or coarser when R would span more texels than this.
	static constexpr float MaxCoreTexelsPerCoreRadius = 64.f;

	// The detail is convolved in FFT tiles of this size, overlapping by R and the reach of the gather's and read-back's taps.
	static constexpr int32 CoreFFTSize = 512;
	static constexpr int32 CoreTileTapMargin = 2;

	// Only the tiles a view sees are convolved, this many at a time so that later batches reuse the earlier ones' memory.
	// A view that sees more tiles, or whose patch holds more, gets the coarse glare only.
	static constexpr int32 CoreTilesPerBatch = 8;
	static constexpr int32 MaxCoreTiles = 64;
	static constexpr int32 MaxCorePatchTiles = 4 * MaxCoreTiles;

	// Points along each of a view's edges that bound its patch, and along each edge of a tile tested against the view.
	static constexpr int32 CoreEdgeSamples = 32;
	static constexpr int32 CoreTileEdgeSamples = 16;

	// Red, green and blue. Each frame's transforms take two of these images per complex slice.
	static constexpr int32 NumConvolutionChannels = 3;

	class FKernelSurveyCS : public FBloomCS
	{
		DECLARE_GLOBAL_SHADER(FKernelSurveyCS);
		SHADER_USE_PARAMETER_STRUCT(FKernelSurveyCS, FBloomCS);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, KernelTexture)
			SHADER_PARAMETER(float, ViewTexelRadiusInKernelTexels)
			SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<float4>, KernelInfoOutput)
		END_SHADER_PARAMETER_STRUCT()
	};
	IMPLEMENT_GLOBAL_SHADER(FKernelSurveyCS, "/Plugin/nDisplay/Private/BloomShaders.usf", "KernelSurveyCS", SF_Compute);

	class FKernelResizeCS : public FBloomCS
	{
		DECLARE_GLOBAL_SHADER(FKernelResizeCS);
		SHADER_USE_PARAMETER_STRUCT(FKernelResizeCS, FBloomCS);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, KernelTexture)
			SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, KernelInfo)
			SHADER_PARAMETER(uint32, GridSize)
			SHADER_PARAMETER(float, KernelTexelsPerGridTexel)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2DArray<float2>, ComplexOutput)
		END_SHADER_PARAMETER_STRUCT()
	};
	IMPLEMENT_GLOBAL_SHADER(FKernelResizeCS, "/Plugin/nDisplay/Private/BloomShaders.usf", "KernelResizeCS", SF_Compute);

	class FCoreWindowCS : public FBloomCS
	{
		DECLARE_GLOBAL_SHADER(FCoreWindowCS);
		SHADER_USE_PARAMETER_STRUCT(FCoreWindowCS, FBloomCS);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER(uint32, GridSize)
			SHADER_PARAMETER(float, CoreRadius)
			SHADER_PARAMETER_RDG_TEXTURE(Texture2DArray<float2>, ComplexInput)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2DArray<float2>, ComplexOutput)
		END_SHADER_PARAMETER_STRUCT()
	};
	IMPLEMENT_GLOBAL_SHADER(FCoreWindowCS, "/Plugin/nDisplay/Private/BloomShaders.usf", "CoreWindowCS", SF_Compute);

	class FBoostMapCS : public FBloomCS
	{
		DECLARE_GLOBAL_SHADER(FBoostMapCS);
		SHADER_USE_PARAMETER_STRUCT(FBoostMapCS, FBloomCS);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_RDG_TEXTURE(TextureCube, PanoramaMap)
			SHADER_PARAMETER_SAMPLER(SamplerState, PanoramaMapSampler)
			SHADER_PARAMETER(uint32, MapSize)
			SHADER_PARAMETER(FVector3f, Boost)
			SHADER_PARAMETER(float, BoostPreExposure)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2DArray<float4>, BoostedMapOutput)
		END_SHADER_PARAMETER_STRUCT()
	};
	IMPLEMENT_GLOBAL_SHADER(FBoostMapCS, "/Plugin/nDisplay/Private/BloomShaders.usf", "BoostMapCS", SF_Compute);

	class FPanoramaCS : public FBloomCS
	{
		DECLARE_GLOBAL_SHADER(FPanoramaCS);
		SHADER_USE_PARAMETER_STRUCT(FPanoramaCS, FBloomCS);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_RDG_TEXTURE(TextureCube, PanoramaMap)
			SHADER_PARAMETER_RDG_TEXTURE(TextureCube, UnboostedMap)
			SHADER_PARAMETER_SAMPLER(SamplerState, PanoramaMapSampler)
			SHADER_PARAMETER(uint32, GridSize)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2DArray<float2>, ComplexOutput)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float>, BoostFactorOutput)
		END_SHADER_PARAMETER_STRUCT()
	};
	IMPLEMENT_GLOBAL_SHADER(FPanoramaCS,"/Plugin/nDisplay/Private/BloomShaders.usf", "PanoramaCS", SF_Compute);

	/** A view's patch of the grid of directions, for its core. */
	BEGIN_SHADER_PARAMETER_STRUCT(FCorePatchParameters, )
		SHADER_PARAMETER(float, CoreCenterLongitude)
		SHADER_PARAMETER(FVector2f, CoreOrigin)
		SHADER_PARAMETER(float, CoreTexelAngle)
		SHADER_PARAMETER(uint32, CoreTileTexels)
		SHADER_PARAMETER(uint32, CoreTileBorder)
		SHADER_PARAMETER(FUintVector2, CoreTiles)
	END_SHADER_PARAMETER_STRUCT()

	/** The tiles of a view's patch one batch convolves, as their index in the patch, Y x CoreTiles.X + X. */
	BEGIN_SHADER_PARAMETER_STRUCT(FCoreBatchParameters, )
		SHADER_PARAMETER_ARRAY(FUintVector4, CoreBatchTiles, [CoreTilesPerBatch / 4])
		SHADER_PARAMETER(uint32, CoreBatchTileCount)
	END_SHADER_PARAMETER_STRUCT()

	class FCoreBatchCS : public FBloomCS
	{
	public:
		FCoreBatchCS() = default;
		FCoreBatchCS(const ShaderMetaType::CompiledShaderInitializerType& Initializer)
			: FBloomCS(Initializer)
		{ }

		static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
		{
			FBloomCS::ModifyCompilationEnvironment(Parameters, OutEnvironment);
			OutEnvironment.SetDefine(TEXT("CORE_TILES_PER_BATCH"), CoreTilesPerBatch);
		}
	};

	class FCoreGatherCS : public FCoreBatchCS
	{
		DECLARE_GLOBAL_SHADER(FCoreGatherCS);
		SHADER_USE_PARAMETER_STRUCT(FCoreGatherCS, FCoreBatchCS);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_STRUCT_INCLUDE(FCorePatchParameters, Patch)
			SHADER_PARAMETER_STRUCT_INCLUDE(FCoreBatchParameters, Batch)
			SHADER_PARAMETER_RDG_TEXTURE(Texture2D, InputTexture)
			SHADER_PARAMETER_SAMPLER(SamplerState, CoreInputSampler)
			SHADER_PARAMETER(FVector2f, CoreInputInvExtent)
			SHADER_PARAMETER(FIntPoint, InputRectMin)
			SHADER_PARAMETER(FUintVector2, RectSize)
			SHADER_PARAMETER(FVector4f, ProjParams)
			SHADER_PARAMETER(FMatrix44f, WorldDirToView)
			SHADER_PARAMETER(uint32, GridSize)
			SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float>, BoostFactorTexture)
			SHADER_PARAMETER_SAMPLER(SamplerState, BoostFactorSampler)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2DArray<float2>, ComplexOutput)
		END_SHADER_PARAMETER_STRUCT()
	};
	IMPLEMENT_GLOBAL_SHADER(FCoreGatherCS, "/Plugin/nDisplay/Private/BloomShaders.usf", "CoreGatherCS", SF_Compute);

	// The largest grid an FFT pass takes, which sizes its groupshared arrays: smaller ones leave room for more groups.
	class FFFTSize : SHADER_PERMUTATION_SPARSE_INT("FFT_MAX_SIZE", 512, 2048);
	static_assert(CoreFFTSize == 512 && MaxConvolutionGridSize == 2048, "FFFTSize must hold every FFT grid size");

	static int32 GetFFTSizePermutation(const int32 InGridSize)
	{
		return InGridSize <= CoreFFTSize ? CoreFFTSize : MaxConvolutionGridSize;
	}

	BEGIN_SHADER_PARAMETER_STRUCT(FFFTParameters, )
		SHADER_PARAMETER(uint32, GridSize)
		SHADER_PARAMETER(uint32, FFTLogSize)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2DArray<float2>, ComplexInput)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2DArray<float2>, ComplexOutput)
	END_SHADER_PARAMETER_STRUCT()

	class FFFTRowsCS : public FBloomCS
	{
		DECLARE_GLOBAL_SHADER(FFFTRowsCS);
		SHADER_USE_PARAMETER_STRUCT(FFFTRowsCS, FBloomCS);

		// Forward to the half spectra of two images per slice, or inverse from them.
		class FRealPairs : SHADER_PERMUTATION_BOOL("REAL_PAIRS");
		using FPermutationDomain = TShaderPermutationDomain<FRealPairs, FFFTSize>;

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_STRUCT_INCLUDE(FFFTParameters, FFT)
			SHADER_PARAMETER(uint32, FFTInverse)
			SHADER_PARAMETER(uint32, FFTLineOffset)
		END_SHADER_PARAMETER_STRUCT()
	};
	IMPLEMENT_GLOBAL_SHADER(FFFTRowsCS, "/Plugin/nDisplay/Private/BloomShaders.usf", "FFTRowsCS", SF_Compute);

	class FFFTColumnsCS : public FBloomCS
	{
		DECLARE_GLOBAL_SHADER(FFFTColumnsCS);
		SHADER_USE_PARAMETER_STRUCT(FFFTColumnsCS, FBloomCS);

		// 0: forward only, 1: half spectra multiplied by a kernel's spectrum, blurred by a Gaussian, and back, 2: the detail
		// a Gaussian takes out, and back.
		class FColumnMode : SHADER_PERMUTATION_INT("COLUMN_MODE", 3);
		using FPermutationDomain = TShaderPermutationDomain<FColumnMode, FFFTSize>;

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_STRUCT_INCLUDE(FFFTParameters, FFT)
			SHADER_PARAMETER_RDG_TEXTURE(Texture2DArray<float2>, KernelSpectrum)
			SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, KernelInfo)
			SHADER_PARAMETER(float, DetailSigmaSq)
			SHADER_PARAMETER(float, AddedSigmaSq)
		END_SHADER_PARAMETER_STRUCT()
	};
	IMPLEMENT_GLOBAL_SHADER(FFFTColumnsCS, "/Plugin/nDisplay/Private/BloomShaders.usf", "FFTColumnsCS", SF_Compute);

	class FPackGlareCS : public FBloomCS
	{
		DECLARE_GLOBAL_SHADER(FPackGlareCS);
		SHADER_USE_PARAMETER_STRUCT(FPackGlareCS, FBloomCS);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_RDG_TEXTURE(Texture2DArray<float2>, ComplexInput)
			SHADER_PARAMETER(uint32, GridSize)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, GlareOutput)
		END_SHADER_PARAMETER_STRUCT()
	};
	IMPLEMENT_GLOBAL_SHADER(FPackGlareCS, "/Plugin/nDisplay/Private/BloomShaders.usf", "PackGlareCS", SF_Compute);

	class FCoreComposeCS : public FCoreBatchCS
	{
		DECLARE_GLOBAL_SHADER(FCoreComposeCS);
		SHADER_USE_PARAMETER_STRUCT(FCoreComposeCS, FCoreBatchCS);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_STRUCT_INCLUDE(FCorePatchParameters, Patch)
			SHADER_PARAMETER_STRUCT_INCLUDE(FCoreBatchParameters, Batch)
			SHADER_PARAMETER_RDG_TEXTURE(Texture2DArray<float2>, ComplexInput)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, CoreOutput)
		END_SHADER_PARAMETER_STRUCT()
	};
	IMPLEMENT_GLOBAL_SHADER(FCoreComposeCS, "/Plugin/nDisplay/Private/BloomShaders.usf", "CoreComposeCS", SF_Compute);

	class FApplyConvolutionCS : public FBloomCS
	{
		DECLARE_GLOBAL_SHADER(FApplyConvolutionCS);
		SHADER_USE_PARAMETER_STRUCT(FApplyConvolutionCS, FBloomCS);

		BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
			SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
			SHADER_PARAMETER_STRUCT_INCLUDE(FCorePatchParameters, Patch)
			SHADER_PARAMETER_RDG_TEXTURE(Texture2D, InputTexture)
			SHADER_PARAMETER(FIntPoint, InputRectMin)
			SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutputTexture)
			SHADER_PARAMETER(FIntPoint, OutputRectMin)
			SHADER_PARAMETER(FUintVector2, RectSize)
			SHADER_PARAMETER(FVector4f, ProjParams)
			SHADER_PARAMETER(FMatrix44f, ViewDirToWorld)
			SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, GlareTexture)
			SHADER_PARAMETER_SAMPLER(SamplerState, GlareSampler)
			SHADER_PARAMETER(uint32, FarGridSize)
			SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, CoreTexture)
			SHADER_PARAMETER_SAMPLER(SamplerState, CoreSampler)
			SHADER_PARAMETER(FUintVector2, CoreSize)
			SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float4>, KernelInfo)
			SHADER_PARAMETER(float, ScatterIntensity)
		END_SHADER_PARAMETER_STRUCT()
	};
	IMPLEMENT_GLOBAL_SHADER(FApplyConvolutionCS, "/Plugin/nDisplay/Private/BloomShaders.usf", "ApplyConvolutionCS", SF_Compute);

	static FRDGTextureDesc GetComplexDesc(const int32 InGridSize, const int32 InNumSlices)
	{
		return FRDGTextureDesc::Create2DArray(FIntPoint(InGridSize), PF_G32R32F, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV, InNumSlices);
	}

	/** Two images' half spectra per slice, side by side. */
	static FRDGTextureDesc GetHalfSpectraDesc(const int32 InGridSize, const int32 InNumSlices)
	{
		return FRDGTextureDesc::Create2DArray(FIntPoint(InGridSize + 2, InGridSize), PF_G32R32F, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV, InNumSlices);
	}

	/** Complex slices for two real images each. */
	static int32 GetNumImagePairs(const int32 InNumImages)
	{
		return FMath::DivideAndRoundUp(InNumImages, 2);
	}

	static void SetFFTParameters(FRDGBuilder& GraphBuilder, const int32 InGridSize, FRDGTextureRef InInput, FRDGTextureRef InOutput, FFFTParameters& OutParameters)
	{
		OutParameters.GridSize = static_cast<uint32>(InGridSize);
		OutParameters.FFTLogSize = FMath::FloorLog2(static_cast<uint32>(InGridSize));
		OutParameters.ComplexInput = InInput;
		OutParameters.ComplexOutput = GraphBuilder.CreateUAV(InOutput);
	}

	/**
	 * FFT of InNumRows rows from InFirstRow on, of every slice. With bInRealPairs, a forward transform writes the half
	 * spectra of each slice's two images (GetHalfSpectraDesc), and an inverse one reads them.
	 */
	static void AddFFTRowsPass(FRDGBuilder& GraphBuilder, FGlobalShaderMap* ShaderMap, const int32 InGridSize, FRDGTextureRef InInput, FRDGTextureRef OutOutput, const bool bInverse, const int32 InFirstRow, const int32 InNumRows, const bool bInRealPairs = false)
	{
		FFFTRowsCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FFFTRowsCS::FParameters>();
		SetFFTParameters(GraphBuilder, InGridSize, InInput, OutOutput, PassParameters->FFT);
		PassParameters->FFTInverse = bInverse ? 1u : 0u;
		PassParameters->FFTLineOffset = static_cast<uint32>(InFirstRow);
		FFFTRowsCS::FPermutationDomain Permutation;
		Permutation.Set<FFFTRowsCS::FRealPairs>(bInRealPairs);
		Permutation.Set<FFFTSize>(GetFFTSizePermutation(InGridSize));
		const int32 NumSlices = InInput->Desc.ArraySize;
		FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("FFT%s rows%s %d x %d", bInverse ? TEXT(" inverse") : TEXT(""), bInRealPairs ? TEXT(", pairs") : TEXT(""), InGridSize, NumSlices),
			TShaderMapRef<FFFTRowsCS>(ShaderMap, Permutation), PassParameters, FIntVector(InNumRows, NumSlices, 1));
	}

	/**
	 * Forward FFT of every column of every slice. With a kernel spectrum, the slices hold two images' half spectra, each
	 * multiplied by the kernel's, blurred by a Gaussian of InAddedSigmaSq grid texels squared and transformed back; with a
	 * detail variance, the slices are left with what a Gaussian of that variance takes out and transformed back.
	 */
	static void AddFFTColumnsPass(FRDGBuilder& GraphBuilder, FGlobalShaderMap* ShaderMap, const int32 InGridSize, FRDGTextureRef InInput, FRDGTextureRef OutOutput, FRDGTextureRef InKernelSpectrum, FRDGBufferRef InKernelInfo, const float InDetailSigmaSq = 0.f, const float InAddedSigmaSq = 0.f)
	{
		FFFTColumnsCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FFFTColumnsCS::FParameters>();
		PassParameters->AddedSigmaSq = InAddedSigmaSq;
		SetFFTParameters(GraphBuilder, InGridSize, InInput, OutOutput, PassParameters->FFT);
		const int32 ColumnMode = InKernelSpectrum ? 1 : (InDetailSigmaSq > 0.f ? 2 : 0);
		FFFTColumnsCS::FPermutationDomain Permutation;
		Permutation.Set<FFFTColumnsCS::FColumnMode>(ColumnMode);
		Permutation.Set<FFFTSize>(GetFFTSizePermutation(InGridSize));
		if (InKernelSpectrum)
		{
			PassParameters->KernelSpectrum = InKernelSpectrum;
			PassParameters->KernelInfo = GraphBuilder.CreateSRV(InKernelInfo);
		}
		PassParameters->DetailSigmaSq = InDetailSigmaSq;
		const int32 NumColumns = InInput->Desc.Extent.X;
		const int32 NumSlices = InInput->Desc.ArraySize;
		static const TCHAR* const ModeNames[] = { TEXT(""), TEXT(", multiply, inverse"), TEXT(", detail, inverse") };
		FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("FFT columns%s %d x %d", ModeNames[ColumnMode], NumColumns, NumSlices),
			TShaderMapRef<FFFTColumnsCS>(ShaderMap, Permutation), PassParameters, FIntVector(NumColumns, NumSlices, 1));
	}

	/** The kernel clamped to its level on an FFT grid, one slice per color channel. */
	static FRDGTextureRef AddKernelResizePass(FRDGBuilder& GraphBuilder, FGlobalShaderMap* ShaderMap, FRDGTextureRef InKernel, FRDGBufferRef InKernelInfo, const int32 InGridSize, const float InKernelTexelsPerGridTexel)
	{
		FRDGTextureRef KernelGrid = GraphBuilder.CreateTexture(GetComplexDesc(InGridSize, NumConvolutionChannels), TEXT("nDisplay.Bloom.ConvolutionKernelGrid"));
		FKernelResizeCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FKernelResizeCS::FParameters>();
		PassParameters->KernelTexture = InKernel;
		PassParameters->KernelInfo = GraphBuilder.CreateSRV(InKernelInfo);
		PassParameters->GridSize = static_cast<uint32>(InGridSize);
		PassParameters->KernelTexelsPerGridTexel = InKernelTexelsPerGridTexel;
		PassParameters->ComplexOutput = GraphBuilder.CreateUAV(KernelGrid);
		FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("KernelResize %d", InGridSize), TShaderMapRef<FKernelResizeCS>(ShaderMap), PassParameters,
			FComputeShaderUtils::GetGroupCount(FIntPoint(InGridSize), GroupSize));
		return KernelGrid;
	}

	/** Spectrum of a grid, one slice per color channel. */
	static FRDGTextureRef AddSpectrumPasses(FRDGBuilder& GraphBuilder, FGlobalShaderMap* ShaderMap, const int32 InGridSize, FRDGTextureRef InGrid)
	{
		FRDGTextureRef Rows = GraphBuilder.CreateTexture(GetComplexDesc(InGridSize, NumConvolutionChannels), TEXT("nDisplay.Bloom.ConvolutionKernelRows"));
		AddFFTRowsPass(GraphBuilder, ShaderMap, InGridSize, InGrid, Rows, false, 0, InGridSize);
		FRDGTextureRef Spectrum = GraphBuilder.CreateTexture(GetComplexDesc(InGridSize, NumConvolutionChannels), TEXT("nDisplay.Bloom.ConvolutionKernelSpectrum"));
		AddFFTColumnsPass(GraphBuilder, ShaderMap, InGridSize, Rows, Spectrum, nullptr, nullptr);
		return Spectrum;
	}

	/**
	 * Spectrum of the kernel's detail on a core tile: the kernel less its blur by a Gaussian of InDetailSigmaSq core texels
	 * squared, the coarse grid's, within InCoreRadiusTexels of its center.
	 */
	static FRDGTextureRef AddDetailSpectrumPasses(FRDGBuilder& GraphBuilder, FGlobalShaderMap* ShaderMap, FRDGTextureRef InKernelGrid, const float InDetailSigmaSq, const float InCoreRadiusTexels)
	{
		FRDGTextureRef Rows = GraphBuilder.CreateTexture(GetComplexDesc(CoreFFTSize, NumConvolutionChannels), TEXT("nDisplay.Bloom.ConvolutionDetailRows"));
		AddFFTRowsPass(GraphBuilder, ShaderMap, CoreFFTSize, InKernelGrid, Rows, false, 0, CoreFFTSize);
		FRDGTextureRef Columns = GraphBuilder.CreateTexture(GetComplexDesc(CoreFFTSize, NumConvolutionChannels), TEXT("nDisplay.Bloom.ConvolutionDetailColumns"));
		AddFFTColumnsPass(GraphBuilder, ShaderMap, CoreFFTSize, Rows, Columns, nullptr, nullptr, InDetailSigmaSq);
		AddFFTRowsPass(GraphBuilder, ShaderMap, CoreFFTSize, Columns, Rows, true, 0, CoreFFTSize);

		FRDGTextureRef Detail = GraphBuilder.CreateTexture(GetComplexDesc(CoreFFTSize, NumConvolutionChannels), TEXT("nDisplay.Bloom.ConvolutionDetail"));
		{
			FCoreWindowCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FCoreWindowCS::FParameters>();
			PassParameters->GridSize = static_cast<uint32>(CoreFFTSize);
			PassParameters->CoreRadius = InCoreRadiusTexels;
			PassParameters->ComplexInput = Rows;
			PassParameters->ComplexOutput = GraphBuilder.CreateUAV(Detail);
			FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("CoreWindow"), TShaderMapRef<FCoreWindowCS>(ShaderMap), PassParameters,
				FComputeShaderUtils::GetGroupCount(FIntVector(CoreFFTSize, CoreFFTSize, NumConvolutionChannels), FIntVector(GroupSize, GroupSize, 1)));
		}
		return AddSpectrumPasses(GraphBuilder, ShaderMap, CoreFFTSize, Detail);
	}

	/** Longitude and latitude of a world direction. */
	static FVector2D GetLongitudeLatitude(const FVector& InDirection)
	{
		return FVector2D(FMath::Atan2(InDirection.Y, InDirection.X), FMath::Asin(FMath::Clamp(InDirection.Z, -1.0, 1.0)));
	}

	/** World direction of a longitude and latitude; past 90 degrees of latitude, over the pole (LongitudeLatitudeDirection in BloomShaders.usf). */
	static FVector GetLongitudeLatitudeDirection(const double InLongitude, const double InLatitude)
	{
		double SinLongitude, CosLongitude, SinLatitude, CosLatitude;
		FMath::SinCos(&SinLongitude, &CosLongitude, InLongitude);
		FMath::SinCos(&SinLatitude, &CosLatitude, InLatitude);
		return FVector(CosLatitude * CosLongitude, CosLatitude * SinLongitude, SinLatitude);
	}
}

FScreenPassTexture FDisplayClusterShadersPostprocess_Bloom::AddBloomPass_RenderThread(FRDGBuilder& GraphBuilder, const FSceneView& View, const FPostProcessMaterialInputs& Inputs, const FDisplayClusterShaderParameters_Bloom& InParameters)
{
	using namespace UE::DisplayClusterShaders::Private::Bloom;

	const FScreenPassTextureSlice SceneColorSlice = Inputs.GetInput(EPostProcessMaterialInput::SceneColor);
	if (!SceneColorSlice.IsValid() || Inputs.OverrideOutput.IsValid() || View.Family == nullptr || InParameters.State == nullptr || InParameters.MapCube == nullptr)
	{
		return Inputs.ReturnUntouchedSceneColorForPostProcessing(GraphBuilder);
	}

	const FScreenPassTexture SceneColor = FScreenPassTexture::CopyFromSlice(GraphBuilder, SceneColorSlice);
	const FIntRect Rect = SceneColor.ViewRect;
	const FIntPoint RectSize = Rect.Size();
	if (RectSize.X <= 0 || RectSize.Y <= 0)
	{
		return SceneColor;
	}

	RDG_EVENT_SCOPE(GraphBuilder, "nDisplay.Bloom");
	if (View.FinalPostProcessSettings.BloomMethod == EBloomMethod::BM_FFT)
	{
		return AddConvolutionPass_RenderThread(GraphBuilder, View, SceneColor, InParameters);
	}

	FDisplayClusterShadersBloomState& State = *InParameters.State;
	FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(View.GetShaderPlatform());

	const FFinalPostProcessSettings& Settings = View.FinalPostProcessSettings;
	const FMatrix& Projection = View.ViewMatrices.GetViewToClipNoAA();
	const float LensProjectionM00 = InParameters.LensProjectionM00 > 0.f ? InParameters.LensProjectionM00 : static_cast<float>(Projection.M[0][0]);
	const FVector4f ProjParams(Projection.M[0][0], Projection.M[1][1], Projection.M[2][0], Projection.M[2][1]);

	const float StageSizes[NumStages] = { Settings.Bloom1Size, Settings.Bloom2Size, Settings.Bloom3Size, Settings.Bloom4Size, Settings.Bloom5Size, Settings.Bloom6Size };
	const FLinearColor StageTints[NumStages] = { Settings.Bloom1Tint, Settings.Bloom2Tint, Settings.Bloom3Tint, Settings.Bloom4Tint, Settings.Bloom5Tint, Settings.Bloom6Tint };
	const int32 MapSize = InParameters.MapCube->GetDesc().Extent.X;
	const float MapTexelAngle = 2.f / static_cast<float>(MapSize);
	float StageAngles[NumStages];
	uint32 MapStageMask = 0;
	for (int32 StageIndex = 0; StageIndex < NumStages; ++StageIndex)
	{
		StageAngles[StageIndex] = FMath::Max(GetKernelAngle(Settings, StageSizes[StageIndex], LensProjectionM00), 1.e-5f);
		if (StageSizes[StageIndex] > UE_SMALL_NUMBER && StageAngles[StageIndex] >= MinMapTexelsPerSigma * MapTexelAngle)
		{
			MapStageMask |= 1u << StageIndex;
		}
	}
	const uint32 NarrowMask = ~MapStageMask & ((1u << NumStages) - 1u);

	// Same scale as the engine's Gaussian bloom, which divides the intensity among its six stages.
	const float TintScale = Settings.BloomIntensity / static_cast<float>(NumStages);

	FThresholdParameters Threshold;
	Threshold.BloomThreshold = Settings.BloomThreshold;
	Threshold.EyeAdaptationBuffer = GraphBuilder.CreateSRV(RegisterEyeAdaptationBuffer(GraphBuilder, View));

	FRHISamplerState* BilinearClamp = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();

	// Mip pyramid of the view's image, for the narrow stages.
	const int32 PyramidMips = FMath::Clamp(static_cast<int32>(FMath::FloorLog2(static_cast<uint32>(FMath::Max(RectSize.X, RectSize.Y)))) + 1, 1, 10);
	FRDGTextureRef Pyramid = GraphBuilder.CreateTexture(
		FRDGTextureDesc::Create2D(RectSize, PF_FloatRGBA, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV, PyramidMips),
		TEXT("nDisplay.Bloom.Pyramid"));
	{
		FCopyRectCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FCopyRectCS::FParameters>();
		PassParameters->View = View.ViewUniformBuffer;
		PassParameters->Threshold = Threshold;
		PassParameters->InputTexture = SceneColor.Texture;
		PassParameters->InputRectMin = Rect.Min;
		PassParameters->OutputSize = RectSize;
		PassParameters->OutputMip = GraphBuilder.CreateUAV(FRDGTextureUAVDesc(Pyramid, 0));
		FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("CopyRect %dx%d", RectSize.X, RectSize.Y), TShaderMapRef<FCopyRectCS>(ShaderMap), PassParameters,
			FComputeShaderUtils::GetGroupCount(RectSize, GroupSize));
	}
	{
		FIntPoint SourceSize = RectSize;
		for (int32 MipIndex = 1; MipIndex < PyramidMips; ++MipIndex)
		{
			const FIntPoint DestSize(FMath::Max(SourceSize.X >> 1, 1), FMath::Max(SourceSize.Y >> 1, 1));
			FDownsampleCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FDownsampleCS::FParameters>();
			PassParameters->SourceMip = GraphBuilder.CreateSRV(FRDGTextureSRVDesc::CreateForMipLevel(Pyramid, MipIndex - 1));
			PassParameters->SourceSampler = BilinearClamp;
			PassParameters->SourceSize = SourceSize;
			PassParameters->DestSize = DestSize;
			PassParameters->DestMip = GraphBuilder.CreateUAV(FRDGTextureUAVDesc(Pyramid, MipIndex));
			FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("Downsample %d", MipIndex), TShaderMapRef<FDownsampleCS>(ShaderMap), PassParameters,
				FComputeShaderUtils::GetGroupCount(DestSize, GroupSize));
			SourceSize = DestSize;
		}
	}

	// Each narrow stage at the coarsest pyramid level that still gives its kernel's minor axis MinNarrowOutputTexelsPerSigma
	// texels everywhere in the view. The kernel is smallest in pixels at the view's point nearest its principal point.
	FRDGTextureRef NarrowTextures[NumStages] = {};
	uint32 NarrowLevels = 0;
	uint32 CoarseNarrowMask = 0;
	const bool bCanSumCoarse = RectSize.X >= (1 << CoarseLevel) && RectSize.Y >= (1 << CoarseLevel);
	const FVector2f TangentMin((-1.f - ProjParams.Z) / ProjParams.X, (-1.f - ProjParams.W) / ProjParams.Y);
	const FVector2f TangentMax((1.f - ProjParams.Z) / ProjParams.X, (1.f - ProjParams.W) / ProjParams.Y);
	const FVector2f NearestTangent(FMath::Clamp(0.f, TangentMin.X, TangentMax.X), FMath::Clamp(0.f, TangentMin.Y, TangentMax.Y));
	const float MinPixelsPerRadian = 0.5f * FMath::Min(ProjParams.X * RectSize.X, ProjParams.Y * RectSize.Y) * FMath::Sqrt(1.f + NearestTangent.SizeSquared());
	{
		// The kernel is longest in pixels along the line from the principal point at the view's farthest corner, where a
		// radian spans PixelsPerTangent * (1 + tangent^2) pixels.
		const float FarthestTangentSq = FMath::Max(FMath::Square(TangentMin.X), FMath::Square(TangentMax.X)) + FMath::Max(FMath::Square(TangentMin.Y), FMath::Square(TangentMax.Y));
		const float MaxPixelsPerRadian = 0.5f * FMath::Max(FMath::Abs(ProjParams.X) * RectSize.X, FMath::Abs(ProjParams.Y) * RectSize.Y) * (1.f + FarthestTangentSq);

		for (int32 StageIndex = 0; StageIndex < NumStages; ++StageIndex)
		{
			if ((NarrowMask & (1u << StageIndex)) == 0 || StageSizes[StageIndex] <= UE_SMALL_NUMBER)
			{
				continue;
			}

			const float MinorPixels = StageAngles[StageIndex] * MinPixelsPerRadian;
			const int32 Level = FMath::Clamp(FMath::FloorToInt(FMath::Log2(FMath::Max(MinorPixels / MinNarrowOutputTexelsPerSigma, 1.f))), 0, PyramidMips - 1);
			const FIntPoint LevelSize(FMath::Max(RectSize.X >> Level, 1), FMath::Max(RectSize.Y >> Level, 1));

			const int32 HalfTaps = FMath::Clamp(FMath::CeilToInt(KernelCutoffSigmas * StageAngles[StageIndex] * MaxPixelsPerRadian / static_cast<float>(1 << Level)) + 1, 1, NarrowMaxHalfTaps);

			// The [1 3 3 1] cascade blurs by 0.25 (1 - 4^-L) texels squared at level L.
			const float LevelScaleSq = static_cast<float>(1 << (2 * Level));
			const bool bCoarse = bCanSumCoarse && Level > CoarseLevel;
			const float CoarseUpsampleTexelsSq = bCoarse ? CoarseUpsamplePixelsSq / LevelScaleSq : 0.f;
			const float PrefilterTexelsSq = 0.25f * (1.f - 1.f / LevelScaleSq) + (Level > 0 ? NarrowUpsampleTexelsSq : 0.f) + NarrowTapTexelsSq + CoarseUpsampleTexelsSq;

			FRDGTextureRef Across = GraphBuilder.CreateTexture(
				FRDGTextureDesc::Create2D(LevelSize, PF_FloatRGBA, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV),
				TEXT("nDisplay.Bloom.NarrowAcross"));
			FRDGTextureRef Narrow = GraphBuilder.CreateTexture(
				FRDGTextureDesc::Create2D(LevelSize, PF_FloatRGBA, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV),
				TEXT("nDisplay.Bloom.Narrow"));

			for (uint32 Direction = 0; Direction < 2; ++Direction)
			{
				FNarrowPassCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FNarrowPassCS::FParameters>();
				PassParameters->NarrowSource = Direction == 0 ? Pyramid : Across;
				PassParameters->NarrowSampler = BilinearClamp;
				PassParameters->NarrowSourceMip = Direction == 0 ? static_cast<float>(Level) : 0.f;
				PassParameters->NarrowSourceSize = FVector2f(static_cast<float>(LevelSize.X), static_cast<float>(LevelSize.Y));
				PassParameters->NarrowPassDirection = Direction;
				PassParameters->RectSize = FUintVector2(static_cast<uint32>(RectSize.X), static_cast<uint32>(RectSize.Y));
				PassParameters->ProjParams = ProjParams;
				PassParameters->KernelAngle = StageAngles[StageIndex];
				PassParameters->PrefilterTexelsSq = PrefilterTexelsSq;
				PassParameters->OutputLevel = static_cast<uint32>(Level);
				PassParameters->NarrowOutputSize = FUintVector2(static_cast<uint32>(LevelSize.X), static_cast<uint32>(LevelSize.Y));
				PassParameters->MaxHalfTaps = static_cast<uint32>(HalfTaps);
				PassParameters->NarrowOutput = GraphBuilder.CreateUAV(Direction == 0 ? Across : Narrow);
				FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("Narrow Bloom%d %s level %d %dx%d", StageIndex + 1, Direction == 0 ? TEXT("across") : TEXT("along"), Level, LevelSize.X, LevelSize.Y),
					TShaderMapRef<FNarrowPassCS>(ShaderMap), PassParameters, FComputeShaderUtils::GetGroupCount(LevelSize, GroupSize));
			}

			NarrowTextures[StageIndex] = Narrow;
			NarrowLevels |= static_cast<uint32>(Level) << (4 * StageIndex);
			CoarseNarrowMask |= bCoarse ? 1u << StageIndex : 0u;
		}
	}

	// The wide stages, blurred from the map by the first view of a frame and read by every view of it with the same settings.
	// The threshold weights the map at the exposure of the view that copied it; GetLastEyeAdaptationExposure tells views
	// with other exposures apart.
	const float ThresholdExposure = Settings.BloomThreshold > -1.f ? View.GetLastEyeAdaptationExposure() : 0.f;
	bool bSameBlurSettings = State.FrameCounter == View.Family->FrameCounter && State.MapStageMask == MapStageMask && State.BloomThreshold == Settings.BloomThreshold
		&& FMath::IsNearlyEqual(State.ThresholdExposure, ThresholdExposure, 0.01f * FMath::Max(State.ThresholdExposure, ThresholdExposure));
	for (int32 StageIndex = 0; StageIndex < NumStages && bSameBlurSettings; ++StageIndex)
	{
		bSameBlurSettings = State.StageAngles[StageIndex] == StageAngles[StageIndex];
	}

	FRDGTextureRef Blurs[NumStages] = {};
	if (!bSameBlurSettings)
	{
		State.FrameCounter = View.Family->FrameCounter;
		State.MapStageMask = MapStageMask;
		State.BloomThreshold = Settings.BloomThreshold;
		State.ThresholdExposure = ThresholdExposure;
		for (int32 StageIndex = 0; StageIndex < NumStages; ++StageIndex)
		{
			State.StageAngles[StageIndex] = StageAngles[StageIndex];
		}
		BlurMap(GraphBuilder, ShaderMap, InParameters.MapCube, Threshold, StageAngles, MapStageMask, State, Blurs);
	}
	else
	{
		for (int32 StageIndex = 0; StageIndex < NumStages; ++StageIndex)
		{
			if ((MapStageMask & (1u << StageIndex)) != 0 && State.Blurs[StageIndex].IsValid())
			{
				Blurs[StageIndex] = GraphBuilder.RegisterExternalTexture(State.Blurs[StageIndex]);
			}
		}
	}

	FRDGTextureRef Output = GraphBuilder.CreateTexture(
		FRDGTextureDesc::Create2D(SceneColor.Texture->Desc.Extent, PF_FloatRGBA, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV | TexCreate_RenderTargetable),
		TEXT("nDisplay.Bloom.Output"));
	{
		FRDGTextureRef BlackCube = GSystemTextures.GetCubeBlackDummy(GraphBuilder);
		FRDGTextureRef Black = GSystemTextures.GetBlackDummy(GraphBuilder);
		uint32 WideMask = MapStageMask;
		uint32 AppliedNarrowMask = NarrowMask;
		for (int32 StageIndex = 0; StageIndex < NumStages; ++StageIndex)
		{
			if (!Blurs[StageIndex])
			{
				WideMask &= ~(1u << StageIndex);
				Blurs[StageIndex] = BlackCube;
			}
			if (!NarrowTextures[StageIndex])
			{
				AppliedNarrowMask &= ~(1u << StageIndex);
				NarrowTextures[StageIndex] = Black;
			}
		}

		FStageParameters Stages;
		Stages.View = View.ViewUniformBuffer;
		Stages.RectSize = FUintVector2(static_cast<uint32>(RectSize.X), static_cast<uint32>(RectSize.Y));
		Stages.ProjParams = ProjParams;
		Stages.ViewDirToWorld = FMatrix44f(View.ViewMatrices.GetViewToWorld().RemoveTranslation());
		for (int32 StageIndex = 0; StageIndex < NumStages; ++StageIndex)
		{
			Stages.KernelTints[StageIndex] = ToVector(StageTints[StageIndex], TintScale);
		}
		Stages.NarrowTexture0 = NarrowTextures[0];
		Stages.NarrowTexture1 = NarrowTextures[1];
		Stages.NarrowTexture2 = NarrowTextures[2];
		Stages.NarrowTexture3 = NarrowTextures[3];
		Stages.NarrowTexture4 = NarrowTextures[4];
		Stages.NarrowTexture5 = NarrowTextures[5];
		Stages.NarrowSampler = BilinearClamp;
		Stages.NarrowLevels = NarrowLevels;
		Stages.BlurTexture0 = Blurs[0];
		Stages.BlurTexture1 = Blurs[1];
		Stages.BlurTexture2 = Blurs[2];
		Stages.BlurTexture3 = Blurs[3];
		Stages.BlurTexture4 = Blurs[4];
		Stages.BlurTexture5 = Blurs[5];
		Stages.BlurSampler = BilinearClamp;

		// A wide stage joins the coarse sum where the sum's read-back blurs it by under MaxCoarseWideVarianceShare of its
		// variance, measured where the view's pixels are largest in angle.
		uint32 CoarseWideMask = 0;
		for (int32 StageIndex = 0; StageIndex < NumStages && bCanSumCoarse; ++StageIndex)
		{
			const float SigmaPixels = StageAngles[StageIndex] * MinPixelsPerRadian;
			if ((WideMask & (1u << StageIndex)) != 0 && CoarseUpsamplePixelsSq < MaxCoarseWideVarianceShare * FMath::Square(SigmaPixels))
			{
				CoarseWideMask |= 1u << StageIndex;
			}
		}
		CoarseNarrowMask &= AppliedNarrowMask;

		FRDGTextureRef Coarse = Black;
		FIntPoint CoarseSize = FIntPoint::ZeroValue;
		if ((CoarseNarrowMask | CoarseWideMask) != 0)
		{
			CoarseSize = FIntPoint(FMath::Max(RectSize.X >> CoarseLevel, 1), FMath::Max(RectSize.Y >> CoarseLevel, 1)) + FIntPoint(2 * CoarseBorder);
			Coarse = GraphBuilder.CreateTexture(
				FRDGTextureDesc::Create2D(CoarseSize, PF_FloatRGBA, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV),
				TEXT("nDisplay.Bloom.Coarse"));

			FCoarseCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FCoarseCS::FParameters>();
			PassParameters->Stages = Stages;
			PassParameters->Stages.NarrowMask = CoarseNarrowMask;
			PassParameters->Stages.WideMask = CoarseWideMask;
			PassParameters->CoarseSize = FUintVector2(static_cast<uint32>(CoarseSize.X), static_cast<uint32>(CoarseSize.Y));
			PassParameters->CoarseOutput = GraphBuilder.CreateUAV(Coarse);
			FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("Coarse %dx%d", CoarseSize.X, CoarseSize.Y), TShaderMapRef<FCoarseCS>(ShaderMap), PassParameters,
				FComputeShaderUtils::GetGroupCount(CoarseSize, GroupSize));
		}

		FApplyCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FApplyCS::FParameters>();
		PassParameters->Stages = Stages;
		PassParameters->Stages.NarrowMask = AppliedNarrowMask & ~CoarseNarrowMask;
		PassParameters->Stages.WideMask = WideMask & ~CoarseWideMask;
		PassParameters->InputTexture = SceneColor.Texture;
		PassParameters->InputRectMin = Rect.Min;
		PassParameters->OutputTexture = GraphBuilder.CreateUAV(Output);
		PassParameters->OutputRectMin = Rect.Min;
		PassParameters->CoarseTexture = Coarse;
		PassParameters->CoarseSize = FUintVector2(static_cast<uint32>(CoarseSize.X), static_cast<uint32>(CoarseSize.Y));
		FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("Apply %dx%d", RectSize.X, RectSize.Y), TShaderMapRef<FApplyCS>(ShaderMap), PassParameters,
			FComputeShaderUtils::GetGroupCount(RectSize, GroupSize));
	}

	return FScreenPassTexture(Output, Rect);
}

FScreenPassTexture FDisplayClusterShadersPostprocess_Bloom::AddConvolutionPass_RenderThread(FRDGBuilder& GraphBuilder, const FSceneView& View, const FScreenPassTexture& SceneColor, const FDisplayClusterShaderParameters_Bloom& InParameters)
{
	using namespace UE::DisplayClusterShaders::Private::Bloom;

	const FFinalPostProcessSettings& Settings = View.FinalPostProcessSettings;
	const FMatrix& Projection = View.ViewMatrices.GetViewToClipNoAA();
	const float LensProjectionM00 = InParameters.LensProjectionM00 > 0.f ? InParameters.LensProjectionM00 : static_cast<float>(Projection.M[0][0]);

	// The renderer puts the engine's default kernel in the view's settings when they name none.
	const UTexture2D* KernelAsset = Settings.BloomConvolutionTexture;
	const FTextureResource* KernelResource = KernelAsset ? KernelAsset->GetResource() : nullptr;
	FRHITexture* KernelRHI = KernelResource ? KernelResource->GetTexture2DRHI() : nullptr;

	// The kernel spans Convolution Size of the ViewPoint frame's width, as the engine's spans that share of its view's, and
	// at most the grids' period: a wider one would wrap onto itself.
	const float KernelAngle = FMath::Min(FMath::Clamp(Settings.BloomConvolutionSize, 0.f, 1.f) * 2.f / LensProjectionM00, UE_TWO_PI);
	if (!KernelRHI || KernelAngle <= UE_SMALL_NUMBER)
	{
		return SceneColor;
	}

	FDisplayClusterShadersBloomConvolutionState& State = InParameters.State->Convolution;
	FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(View.GetShaderPlatform());

	const int32 MapSize = InParameters.MapCube->GetDesc().Extent.X;
	const float MapTexelAngle = UE_HALF_PI / static_cast<float>(FMath::Max(MapSize, 1));
	const float CoarseBlur = CoarseBlurMapTexels * MapTexelAngle;

	const float MinCoreRadius = FMath::Max(MinFarTexelsPerCoreRadius * UE_TWO_PI / static_cast<float>(MaxConvolutionGridSize), MinCoreRadiusPerCoarseBlur * CoarseBlur);
	const float CoreRadius = FMath::Min(FMath::Max(CoreRadiusShare * KernelAngle, MinCoreRadius), 0.5f * KernelAngle);
	const int32 FarGridSize = FMath::Clamp(static_cast<int32>(FMath::RoundUpToPowerOfTwo(static_cast<uint32>(FMath::CeilToInt(MinFarTexelsPerCoreRadius * UE_TWO_PI / CoreRadius)))),
		MinConvolutionGridSize, MaxConvolutionGridSize);
	const float FarTexelAngle = UE_TWO_PI / static_cast<float>(FarGridSize);
	const int32 KernelWidth = KernelRHI->GetDesc().Extent.X;
	const float CoreTexelAngle = FMath::Max(KernelAngle / static_cast<float>(KernelWidth), CoreRadius / MaxCoreTexelsPerCoreRadius);
	const int32 CoreTileBorder = FMath::CeilToInt(CoreRadius / CoreTexelAngle) + CoreTileTapMargin;
	const int32 CoreTileTexels = CoreFFTSize - 2 * CoreTileBorder;

	// The coarse glare is blurred by the tent the map is read through on the grid, a box of a grid texel on the kernel, the
	// cubic B-spline it is read back with and the map's own texels, about a quarter and a twelfth of one squared at a face's
	// center; a Gaussian on the kernel's spectrum makes up the rest of CoarseBlur. The detail takes away all of that blur.
	const float GridSigmaSq = FMath::Square(FarTexelAngle) * (1.f / 6.f + 1.f / 12.f + 1.f / 3.f) + FMath::Square(MapTexelAngle) * (1.f / 4.f + 1.f / 12.f);
	const float AddedSigmaSq = FMath::Max(FMath::Square(CoarseBlur) - GridSigmaSq, 0.f);
	const float DetailSigmaSq = (GridSigmaSq + AddedSigmaSq) / FMath::Square(CoreTexelAngle);
	const float FarAddedSigmaSq = AddedSigmaSq / FMath::Square(FarTexelAngle);

	// The kernel's energy split and both grids' spectra, made again when the kernel, its size or the grids change.
	FRDGBufferRef KernelInfo = nullptr;
	FRDGTextureRef CoreSpectrum = nullptr;
	FRDGTextureRef FarSpectrum = nullptr;
	const bool bSameKernel = State.KernelTexture == KernelRHI && State.KernelAngle == KernelAngle && State.CoreRadius == CoreRadius && State.CoreTexelAngle == CoreTexelAngle
		&& State.FarGridSize == FarGridSize && State.DetailSigmaSq == DetailSigmaSq && State.KernelInfo.IsValid() && State.CoreSpectrum.IsValid() && State.FarSpectrum.IsValid();
	if (bSameKernel)
	{
		KernelInfo = GraphBuilder.RegisterExternalBuffer(State.KernelInfo);
		CoreSpectrum = GraphBuilder.RegisterExternalTexture(State.CoreSpectrum);
		FarSpectrum = GraphBuilder.RegisterExternalTexture(State.FarSpectrum);
	}
	else
	{
		RDG_EVENT_SCOPE(GraphBuilder, "Kernel %dx%d", KernelWidth, KernelRHI->GetDesc().Extent.Y);
		FRDGTextureRef Kernel = RegisterExternalTexture(GraphBuilder, KernelRHI, TEXT("nDisplay.Bloom.ConvolutionKernel"));

		// The split between the light that stays in place and the light that spreads is the engine's at the core's resolution.
		const float CoreKernelTexels = static_cast<float>(KernelWidth) * CoreTexelAngle / KernelAngle;
		KernelInfo = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateStructuredDesc(sizeof(FVector4f), 4), TEXT("nDisplay.Bloom.ConvolutionKernelInfo"));
		{
			FKernelSurveyCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FKernelSurveyCS::FParameters>();
			PassParameters->KernelTexture = Kernel;
			PassParameters->ViewTexelRadiusInKernelTexels = 0.5f * FMath::Max(CoreKernelTexels, 1.f);
			PassParameters->KernelInfoOutput = GraphBuilder.CreateUAV(KernelInfo);
			FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("KernelSurvey"), TShaderMapRef<FKernelSurveyCS>(ShaderMap), PassParameters, FIntVector(1, 1, 1));
		}

		CoreSpectrum = AddDetailSpectrumPasses(GraphBuilder, ShaderMap, AddKernelResizePass(GraphBuilder, ShaderMap, Kernel, KernelInfo, CoreFFTSize, CoreKernelTexels),
			DetailSigmaSq, CoreRadius / CoreTexelAngle);
		FarSpectrum = AddSpectrumPasses(GraphBuilder, ShaderMap, FarGridSize,
			AddKernelResizePass(GraphBuilder, ShaderMap, Kernel, KernelInfo, FarGridSize, static_cast<float>(KernelWidth) * FarTexelAngle / KernelAngle));

		// Converted now rather than extracted, so a later view in the same graph reads these and not the previous ones.
		State.KernelInfo = GraphBuilder.ConvertToExternalBuffer(KernelInfo);
		State.CoreSpectrum = GraphBuilder.ConvertToExternalTexture(CoreSpectrum);
		State.FarSpectrum = GraphBuilder.ConvertToExternalTexture(FarSpectrum);
		State.KernelTexture = KernelRHI;
		State.KernelAngle = KernelAngle;
		State.CoreRadius = CoreRadius;
		State.CoreTexelAngle = CoreTexelAngle;
		State.FarGridSize = FarGridSize;
		State.DetailSigmaSq = DetailSigmaSq;
	}

	// The coarse glare from the map, and the map's boost factors, made by the first view of a frame and read by every view of
	// it with the same boost. The boost weights the map at the pre-exposure of the view that made the glare.
	const FVector3f Boost(Settings.BloomConvolutionPreFilterMin, Settings.BloomConvolutionPreFilterMax, Settings.BloomConvolutionPreFilterMult);
	const float BoostPreExposure = Boost.Y > Boost.X ? (View.State ? View.State->GetPreExposure() : 1.f) : 0.f;
	const bool bSameGlare = bSameKernel && State.Glare.IsValid() && State.BoostFactor.IsValid() && State.FrameCounter == View.Family->FrameCounter && State.Boost == Boost
		&& FMath::IsNearlyEqual(State.BoostPreExposure, BoostPreExposure, 0.01f * FMath::Max(State.BoostPreExposure, BoostPreExposure));
	FRDGTextureRef Glare = nullptr;
	FRDGTextureRef BoostFactor = nullptr;
	if (bSameGlare)
	{
		Glare = GraphBuilder.RegisterExternalTexture(State.Glare);
		BoostFactor = GraphBuilder.RegisterExternalTexture(State.BoostFactor);
	}
	else
	{
		RDG_EVENT_SCOPE(GraphBuilder, "Coarse %dx%d", FarGridSize, FarGridSize);

		// The map boosted texel by texel, in full float since a boosted texel without pre-exposure can pass the half-float range.
		FRDGTextureRef ReceivedMap = RegisterExternalTexture(GraphBuilder, InParameters.MapCube, TEXT("nDisplay.Bloom.ReceivedMap"));
		FRDGTextureRef BoostedMap = GraphBuilder.CreateTexture(FRDGTextureDesc::CreateCube(MapSize, PF_A32B32G32R32F, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV),
			TEXT("nDisplay.Bloom.ConvolutionBoostedMap"));
		{
			FBoostMapCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FBoostMapCS::FParameters>();
			PassParameters->PanoramaMap = ReceivedMap;
			PassParameters->PanoramaMapSampler = TStaticSamplerState<SF_Point, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
			PassParameters->MapSize = static_cast<uint32>(MapSize);
			PassParameters->Boost = Boost;
			PassParameters->BoostPreExposure = BoostPreExposure;
			PassParameters->BoostedMapOutput = GraphBuilder.CreateUAV(FRDGTextureUAVDesc(BoostedMap, 0));
			FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("BoostMap %d", MapSize), TShaderMapRef<FBoostMapCS>(ShaderMap), PassParameters,
				FComputeShaderUtils::GetGroupCount(FIntVector(MapSize, MapSize, 6), FIntVector(GroupSize, GroupSize, 1)));
		}

		const int32 NumSlices = GetNumImagePairs(NumConvolutionChannels);
		FRDGTextureRef Panorama = GraphBuilder.CreateTexture(GetComplexDesc(FarGridSize, NumSlices), TEXT("nDisplay.Bloom.ConvolutionPanorama"));
		BoostFactor = GraphBuilder.CreateTexture(FRDGTextureDesc::Create2D(FIntPoint(FarGridSize), PF_R32_FLOAT, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV),
			TEXT("nDisplay.Bloom.ConvolutionBoostFactor"));
		{
			FPanoramaCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FPanoramaCS::FParameters>();
			PassParameters->PanoramaMap = BoostedMap;
			PassParameters->UnboostedMap = ReceivedMap;
			PassParameters->PanoramaMapSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
			PassParameters->GridSize = static_cast<uint32>(FarGridSize);
			PassParameters->ComplexOutput = GraphBuilder.CreateUAV(Panorama);
			PassParameters->BoostFactorOutput = GraphBuilder.CreateUAV(BoostFactor);
			FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("Panorama"), TShaderMapRef<FPanoramaCS>(ShaderMap), PassParameters,
				FComputeShaderUtils::GetGroupCount(FIntPoint(FarGridSize), GroupSize));
		}

		// Only the grid's first cover of the sphere is read back: rows for latitudes 90 to -90 degrees, and the B-spline
		// read-back's reach past each pole, where the grid runs on over it.
		FRDGTextureRef Rows = GraphBuilder.CreateTexture(GetHalfSpectraDesc(FarGridSize, NumSlices), TEXT("nDisplay.Bloom.ConvolutionRows"));
		AddFFTRowsPass(GraphBuilder, ShaderMap, FarGridSize, Panorama, Rows, false, 0, FarGridSize, true);
		FRDGTextureRef Columns = GraphBuilder.CreateTexture(GetHalfSpectraDesc(FarGridSize, NumSlices), TEXT("nDisplay.Bloom.ConvolutionColumns"));
		AddFFTColumnsPass(GraphBuilder, ShaderMap, FarGridSize, Rows, Columns, FarSpectrum, KernelInfo, 0.f, FarAddedSigmaSq);
		const FIntPoint GlareSize(FarGridSize, FarGridSize / 2 + 2 * CoarseBorder);
		AddFFTRowsPass(GraphBuilder, ShaderMap, FarGridSize, Columns, Panorama, true, FarGridSize / 4 - CoarseBorder, GlareSize.Y, true);

		Glare = GraphBuilder.CreateTexture(
			FRDGTextureDesc::Create2D(GlareSize, PF_FloatRGBA, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV),
			TEXT("nDisplay.Bloom.ConvolutionGlare"));
		{
			FPackGlareCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FPackGlareCS::FParameters>();
			PassParameters->ComplexInput = Panorama;
			PassParameters->GridSize = static_cast<uint32>(FarGridSize);
			PassParameters->GlareOutput = GraphBuilder.CreateUAV(Glare);
			FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("PackGlare"), TShaderMapRef<FPackGlareCS>(ShaderMap), PassParameters,
				FComputeShaderUtils::GetGroupCount(GlareSize, GroupSize));
		}

		State.Glare = GraphBuilder.ConvertToExternalTexture(Glare);
		State.BoostFactor = GraphBuilder.ConvertToExternalTexture(BoostFactor);
		State.FrameCounter = View.Family->FrameCounter;
		State.Boost = Boost;
		State.BoostPreExposure = BoostPreExposure;
	}

	// The view's patch of the grid, bounded by its edges' directions, with longitudes relative to its center's. A pole in
	// the view puts every longitude in its patch.
	const FIntRect Rect = SceneColor.ViewRect;
	const FIntPoint RectSize = Rect.Size();
	const FVector4f ProjParams(Projection.M[0][0], Projection.M[1][1], Projection.M[2][0], Projection.M[2][1]);
	const FMatrix ViewDirToWorld = View.ViewMatrices.GetViewToWorld().RemoveTranslation();
	const FMatrix WorldDirToView = View.ViewMatrices.GetWorldToView().RemoveTranslation();
	const auto GetViewportDirection = [&ProjParams, &ViewDirToWorld](const double U, const double V) -> FVector
	{
		const FVector Tangent((2.0 * U - 1.0 - ProjParams.Z) / ProjParams.X, (1.0 - 2.0 * V - ProjParams.W) / ProjParams.Y, 1.0);
		return ViewDirToWorld.TransformVector(Tangent).GetSafeNormal();
	};

	const double CenterLongitude = GetLongitudeLatitude(GetViewportDirection(0.5, 0.5)).X;
	TArray<FVector2D, TInlineAllocator<4 * (CoreEdgeSamples + 1)>> EdgePoints;
	FVector2D PatchMin(UE_DOUBLE_BIG_NUMBER);
	FVector2D PatchMax(-UE_DOUBLE_BIG_NUMBER);
	for (int32 Sample = 0; Sample <= CoreEdgeSamples; ++Sample)
	{
		const double Along = static_cast<double>(Sample) / static_cast<double>(CoreEdgeSamples);
		for (const FVector2D& UV : { FVector2D(Along, 0.0), FVector2D(Along, 1.0), FVector2D(0.0, Along), FVector2D(1.0, Along) })
		{
			FVector2D LongitudeLatitude = GetLongitudeLatitude(GetViewportDirection(UV.X, UV.Y));
			LongitudeLatitude.X = FMath::UnwindRadians(LongitudeLatitude.X - CenterLongitude);
			PatchMin = FVector2D::Min(PatchMin, LongitudeLatitude);
			PatchMax = FVector2D::Max(PatchMax, LongitudeLatitude);
			EdgePoints.Add(LongitudeLatitude);
		}
	}
	for (const double PoleZ : { 1.0, -1.0 })
	{
		const FVector Pole = WorldDirToView.TransformVector(FVector(0.0, 0.0, PoleZ));
		if (Pole.Z > UE_SMALL_NUMBER && FMath::Abs(Pole.X / Pole.Z * ProjParams.X + ProjParams.Z) <= 1.0 && FMath::Abs(Pole.Y / Pole.Z * ProjParams.Y + ProjParams.W) <= 1.0)
		{
			PatchMin = FVector2D(-UE_DOUBLE_PI, PoleZ < 0.0 ? -UE_DOUBLE_HALF_PI : PatchMin.Y);
			PatchMax = FVector2D(UE_DOUBLE_PI, PoleZ > 0.0 ? UE_DOUBLE_HALF_PI : PatchMax.Y);
		}
	}
	const FIntPoint PatchTexels(FMath::CeilToInt((PatchMax.X - PatchMin.X) / CoreTexelAngle) + 1, FMath::CeilToInt((PatchMax.Y - PatchMin.Y) / CoreTexelAngle) + 1);
	const FIntPoint CoreTiles(FMath::DivideAndRoundUp(PatchTexels.X, CoreTileTexels), FMath::DivideAndRoundUp(PatchTexels.Y, CoreTileTexels));
	const int32 NumPatchTiles = CoreTiles.X * CoreTiles.Y;

	// The detail lands in one texture over the whole patch, which a pole in the view stretches around every longitude.
	const bool bPatchFits = NumPatchTiles <= MaxCorePatchTiles && FMath::Max(CoreTiles.X, CoreTiles.Y) * CoreTileTexels <= static_cast<int32>(GetMax2DTextureDimension());

	// The tiles the view sees inside, or within the read-back's reach of it: those with a point of the view's edges in
	// them, or with a point of their own edges in the view.
	const auto IsInView = [&ProjParams, &WorldDirToView](const FVector& InDirection) -> bool
	{
		const FVector ViewDirection = WorldDirToView.TransformVector(InDirection);
		return ViewDirection.Z > UE_SMALL_NUMBER
			&& FMath::Abs(ViewDirection.X / ViewDirection.Z * ProjParams.X + ProjParams.Z) <= 1.0
			&& FMath::Abs(ViewDirection.Y / ViewDirection.Z * ProjParams.Y + ProjParams.W) <= 1.0;
	};
	TArray<uint32, TInlineAllocator<MaxCoreTiles>> SeenTiles;
	for (int32 TileY = 0; TileY < CoreTiles.Y && bPatchFits; ++TileY)
	{
		for (int32 TileX = 0; TileX < CoreTiles.X; ++TileX)
		{
			const double MinLongitude = PatchMin.X + static_cast<double>(TileX * CoreTileTexels - CoreTileTapMargin) * CoreTexelAngle;
			const double MaxLongitude = PatchMin.X + static_cast<double>((TileX + 1) * CoreTileTexels + CoreTileTapMargin) * CoreTexelAngle;
			const double MaxLatitude = PatchMax.Y - static_cast<double>(TileY * CoreTileTexels - CoreTileTapMargin) * CoreTexelAngle;
			const double MinLatitude = PatchMax.Y - static_cast<double>((TileY + 1) * CoreTileTexels + CoreTileTapMargin) * CoreTexelAngle;
			bool bSeen = EdgePoints.ContainsByPredicate([MinLongitude, MaxLongitude, MinLatitude, MaxLatitude](const FVector2D& InPoint)
			{
				return InPoint.X >= MinLongitude && InPoint.X <= MaxLongitude && InPoint.Y >= MinLatitude && InPoint.Y <= MaxLatitude;
			});
			for (int32 Sample = 0; !bSeen && Sample <= CoreTileEdgeSamples; ++Sample)
			{
				const double Along = static_cast<double>(Sample) / static_cast<double>(CoreTileEdgeSamples);
				const double Longitude = FMath::Lerp(MinLongitude, MaxLongitude, Along);
				const double Latitude = FMath::Lerp(MinLatitude, MaxLatitude, Along);
				for (const FVector2D& Point : { FVector2D(Longitude, MinLatitude), FVector2D(Longitude, MaxLatitude), FVector2D(MinLongitude, Latitude), FVector2D(MaxLongitude, Latitude) })
				{
					if (IsInView(GetLongitudeLatitudeDirection(CenterLongitude + Point.X, Point.Y)))
					{
						bSeen = true;
						break;
					}
				}
			}
			if (bSeen)
			{
				SeenTiles.Add(static_cast<uint32>(TileY * CoreTiles.X + TileX));
			}
		}
	}
	const int32 NumSeenTiles = SeenTiles.Num();

	FCorePatchParameters Patch;
	Patch.CoreCenterLongitude = static_cast<float>(CenterLongitude);
	Patch.CoreOrigin = FVector2f(static_cast<float>(PatchMin.X), static_cast<float>(PatchMax.Y));
	Patch.CoreTexelAngle = CoreTexelAngle;
	Patch.CoreTileTexels = static_cast<uint32>(CoreTileTexels);
	Patch.CoreTileBorder = static_cast<uint32>(CoreTileBorder);
	Patch.CoreTiles = FUintVector2(static_cast<uint32>(CoreTiles.X), static_cast<uint32>(CoreTiles.Y));

	// The detail from the view's own image, in FFT tiles that overlap by R.
	FRDGTextureRef Core = GSystemTextures.GetBlackDummy(GraphBuilder);
	FIntPoint CoreSize(1, 1);
	if (NumSeenTiles > 0 && NumSeenTiles <= MaxCoreTiles)
	{
		RDG_EVENT_SCOPE(GraphBuilder, "Core %d of %dx%d tiles", NumSeenTiles, CoreTiles.X, CoreTiles.Y);
		CoreSize = CoreTiles * CoreTileTexels;
		Core = GraphBuilder.CreateTexture(FRDGTextureDesc::Create2D(CoreSize, PF_FloatRGBA, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV),
			TEXT("nDisplay.Bloom.ConvolutionCore"));
		FRDGTextureUAVRef CoreUAV = GraphBuilder.CreateUAV(Core);
		if (NumSeenTiles < NumPatchTiles)
		{
			AddClearUAVPass(GraphBuilder, CoreUAV, 0.f);
		}

		for (int32 FirstTile = 0; FirstTile < NumSeenTiles; FirstTile += CoreTilesPerBatch)
		{
			FCoreBatchParameters Batch;
			const int32 NumBatchTiles = FMath::Min(CoreTilesPerBatch, NumSeenTiles - FirstTile);
			Batch.CoreBatchTileCount = static_cast<uint32>(NumBatchTiles);
			for (int32 Index = 0; Index < CoreTilesPerBatch; ++Index)
			{
				Batch.CoreBatchTiles[Index / 4][Index % 4] = Index < NumBatchTiles ? SeenTiles[FirstTile + Index] : 0u;
			}
			const int32 NumSlices = GetNumImagePairs(NumBatchTiles * NumConvolutionChannels);

			FRDGTextureRef Tiles = GraphBuilder.CreateTexture(GetComplexDesc(CoreFFTSize, NumSlices), TEXT("nDisplay.Bloom.ConvolutionCoreTiles"));
			{
				FCoreGatherCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FCoreGatherCS::FParameters>();
				PassParameters->Patch = Patch;
				PassParameters->Batch = Batch;
				PassParameters->InputTexture = SceneColor.Texture;
				PassParameters->CoreInputSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
				PassParameters->CoreInputInvExtent = FVector2f(1.f / static_cast<float>(SceneColor.Texture->Desc.Extent.X), 1.f / static_cast<float>(SceneColor.Texture->Desc.Extent.Y));
				PassParameters->InputRectMin = Rect.Min;
				PassParameters->RectSize = FUintVector2(static_cast<uint32>(RectSize.X), static_cast<uint32>(RectSize.Y));
				PassParameters->ProjParams = ProjParams;
				PassParameters->WorldDirToView = FMatrix44f(WorldDirToView);
				PassParameters->GridSize = static_cast<uint32>(CoreFFTSize);
				PassParameters->BoostFactorTexture = BoostFactor;
				PassParameters->BoostFactorSampler = TStaticSamplerState<SF_Bilinear, AM_Wrap, AM_Clamp, AM_Clamp>::GetRHI();
				PassParameters->ComplexOutput = GraphBuilder.CreateUAV(Tiles);
				FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("CoreGather %d tiles", NumBatchTiles), TShaderMapRef<FCoreGatherCS>(ShaderMap), PassParameters,
					FComputeShaderUtils::GetGroupCount(FIntVector(CoreFFTSize, CoreFFTSize, FMath::DivideAndRoundUp(NumBatchTiles, 2)), FIntVector(GroupSize, GroupSize, 1)));
			}

			FRDGTextureRef Rows = GraphBuilder.CreateTexture(GetHalfSpectraDesc(CoreFFTSize, NumSlices), TEXT("nDisplay.Bloom.ConvolutionCoreRows"));
			AddFFTRowsPass(GraphBuilder, ShaderMap, CoreFFTSize, Tiles, Rows, false, 0, CoreFFTSize, true);
			FRDGTextureRef Columns = GraphBuilder.CreateTexture(GetHalfSpectraDesc(CoreFFTSize, NumSlices), TEXT("nDisplay.Bloom.ConvolutionCoreColumns"));
			AddFFTColumnsPass(GraphBuilder, ShaderMap, CoreFFTSize, Rows, Columns, CoreSpectrum, KernelInfo);
			AddFFTRowsPass(GraphBuilder, ShaderMap, CoreFFTSize, Columns, Tiles, true, CoreTileBorder, CoreTileTexels, true);

			FCoreComposeCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FCoreComposeCS::FParameters>();
			PassParameters->Patch = Patch;
			PassParameters->Batch = Batch;
			PassParameters->ComplexInput = Tiles;
			PassParameters->CoreOutput = CoreUAV;
			FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("CoreCompose %d tiles", NumBatchTiles), TShaderMapRef<FCoreComposeCS>(ShaderMap), PassParameters,
				FComputeShaderUtils::GetGroupCount(FIntVector(CoreTileTexels, CoreTileTexels, NumBatchTiles), FIntVector(GroupSize, GroupSize, 1)));
		}
	}

	FRDGTextureRef Output = GraphBuilder.CreateTexture(
		FRDGTextureDesc::Create2D(SceneColor.Texture->Desc.Extent, PF_FloatRGBA, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV | TexCreate_RenderTargetable),
		TEXT("nDisplay.Bloom.Output"));
	{
		FApplyConvolutionCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FApplyConvolutionCS::FParameters>();
		PassParameters->View = View.ViewUniformBuffer;
		PassParameters->Patch = Patch;
		PassParameters->InputTexture = SceneColor.Texture;
		PassParameters->InputRectMin = Rect.Min;
		PassParameters->OutputTexture = GraphBuilder.CreateUAV(Output);
		PassParameters->OutputRectMin = Rect.Min;
		PassParameters->RectSize = FUintVector2(static_cast<uint32>(RectSize.X), static_cast<uint32>(RectSize.Y));
		PassParameters->ProjParams = ProjParams;
		PassParameters->ViewDirToWorld = FMatrix44f(ViewDirToWorld);
		PassParameters->GlareTexture = Glare;
		PassParameters->GlareSampler = TStaticSamplerState<SF_Bilinear, AM_Wrap, AM_Clamp, AM_Clamp>::GetRHI();
		PassParameters->FarGridSize = static_cast<uint32>(FarGridSize);
		PassParameters->CoreTexture = Core;
		PassParameters->CoreSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
		PassParameters->CoreSize = FUintVector2(static_cast<uint32>(CoreSize.X), static_cast<uint32>(CoreSize.Y));
		PassParameters->KernelInfo = GraphBuilder.CreateSRV(KernelInfo);

		// A view nDisplay takes over carries its Convolution Intensity negated (FDisplayClusterBloom::SetupSceneView).
		PassParameters->ScatterIntensity = Settings.BloomConvolutionScatterDispersion * Settings.BloomIntensity * FMath::Abs(Settings.BloomConvolutionIntensity);
		FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("ApplyConvolution %dx%d", RectSize.X, RectSize.Y), TShaderMapRef<FApplyConvolutionCS>(ShaderMap), PassParameters,
			FComputeShaderUtils::GetGroupCount(RectSize, GroupSize));
	}

	return FScreenPassTexture(Output, Rect);
}

void FDisplayClusterShadersPostprocess_Bloom::AddMapHistoryPass(FRDGBuilder& GraphBuilder, FRDGTexture* InCaptureCube, const FMatrix44f& InWorldToCapture, FRDGTexture* InOutHistory, int32 InSlot)
{
	using namespace UE::DisplayClusterShaders::Private::Bloom;

	if (!InCaptureCube || !InOutHistory || InSlot < 0)
	{
		return;
	}

	const int32 MapSize = InOutHistory->Desc.Extent.X;
	FMapHistoryCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FMapHistoryCS::FParameters>();
	PassParameters->CaptureTexture = InCaptureCube;
	PassParameters->CaptureSampler = TStaticSamplerState<SF_Point, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
	PassParameters->CaptureSize = static_cast<uint32>(InCaptureCube->Desc.Extent.X);
	PassParameters->MapSize = static_cast<uint32>(MapSize);
	PassParameters->WorldToCapture = InWorldToCapture;
	PassParameters->HistorySlot = static_cast<uint32>(InSlot);
	PassParameters->HistoryOutput = GraphBuilder.CreateUAV(InOutHistory);
	FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("nDisplay.Bloom.MapHistory %d to %d slot %d", InCaptureCube->Desc.Extent.X, MapSize, InSlot),
		TShaderMapRef<FMapHistoryCS>(GetGlobalShaderMap(GMaxRHIFeatureLevel)), PassParameters,
		FComputeShaderUtils::GetGroupCount(FIntVector(MapSize, MapSize, 6), FIntVector(GroupSize, GroupSize, 1)));
}

void FDisplayClusterShadersPostprocess_Bloom::AddMapPackPass(FRDGBuilder& GraphBuilder, FRDGTexture* InHistory, int32 InNumSlots, float InTransportScale, FRDGTexture* OutPackedImage)
{
	using namespace UE::DisplayClusterShaders::Private::Bloom;

	if (!InHistory || !OutPackedImage || InNumSlots <= 0)
	{
		return;
	}

	const int32 MapSize = InHistory->Desc.Extent.X;
	FMapPackCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FMapPackCS::FParameters>();
	PassParameters->HistoryTexture = InHistory;
	PassParameters->NumHistorySlots = static_cast<uint32>(InNumSlots);
	PassParameters->MapSize = static_cast<uint32>(MapSize);
	PassParameters->PackScale = InTransportScale;
	PassParameters->PackedOutput = GraphBuilder.CreateUAV(OutPackedImage);
	FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("nDisplay.Bloom.MapPack %d, %d frames", MapSize, InNumSlots),
		TShaderMapRef<FMapPackCS>(GetGlobalShaderMap(GMaxRHIFeatureLevel)), PassParameters,
		FComputeShaderUtils::GetGroupCount(FIntVector(MapSize, MapSize, 6), FIntVector(GroupSize, GroupSize, 1)));
}

void FDisplayClusterShadersPostprocess_Bloom::AddMapAveragePass(FRDGBuilder& GraphBuilder, FRDGTexture* InHistory, int32 InNumSlots, FRDGTexture* OutMapCube)
{
	using namespace UE::DisplayClusterShaders::Private::Bloom;

	if (!InHistory || !OutMapCube || InNumSlots <= 0)
	{
		return;
	}

	const int32 MapSize = OutMapCube->Desc.Extent.X;
	FMapAverageCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FMapAverageCS::FParameters>();
	PassParameters->HistoryTexture = InHistory;
	PassParameters->NumHistorySlots = static_cast<uint32>(InNumSlots);
	PassParameters->MapSize = static_cast<uint32>(MapSize);
	PassParameters->MapOutput = GraphBuilder.CreateUAV(FRDGTextureUAVDesc(OutMapCube, 0));
	FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("nDisplay.Bloom.MapAverage %d, %d frames", MapSize, InNumSlots),
		TShaderMapRef<FMapAverageCS>(GetGlobalShaderMap(GMaxRHIFeatureLevel)), PassParameters,
		FComputeShaderUtils::GetGroupCount(FIntVector(MapSize, MapSize, 6), FIntVector(GroupSize, GroupSize, 1)));
}

void FDisplayClusterShadersPostprocess_Bloom::AddMapUnpackPass(FRDGBuilder& GraphBuilder, FRDGTexture* InPackedImage, float InTransportScale, FRDGTexture* OutMapCube)
{
	using namespace UE::DisplayClusterShaders::Private::Bloom;

	if (!InPackedImage || !OutMapCube || InTransportScale <= 0.f)
	{
		return;
	}

	const int32 MapSize = OutMapCube->Desc.Extent.X;
	FMapUnpackCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FMapUnpackCS::FParameters>();
	PassParameters->PackedTexture = InPackedImage;
	PassParameters->MapSize = static_cast<uint32>(MapSize);
	PassParameters->PackScale = 1.f / InTransportScale;
	PassParameters->MapOutput = GraphBuilder.CreateUAV(FRDGTextureUAVDesc(OutMapCube, 0));
	FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("nDisplay.Bloom.MapUnpack %d", MapSize),
		TShaderMapRef<FMapUnpackCS>(GetGlobalShaderMap(GMaxRHIFeatureLevel)), PassParameters,
		FComputeShaderUtils::GetGroupCount(FIntVector(MapSize, MapSize, 6), FIntVector(GroupSize, GroupSize, 1)));
}
