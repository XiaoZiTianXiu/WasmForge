// Copyright Epic Games, Inc. All Rights Reserved.

/*=============================================================================
	SoftwarePathTracing.cpp: Layer 2 Progressive Compute Software Path Tracer.
	- Hybrid primary hit (SceneDepth/GBuffer) or full Compute BVH primary ray
	- 1..4 bounce GGX/Lambert BSDF importance sampling via TraceSoftwareBVHClosestHit()
	- Direct lighting NEE via TraceSoftwareBVHShadowRay() across Directional/Point/Spot/Rect/Sky
	- Optional Lumen Surface Cache albedo/emissive bounce shading (<= 8 storage buffers total)
	- Progressive RGBA32F ping-pong accumulation keyed per FSceneViewState with automatic
	  camera-motion, viewport-resize, and scene invalidation resets.
=============================================================================*/

#include "SoftwareRT/SoftwarePathTracing.h"

#include "DataDrivenShaderPlatformInfo.h"
#include "GlobalShader.h"
#include "HAL/IConsoleManager.h"
#include "LightSceneInfo.h"
#include "LightSceneProxy.h"
#include "Lumen/LumenSceneData.h"
#include "PixelFormat.h"
#include "ReflectionEnvironment.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RenderResource.h"
#include "RHICommandList.h"
#include "ScenePrivate.h"
#include "SceneRendering.h"
#include "SceneTextures.h"
#include "SceneView.h"
#include "SceneViewState.h"
#include "ScreenPass.h"
#include "ShaderParameterStruct.h"
#include "SoftwareRT/SoftwareRTScene.h"
#include "SystemTextures.h"

static TAutoConsoleVariable<int32> CVarWebGPUSoftwarePathTracing(
	TEXT("r.WebGPU.SoftwarePathTracing"),
	0,
	TEXT("Enables the compute Software Path Tracer when ShowFlag.PathTracing is active.\n")
	TEXT("0 - Disabled unless r.WebGPU.SoftwareRT=1 and ShowFlag.PathTracing=1 (default)\n")
	TEXT("1 - Enabled whenever ShowFlag.PathTracing=1 (lazily activates Compute BVH)"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarWebGPUSoftwarePathTracingMaxBounces(
	TEXT("r.WebGPU.SoftwarePathTracing.MaxBounces"),
	3,
	TEXT("Maximum path bounce depth for compute Software Path Tracing (1..4)."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarWebGPUSoftwarePathTracingSPP(
	TEXT("r.WebGPU.SoftwarePathTracing.SamplesPerPixel"),
	1,
	TEXT("Samples per pixel traced per frame during progressive accumulation (1..4)."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarWebGPUSoftwarePathTracingMaxSamples(
	TEXT("r.WebGPU.SoftwarePathTracing.MaxSamples"),
	256,
	TEXT("Maximum progressive accumulation sample count before convergence stops tracing."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarWebGPUSoftwarePathTracingPrimaryRayMode(
	TEXT("r.WebGPU.SoftwarePathTracing.PrimaryRayMode"),
	0,
	TEXT("Primary hit mode for compute Software Path Tracing.\n")
	TEXT("0 - Hybrid GBuffer/SceneDepth primary hit (default; matches Nanite/Landscape immediately)\n")
	TEXT("1 - Full Compute BVH primary ray with sub-pixel jitter"),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarWebGPUSoftwarePathTracingMaxPathIntensity(
	TEXT("r.WebGPU.SoftwarePathTracing.MaxPathIntensity"),
	20.0f,
	TEXT("Firefly radiance clamp threshold for compute Software Path Tracing."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarWebGPUSoftwarePathTracingSkyLightScale(
	TEXT("r.WebGPU.SoftwarePathTracing.SkyLightScale"),
	1.0f,
	TEXT("Intensity multiplier for SkyLight environment radiance in compute Software Path Tracing."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarWebGPUSoftwarePathTracingReset(
	TEXT("r.WebGPU.SoftwarePathTracing.Reset"),
	0,
	TEXT("Increment to manually reset progressive accumulation history."),
	ECVF_RenderThreadSafe);

namespace SoftwarePathTracingInternal
{
	static constexpr uint32 LightTypeDirectional = 0u;
	static constexpr uint32 LightTypePoint = 1u;
	static constexpr uint32 LightTypeSpot = 2u;
	static constexpr uint32 LightTypeRect = 3u;

	struct alignas(16) FSWRTPathTracingLight
	{
		FVector4f TranslatedPositionAndInvRadius;
		FVector4f DirectionAndSpotAngleX;
		FVector4f ColorAndSourceRadius;
		FVector4f TangentAndSpotAngleY;
		FUintVector4 TypeAndFlags;
	};
	static_assert(sizeof(FSWRTPathTracingLight) == 80, "FSWRTPathTracingLight must be 80 bytes");

	struct FViewHistoryState
	{
		TRefCountPtr<IPooledRenderTarget> AccumulationHistoryRT;
		FMatrix LastViewProjectionMatrix = FMatrix::Identity;
		FVector LastCameraOrigin = FVector::ZeroVector;
		FIntPoint LastBufferExtent = FIntPoint::ZeroValue;
		FIntRect LastViewRect = FIntRect(0, 0, 0, 0);
		uint32 AccumulatedSamples = 0u;
		uint32 LastSceneInvalidationCounter = 0u;
		uint32 LastConfigHash = 0u;
		uint32 LastTouchedFrame = 0u;
	};

	class FSoftwarePathTracingHistoryManager : public FRenderResource
	{
	public:
		TMap<uint64, FViewHistoryState> ViewHistories;
		uint32 RenderFrameCounter = 0u;

		virtual void ReleaseRHI() override
		{
			ViewHistories.Reset();
		}

		FViewHistoryState& GetOrAddViewHistory(uint64 Key)
		{
			if (!IsInitialized())
			{
				InitResource(FRHICommandListImmediate::Get());
			}

			++RenderFrameCounter;

			// Prune stale view states (e.g. closed viewports) periodically to prevent unbounded growth
			if ((RenderFrameCounter & 0xFFu) == 0u && ViewHistories.Num() > 8)
			{
				for (auto It = ViewHistories.CreateIterator(); It; ++It)
				{
					if ((RenderFrameCounter - It.Value().LastTouchedFrame) > 300u)
					{
						It.RemoveCurrent();
					}
				}
			}

			FViewHistoryState& State = ViewHistories.FindOrAdd(Key);
			State.LastTouchedFrame = RenderFrameCounter;
			return State;
		}
	};

	static TGlobalResource<FSoftwarePathTracingHistoryManager> GSoftwarePathTracingHistoryManager;

	static bool AreMatricesClose(const FMatrix& A, const FMatrix& B, double Tolerance)
	{
		for (int32 Row = 0; Row < 4; ++Row)
		{
			for (int32 Col = 0; Col < 4; ++Col)
			{
				if (FMath::Abs(A.M[Row][Col] - B.M[Row][Col]) > Tolerance)
				{
					return false;
				}
			}
		}
		return true;
	}

	static void GatherSceneLights(
		const FScene& Scene,
		const FViewInfo& View,
		TArray<FSWRTPathTracingLight>& OutLights)
	{
		OutLights.Reset();
		const FVector PreViewTranslation = View.ViewMatrices.GetPreViewTranslation();

		// Put directional lights first so light index 0 is the primary sun when N > 4
		TArray<FSWRTPathTracingLight> LocalLights;
		LocalLights.Reserve(32);

		for (const FLightSceneInfoCompact& LightCompact : Scene.Lights)
		{
			const FLightSceneInfo* LightInfo = LightCompact.LightSceneInfo;
			if (LightInfo == nullptr || LightInfo->Proxy == nullptr || !LightInfo->ShouldRenderLightViewIndependent())
			{
				continue;
			}

			const FLightSceneProxy* Proxy = LightInfo->Proxy;
			const uint8 EngineLightType = Proxy->GetLightType();

			FLightRenderParameters LightParams;
			Proxy->GetLightShaderParameters(LightParams);

			if (LightParams.Color.IsAlmostBlack())
			{
				continue;
			}

			FSWRTPathTracingLight GpuLight;
			const FVector TranslatedPos = LightParams.WorldPosition + PreViewTranslation;
			GpuLight.TranslatedPositionAndInvRadius = FVector4f(
				static_cast<float>(TranslatedPos.X),
				static_cast<float>(TranslatedPos.Y),
				static_cast<float>(TranslatedPos.Z),
				LightParams.InvRadius);

			GpuLight.DirectionAndSpotAngleX = FVector4f(
				LightParams.Direction.X,
				LightParams.Direction.Y,
				LightParams.Direction.Z,
				LightParams.SpotAngles.X);

			GpuLight.ColorAndSourceRadius = FVector4f(
				LightParams.Color.R,
				LightParams.Color.G,
				LightParams.Color.B,
				LightParams.SourceRadius);

			GpuLight.TangentAndSpotAngleY = FVector4f(
				LightParams.Tangent.X,
				LightParams.Tangent.Y,
				LightParams.Tangent.Z,
				LightParams.SpotAngles.Y);

			const uint32 CastShadows = (Proxy->CastsDynamicShadow() || Proxy->CastsStaticShadow()) ? 1u : 0u;
			const uint32 InvSquared = Proxy->IsInverseSquared() ? 1u : 0u;

			if (EngineLightType == LightType_Directional)
			{
				GpuLight.TypeAndFlags = FUintVector4(LightTypeDirectional, CastShadows, 0u, 0u);
				OutLights.Add(GpuLight);
			}
			else if (EngineLightType == LightType_Point)
			{
				GpuLight.TangentAndSpotAngleY.W = LightParams.FalloffExponent;
				GpuLight.TypeAndFlags = FUintVector4(LightTypePoint, CastShadows, InvSquared, 0u);
				LocalLights.Add(GpuLight);
			}
			else if (EngineLightType == LightType_Spot)
			{
				GpuLight.TypeAndFlags = FUintVector4(LightTypeSpot, CastShadows, InvSquared, 0u);
				LocalLights.Add(GpuLight);
			}
			else if (EngineLightType == LightType_Rect)
			{
				// For Rect lights, SourceRadius holds half-width and SourceLength holds half-height
				GpuLight.DirectionAndSpotAngleX.W = LightParams.SourceRadius;
				GpuLight.ColorAndSourceRadius.W = LightParams.SourceLength;
				GpuLight.TangentAndSpotAngleY.W = LightParams.FalloffExponent;
				GpuLight.TypeAndFlags = FUintVector4(LightTypeRect, CastShadows, InvSquared, 0u);
				LocalLights.Add(GpuLight);
			}

			if ((OutLights.Num() + LocalLights.Num()) >= 256)
			{
				break;
			}
		}

		OutLights.Append(LocalLights);
	}
}

class FSoftwarePathTracingCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FSoftwarePathTracingCS)
	SHADER_USE_PARAMETER_STRUCT(FSoftwarePathTracingCS, FGlobalShader)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER_RDG_UNIFORM_BUFFER(FSceneTextureUniformParameters, SceneTexturesStruct)
		SHADER_PARAMETER_RDG_UNIFORM_BUFFER(FReflectionUniformParameters, ReflectionStruct)
		SHADER_PARAMETER_RDG_UNIFORM_BUFFER(FLumenCardScene, LumenCardScene)
		SHADER_PARAMETER_STRUCT_INCLUDE(SoftwareRT::FSceneParameters, SoftwareRTParameters)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FSWRTPathTracingLight>, PathTracingLights)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, PrevAccumulationTexture)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, RWAccumulationTexture)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, RWSceneColor)
		SHADER_PARAMETER(FUintVector2, ViewRectMin)
		SHADER_PARAMETER(FUintVector2, ViewRectSize)
		SHADER_PARAMETER(uint32, NumPathTracingLights)
		SHADER_PARAMETER(uint32, SampleIndex)
		SHADER_PARAMETER(uint32, SamplesPerPixel)
		SHADER_PARAMETER(uint32, MaxBounces)
		SHADER_PARAMETER(uint32, PrimaryRayMode)
		SHADER_PARAMETER(uint32, bResetHistory)
		SHADER_PARAMETER(uint32, bOutputOnlyConverged)
		SHADER_PARAMETER(float, MaxPathIntensity)
		SHADER_PARAMETER(float, SkyLightIntensityScale)
	END_SHADER_PARAMETER_STRUCT()

	class FUseLumenSurfaceCache : SHADER_PERMUTATION_BOOL("USE_LUMEN_SURFACE_CACHE");
	using FPermutationDomain = TShaderPermutationDomain<FUseLumenSurfaceCache>;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return SoftwarePathTracing::ShouldCompileShaders(Parameters.Platform);
	}
};

IMPLEMENT_GLOBAL_SHADER(FSoftwarePathTracingCS, "/Engine/Private/SoftwareRT/SoftwarePathTracing.usf", "SoftwarePathTracingCS", SF_Compute);

namespace SoftwarePathTracing
{
	bool ShouldCompileShaders(EShaderPlatform Platform)
	{
		return SoftwareRT::ShouldCompileShaders(Platform);
	}

	bool IsEnabled(const FViewInfo& View)
	{
		if (View.Family == nullptr || !View.Family->EngineShowFlags.PathTracing)
		{
			return false;
		}
		if (!ShouldCompileShaders(View.GetShaderPlatform()))
		{
			return false;
		}
		return (CVarWebGPUSoftwarePathTracing.GetValueOnRenderThread() != 0) || SoftwareRT::IsEnabled();
	}

	void Render(
		FRDGBuilder& GraphBuilder,
		const FScene& Scene,
		const FViewInfo& View,
		const FSceneTextures& SceneTextures,
		const FLumenSceneFrameTemporaries& LumenFrameTemporaries)
	{
		if (!IsEnabled(View))
		{
			return;
		}

		using namespace SoftwarePathTracingInternal;

		RDG_EVENT_SCOPE(GraphBuilder, "SoftwarePathTracing");

		// 1. Lazily build/fetch Layer 0 Compute BVH scene (force-enabled when SoftwarePathTracing is active)
		SoftwareRT::FSceneParameters SoftwareRTParams;
		SoftwareRT::GetOrBuildSceneParameters(GraphBuilder, Scene, View, SoftwareRTParams, /*bForceEnable*/ true);

		// 2. Gather scene lights (Directional, Point, Spot, Rect) independently of ForwardLightStruct
		TArray<FSWRTPathTracingLight> SceneLights;
		GatherSceneLights(Scene, View, SceneLights);

		FRDGBufferRef LightsBuffer = nullptr;
		if (SceneLights.Num() > 0)
		{
			LightsBuffer = CreateStructuredBuffer(
				GraphBuilder,
				TEXT("SoftwarePathTracing.Lights"),
				sizeof(FSWRTPathTracingLight),
				static_cast<uint32>(SceneLights.Num()),
				SceneLights.GetData(),
				static_cast<uint64>(SceneLights.Num()) * sizeof(FSWRTPathTracingLight),
				ERDGInitialDataFlags::None);
		}
		else
		{
			LightsBuffer = GSystemTextures.GetDefaultStructuredBuffer(GraphBuilder, sizeof(FSWRTPathTracingLight));
		}

		// 3. Resolve per-view progressive RGBA32F accumulation history & camera-motion invalidation
		const uint64 ViewKey = View.ViewState != nullptr
			? reinterpret_cast<uint64>(View.ViewState)
			: (0x100000000ull ^ static_cast<uint64>(View.ViewRect.Min.X) ^ (static_cast<uint64>(View.ViewRect.Min.Y) << 16u));

		FViewHistoryState& History = GSoftwarePathTracingHistoryManager.GetOrAddViewHistory(ViewKey);

		const uint32 MaxBounces = static_cast<uint32>(FMath::Clamp(CVarWebGPUSoftwarePathTracingMaxBounces.GetValueOnRenderThread(), 1, 4));
		const uint32 SamplesPerPixel = static_cast<uint32>(FMath::Clamp(CVarWebGPUSoftwarePathTracingSPP.GetValueOnRenderThread(), 1, 4));
		const uint32 MaxSamples = static_cast<uint32>(FMath::Clamp(CVarWebGPUSoftwarePathTracingMaxSamples.GetValueOnRenderThread(), 1, 4096));
		const uint32 PrimaryRayMode = static_cast<uint32>(FMath::Clamp(CVarWebGPUSoftwarePathTracingPrimaryRayMode.GetValueOnRenderThread(), 0, 1));
		const float MaxPathIntensity = FMath::Max(CVarWebGPUSoftwarePathTracingMaxPathIntensity.GetValueOnRenderThread(), 1.0f);
		const float SkyLightScale = FMath::Max(CVarWebGPUSoftwarePathTracingSkyLightScale.GetValueOnRenderThread(), 0.0f);
		const uint32 ResetCounter = static_cast<uint32>(CVarWebGPUSoftwarePathTracingReset.GetValueOnRenderThread());

		const uint32 SceneInvalidationCounter = Scene.PathTracingInvalidationCounter.Load();
		uint32 ConfigHash = MaxBounces;
		ConfigHash = HashCombine(ConfigHash, PrimaryRayMode);
		ConfigHash = HashCombine(ConfigHash, static_cast<uint32>(SceneLights.Num()));
		ConfigHash = HashCombine(ConfigHash, ResetCounter);
		ConfigHash = HashCombine(ConfigHash, SoftwareRTParams.SWRT_TLASInstanceCount);

		const FIntPoint BufferExtent = SceneTextures.Color.Target->Desc.Extent;
		const FMatrix CurrentVP = View.ViewMatrices.GetViewProjectionMatrix();
		const FVector CurrentOrigin = View.ViewMatrices.GetViewOrigin();

		const bool bCameraMoved =
			!CurrentOrigin.Equals(History.LastCameraOrigin, 1e-3)
			|| !AreMatricesClose(CurrentVP, History.LastViewProjectionMatrix, 1e-5);

		const bool bNeedsReset =
			!History.AccumulationHistoryRT.IsValid()
			|| View.bCameraCut
			|| View.bPrevTransformsReset
			|| bCameraMoved
			|| History.LastBufferExtent != BufferExtent
			|| History.LastViewRect != View.ViewRect
			|| History.LastSceneInvalidationCounter != SceneInvalidationCounter
			|| History.LastConfigHash != ConfigHash;

		if (bNeedsReset)
		{
			History.AccumulatedSamples = 0u;
			History.LastViewProjectionMatrix = CurrentVP;
			History.LastCameraOrigin = CurrentOrigin;
			History.LastBufferExtent = BufferExtent;
			History.LastViewRect = View.ViewRect;
			History.LastSceneInvalidationCounter = SceneInvalidationCounter;
			History.LastConfigHash = ConfigHash;
		}

		const bool bConverged = !bNeedsReset && (History.AccumulatedSamples >= MaxSamples);

		FRDGTextureRef PrevAccumTexture = (!bNeedsReset && History.AccumulationHistoryRT.IsValid())
			? GraphBuilder.RegisterExternalTexture(History.AccumulationHistoryRT, TEXT("SoftwarePathTracing.PrevAccumulation"))
			: GSystemTextures.GetBlackDummy(GraphBuilder);

		FRDGTextureRef NextAccumTexture = GraphBuilder.CreateTexture(
			FRDGTextureDesc::Create2D(
				BufferExtent,
				PF_A32B32G32R32F,
				FClearValueBinding::Black,
				TexCreate_ShaderResource | TexCreate_UAV),
			TEXT("SoftwarePathTracing.Accumulation"));

		// Write directly into SceneTextures.Color.Target if UAV-capable; otherwise stage via RGBA16F and draw-copy.
		const bool bSceneColorSupportsUAV =
			EnumHasAnyFlags(SceneTextures.Color.Target->Desc.Flags, TexCreate_UAV)
			&& UE::PixelFormat::HasCapabilities(SceneTextures.Color.Target->Desc.Format, EPixelFormatCapabilities::UAV);
		FRDGTextureRef OutputColorTexture = SceneTextures.Color.Target;
		if (!bSceneColorSupportsUAV)
		{
			OutputColorTexture = GraphBuilder.CreateTexture(
				FRDGTextureDesc::Create2D(
					BufferExtent,
					PF_FloatRGBA,
					FClearValueBinding::Black,
					TexCreate_ShaderResource | TexCreate_UAV),
				TEXT("SoftwarePathTracing.SceneColorStaging"));
		}

		const bool bHasLumenSurfaceCache = (LumenFrameTemporaries.LumenCardSceneUniformBuffer != nullptr);

		// Bind SceneDepth + GBuffers only (omitting SceneColor) so RWSceneColor has zero SRV/UAV aliasing conflict in RDG.
		TRDGUniformBufferRef<FSceneTextureUniformParameters> SceneTexturesWithoutColorUB = CreateSceneTextureUniformBuffer(
			GraphBuilder,
			&SceneTextures,
			View.GetFeatureLevel(),
			ESceneTextureSetupMode::SceneDepth | ESceneTextureSetupMode::GBuffers);

		FSoftwarePathTracingCS::FParameters* PassParams = GraphBuilder.AllocParameters<FSoftwarePathTracingCS::FParameters>();
		PassParams->View = View.ViewUniformBuffer;
		PassParams->SceneTexturesStruct = SceneTexturesWithoutColorUB;
		PassParams->ReflectionStruct = CreateReflectionUniformBuffer(GraphBuilder, View);
		PassParams->LumenCardScene = LumenFrameTemporaries.LumenCardSceneUniformBuffer;
		PassParams->SoftwareRTParameters = SoftwareRTParams;
		PassParams->PathTracingLights = GraphBuilder.CreateSRV(LightsBuffer);
		PassParams->PrevAccumulationTexture = PrevAccumTexture;
		PassParams->RWAccumulationTexture = GraphBuilder.CreateUAV(NextAccumTexture);
		PassParams->RWSceneColor = GraphBuilder.CreateUAV(OutputColorTexture);
		PassParams->ViewRectMin = FUintVector2(static_cast<uint32>(View.ViewRect.Min.X), static_cast<uint32>(View.ViewRect.Min.Y));
		PassParams->ViewRectSize = FUintVector2(static_cast<uint32>(View.ViewRect.Width()), static_cast<uint32>(View.ViewRect.Height()));
		PassParams->NumPathTracingLights = static_cast<uint32>(SceneLights.Num());
		PassParams->SampleIndex = History.AccumulatedSamples;
		PassParams->SamplesPerPixel = SamplesPerPixel;
		PassParams->MaxBounces = MaxBounces;
		PassParams->PrimaryRayMode = PrimaryRayMode;
		PassParams->bResetHistory = bNeedsReset ? 1u : 0u;
		PassParams->bOutputOnlyConverged = bConverged ? 1u : 0u;
		PassParams->MaxPathIntensity = MaxPathIntensity;
		PassParams->SkyLightIntensityScale = SkyLightScale;

		FSoftwarePathTracingCS::FPermutationDomain PermutationVector;
		PermutationVector.Set<FSoftwarePathTracingCS::FUseLumenSurfaceCache>(bHasLumenSurfaceCache);
		auto ComputeShader = View.ShaderMap->GetShader<FSoftwarePathTracingCS>(PermutationVector);

		FComputeShaderUtils::AddPass(
			GraphBuilder,
			RDG_EVENT_NAME("SoftwarePathTracing(Sample=%u/%u,Bounces=%u,LumenCards=%d)",
				History.AccumulatedSamples, MaxSamples, MaxBounces, bHasLumenSurfaceCache ? 1 : 0),
			ComputeShader,
			PassParams,
			FComputeShaderUtils::GetGroupCount(View.ViewRect.Size(), 8));

		if (!bSceneColorSupportsUAV)
		{
			AddDrawTexturePass(GraphBuilder, View, OutputColorTexture, SceneTextures.Color.Target, View.ViewRect);
		}

		GraphBuilder.QueueTextureExtraction(NextAccumTexture, &History.AccumulationHistoryRT);

		if (!bConverged)
		{
			History.AccumulatedSamples = FMath::Min(History.AccumulatedSamples + SamplesPerPixel, MaxSamples);
		}
	}
}
