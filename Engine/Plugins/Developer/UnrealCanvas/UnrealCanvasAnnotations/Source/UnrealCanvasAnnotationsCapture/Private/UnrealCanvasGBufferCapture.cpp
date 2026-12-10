// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasGBufferCapture.h"
#include "UnrealCanvasSpatialAnnotationsCaptureModule.h"
#include "UnrealCanvasProxyTypes.h"

#include "RenderGraphUtils.h"
#include "RHIGPUReadback.h"
#include "PixelFormat.h"
#include "Modules/ModuleManager.h"
#include "GlobalShader.h"
#include "ShaderParameterStruct.h"
#include "PipelineStateCache.h"
#include "RHIStaticStates.h"
#include "CommonRenderResources.h"
#include "StaticMeshResources.h"
#include "UnrealClient.h"
#include "RHIResourceUtils.h"

#include "PostProcess/PostProcessInputs.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "ScreenPass.h"
#include "PixelShaderUtils.h"
#include "SceneRendering.h"
#include "Substrate/Substrate.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

DECLARE_GPU_STAT_NAMED(UnrealCanvasDepthResolve,   TEXT("UnrealCanvas::DepthResolve"));
DECLARE_GPU_STAT_NAMED(UnrealCanvasDepthNormalize, TEXT("UnrealCanvas::DepthNormalize"));
DECLARE_GPU_STAT_NAMED(UnrealCanvasNormalCopy,     TEXT("UnrealCanvas::NormalCopy"));
DECLARE_GPU_STAT_NAMED(UnrealCanvasNormalFromGBufA, TEXT("UnrealCanvas::NormalFromGBufA"));
DECLARE_GPU_STAT_NAMED(UnrealCanvasStencil,             TEXT("UnrealCanvas::Stencil"));
DECLARE_GPU_STAT_NAMED(UnrealCanvasAnnotationRaster,    TEXT("UnrealCanvas::AnnotationRaster"));

static std::atomic<bool> GUnrealCanvasOfflineCaptureEnabled{false};

static TUniquePtr<FRHIGPUTextureReadback> GOfflineAnnReadback;
static std::atomic<FIntPoint> GOfflineAnnDims{FIntPoint(0, 0)};

// The annotated composite cannot double as the matte: scene colour vs group colours on black.
static TUniquePtr<FRHIGPUTextureReadback> GOfflineMatteReadback;
static std::atomic<FIntPoint> GOfflineMatteDims{FIntPoint(0, 0)};

static FVertexDeclarationRHIRef GAnnotationPositionDecl;

static bool EnqueueOfflineReadbackShared(
	FRDGBuilder& GraphBuilder,
	FRDGTexture* SrcTex,
	FIntPoint Size,
	TUniquePtr<FRHIGPUTextureReadback>& Readback,
	std::atomic<FIntPoint>& Dims,
	uint64& LastEnqueueFrame,
	const TCHAR* DebugName)
{
	if (!SrcTex || Size.X < 1 || Size.Y < 1)
	{
		return false;
	}
	// One per surface per frame: the queued copy holds a raw pointer a second view would free.
	if (LastEnqueueFrame == GFrameCounterRenderThread)
	{
		return false;
	}
	const bool bDimsMatch = Readback && Dims.load(std::memory_order_relaxed) == Size;
	if (bDimsMatch && !Readback->IsReady())
	{
		return false;
	}
	if (!bDimsMatch)
	{
		Readback = MakeUnique<FRHIGPUTextureReadback>(FName(DebugName));
	}
	Dims.store(Size, std::memory_order_relaxed);
	LastEnqueueFrame = GFrameCounterRenderThread;
	AddEnqueueCopyPass(GraphBuilder, Readback.Get(), SrcTex);
	return true;
}

static bool TryConsumeOfflineReadbackShared(
	TArray<FColor>& OutColor,
	FIntPoint& OutSize,
	TUniquePtr<FRHIGPUTextureReadback>& Readback,
	std::atomic<FIntPoint>& Dims)
{
	const FIntPoint OfflineDims = Dims.load(std::memory_order_relaxed);
	const int32 Width = OfflineDims.X;
	const int32 Height = OfflineDims.Y;
	if (!Readback || Width < 1 || Height < 1 || !Readback->IsReady())
	{
		return false;
	}
	int32 RowPitchInPixels = 0, BufferHeight = 0;
	void* Data = Readback->Lock(RowPitchInPixels, &BufferHeight);
	if (!Data || RowPitchInPixels < Width || BufferHeight < Height)
	{
		if (Data)
		{
			Readback->Unlock();
		}
		return false;
	}
	const int64 Count64 = static_cast<int64>(Width) * static_cast<int64>(Height);
	if (Count64 <= 0 || Count64 > MAX_int32)
	{
		Readback->Unlock();
		return false;
	}
	OutColor.SetNumUninitialized(static_cast<int32>(Count64));
	const uint8* Src = reinterpret_cast<const uint8*>(Data);
	for (int32 y = 0; y < Height; ++y)
	{
		const uint8* Row = Src + static_cast<int64>(y) * RowPitchInPixels * 4;
		for (int32 x = 0; x < Width; ++x)
		{
			const uint8* SrcPixel = Row + static_cast<int64>(x) * 4;
			OutColor[static_cast<int64>(y) * Width + x] = FColor(SrcPixel[0], SrcPixel[1], SrcPixel[2], SrcPixel[3]);
		}
	}
	Readback->Unlock();
	OutSize = FIntPoint(Width, Height);
	// Zeroed so the next consume cannot re-read a surface this render already claimed.
	Dims.store(FIntPoint(0, 0), std::memory_order_relaxed);
	return true;
}

void FUnrealCanvasGBufferCapture::SetOfflineCaptureEnabled(bool bEnable)
{
	GUnrealCanvasOfflineCaptureEnabled.store(bEnable, std::memory_order_relaxed);
	if (bEnable)
	{
		GOfflineAnnDims.store(FIntPoint(0, 0), std::memory_order_relaxed);
		GOfflineMatteDims.store(FIntPoint(0, 0), std::memory_order_relaxed);
	}
}
bool FUnrealCanvasGBufferCapture::IsOfflineCaptureEnabled()
{
	return GUnrealCanvasOfflineCaptureEnabled.load(std::memory_order_relaxed);
}

FIntPoint FUnrealCanvasGBufferCapture::ComputeCaptureSize(FIntPoint DisplaySize) const
{
	const int32 TargetWidth = TargetCaptureW.load(std::memory_order_relaxed);
	const int32 TargetHeight = TargetCaptureH.load(std::memory_order_relaxed);
	if (TargetWidth > 0 && TargetHeight > 0 && (DisplaySize.X > TargetWidth || DisplaySize.Y > TargetHeight))
	{
		const float Scale = FMath::Min(
			static_cast<float>(TargetWidth) / static_cast<float>(DisplaySize.X),
			static_cast<float>(TargetHeight) / static_cast<float>(DisplaySize.Y));
		return FIntPoint(
			FMath::Max(2, FMath::RoundToInt32(DisplaySize.X * Scale) & ~1),
			FMath::Max(2, FMath::RoundToInt32(DisplaySize.Y * Scale) & ~1));
	}
	return DisplaySize;
}

static bool IsEligibleView(const FSceneView& InView)
{
	return InView.IsPerspectiveProjection() && !InView.bIsSceneCapture && !InView.bIsReflectionCapture
		&& InView.Family && !InView.Family->EngineShowFlags.HitProxies;
}

static FUnrealCanvasViewCamera MakeViewCamera(const FSceneView& InView)
{
	FUnrealCanvasViewCamera Camera;
	Camera.Location = InView.ViewLocation;
	Camera.Rotation = InView.ViewRotation;
	Camera.ViewSize = InView.UnscaledViewRect.Size();
	if (InView.IsPerspectiveProjection())
	{
		// Equals 2 * ComputeHalfFieldOfViewPerAxis().X for a centered frustum, without its matrix inverse. TAA jitter
		// moves M[2][0], not M[0][0].
		const double InvTanHalfFovX = InView.ViewMatrices.GetViewToClip().M[0][0];
		Camera.HorizontalFovDegrees = InvTanHalfFovX > 0.0 ? FMath::RadiansToDegrees(2.0 * FMath::Atan(1.0 / InvTanHalfFovX)) : 0.0;
	}
	else
	{
		Camera.bOrthographic = true;
		Camera.OrthoWidth = InView.ViewMatrices.GetOrthoDimensions().X;
	}
	return Camera;
}

bool FUnrealCanvasGBufferCapture::ShouldProcessView(const FSceneView& InView)
{
	if (!bInitialized.load(std::memory_order_acquire) || !IsEligibleView(InView))
	{
		return false;
	}
	if (InView.bIsOfflineRender && IsOfflineCaptureEnabled())
	{
		return true;
	}
	// Same rule as IsActiveThisFrame_Internal: no target means process nothing.
	const FViewport* Target = TargetViewport.load(std::memory_order_relaxed);
	return Target != nullptr
	    && InView.Family->RenderTarget == static_cast<const FRenderTarget*>(Target);
}

bool FUnrealCanvasGBufferCapture::IsOverlayOnlyView(const FSceneView& InView) const
{
	if (!bInitialized.load(std::memory_order_acquire)
		|| !bShowAnnotationsInViewport.load(std::memory_order_relaxed)
		|| InView.bIsOfflineRender || !IsEligibleView(InView))
	{
		return false;
	}
	const FViewport* Target = TargetViewport.load(std::memory_order_relaxed);
	return InView.Family->RenderTarget != static_cast<const FRenderTarget*>(Target)
		&& IsOverlayViewport(InView.Family->RenderTarget);
}

bool FUnrealCanvasGBufferCapture::IsOverlayViewport(const FRenderTarget* RenderTarget) const
{
	FScopeLock Lock(&OverlayViewportsMutex);
	return RenderTarget && OverlayViewports.ContainsByPredicate([RenderTarget](const FViewport* Viewport)
	{
		return static_cast<const FRenderTarget*>(Viewport) == RenderTarget;
	});
}

class FUnrealCanvasDepthResolveCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FUnrealCanvasDepthResolveCS);
	SHADER_USE_PARAMETER_STRUCT(FUnrealCanvasDepthResolveCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<float>, InputDepth)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float>, OutputDepth)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, MinDepth)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, MaxDepth)
		SHADER_PARAMETER(uint32, InputWidth)
		SHADER_PARAMETER(uint32, InputHeight)
		SHADER_PARAMETER(uint32, InputOffsetX)
		SHADER_PARAMETER(uint32, InputOffsetY)
		SHADER_PARAMETER(uint32, OutputWidth)
		SHADER_PARAMETER(uint32, OutputHeight)
		SHADER_PARAMETER(float,  NearClipCm)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};
IMPLEMENT_GLOBAL_SHADER(FUnrealCanvasDepthResolveCS, "/UnrealCanvasAnnotationsCapture/UnrealCanvasDepthResolve.usf", "CopyDepthCS", SF_Compute);

class FUnrealCanvasDepthNormalizeCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FUnrealCanvasDepthNormalizeCS);
	SHADER_USE_PARAMETER_STRUCT(FUnrealCanvasDepthNormalizeCS, FGlobalShader);

	class FDepthEncoding : SHADER_PERMUTATION_INT("DEPTH_ENCODING", 3);
	using FPermutationDomain = TShaderPermutationDomain<FDepthEncoding>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<float>, InputDepth)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutputDepth)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, MinDepth)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<uint>, MaxDepth)
		SHADER_PARAMETER(uint32, OutputWidth)
		SHADER_PARAMETER(uint32, OutputHeight)
		SHADER_PARAMETER(float,  NearCm)
		SHADER_PARAMETER(float,  FarCm)
		SHADER_PARAMETER(float,  NearClipCm)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};
IMPLEMENT_GLOBAL_SHADER(FUnrealCanvasDepthNormalizeCS, "/UnrealCanvasAnnotationsCapture/UnrealCanvasDepthNormalize.usf", "DepthNormalizeCS", SF_Compute);

class FUnrealCanvasNormalCopyCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FUnrealCanvasNormalCopyCS);
	SHADER_USE_PARAMETER_STRUCT(FUnrealCanvasNormalCopyCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<uint>, InputTopLayer)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutputNormal)
		SHADER_PARAMETER(uint32, InputWidth)
		SHADER_PARAMETER(uint32, InputHeight)
		SHADER_PARAMETER(uint32, InputOffsetX)
		SHADER_PARAMETER(uint32, InputOffsetY)
		SHADER_PARAMETER(uint32, OutputWidth)
		SHADER_PARAMETER(uint32, OutputHeight)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};
IMPLEMENT_GLOBAL_SHADER(FUnrealCanvasNormalCopyCS, "/UnrealCanvasAnnotationsCapture/UnrealCanvasNormalCopy.usf", "CopyNormalCS", SF_Compute);

class FUnrealCanvasNormalFromGBufACS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FUnrealCanvasNormalFromGBufACS);
	SHADER_USE_PARAMETER_STRUCT(FUnrealCanvasNormalFromGBufACS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<float4>, InputGBufA)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutputGBufNormal)
		SHADER_PARAMETER(uint32, InputGBufAWidth)
		SHADER_PARAMETER(uint32, InputGBufAHeight)
		SHADER_PARAMETER(uint32, InputGBufAOffsetX)
		SHADER_PARAMETER(uint32, InputGBufAOffsetY)
		SHADER_PARAMETER(uint32, OutputGBufNormalWidth)
		SHADER_PARAMETER(uint32, OutputGBufNormalHeight)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};
IMPLEMENT_GLOBAL_SHADER(FUnrealCanvasNormalFromGBufACS, "/UnrealCanvasAnnotationsCapture/UnrealCanvasNormalCopy.usf", "CopyNormalFromGBufACS", SF_Compute);

class FUnrealCanvasStencilCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FUnrealCanvasStencilCS);
	SHADER_USE_PARAMETER_STRUCT(FUnrealCanvasStencilCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<uint2>,    InputStencil)
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<float>,    CustomDepth)
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<float>,    SceneDepth)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutputMatte)
		SHADER_PARAMETER(uint32, OutputWidth)
		SHADER_PARAMETER(uint32, OutputHeight)
		SHADER_PARAMETER(uint32, InputStencilWidth)
		SHADER_PARAMETER(uint32, InputStencilHeight)
		SHADER_PARAMETER(uint32, InputStencilOffsetX)
		SHADER_PARAMETER(uint32, InputStencilOffsetY)
		SHADER_PARAMETER_ARRAY(FVector4f, StencilColorMap, [32])
		SHADER_PARAMETER(uint32, StencilGroupCount)
		SHADER_PARAMETER(uint32, VisibilityMask)
		SHADER_PARAMETER(uint32, AlwaysOnTopMask)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};
IMPLEMENT_GLOBAL_SHADER(FUnrealCanvasStencilCS, "/UnrealCanvasAnnotationsCapture/UnrealCanvasStencilMasks.usf", "StencilCS", SF_Compute);

class FUnrealCanvasStencilPresenceCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FUnrealCanvasStencilPresenceCS);
	SHADER_USE_PARAMETER_STRUCT(FUnrealCanvasStencilPresenceCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<uint2>, InputStencil)
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<float>, CustomDepth)
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<float>, SceneDepth)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>,    Present)
		SHADER_PARAMETER(uint32, Width)
		SHADER_PARAMETER(uint32, Height)
		SHADER_PARAMETER(uint32, OffsetX)
		SHADER_PARAMETER(uint32, OffsetY)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};
IMPLEMENT_GLOBAL_SHADER(FUnrealCanvasStencilPresenceCS, "/UnrealCanvasAnnotationsCapture/UnrealCanvasStencilPresence.usf", "PresenceCS", SF_Compute);

BEGIN_SHADER_PARAMETER_STRUCT(FUnrealCanvasAnnotationMeshParams, )
	SHADER_PARAMETER(FMatrix44f, LocalToWorld)
	SHADER_PARAMETER(FVector4f, ColorAlpha)
	SHADER_PARAMETER(FVector4f, MatteColor)
	SHADER_PARAMETER(FVector4f, Params)
	SHADER_PARAMETER(FMatrix44f, ViewProj)
	SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<float>, SceneDepth)
	SHADER_PARAMETER(uint32, TargetW)
	SHADER_PARAMETER(uint32, TargetH)
	SHADER_PARAMETER(uint32, SceneRectMinX)
	SHADER_PARAMETER(uint32, SceneRectMinY)
	SHADER_PARAMETER(uint32, SceneRectW)
	SHADER_PARAMETER(uint32, SceneRectH)
	SHADER_PARAMETER(float, OutlineThickness)
	SHADER_PARAMETER(FVector4f, OutlineColor)
	SHADER_PARAMETER(uint32, OutlineMode)
	SHADER_PARAMETER(uint32, MatteMode)
	RENDER_TARGET_BINDING_SLOTS()
END_SHADER_PARAMETER_STRUCT()

static TAutoConsoleVariable<int32> CVarUnrealCanvasAnnotationSuperSample(
	TEXT("r.UnrealCanvas.Annotation.SuperSample"),
	1,
	TEXT("Unreal Canvas annotations (offline/MRG): supersample factor for the Annotations composite (1=off, 2-4)."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<float> CVarUnrealCanvasAnnotationOutline(
	TEXT("r.UnrealCanvas.Annotation.Outline"),
	0.0f,
	TEXT("Unreal Canvas annotations: outline (inverted-hull) thickness as a fraction of mesh size (0=off)."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarUnrealCanvasAnnotationOutlineColor(
	TEXT("r.UnrealCanvas.Annotation.OutlineColor"),
	0,
	TEXT("Unreal Canvas annotations: outline color as 0xRRGGBB (default 0 = black)."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarUnrealCanvasAnnotationCull(
	TEXT("r.UnrealCanvas.Annotation.Cull"),
	1,
	TEXT("Unreal Canvas annotations box cull: 0=none, 1=back faces (default), 2=front faces."),
	ECVF_RenderThreadSafe);

static TAutoConsoleVariable<int32> CVarUnrealCanvasAnnotationStencilAA(
	TEXT("r.UnrealCanvas.Annotation.StencilOverlayAA"),
	1,
	TEXT("Unreal Canvas annotations: stencil-overlay edge AA radius (0=hard, 1=3x3, 2=5x5)."),
	ECVF_RenderThreadSafe);

class FUnrealCanvasAnnotationMeshVS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FUnrealCanvasAnnotationMeshVS);
	SHADER_USE_PARAMETER_STRUCT(FUnrealCanvasAnnotationMeshVS, FGlobalShader);
	using FParameters = FUnrealCanvasAnnotationMeshParams;
	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return FDataDrivenShaderPlatformInfo::GetSupportsBarycentricsSemantic(Parameters.Platform) != ERHIFeatureSupport::Unsupported;
	}
};
IMPLEMENT_GLOBAL_SHADER(FUnrealCanvasAnnotationMeshVS, "/UnrealCanvasAnnotationsCapture/UnrealCanvasAnnotationMesh.usf", "MainVS", SF_Vertex);

class FUnrealCanvasAnnotationMeshPS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FUnrealCanvasAnnotationMeshPS);
	SHADER_USE_PARAMETER_STRUCT(FUnrealCanvasAnnotationMeshPS, FGlobalShader);
	using FParameters = FUnrealCanvasAnnotationMeshParams;
	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return FDataDrivenShaderPlatformInfo::GetSupportsBarycentricsSemantic(Parameters.Platform) != ERHIFeatureSupport::Unsupported;
	}
};
IMPLEMENT_GLOBAL_SHADER(FUnrealCanvasAnnotationMeshPS, "/UnrealCanvasAnnotationsCapture/UnrealCanvasAnnotationMesh.usf", "MainPS", SF_Pixel);

class FUnrealCanvasAnnotationDownsamplePS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FUnrealCanvasAnnotationDownsamplePS);
	SHADER_USE_PARAMETER_STRUCT(FUnrealCanvasAnnotationDownsamplePS, FGlobalShader);
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<float4>, SrcAOV)
		SHADER_PARAMETER(uint32, SS)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()
	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};
IMPLEMENT_GLOBAL_SHADER(FUnrealCanvasAnnotationDownsamplePS, "/UnrealCanvasAnnotationsCapture/UnrealCanvasAnnotationDownsample.usf", "DownsampleCompositePS", SF_Pixel);

static void AddUnrealCanvasAnnotationDownsamplePass(
	FRDGBuilder& GraphBuilder, FRDGTextureRef SrcAOV, int32 SuperSample,
	FRDGTextureRef DstTarget, FIntPoint DstSize, bool bCompositeOver)
{
	auto* Parameters = GraphBuilder.AllocParameters<FUnrealCanvasAnnotationDownsamplePS::FParameters>();
	Parameters->SrcAOV = GraphBuilder.CreateSRV(FRDGTextureSRVDesc(SrcAOV));
	Parameters->SS     = static_cast<uint32>(SuperSample);
	Parameters->RenderTargets[0] = FRenderTargetBinding(DstTarget, ERenderTargetLoadAction::ELoad);

	TShaderMapRef<FUnrealCanvasAnnotationDownsamplePS> PixelShader(GetGlobalShaderMap(GMaxRHIShaderPlatform));
	FRHIBlendState* Blend = bCompositeOver
		? TStaticBlendState<CW_RGBA, BO_Add, BF_SourceAlpha, BF_InverseSourceAlpha, BO_Add, BF_One, BF_InverseSourceAlpha>::GetRHI()
		: TStaticBlendState<CW_RGBA>::GetRHI();
	FPixelShaderUtils::AddFullscreenPass(
		GraphBuilder, GetGlobalShaderMap(GMaxRHIShaderPlatform),
		RDG_EVENT_NAME("UnrealCanvas::AnnotationDownsample"), PixelShader, Parameters,
		FIntRect(0, 0, DstSize.X, DstSize.Y), Blend);
}

class FUnrealCanvasAnnotationStencilOverlayPS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FUnrealCanvasAnnotationStencilOverlayPS);
	SHADER_USE_PARAMETER_STRUCT(FUnrealCanvasAnnotationStencilOverlayPS, FGlobalShader);
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<uint2>, InputStencil)
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<float>, CustomDepth)
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<float>, SceneDepth)
		SHADER_PARAMETER(uint32,    OutputWidth)
		SHADER_PARAMETER(uint32,    OutputHeight)
		SHADER_PARAMETER(uint32,    InputStencilWidth)
		SHADER_PARAMETER(uint32,    InputStencilHeight)
		SHADER_PARAMETER(uint32,    InputStencilOffsetX)
		SHADER_PARAMETER(uint32,    InputStencilOffsetY)
		SHADER_PARAMETER_ARRAY(FVector4f, StencilColorMap, [32])
		SHADER_PARAMETER(uint32,    StencilGroupCount)
		SHADER_PARAMETER(uint32,    VisibilityMask)
		SHADER_PARAMETER(FVector2f, StencilJitter)
		SHADER_PARAMETER(uint32,    AlwaysOnTopMask)
		SHADER_PARAMETER(uint32,    StencilAARadius)
		SHADER_PARAMETER_ARRAY(FVector4f, GroupParams, [32])
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()
	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};
IMPLEMENT_GLOBAL_SHADER(FUnrealCanvasAnnotationStencilOverlayPS, "/UnrealCanvasAnnotationsCapture/UnrealCanvasStencilMasks.usf", "OverlayPS", SF_Pixel);

class FUnrealCanvasColorCopyCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FUnrealCanvasColorCopyCS);
	SHADER_USE_PARAMETER_STRUCT(FUnrealCanvasColorCopyCS, FGlobalShader);

	class FSceneColorIsLinearIn : SHADER_PERMUTATION_BOOL("SCENE_COLOR_IS_LINEAR_INPUT");
	using FPermutationDomain = TShaderPermutationDomain<FSceneColorIsLinearIn>;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<float4>,   InputColor)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, OutputColor)
		SHADER_PARAMETER(uint32, InputWidth)
		SHADER_PARAMETER(uint32, InputHeight)
		SHADER_PARAMETER(uint32, InputOffsetX)
		SHADER_PARAMETER(uint32, InputOffsetY)
		SHADER_PARAMETER(uint32, OutputWidth)
		SHADER_PARAMETER(uint32, OutputHeight)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
	}
};
IMPLEMENT_GLOBAL_SHADER(FUnrealCanvasColorCopyCS, "/UnrealCanvasAnnotationsCapture/UnrealCanvasColorCopy.usf", "CopyColorCS", SF_Compute);

static void AddUnrealCanvasColorCopyPass(
	FRDGBuilder& GraphBuilder,
	FRDGTextureRef SourceColor, const FIntRect& SourceRect,
	FRDGTextureRef OutputColor, FIntPoint OutputSize,
	bool bSceneColorIsLinearInput)
{
	FUnrealCanvasColorCopyCS::FPermutationDomain Perm;
	Perm.Set<FUnrealCanvasColorCopyCS::FSceneColorIsLinearIn>(bSceneColorIsLinearInput);
	TShaderMapRef<FUnrealCanvasColorCopyCS> CS(GetGlobalShaderMap(GMaxRHIShaderPlatform), Perm);
	auto* Params = GraphBuilder.AllocParameters<FUnrealCanvasColorCopyCS::FParameters>();
	Params->InputColor   = GraphBuilder.CreateSRV(FRDGTextureSRVDesc(SourceColor));
	Params->OutputColor  = GraphBuilder.CreateUAV(OutputColor);
	Params->InputWidth   = static_cast<uint32>(SourceRect.Width());
	Params->InputHeight  = static_cast<uint32>(SourceRect.Height());
	Params->InputOffsetX = static_cast<uint32>(SourceRect.Min.X);
	Params->InputOffsetY = static_cast<uint32>(SourceRect.Min.Y);
	Params->OutputWidth  = static_cast<uint32>(OutputSize.X);
	Params->OutputHeight = static_cast<uint32>(OutputSize.Y);
	FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("UnrealCanvas::ColorCopy"),
		CS, Params,
		FIntVector(FMath::DivideAndRoundUp(OutputSize.X, 8),
		           FMath::DivideAndRoundUp(OutputSize.Y, 8), 1));
}

FUnrealCanvasGBufferCapture::FUnrealCanvasGBufferCapture(const FAutoRegister& AutoRegister)
	: FSceneViewExtensionBase(AutoRegister)
{
}

FUnrealCanvasGBufferCapture::~FUnrealCanvasGBufferCapture()
{
	if (IsInGameThread())
	{
		FlushRenderingCommands();
	}
}

void FUnrealCanvasGBufferCapture::DiscardPass_RenderThread(
	std::atomic<bool>& bDiscardPending,
	TUniquePtr<FRHIGPUTextureReadback>& Readback,
	std::atomic<FIntPoint>& SrcDims,
	std::atomic<bool>& bRawPending,
	FCriticalSection& RawMutex,
	TArray<uint8>& PendingRaw)
{
	if (!bDiscardPending.exchange(false, std::memory_order_acquire))
	{
		return;
	}
	// Reset, not just zero SrcDims: skipping the drain leaves an outstanding copy (E_INVALIDARG).
	Readback.Reset();
	SrcDims.store(FIntPoint(0, 0), std::memory_order_relaxed);
	// Under the mutex: a ConsumePending past its own re-check would else Swap out these bytes.
	DropPendingRaw(RawMutex, bRawPending, PendingRaw);
}

void FUnrealCanvasGBufferCapture::ApplyPendingPassDiscards_RenderThread()
{
	DiscardPass_RenderThread(bDiscardColorPending,      ColorReadback,      ColorSrcDims,      bColorRawPending,      ColorRawMutex,      PendingColorRaw);
	DiscardPass_RenderThread(bDiscardDepthPending,      DepthReadback,      DepthSrcDims,      bDepthRawPending,      DepthRawMutex,      PendingDepthRaw);
	DiscardPass_RenderThread(bDiscardNormalPending,     NormalReadback,     NormalSrcDims,     bNormalRawPending,     NormalRawMutex,     PendingNormalRaw);
	DiscardPass_RenderThread(bDiscardMattePending,      MatteReadback,      MatteSrcDims,      bMatteRawPending,      MatteRawMutex,      PendingMatteRaw);
	DiscardPass_RenderThread(bDiscardAnnotationPending, AnnotationReadback, AnnotationSrcDims, bAnnotationRawPending, AnnotationRawMutex, PendingAnnotationRaw);
}

bool FUnrealCanvasGBufferCapture::IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const
{
	if (!bCaptureColor.load(std::memory_order_relaxed) &&
	    !bCaptureDepth.load(std::memory_order_relaxed) &&
	    !bCaptureNormal.load(std::memory_order_relaxed) &&
	    !bCaptureStencil.load(std::memory_order_relaxed) &&
	    !bShowAnnotationsInViewport.load(std::memory_order_relaxed))
	{
		return false;
	}

	FViewport* Target = TargetViewport.load(std::memory_order_relaxed);

	if (Context.Viewport == nullptr && Context.Scene != nullptr && IsOfflineCaptureEnabled())
	{
		return true;
	}

	// A null target means no perspective viewport qualified, not "any"; offline opts in above.
	if (Target != nullptr && Context.Viewport == Target)
	{
		return true;
	}
	return bShowAnnotationsInViewport.load(std::memory_order_relaxed) && IsOverlayViewport(Context.Viewport);
}

void FUnrealCanvasGBufferCapture::SetupViewFamily(FSceneViewFamily&)
{
}
void FUnrealCanvasGBufferCapture::BeginRenderViewFamily(FSceneViewFamily&)
{
}
void FUnrealCanvasGBufferCapture::PreRenderViewFamily_RenderThread(FRDGBuilder&, FSceneViewFamily& InViewFamily)
{
	// A family that records no depth must not see another graph's texture.
	SceneDepthForAnnotations_RenderFrame     = nullptr;
	SceneDepthRectForAnnotations_RenderFrame = FIntRect(0, 0, 0, 0);

	bool bAnyProcessable = false;
	bool bAnyOverlayOnly = false;
	for (const FSceneView* V : InViewFamily.Views)
	{
		if (V && ShouldProcessView(*V))
		{
			bAnyProcessable = true;
			break;
		}
		bAnyOverlayOnly |= V && IsOverlayOnlyView(*V);
	}
	if (!bAnyProcessable)
	{
		if (bAnyOverlayOnly)
		{
			// Leave the stage tracking alone: it describes the captured viewport's frames.
			bShowAnnotationsInViewport_RenderFrame = true;
		}
		return;
	}

	CaptureStage_RenderFrame    = static_cast<EUnrealCanvasCaptureStage>(CaptureStage.load(std::memory_order_relaxed));
	bCaptureStencil_RenderFrame = bCaptureStencil.load(std::memory_order_relaxed);
	bCaptureColor_RenderFrame   = bCaptureColor.load(std::memory_order_relaxed);
	bShowAnnotationsInViewport_RenderFrame = bShowAnnotationsInViewport.load(std::memory_order_relaxed);

	ApplyPendingPassDiscards_RenderThread();

	bColorEnqueuedThisFrame_RenderFrame     = false;
	bColorSunkThisFrame_RenderFrame         = false;
	bStencilDispatchedThisFrame_RenderFrame = false;

	bPostTonemapWasAvailable_LastFrame = bTonemapEnabled_RenderFrame;
	bPostFinalWasAvailable_LastFrame   = bFXAAEnabled_RenderFrame || bSMAAEnabled_RenderFrame;
	bTonemapEnabled_RenderFrame = false;
	bFXAAEnabled_RenderFrame    = false;
	bSMAAEnabled_RenderFrame    = false;

	switch (CaptureStage_RenderFrame)
	{
	case EUnrealCanvasCaptureStage::PostFinal:
		if (bPostFinalWasAvailable_LastFrame)
		{
			EffectiveCaptureStage_RenderFrame = EUnrealCanvasCaptureStage::PostFinal;
		}
		else if (bPostTonemapWasAvailable_LastFrame)
		{
			EffectiveCaptureStage_RenderFrame = EUnrealCanvasCaptureStage::PostTonemap;
		}
		else
		{
			EffectiveCaptureStage_RenderFrame = EUnrealCanvasCaptureStage::PrePostProcess;
		}
		break;
	case EUnrealCanvasCaptureStage::PostTonemap:
		EffectiveCaptureStage_RenderFrame = bPostTonemapWasAvailable_LastFrame
			? EUnrealCanvasCaptureStage::PostTonemap
			: EUnrealCanvasCaptureStage::PrePostProcess;
		break;
	case EUnrealCanvasCaptureStage::PrePostProcess:
	default:
		EffectiveCaptureStage_RenderFrame = EUnrealCanvasCaptureStage::PrePostProcess;
		break;
	}

	const bool bDowngraded = static_cast<uint8>(EffectiveCaptureStage_RenderFrame) < static_cast<uint8>(CaptureStage_RenderFrame);

	if (bDowngraded)
	{
		if (StageDowngradeStreak_RenderFrame <= MaxSuppressedDowngradeFrames)
		{
			++StageDowngradeStreak_RenderFrame;
		}
		bSuppressColorThisFrame_RenderFrame = (StageDowngradeStreak_RenderFrame <= MaxSuppressedDowngradeFrames);
	}
	else
	{
		StageDowngradeStreak_RenderFrame   = 0;
		bSuppressColorThisFrame_RenderFrame = false;
	}
}
void FUnrealCanvasGBufferCapture::PreRenderView_RenderThread(FRDGBuilder&, FSceneView&)
{
}

void FUnrealCanvasGBufferCapture::SubscribeToPostProcessingPass(
	EPostProcessingPass Pass,
	const FSceneView& InView,
	FPostProcessingPassDelegateArray& InOutPassCallbacks,
	bool bIsPassEnabled)
{
	const bool bRelevantPass =
		Pass == EPostProcessingPass::Tonemap ||
		Pass == EPostProcessingPass::FXAA ||
		Pass == EPostProcessingPass::SMAA;
	if (!bRelevantPass || !bIsPassEnabled)
	{
		return;
	}
	auto SharedSelf = StaticCastSharedRef<FUnrealCanvasGBufferCapture>(AsShared());
	auto AddAfterPassCallback = [&]()
	{
		InOutPassCallbacks.Add(FAfterPassCallbackDelegate::CreateSP(SharedSelf,
			Pass == EPostProcessingPass::Tonemap
				? &FUnrealCanvasGBufferCapture::AfterTonemapPass_RenderThread
				: &FUnrealCanvasGBufferCapture::AfterFinalPass_RenderThread));
	};
	if (!ShouldProcessView(InView))
	{
		// Overlay once, after the last of these passes: skip Tonemap when FXAA/SMAA follows.
		const EAntiAliasingMethod AAMethod = static_cast<const FViewInfo&>(InView).AntiAliasingMethod;
		const bool bFinalPassFollows = (AAMethod == AAM_FXAA || AAMethod == AAM_SMAA)
			&& !InView.Family->EngineShowFlags.VisualizeDOF;
		if (IsOverlayOnlyView(InView) && (Pass != EPostProcessingPass::Tonemap || !bFinalPassFollows))
		{
			AddAfterPassCallback();
		}
		return;
	}
	if (InView.bIsOfflineRender && IsOfflineCaptureEnabled())
	{
		if (Pass == EPostProcessingPass::Tonemap)
		{
			AddAfterPassCallback();
		}
		return;
	}
	switch (Pass)
	{
	case EPostProcessingPass::Tonemap: bTonemapEnabled_RenderFrame = true; break;
	case EPostProcessingPass::FXAA:    bFXAAEnabled_RenderFrame    = true; break;
	case EPostProcessingPass::SMAA:    bSMAAEnabled_RenderFrame    = true; break;
	default: break;
	}
	if (!bCaptureColor_RenderFrame && !bCaptureStencil_RenderFrame
		&& !bShowAnnotationsInViewport_RenderFrame)
	{
		return;
	}

	const EUnrealCanvasCaptureStage Stage = EffectiveCaptureStage_RenderFrame;
	const bool bWantThisPass =
		(Stage == EUnrealCanvasCaptureStage::PostTonemap && Pass == EPostProcessingPass::Tonemap) ||
		(Stage == EUnrealCanvasCaptureStage::PostFinal   && (Pass == EPostProcessingPass::FXAA || Pass == EPostProcessingPass::SMAA));

	if (!bWantThisPass)
	{
		return;
	}
	AddAfterPassCallback();
}

FScreenPassTexture FUnrealCanvasGBufferCapture::AfterTonemapPass_RenderThread(
	FRDGBuilder& GraphBuilder,
	const FSceneView& InView,
	const FPostProcessMaterialInputs& Inputs)
{
	return CaptureAtPostProcessStage_RenderThread(GraphBuilder, InView, Inputs, EUnrealCanvasCaptureStage::PostTonemap);
}

FScreenPassTexture FUnrealCanvasGBufferCapture::AfterFinalPass_RenderThread(
	FRDGBuilder& GraphBuilder,
	const FSceneView& InView,
	const FPostProcessMaterialInputs& Inputs)
{
	return CaptureAtPostProcessStage_RenderThread(GraphBuilder, InView, Inputs, EUnrealCanvasCaptureStage::PostFinal);
}

FScreenPassTexture FUnrealCanvasGBufferCapture::CaptureAtPostProcessStage_RenderThread(
	FRDGBuilder& GraphBuilder,
	const FSceneView& InView,
	const FPostProcessMaterialInputs& Inputs,
	EUnrealCanvasCaptureStage Stage)
{
	const FScreenPassTextureSlice SceneColorSlice = Inputs.GetInput(EPostProcessMaterialInput::SceneColor);
	const FScreenPassTexture SceneColor = SceneColorSlice.IsValid()
		? FScreenPassTexture::CopyFromSlice(GraphBuilder, SceneColorSlice)
		: FScreenPassTexture();
	FScreenPassTexture Passthrough = SceneColor;

	bool bDirectTarget = false;
	if (Inputs.OverrideOutput.IsValid())
	{
		if (Passthrough.IsValid())
		{
			AddDrawTexturePass(GraphBuilder, InView, Passthrough, Inputs.OverrideOutput);
		}
		Passthrough = FScreenPassTexture(Inputs.OverrideOutput.Texture, Inputs.OverrideOutput.ViewRect);
		bDirectTarget = true;
	}

	if (!ShouldProcessView(InView))
	{
		if (IsOverlayOnlyView(InView))
		{
			CompositeViewportOverlay_RenderThread(GraphBuilder, InView, Inputs, SceneColor, Passthrough, bDirectTarget);
		}
		return Passthrough;
	}

	if (InView.bIsOfflineRender && IsOfflineCaptureEnabled())
	{
		if (Passthrough.IsValid() && Passthrough.Texture && SceneDepthForAnnotations_RenderFrame)
		{
			const FIntPoint Size = Passthrough.ViewRect.Size();
			if (Size.X >= 2 && Size.Y >= 2)
			{
				FRDGTextureRef CompositeTex = GraphBuilder.CreateTexture(
					FRDGTextureDesc::Create2D(Size, PF_R8G8B8A8, FClearValueBinding::Black,
						TexCreate_UAV | TexCreate_ShaderResource | TexCreate_RenderTargetable),
					TEXT("UnrealCanvasOfflineAnnotationComposite"));
				AddUnrealCanvasColorCopyPass(GraphBuilder, Passthrough.Texture, Passthrough.ViewRect, CompositeTex, Size,  true);
				const bool bOfflineOverlay = RenderAnnotationStencilOverlay_RenderThread(GraphBuilder, InView, Inputs.SceneTextures.SceneTextures.GetUniformBuffer(), CompositeTex, Size);
				const bool bOfflineMeshes = RenderAnnotationMeshes_RenderThread(GraphBuilder, InView, CompositeTex,
						SceneDepthForAnnotations_RenderFrame, SceneDepthRectForAnnotations_RenderFrame,
						Size,  true);
				if (bOfflineOverlay || bOfflineMeshes)
				{
					EnqueueOfflineAnnotationReadback(GraphBuilder, CompositeTex, Size);

					// Same builder as the live path; this view's rect, since the stored one is per-frame.
					if (FRDGTexture* MatteTex = BuildMatteTexture_RenderThread(
							GraphBuilder, InView, Inputs.SceneTextures.SceneTextures.GetUniformBuffer(),
							SceneDepthForAnnotations_RenderFrame,
							static_cast<const FViewInfo&>(InView).ViewRect, Size))
					{
						EnqueueOfflineMatteReadback(GraphBuilder, MatteTex, Size);
					}
				}
			}
		}
		return Passthrough;
	}

	auto CompositeViewportOverlay = [&]()
	{
		CompositeViewportOverlay_RenderThread(GraphBuilder, InView, Inputs, SceneColor, Passthrough, bDirectTarget);
	};

	if (EffectiveCaptureStage_RenderFrame != Stage)
	{
		return Passthrough;
	}
	if (!Passthrough.IsValid())
	{
		return Passthrough;
	}

	if (!bCaptureColor_RenderFrame && !bCaptureStencil_RenderFrame)
	{
		CompositeViewportOverlay();
		return Passthrough;
	}

	const FIntPoint DisplaySize = Passthrough.ViewRect.Size();
	if (DisplaySize.X < 64 || DisplaySize.Y < 64)
	{
		return Passthrough;
	}

	FIntPoint CaptureSize = ComputeCaptureSize(DisplaySize);

	FRDGTextureRef CaptureTex = GraphBuilder.CreateTexture(
		FRDGTextureDesc::Create2D(CaptureSize, PF_R8G8B8A8, FClearValueBinding::Black,
			TexCreate_UAV | TexCreate_ShaderResource | TexCreate_RenderTargetable),
		TEXT("UnrealCanvasTonemappedColorCapture"));
	AddUnrealCanvasColorCopyPass(GraphBuilder, Passthrough.Texture, Passthrough.ViewRect,
		CaptureTex, CaptureSize,  false);

	// True once the viewport-shown path renders the overlay, so the tail call below skips it.
	bool bViewportOverlayComposited = false;
	const bool bWantAnn_Post = bCaptureProxies.load(std::memory_order_relaxed) || bHasAnnotationOverlay.load(std::memory_order_relaxed);
	if (bCaptureAnnotations.load(std::memory_order_relaxed)
		&& (bWantAnn_Post || bAnnotationEmittedLastFrame_RenderFrame))
	{
		FRDGTextureRef AnnTex = GraphBuilder.CreateTexture(
			FRDGTextureDesc::Create2D(CaptureSize, PF_R8G8B8A8, FClearValueBinding::Black,
				TexCreate_UAV | TexCreate_ShaderResource | TexCreate_RenderTargetable),
			TEXT("UnrealCanvasAnnotationCapture"));
		// Annotation AOV = annotated color (overlay over the clean color), matching the offline path.
		if (bShowAnnotationsInViewport_RenderFrame)
		{
			// Shown in-editor: reuse that composite instead of rastering the overlay twice.
			CompositeViewportOverlay();
			bViewportOverlayComposited = true;
			AddUnrealCanvasColorCopyPass(GraphBuilder, Passthrough.Texture, Passthrough.ViewRect,
				AnnTex, CaptureSize,  false);
		}
		else
		{
			// Hidden in-editor: render the overlay into AnnTex over a copy of the clean color.
			FRDGTextureRef AnnSceneDepth = SceneDepthForAnnotations_RenderFrame;
			const FIntRect AnnDepthRect  = SceneDepthRectForAnnotations_RenderFrame;
			AddUnrealCanvasColorCopyPass(GraphBuilder, Passthrough.Texture, Passthrough.ViewRect,
				AnnTex, CaptureSize,  false);
			RenderAnnotationStencilOverlay_RenderThread(
				GraphBuilder, InView, Inputs.SceneTextures.SceneTextures.GetUniformBuffer(), AnnTex, CaptureSize);
			RenderAnnotationMeshes_RenderThread(GraphBuilder, InView, AnnTex, AnnSceneDepth, AnnDepthRect, CaptureSize,  true);
		}
		EnqueueAnnotationReadback(GraphBuilder, AnnTex, CaptureSize);
		bAnnotationEmittedLastFrame_RenderFrame = bWantAnn_Post;
	}

	if (bCaptureColor_RenderFrame && !bSuppressColorThisFrame_RenderFrame)
	{
		SendColorToSink_RenderThread(GraphBuilder, CaptureTex);
	}

	if (bCaptureColor_RenderFrame && !bColorEnqueuedThisFrame_RenderFrame
		&& !bSuppressColorThisFrame_RenderFrame)
	{
		if (EnqueueColorReadback(GraphBuilder, InView, CaptureTex, CaptureSize))
		{
			bColorEnqueuedThisFrame_RenderFrame = true;
		}
	}

	if (bCaptureStencil_RenderFrame && !bStencilDispatchedThisFrame_RenderFrame)
	{
		if (EmitStencilOutputs_RenderThread(
				GraphBuilder, InView, CaptureSize,
				Inputs.SceneTextures.SceneTextures.GetUniformBuffer()))
		{
			bStencilDispatchedThisFrame_RenderFrame = true;
		}
	}

	// Skip if the annotation-capture branch above already ran it (viewport-shown reuse path).
	if (!bViewportOverlayComposited)
	{
		CompositeViewportOverlay();
	}

	return Passthrough;
}

void FUnrealCanvasGBufferCapture::CompositeViewportOverlay_RenderThread(
	FRDGBuilder& GraphBuilder,
	const FSceneView& InView,
	const FPostProcessMaterialInputs& Inputs,
	const FScreenPassTexture& SceneColor,
	FScreenPassTexture& Passthrough,
	bool bDirectTarget)
{
	if (!bShowAnnotationsInViewport_RenderFrame || !Passthrough.IsValid() || !SceneDepthForAnnotations_RenderFrame)
	{
		return;
	}
	const FIntPoint OverlaySize = Passthrough.ViewRect.Size();
	if (OverlaySize.X < 2 || OverlaySize.Y < 2)
	{
		return;
	}
	const TRDGUniformBufferRef<FSceneTextureUniformParameters> SceneTextures = Inputs.SceneTextures.SceneTextures.GetUniformBuffer();
	// The overlay passes draw from the target's origin, so a letterboxed override output takes the copy path.
	const bool bCanDirect = bDirectTarget && Passthrough.Texture
		&& EnumHasAnyFlags(Passthrough.Texture->Desc.Flags, TexCreate_RenderTargetable)
		&& Passthrough.ViewRect.Min == FIntPoint::ZeroValue;
	if (bCanDirect)
	{
		RenderAnnotationStencilOverlay_RenderThread(GraphBuilder, InView, SceneTextures, Passthrough.Texture, OverlaySize);
		RenderAnnotationMeshes_RenderThread(GraphBuilder, InView, Passthrough.Texture,
			SceneDepthForAnnotations_RenderFrame, SceneDepthRectForAnnotations_RenderFrame, OverlaySize, true);
		return;
	}

	const FScreenPassTexture& Source = bDirectTarget ? SceneColor : Passthrough;
	if (!Source.IsValid())
	{
		return;
	}
	// Source's format, so an HDR output is not truncated to 8 bits.
	FRDGTextureRef OverlayTex = GraphBuilder.CreateTexture(
		FRDGTextureDesc::Create2D(OverlaySize, Source.Texture->Desc.Format, FClearValueBinding::Black,
			TexCreate_ShaderResource | TexCreate_RenderTargetable),
		TEXT("UnrealCanvasAnnotationViewportOverlay"));
	const FScreenPassTexture Overlay(OverlayTex, FIntRect(FIntPoint::ZeroValue, OverlaySize));
	AddDrawTexturePass(GraphBuilder, InView, Source, FScreenPassRenderTarget(Overlay, ERenderTargetLoadAction::ENoAction));
	const bool bOverlay = RenderAnnotationStencilOverlay_RenderThread(GraphBuilder, InView, SceneTextures, OverlayTex, OverlaySize);
	const bool bDrew = RenderAnnotationMeshes_RenderThread(GraphBuilder, InView, OverlayTex,
		SceneDepthForAnnotations_RenderFrame, SceneDepthRectForAnnotations_RenderFrame, OverlaySize, true);
	if (!bDrew && !bOverlay)
	{
		return;
	}
	if (bDirectTarget)
	{
		AddDrawTexturePass(GraphBuilder, InView, Overlay, Inputs.OverrideOutput);
	}
	else
	{
		Passthrough = Overlay;
	}
}

bool FUnrealCanvasGBufferCapture::ConsumePending(
	std::atomic<bool>& bGate, std::atomic<bool>& bPending,
	FCriticalSection& Mutex, TArray<uint8>& Scratch, TArray<uint8>& PendingRaw,
	int32& PendingWidth, int32& PendingHeight, int32& PendingRowPitch,
	TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight,
	FColorFrameCameras* Cameras)
{
	if (!bGate.load(std::memory_order_relaxed))
	{
		return false;
	}
	if (!bPending.load(std::memory_order_acquire))
	{
		return false;
	}

	TArray<uint8>& RawBytes = Scratch;
	int32 Width = 0, Height = 0, RowPitchInPixels = 0;
	{
		FScopeLock ScopeLock(&Mutex);
		if (!bPending.load(std::memory_order_relaxed))
		{
			return false;
		}
		Swap(RawBytes, PendingRaw);
		Width            = PendingWidth;
		Height           = PendingHeight;
		RowPitchInPixels = PendingRowPitch;
		bPending.store(false, std::memory_order_relaxed);
		if (Cameras)
		{
			Cameras->Consumed = Cameras->Pending;
			Cameras->bHasConsumed = true;
		}
	}

	if (Width <= 0 || Height <= 0 || RowPitchInPixels <= 0 || RawBytes.Num() == 0)
	{
		return false;
	}

	const int64 RowBytes64   = static_cast<int64>(Width) * static_cast<int64>(sizeof(uint32));
	const int64 TotalBytes64 = RowBytes64 * static_cast<int64>(Height);
	if (RowBytes64 <= 0 || TotalBytes64 <= 0 || TotalBytes64 > MAX_int32)
	{
		return false;
	}
	const int32 RowBytes = static_cast<int32>(RowBytes64);
	TArray<uint8>& Pixels = OutRgba;
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::ConsumePending::Destripe);
		Pixels.SetNumUninitialized(static_cast<int32>(TotalBytes64));
		const uint8* Src = RawBytes.GetData();
		if (RowPitchInPixels == Width)
		{
			FMemory::Memcpy(Pixels.GetData(), Src, static_cast<int32>(TotalBytes64));
		}
		else
		{
			for (int32 Y = 0; Y < Height; ++Y)
			{
				FMemory::Memcpy(
					Pixels.GetData() + static_cast<int64>(Y) * RowBytes,
					Src + static_cast<int64>(Y) * RowPitchInPixels * sizeof(uint32),
					RowBytes);
			}
		}
	}

	OutWidth = Width;
	OutHeight = Height;
	return true;
}

// TODO: This copies on render thread from CPU readback to our CPU cache. It has a memcopy operation that we could move out for a certain amount of optimization. 
// It also gets called right before we enqueue a new copy instead of the moment the GPU-CPU readback is done. We could reduce the latency in the future with polling the completion fence.
bool FUnrealCanvasGBufferCapture::DrainReadback(
	TUniquePtr<FRHIGPUTextureReadback>& Readback,
	std::atomic<FIntPoint>& SrcDims,
	std::atomic<bool>& bPending, FCriticalSection& Mutex,
	TArray<uint8>& PendingRaw, int32& PendingWidth, int32& PendingHeight, int32& PendingRowPitch,
	const std::atomic<bool>& bDiscardPending,
	FColorFrameCameras* Cameras)
{
	// A pending discard means this readback predates the session; draining refills what was emptied.
	if (bDiscardPending.load(std::memory_order_acquire))
	{
		return false;
	}
	const FIntPoint DimsSnapshot = SrcDims.load(std::memory_order_relaxed);
	if (DimsSnapshot.X > 0 &&
	    !bPending.load(std::memory_order_relaxed))
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::DrainReadback::Lock);
		int32 RowPitchInPixels = 0, BufferHeight = 0;
		void* Data = Readback->Lock(RowPitchInPixels, &BufferHeight);
		if (Data && RowPitchInPixels > 0 && BufferHeight > 0)
		{
			const int32 Width       = DimsSnapshot.X;
			const int32 Height      = FMath::Min(DimsSnapshot.Y, BufferHeight);
			const int64 ByteCount64 = static_cast<int64>(RowPitchInPixels) * sizeof(uint32) * Height;
			if (ByteCount64 <= 0 || ByteCount64 > MAX_int32)
			{
				Readback->Unlock();
				return false;
			}
			const int32 ByteCount = static_cast<int32>(ByteCount64);
			FScopeLock ScopeLock(&Mutex);
			// Re-test under the lock: RequestFreshCapture raises the flag before taking this mutex.
			if (bDiscardPending.load(std::memory_order_acquire))
			{
				Readback->Unlock();
				return false;
			}
			PendingRaw.SetNumUninitialized(ByteCount);
			FMemory::Memcpy(PendingRaw.GetData(), Data, static_cast<SIZE_T>(ByteCount));
			PendingWidth    = Width;
			PendingHeight   = Height;
			PendingRowPitch = RowPitchInPixels;
			if (Cameras)
			{
				Cameras->Pending = Cameras->Enqueued;
			}
			bPending.store(true, std::memory_order_release);
		}
		Readback->Unlock();
	}
	return true;
}

void FUnrealCanvasGBufferCapture::EnsureReadbackAndEnqueue(
	FRDGBuilder& GraphBuilder,
	TUniquePtr<FRHIGPUTextureReadback>& Readback,
	std::atomic<FIntPoint>& SrcDims,
	FIntPoint Size, const TCHAR* ReadbackName, FRDGTexture* SrcTex)
{
	const FIntPoint CurrentDims = SrcDims.load(std::memory_order_relaxed);
	if (!Readback ||
	    (CurrentDims.X > 0 && CurrentDims != Size))
	{
		Readback = MakeUnique<FRHIGPUTextureReadback>(FName(ReadbackName));
		SrcDims.store(FIntPoint(0, 0), std::memory_order_relaxed);
	}
	SrcDims.store(Size, std::memory_order_relaxed);
	AddEnqueueCopyPass(GraphBuilder, Readback.Get(), SrcTex);
}

bool FUnrealCanvasGBufferCapture::EnqueueColorReadback(FRDGBuilder& GraphBuilder, const FSceneView& InView, FRDGTexture* CaptureTex, FIntPoint CaptureSize)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::EnqueueColorReadback);
	const bool bColorFirstOrDone = (ColorSrcDims.load(std::memory_order_relaxed).X == 0)
	                             || (ColorReadback && ColorReadback->IsReady());
	if (!bColorFirstOrDone)
	{
		return false;
	}

	if (!DrainReadback(ColorReadback, ColorSrcDims, bColorRawPending, ColorRawMutex,
			PendingColorRaw, PendingColorW, PendingColorH, PendingColorRowPitch, bDiscardColorPending, &ColorCameras))
	{
		return false;
	}

	EnsureReadbackAndEnqueue(GraphBuilder, ColorReadback, ColorSrcDims,
		CaptureSize, TEXT("UnrealCanvasColorReadback"), CaptureTex);
	ColorCameras.Enqueued = MakeViewCamera(InView);
	return true;
}

void FUnrealCanvasGBufferCapture::SendColorToSink_RenderThread(FRDGBuilder& GraphBuilder, FRDGTexture* CaptureTex)
{
	if (bColorSunkThisFrame_RenderFrame)
	{
		return;
	}

	TSharedPtr<FColorSink, ESPMode::ThreadSafe> Sink;
	{
		FScopeLock Lock(&ColorSinkMutex);
		Sink = ColorSink;
	}
	if (Sink.IsValid())
	{
		bColorSunkThisFrame_RenderFrame = true;
		(*Sink)(GraphBuilder, CaptureTex);
	}
}

void FUnrealCanvasGBufferCapture::PostRenderViewFamily_RenderThread(
	FRDGBuilder& ,
	FSceneViewFamily& )
{
}

void FUnrealCanvasGBufferCapture::PostRenderBasePassDeferred_RenderThread(
	FRDGBuilder& GraphBuilder,
	FSceneView& InView,
	const FRenderTargetBindingSlots& ,
	TRDGUniformBufferRef<FSceneTextureUniformParameters> SceneTextures)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::PostRenderBasePassDeferred);

	const bool bCaptureView = ShouldProcessView(InView);
	if (!bCaptureView && !IsOverlayOnlyView(InView))
	{
		return;
	}
	const FViewInfo& ViewInfo = static_cast<const FViewInfo&>(InView);
	if (SceneTextures)
	{
		SceneDepthForAnnotations_RenderFrame = (*SceneTextures)->SceneDepthTexture;
		SceneDepthRectForAnnotations_RenderFrame = ViewInfo.ViewRect;
	}
	if (!bCaptureView || (InView.bIsOfflineRender && IsOfflineCaptureEnabled()))
	{
		return;
	}
	if (!bCaptureDepth.load(std::memory_order_relaxed))
	{
		if (DepthReadback)
		{
			DepthReadback.Reset();
			DepthSrcDims.store(FIntPoint(0, 0), std::memory_order_relaxed);
			// Drop the drained pixels too, or a gate off/on serves the pre-gap frame.
			DropPendingRaw(DepthRawMutex, bDepthRawPending, PendingDepthRaw);
		}
		return;
	}
	if (!SceneTextures)
	{
		return;
	}

	FRDGTextureRef DepthTex = (*SceneTextures)->SceneDepthTexture;
	if (!DepthTex || DepthTex->Desc.Extent.X < 64 || DepthTex->Desc.Extent.Y < 64)
	{
		return;
	}

	const FIntPoint DisplaySize(InView.UnscaledViewRect.Width(), InView.UnscaledViewRect.Height());
	FIntPoint OutputSize = ComputeCaptureSize(DisplaySize);
	if (OutputSize.X < 64 || OutputSize.Y < 64)
	{
		return;
	}

	const bool bFirstOrDone = (DepthSrcDims.load(std::memory_order_relaxed).X == 0)
	                        || (DepthReadback && DepthReadback->IsReady());
	if (!bFirstOrDone)
	{
		return;
	}

	if (!DrainReadback(DepthReadback, DepthSrcDims, bDepthRawPending, DepthRawMutex,
			PendingDepthRaw, PendingDepthW, PendingDepthH, PendingDepthRowPitch, bDiscardDepthPending))
	{
		return;
	}

	FRDGBufferRef MinBuf = GraphBuilder.CreateBuffer(
		FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), 1), TEXT("UnrealCanvasDepthMin"));
	FRDGBufferRef MaxBuf = GraphBuilder.CreateBuffer(
		FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), 1), TEXT("UnrealCanvasDepthMax"));
	FRDGBufferUAVRef MinUAV = GraphBuilder.CreateUAV(MinBuf, PF_R32_UINT);
	FRDGBufferUAVRef MaxUAV = GraphBuilder.CreateUAV(MaxBuf, PF_R32_UINT);
	AddClearUAVPass(GraphBuilder, MinUAV, 0x501502F9u);
	AddClearUAVPass(GraphBuilder, MaxUAV, 0x00000000u);

	FRDGTextureRef R32FTex = GraphBuilder.CreateTexture(
		FRDGTextureDesc::Create2D(OutputSize, PF_R32_FLOAT, FClearValueBinding::Black,
			TexCreate_UAV | TexCreate_ShaderResource),
		TEXT("UnrealCanvasDepthR32F"));
	{
		RDG_EVENT_SCOPE_STAT(GraphBuilder, UnrealCanvasDepthResolve, "UnrealCanvas::DepthResolve");
		TShaderMapRef<FUnrealCanvasDepthResolveCS> CS(GetGlobalShaderMap(GMaxRHIShaderPlatform));
		auto* Parameters = GraphBuilder.AllocParameters<FUnrealCanvasDepthResolveCS::FParameters>();
		Parameters->InputDepth   = GraphBuilder.CreateSRV(FRDGTextureSRVDesc::CreateForMetaData(DepthTex, ERDGTextureMetaDataAccess::Depth));
		Parameters->OutputDepth  = GraphBuilder.CreateUAV(R32FTex);
		Parameters->MinDepth     = MinUAV;
		Parameters->MaxDepth     = MaxUAV;
		Parameters->InputWidth   = static_cast<uint32>(ViewInfo.ViewRect.Width());
		Parameters->InputHeight  = static_cast<uint32>(ViewInfo.ViewRect.Height());
		Parameters->InputOffsetX = static_cast<uint32>(ViewInfo.ViewRect.Min.X);
		Parameters->InputOffsetY = static_cast<uint32>(ViewInfo.ViewRect.Min.Y);
		Parameters->OutputWidth  = static_cast<uint32>(OutputSize.X);
		Parameters->OutputHeight = static_cast<uint32>(OutputSize.Y);
		Parameters->NearClipCm   = static_cast<float>(InView.NearClippingDistance);
		FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("UnrealCanvas::DepthResolve"),
			CS, Parameters,
			FIntVector(FMath::DivideAndRoundUp(OutputSize.X, 8),
			           FMath::DivideAndRoundUp(OutputSize.Y, 8), 1));
	}

	FRDGTextureRef DepthRgbaTex = GraphBuilder.CreateTexture(
		FRDGTextureDesc::Create2D(OutputSize, PF_R8G8B8A8, FClearValueBinding::Black,
			TexCreate_UAV | TexCreate_ShaderResource),
		TEXT("UnrealCanvasDepthRGBA8"));
	{
		RDG_EVENT_SCOPE_STAT(GraphBuilder, UnrealCanvasDepthNormalize, "UnrealCanvas::DepthNormalize");
		const uint32 EncodingIndex = FMath::Clamp<uint32>(DepthEncoding.load(std::memory_order_relaxed), 0u, 2u);
		FUnrealCanvasDepthNormalizeCS::FPermutationDomain Perm;
		Perm.Set<FUnrealCanvasDepthNormalizeCS::FDepthEncoding>(EncodingIndex);
		TShaderMapRef<FUnrealCanvasDepthNormalizeCS> CS(GetGlobalShaderMap(GMaxRHIShaderPlatform), Perm);
		auto* Parameters = GraphBuilder.AllocParameters<FUnrealCanvasDepthNormalizeCS::FParameters>();
		Parameters->InputDepth   = GraphBuilder.CreateSRV(FRDGTextureSRVDesc(R32FTex));
		Parameters->OutputDepth  = GraphBuilder.CreateUAV(DepthRgbaTex);
		Parameters->MinDepth     = GraphBuilder.CreateSRV(MinBuf, PF_R32_UINT);
		Parameters->MaxDepth     = GraphBuilder.CreateSRV(MaxBuf, PF_R32_UINT);
		Parameters->OutputWidth  = static_cast<uint32>(OutputSize.X);
		Parameters->OutputHeight = static_cast<uint32>(OutputSize.Y);
		Parameters->NearCm       = NearDepthCm.load(std::memory_order_relaxed);
		Parameters->FarCm        = FarDepthCm.load (std::memory_order_relaxed);
		Parameters->NearClipCm   = static_cast<float>(InView.NearClippingDistance);
		FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("UnrealCanvas::DepthNormalize"),
			CS, Parameters,
			FIntVector(FMath::DivideAndRoundUp(OutputSize.X, 8),
			           FMath::DivideAndRoundUp(OutputSize.Y, 8), 1));
	}

	EnsureReadbackAndEnqueue(GraphBuilder, DepthReadback, DepthSrcDims,
		OutputSize, TEXT("UnrealCanvasDepthReadback"), DepthRgbaTex);
}

void FUnrealCanvasGBufferCapture::PrePostProcessPass_RenderThread(
	FRDGBuilder& GraphBuilder,
	const FSceneView& InView,
	const FPostProcessingInputs& Inputs)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::PrePostProcessPass);

	if (!ShouldProcessView(InView))
	{
		return;
	}

	const FViewInfo& ViewInfo = static_cast<const FViewInfo&>(InView);

	if (InView.bIsOfflineRender && IsOfflineCaptureEnabled())
	{
		return;
	}

	FIntPoint      LDRColorCaptureSize{0, 0};

	[&]()
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::ColorCapture);
		if (!bCaptureColor_RenderFrame)
		{
			if (ColorReadback)
			{
				ColorReadback.Reset();
				ColorSrcDims.store(FIntPoint(0, 0), std::memory_order_relaxed);
				// Drop the drained pixels too, or a gate off/on serves the pre-gap frame.
				DropPendingRaw(ColorRawMutex, bColorRawPending, PendingColorRaw);
			}
			return;
		}
		if (!Inputs.SceneTextures)
		{
			return;
		}
		FRDGTextureRef SceneColorTex = (*Inputs.SceneTextures)->SceneColorTexture;
		if (!SceneColorTex || SceneColorTex->Desc.Extent.X < 64 || SceneColorTex->Desc.Extent.Y < 64)
		{
			return;
		}

		const FIntPoint DisplaySize(InView.UnscaledViewRect.Width(), InView.UnscaledViewRect.Height());
		if (DisplaySize.X < 64 || DisplaySize.Y < 64)
		{
			return;
		}

		FIntPoint CaptureSize = ComputeCaptureSize(DisplaySize);

		const bool bPrePPColorEnqueue = (EffectiveCaptureStage_RenderFrame == EUnrealCanvasCaptureStage::PrePostProcess);
		if (!bPrePPColorEnqueue)
		{
			return;
		}

		FRDGTextureRef CaptureTex = GraphBuilder.CreateTexture(
			FRDGTextureDesc::Create2D(CaptureSize, PF_R8G8B8A8, FClearValueBinding::Black,
				TexCreate_UAV | TexCreate_ShaderResource | TexCreate_RenderTargetable),
			TEXT("UnrealCanvasColorCapture"));

		AddUnrealCanvasColorCopyPass(GraphBuilder, SceneColorTex, ViewInfo.ViewRect,
			CaptureTex, CaptureSize,  true);

		const bool bWantAnn_Pre = bCaptureProxies.load(std::memory_order_relaxed) || bHasAnnotationOverlay.load(std::memory_order_relaxed);
		if (bCaptureAnnotations.load(std::memory_order_relaxed)
			&& (bWantAnn_Pre || bAnnotationEmittedLastFrame_RenderFrame))
		{
			FRDGTextureRef AnnSceneDepth = SceneDepthForAnnotations_RenderFrame
				? SceneDepthForAnnotations_RenderFrame
				: (Inputs.SceneTextures ? (*Inputs.SceneTextures)->SceneDepthTexture : nullptr);
			const FIntRect AnnDepthRect = (SceneDepthRectForAnnotations_RenderFrame.Width() > 0)
				? SceneDepthRectForAnnotations_RenderFrame
				: ViewInfo.ViewRect;
			FRDGTextureRef AnnTex = GraphBuilder.CreateTexture(
				FRDGTextureDesc::Create2D(CaptureSize, PF_R8G8B8A8, FClearValueBinding::Black,
					TexCreate_UAV | TexCreate_ShaderResource | TexCreate_RenderTargetable),
				TEXT("UnrealCanvasAnnotationCapture"));
			// Annotation AOV = annotated color (overlay over the clean color), matching the offline path.
			AddUnrealCanvasColorCopyPass(GraphBuilder, SceneColorTex, ViewInfo.ViewRect,
				AnnTex, CaptureSize,  true);
			RenderAnnotationStencilOverlay_RenderThread(
				GraphBuilder, InView, Inputs.SceneTextures, AnnTex, CaptureSize);
			RenderAnnotationMeshes_RenderThread(GraphBuilder, InView, AnnTex, AnnSceneDepth, AnnDepthRect, CaptureSize,  true);
			EnqueueAnnotationReadback(GraphBuilder, AnnTex, CaptureSize);
			bAnnotationEmittedLastFrame_RenderFrame = bWantAnn_Pre;
		}

		LDRColorCaptureSize = CaptureSize;

		if (bSuppressColorThisFrame_RenderFrame)
		{
			return;
		}

		SendColorToSink_RenderThread(GraphBuilder, CaptureTex);

		if (EnqueueColorReadback(GraphBuilder, InView, CaptureTex, CaptureSize))
		{
			bColorEnqueuedThisFrame_RenderFrame = true;
		}
	}();

	[&]()
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::NormalCapture);
		if (!bCaptureNormal.load(std::memory_order_relaxed))
		{
			if (NormalReadback)
			{
				NormalReadback.Reset();
				NormalSrcDims.store(FIntPoint(0, 0), std::memory_order_relaxed);
				// Drop the drained pixels too, or a gate off/on serves the pre-gap frame.
				DropPendingRaw(NormalRawMutex, bNormalRawPending, PendingNormalRaw);
			}
			return;
		}

		FRDGTextureRef NormalTex = nullptr;
		FRDGTextureRef GBufATex  = nullptr;

		if (ViewInfo.SubstrateViewData.SceneData &&
		    ViewInfo.SubstrateViewData.SceneData->TopLayerTexture)
		{
			FRDGTextureRef TopLayer = ViewInfo.SubstrateViewData.SceneData->TopLayerTexture;
			if (TopLayer->Desc.Extent.X >= 64 && TopLayer->Desc.Extent.Y >= 64 &&
			    TopLayer->Desc.Format == PF_R32_UINT)
			{
				NormalTex = TopLayer;
			}
		}

		if (!NormalTex && Inputs.SceneTextures)
		{
			FRDGTextureRef Candidate = (*Inputs.SceneTextures)->GBufferATexture;
			if (Candidate &&
			    Candidate->Desc.Extent.X >= 64 && Candidate->Desc.Extent.Y >= 64)
			{
				GBufATex = Candidate;
			}
		}

		if (!NormalTex && !GBufATex)
		{
			return;
		}

		const FIntPoint DisplaySizeN(InView.UnscaledViewRect.Width(), InView.UnscaledViewRect.Height());
		FIntPoint OutputSize = ComputeCaptureSize(DisplaySizeN);
		if (OutputSize.X < 64 || OutputSize.Y < 64)
		{
			return;
		}

		const bool bFirstOrDone = (NormalSrcDims.load(std::memory_order_relaxed).X == 0)
		                        || (NormalReadback && NormalReadback->IsReady());
		if (!bFirstOrDone)
		{
			return;
		}

		if (!DrainReadback(NormalReadback, NormalSrcDims, bNormalRawPending, NormalRawMutex,
				PendingNormalRaw, PendingNormalW, PendingNormalH, PendingNormalRowPitch, bDiscardNormalPending))
		{
			return;
		}

		FRDGTextureRef R8Tex = GraphBuilder.CreateTexture(
			FRDGTextureDesc::Create2D(OutputSize, PF_R8G8B8A8, FClearValueBinding::Black,
				TexCreate_UAV | TexCreate_ShaderResource),
			TEXT("UnrealCanvasNormalR8"));

		if (NormalTex)
		{
			RDG_EVENT_SCOPE_STAT(GraphBuilder, UnrealCanvasNormalCopy, "UnrealCanvas::NormalCopy");
			TShaderMapRef<FUnrealCanvasNormalCopyCS> CS(GetGlobalShaderMap(GMaxRHIShaderPlatform));
			auto* Params = GraphBuilder.AllocParameters<FUnrealCanvasNormalCopyCS::FParameters>();
			Params->InputTopLayer = GraphBuilder.CreateSRV(FRDGTextureSRVDesc(NormalTex));
			Params->OutputNormal  = GraphBuilder.CreateUAV(R8Tex);
			Params->InputWidth    = static_cast<uint32>(ViewInfo.ViewRect.Width());
			Params->InputHeight   = static_cast<uint32>(ViewInfo.ViewRect.Height());
			Params->InputOffsetX  = static_cast<uint32>(ViewInfo.ViewRect.Min.X);
			Params->InputOffsetY  = static_cast<uint32>(ViewInfo.ViewRect.Min.Y);
			Params->OutputWidth   = static_cast<uint32>(OutputSize.X);
			Params->OutputHeight  = static_cast<uint32>(OutputSize.Y);
			FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("UnrealCanvas::NormalCopy"),
				CS, Params,
				FIntVector(FMath::DivideAndRoundUp(OutputSize.X, 8),
				           FMath::DivideAndRoundUp(OutputSize.Y, 8), 1));
		}
		else
		{
			RDG_EVENT_SCOPE_STAT(GraphBuilder, UnrealCanvasNormalFromGBufA, "UnrealCanvas::NormalFromGBufA");
			TShaderMapRef<FUnrealCanvasNormalFromGBufACS> CS(GetGlobalShaderMap(GMaxRHIShaderPlatform));
			auto* Params = GraphBuilder.AllocParameters<FUnrealCanvasNormalFromGBufACS::FParameters>();
			Params->InputGBufA             = GraphBuilder.CreateSRV(FRDGTextureSRVDesc(GBufATex));
			Params->OutputGBufNormal       = GraphBuilder.CreateUAV(R8Tex);
			Params->InputGBufAWidth        = static_cast<uint32>(ViewInfo.ViewRect.Width());
			Params->InputGBufAHeight       = static_cast<uint32>(ViewInfo.ViewRect.Height());
			Params->InputGBufAOffsetX      = static_cast<uint32>(ViewInfo.ViewRect.Min.X);
			Params->InputGBufAOffsetY      = static_cast<uint32>(ViewInfo.ViewRect.Min.Y);
			Params->OutputGBufNormalWidth  = static_cast<uint32>(OutputSize.X);
			Params->OutputGBufNormalHeight = static_cast<uint32>(OutputSize.Y);
			FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("UnrealCanvas::NormalFromGBufA"),
				CS, Params,
				FIntVector(FMath::DivideAndRoundUp(OutputSize.X, 8),
				           FMath::DivideAndRoundUp(OutputSize.Y, 8), 1));
		}

		EnsureReadbackAndEnqueue(GraphBuilder, NormalReadback, NormalSrcDims,
			OutputSize, TEXT("UnrealCanvasNormalReadback"), R8Tex);
	}();

	if (!bCaptureStencil_RenderFrame)
	{
		if (MatteReadback)
		{
			MatteReadback.Reset();
			MatteSrcDims.store(FIntPoint(0, 0), std::memory_order_relaxed);
			// Drop the drained pixels too, or a gate off/on serves the pre-gap frame.
			DropPendingRaw(MatteRawMutex, bMatteRawPending, PendingMatteRaw);
		}
	}
	else if (Inputs.SceneTextures)
	{
		if (EffectiveCaptureStage_RenderFrame == EUnrealCanvasCaptureStage::PrePostProcess)
		{
			if (EmitStencilOutputs_RenderThread(
					GraphBuilder, InView, LDRColorCaptureSize, Inputs.SceneTextures))
			{
				bStencilDispatchedThisFrame_RenderFrame = true;
			}
		}
	}

}

bool FUnrealCanvasGBufferCapture::RenderAnnotationStencilOverlay_RenderThread(
	FRDGBuilder& GraphBuilder,
	const FSceneView& InView,
	TRDGUniformBufferRef<FSceneTextureUniformParameters> SceneTextures,
	FRDGTexture* DstTarget,
	FIntPoint Size)
{
	if (!SceneTextures || !DstTarget || Size.X < 2 || Size.Y < 2)
	{
		return false;
	}

	TArray<FUnrealCanvasStencilColorEntry> LocalMap;
	{
		FScopeLock Lock(&ColorMapMutex);
		LocalMap = AnnotationColorMap;
	}
	const int32 NumGroups = FMath::Min(LocalMap.Num(), 32);
	if (NumGroups == 0)
	{
		return false;
	}

	FRDGTextureSRVRef StencilSRV     = (*SceneTextures)->CustomStencilTexture;
	FRDGTextureRef    CustomDepthTex = (*SceneTextures)->CustomDepthTexture;
	if (!StencilSRV || !CustomDepthTex ||
	    CustomDepthTex->Desc.Extent.X < 4 || CustomDepthTex->Desc.Extent.Y < 4)
	{
		return false;
	}

	const FViewInfo& ViewInfo = static_cast<const FViewInfo&>(InView);

	const FVector2D JitterNDC = InView.ViewMatrices.GetTemporalAAJitter();
	const FVector2f Jitter(
		 static_cast<float>(JitterNDC.X) * 0.5f * static_cast<float>(ViewInfo.ViewRect.Width()),
		-static_cast<float>(JitterNDC.Y) * 0.5f * static_cast<float>(ViewInfo.ViewRect.Height()));

	FRDGTextureRef SceneDepthTex = SceneDepthForAnnotations_RenderFrame
		? SceneDepthForAnnotations_RenderFrame
		: (*SceneTextures)->SceneDepthTexture;
	if (!SceneDepthTex)
	{
		return false;
	}

	auto* Parameters = GraphBuilder.AllocParameters<FUnrealCanvasAnnotationStencilOverlayPS::FParameters>();
	Parameters->InputStencil = StencilSRV;
	Parameters->CustomDepth  = GraphBuilder.CreateSRV(FRDGTextureSRVDesc::CreateForMetaData(CustomDepthTex, ERDGTextureMetaDataAccess::Depth));
	Parameters->SceneDepth   = GraphBuilder.CreateSRV(FRDGTextureSRVDesc::CreateForMetaData(SceneDepthTex, ERDGTextureMetaDataAccess::Depth));
	Parameters->OutputWidth         = static_cast<uint32>(Size.X);
	Parameters->OutputHeight        = static_cast<uint32>(Size.Y);
	Parameters->InputStencilWidth   = static_cast<uint32>(ViewInfo.ViewRect.Width());
	Parameters->InputStencilHeight  = static_cast<uint32>(ViewInfo.ViewRect.Height());
	Parameters->InputStencilOffsetX = static_cast<uint32>(ViewInfo.ViewRect.Min.X);
	Parameters->InputStencilOffsetY = static_cast<uint32>(ViewInfo.ViewRect.Min.Y);
	uint32 VisMask = 0u, OnTopMask = 0u;
	for (int32 GroupIndex = 0; GroupIndex < NumGroups; ++GroupIndex)
	{
		Parameters->StencilColorMap[GroupIndex] = FVector4f(
			static_cast<float>(LocalMap[GroupIndex].StencilId),
			static_cast<float>(LocalMap[GroupIndex].R),
			static_cast<float>(LocalMap[GroupIndex].G),
			static_cast<float>(LocalMap[GroupIndex].B));
		Parameters->GroupParams[GroupIndex] = FVector4f(FMath::Clamp(LocalMap[GroupIndex].Opacity, 0.0f, 1.0f), 0.0f, 0.0f, 0.0f);
		if (LocalMap[GroupIndex].bVisible)     { VisMask   |= (1u << GroupIndex); }
		if (LocalMap[GroupIndex].bAlwaysOnTop) { OnTopMask |= (1u << GroupIndex); }
	}
	Parameters->StencilGroupCount   = static_cast<uint32>(NumGroups);
	Parameters->VisibilityMask      = VisMask;
	Parameters->StencilJitter       = Jitter;
	Parameters->AlwaysOnTopMask     = OnTopMask;
	Parameters->StencilAARadius     = static_cast<uint32>(FMath::Clamp(CVarUnrealCanvasAnnotationStencilAA.GetValueOnRenderThread(), 0, 4));
	Parameters->RenderTargets[0]    = FRenderTargetBinding(DstTarget, ERenderTargetLoadAction::ELoad);

	TShaderMapRef<FUnrealCanvasAnnotationStencilOverlayPS> PS(GetGlobalShaderMap(GMaxRHIShaderPlatform));
	FRHIBlendState* Blend = TStaticBlendState<CW_RGBA, BO_Add, BF_One, BF_InverseSourceAlpha,
	                                          BO_Add, BF_One, BF_InverseSourceAlpha>::GetRHI();
	FPixelShaderUtils::AddFullscreenPass(
		GraphBuilder, GetGlobalShaderMap(GMaxRHIShaderPlatform),
		RDG_EVENT_NAME("UnrealCanvas::AnnotationStencilOverlay"), PS, Parameters,
		FIntRect(0, 0, Size.X, Size.Y), Blend);
	return true;
}

FRDGTexture* FUnrealCanvasGBufferCapture::BuildMatteTexture_RenderThread(
	FRDGBuilder& GraphBuilder,
	const FSceneView& InView,
	TRDGUniformBufferRef<FSceneTextureUniformParameters> SceneTextures,
	FRDGTexture* SceneDepthTex,
	FIntRect SceneDepthRect,
	FIntPoint Size)
{
	if (!SceneTextures || !SceneDepthTex || Size.X < 1 || Size.Y < 1)
	{
		return nullptr;
	}
	FRDGTextureSRVRef StencilSRV     = (*SceneTextures)->CustomStencilTexture;
	FRDGTextureRef    CustomDepthTex = (*SceneTextures)->CustomDepthTexture;
	// 1x1 system-dummy check: the offline path has no guard, and the dummy yields a black matte.
	if (!StencilSRV || !CustomDepthTex
		|| CustomDepthTex->Desc.Extent.X < 4 || CustomDepthTex->Desc.Extent.Y < 4)
	{
		return nullptr;
	}
	const FViewInfo& ViewInfo = static_cast<const FViewInfo&>(InView);

	TArray<FUnrealCanvasStencilColorEntry> LocalColorMap;
	{
		FScopeLock Lock(&ColorMapMutex);
		LocalColorMap = StencilColorMap;
	}
	const int32 NumGroups = FMath::Min(LocalColorMap.Num(), 32);

	FRDGTextureRef MatteTex = GraphBuilder.CreateTexture(
		FRDGTextureDesc::Create2D(Size, PF_R8G8B8A8, FClearValueBinding::Black,
			TexCreate_UAV | TexCreate_ShaderResource | TexCreate_RenderTargetable),
		TEXT("UnrealCanvasMatte"));

	{
		RDG_EVENT_SCOPE_STAT(GraphBuilder, UnrealCanvasStencil, "UnrealCanvas::Stencil");
		TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::Stencil::Dispatch);

		TShaderMapRef<FUnrealCanvasStencilCS> CS(GetGlobalShaderMap(GMaxRHIShaderPlatform));

		auto* Params = GraphBuilder.AllocParameters<FUnrealCanvasStencilCS::FParameters>();
		Params->InputStencil        = StencilSRV;
		Params->CustomDepth         = GraphBuilder.CreateSRV(FRDGTextureSRVDesc::CreateForMetaData(CustomDepthTex, ERDGTextureMetaDataAccess::Depth));
		Params->SceneDepth          = GraphBuilder.CreateSRV(FRDGTextureSRVDesc::CreateForMetaData(SceneDepthTex, ERDGTextureMetaDataAccess::Depth));
		Params->OutputMatte         = GraphBuilder.CreateUAV(MatteTex);
		Params->OutputWidth         = static_cast<uint32>(Size.X);
		Params->OutputHeight        = static_cast<uint32>(Size.Y);
		Params->InputStencilWidth   = static_cast<uint32>(ViewInfo.ViewRect.Width());
		Params->InputStencilHeight  = static_cast<uint32>(ViewInfo.ViewRect.Height());
		Params->InputStencilOffsetX = static_cast<uint32>(ViewInfo.ViewRect.Min.X);
		Params->InputStencilOffsetY = static_cast<uint32>(ViewInfo.ViewRect.Min.Y);
		Params->StencilGroupCount   = static_cast<uint32>(NumGroups);
		uint32 VisMask = 0u, OnTopMask = 0u;
		for (int32 GroupIndex = 0; GroupIndex < NumGroups; ++GroupIndex)
		{
			Params->StencilColorMap[GroupIndex] = FVector4f(
				static_cast<float>(LocalColorMap[GroupIndex].StencilId),
				static_cast<float>(LocalColorMap[GroupIndex].R),
				static_cast<float>(LocalColorMap[GroupIndex].G),
				static_cast<float>(LocalColorMap[GroupIndex].B));
			if (LocalColorMap[GroupIndex].bVisible)     { VisMask   |= (1u << GroupIndex); }
			if (LocalColorMap[GroupIndex].bAlwaysOnTop) { OnTopMask |= (1u << GroupIndex); }
		}
		// Always-on-top applies to the matte too, or it would disagree with what the artist placed.
		Params->AlwaysOnTopMask = OnTopMask;
		Params->VisibilityMask  = VisMask;

		FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("UnrealCanvas::Stencil"),
			CS, Params,
			FIntVector(FMath::DivideAndRoundUp(Size.X, 8),
			           FMath::DivideAndRoundUp(Size.Y, 8), 1));
	}

	// ProxyPass annotations never write the stencil buffer, so raster them in; no-op without proxies.
	RenderAnnotationMeshes_RenderThread(GraphBuilder, InView, MatteTex, SceneDepthTex,
		SceneDepthRect, Size, /*bCompositeOver*/ false, /*bMatteMode*/ true);

	return MatteTex;
}

bool FUnrealCanvasGBufferCapture::EmitStencilOutputs_RenderThread(
	FRDGBuilder& GraphBuilder,
	const FSceneView& InView,
	FIntPoint CaptureSize,
	TRDGUniformBufferRef<FSceneTextureUniformParameters> SceneTextures)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::StencilCapture);
	if (!SceneTextures)
	{
		return false;
	}
	const FViewInfo& ViewInfo = static_cast<const FViewInfo&>(InView);

	FRDGTextureSRVRef StencilSRV     = (*SceneTextures)->CustomStencilTexture;
	FRDGTextureRef    CustomDepthTex = (*SceneTextures)->CustomDepthTexture;
	if (!StencilSRV || !CustomDepthTex ||
	    CustomDepthTex->Desc.Extent.X < 4 || CustomDepthTex->Desc.Extent.Y < 4)
	{
		return false;
	}

	const FIntPoint DisplaySizeS = CaptureSize.X > 0 && CaptureSize.Y > 0
		? CaptureSize
		: FIntPoint(InView.UnscaledViewRect.Width(), InView.UnscaledViewRect.Height());
	FIntPoint OutputSizeS = ComputeCaptureSize(DisplaySizeS);
	if (OutputSizeS.X < 64 || OutputSizeS.Y < 64)
	{
		return false;
	}

	const bool bStencilFirstOrDone = (MatteSrcDims.load(std::memory_order_relaxed).X == 0)
	                               || (MatteReadback && MatteReadback->IsReady());
	if (!bStencilFirstOrDone)
	{
		return false;
	}

	// Same pre-session guard as DrainReadback: this readback survives the inter-session gap.
	if (bDiscardMattePending.load(std::memory_order_acquire))
	{
		return false;
	}
	const FIntPoint MatteDims = MatteSrcDims.load(std::memory_order_relaxed);
	if (MatteDims.X > 0 &&
	    !bMatteRawPending.load(std::memory_order_relaxed))
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::MatteReadback::Lock);
		int32 RowPitchInPixels = 0, BufferHeight = 0;
		void* Data = MatteReadback->Lock(RowPitchInPixels, &BufferHeight);
		if (Data && RowPitchInPixels > 0 && BufferHeight > 0)
		{
			const int32 Width       = MatteDims.X;
			const int32 Height      = FMath::Min(MatteDims.Y, BufferHeight);
			const int64 ByteCount64 = static_cast<int64>(RowPitchInPixels) * sizeof(uint32) * Height;
			if (ByteCount64 > 0 && ByteCount64 <= MAX_int32)
			{
				const int32 ByteCount = static_cast<int32>(ByteCount64);
				FScopeLock ScopeLock(&MatteRawMutex);
				// Re-test under the lock, same reason as DrainReadback.
				if (bDiscardMattePending.load(std::memory_order_acquire))
				{
					MatteReadback->Unlock();
					return false;
				}
				PendingMatteRaw.SetNumUninitialized(ByteCount);
				FMemory::Memcpy(PendingMatteRaw.GetData(), Data, static_cast<SIZE_T>(ByteCount));
				PendingMatteW        = Width;
				PendingMatteH        = Height;
				PendingMatteRowPitch = RowPitchInPixels;
				bMatteRawPending.store(true, std::memory_order_release);
			}
		}
		MatteReadback->Unlock();
	}

	FRDGTextureRef StencilSceneDepthTex = SceneDepthForAnnotations_RenderFrame
		? SceneDepthForAnnotations_RenderFrame
		: (*SceneTextures)->SceneDepthTexture;
	if (!StencilSceneDepthTex)
	{
		return false;
	}
	// This view's rect, not the stored one: that is per-frame, so in a multi-view family it belongs
	// to whichever view ran the base pass last.
	const FIntRect StencilSceneDepthRect = ViewInfo.ViewRect;

	FRDGTextureRef MatteTex = BuildMatteTexture_RenderThread(
		GraphBuilder, InView, SceneTextures, StencilSceneDepthTex, StencilSceneDepthRect, OutputSizeS);
	// A missing matte must not take the stencil-presence readback with it.
	if (MatteTex)
	{
		EnsureReadbackAndEnqueue(GraphBuilder, MatteReadback, MatteSrcDims,
			OutputSizeS, TEXT("UnrealCanvasMatteReadback"), MatteTex);
	}

	if (bCaptureStencilIds.load(std::memory_order_relaxed))
	{
		// Outlives a session; consumed under VisibleIdsMutex so a repopulate cannot straddle the clear.
		bool bDiscardPresence = false;
		{
			FScopeLock ScopeLock(&VisibleIdsMutex);
			bDiscardPresence = bDiscardStencilPresencePending.exchange(false, std::memory_order_acquire);
		}
		if (bDiscardPresence)
		{
			StencilPresenceReadback.Reset();
		}
		if (StencilPresenceReadback && StencilPresenceReadback->IsReady())
		{
			const uint32* Data = static_cast<const uint32*>(StencilPresenceReadback->Lock(256 * sizeof(uint32)));
			if (Data)
			{
				// Repopulate only: the matte copy is enqueued, so returning would stack a second.
				FScopeLock ScopeLock(&VisibleIdsMutex);
				if (!bDiscardStencilPresencePending.load(std::memory_order_acquire))
				{
					VisibleStencilIds.Reset();
					for (uint32 StencilId = 1; StencilId < 256; ++StencilId)
					{
						if (Data[StencilId] != 0u)
						{
							VisibleStencilIds.Add(static_cast<uint8>(StencilId));
						}
					}
				}
			}
			StencilPresenceReadback->Unlock();
		}

		const bool bFreeToEnqueue = !StencilPresenceReadback || StencilPresenceReadback->IsReady();
		if (bFreeToEnqueue)
		{
			if (!StencilPresenceReadback)
			{
				StencilPresenceReadback = MakeUnique<FRHIGPUBufferReadback>(TEXT("UnrealCanvasStencilPresentReadback"));
			}

			FRDGBufferRef PresentBuf = GraphBuilder.CreateBuffer(
				FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), 256), TEXT("UnrealCanvasStencilPresent"));
			FRDGBufferUAVRef PresentUAV = GraphBuilder.CreateUAV(PresentBuf, PF_R32_UINT);
			AddClearUAVPass(GraphBuilder, PresentUAV, 0u);

			auto* PresenceParameters = GraphBuilder.AllocParameters<FUnrealCanvasStencilPresenceCS::FParameters>();
			PresenceParameters->InputStencil = StencilSRV;
			PresenceParameters->CustomDepth  = GraphBuilder.CreateSRV(FRDGTextureSRVDesc::CreateForMetaData(CustomDepthTex, ERDGTextureMetaDataAccess::Depth));
			PresenceParameters->SceneDepth   = GraphBuilder.CreateSRV(FRDGTextureSRVDesc::CreateForMetaData(StencilSceneDepthTex, ERDGTextureMetaDataAccess::Depth));
			PresenceParameters->Present      = PresentUAV;
			PresenceParameters->Width        = static_cast<uint32>(ViewInfo.ViewRect.Width());
			PresenceParameters->Height       = static_cast<uint32>(ViewInfo.ViewRect.Height());
			PresenceParameters->OffsetX      = static_cast<uint32>(ViewInfo.ViewRect.Min.X);
			PresenceParameters->OffsetY      = static_cast<uint32>(ViewInfo.ViewRect.Min.Y);

			TShaderMapRef<FUnrealCanvasStencilPresenceCS> PresCS(GetGlobalShaderMap(GMaxRHIShaderPlatform));
			FComputeShaderUtils::AddPass(GraphBuilder, RDG_EVENT_NAME("UnrealCanvas::StencilPresence"),
				PresCS, PresenceParameters,
				FIntVector(FMath::DivideAndRoundUp<int32>(ViewInfo.ViewRect.Width(), 8),
				           FMath::DivideAndRoundUp<int32>(ViewInfo.ViewRect.Height(), 8), 1));

			AddEnqueueCopyPass(GraphBuilder, StencilPresenceReadback.Get(), PresentBuf, 256 * sizeof(uint32));
		}
	}

	return true;
}

void FUnrealCanvasGBufferCapture::GetVisibleStencilIds(TArray<uint8>& Out)
{
	FScopeLock ScopeLock(&VisibleIdsMutex);
	Out = VisibleStencilIds;
}

void FUnrealCanvasGBufferCapture::SetProxyInstances(const TArray<FUnrealCanvasProxyInstance>& In)
{
	FScopeLock Lock(&ProxyMutex);
	ProxyInstances = In;
}

bool FUnrealCanvasGBufferCapture::RenderAnnotationMeshes_RenderThread(
	FRDGBuilder& GraphBuilder, const FSceneView& InView, FRDGTexture* AnnTarget, FRDGTexture* SceneDepthTex, FIntRect SceneDepthRect, FIntPoint Size, bool bCompositeOver, bool bMatteMode)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::AnnotationRaster);
	const bool bCaptureProxiesEnabled = bCaptureProxies.load(std::memory_order_relaxed);

	TArray<FUnrealCanvasProxyInstance> LocalInstances;
	{
		FScopeLock Lock(&ProxyMutex);
		LocalInstances = ProxyInstances;
	}

	if (!bCaptureProxiesEnabled || !AnnTarget || Size.X < 2 || Size.Y < 2)
	{
		return false;
	}

	{
		const ERHIFeatureSupport BarycentricsSupport = FDataDrivenShaderPlatformInfo::GetSupportsBarycentricsSemantic(GMaxRHIShaderPlatform);
		if (BarycentricsSupport == ERHIFeatureSupport::Unsupported ||
			(BarycentricsSupport == ERHIFeatureSupport::RuntimeDependent && !GRHIGlobals.SupportsBarycentricsSemantic))
		{
			return false;
		}
	}

	if (LocalInstances.Num() == 0)
	{
		// Matte mode must not clear: the stencil groups just written have to survive.
		if (bCompositeOver || bMatteMode)
		{
			return false;
		}
		AddClearRenderTargetPass(GraphBuilder, AnnTarget, FLinearColor::Transparent);
		return true;
	}

	if (!SceneDepthTex)
	{
		return false;
	}

	RDG_EVENT_SCOPE_STAT(GraphBuilder, UnrealCanvasAnnotationRaster, "UnrealCanvas::AnnotationRaster");

	// Matte is an exact id-map: no supersample (would AA the group-colour edges and break thresholding).
	const int32 SuperSample = bMatteMode ? 1 : FMath::Clamp(CVarUnrealCanvasAnnotationSuperSample.GetValueOnRenderThread(), 1, 4);
	const FIntPoint DrawSize = (SuperSample > 1) ? FIntPoint(Size.X * SuperSample, Size.Y * SuperSample) : Size;
	FRDGTextureRef SuperSampledAOV = (SuperSample > 1)
		? GraphBuilder.CreateTexture(
			FRDGTextureDesc::Create2D(DrawSize, PF_R8G8B8A8, FClearValueBinding::Transparent,
				TexCreate_ShaderResource | TexCreate_RenderTargetable),
			TEXT("UnrealCanvasAnnotationSSAA"))
		: nullptr;
	FRDGTextureRef DrawTarget = (SuperSample > 1) ? SuperSampledAOV : AnnTarget;
	const bool DrawComposite  = (SuperSample > 1) ? false : bCompositeOver;

	// Without ShaderResource, D3D12 sets DENY_SHADER_RESOURCE and RDG's SRVMask epilogue asserts.
	FRDGTextureRef DepthTex = GraphBuilder.CreateTexture(
		FRDGTextureDesc::Create2D(DrawSize, PF_DepthStencil, FClearValueBinding::DepthZero,
			TexCreate_DepthStencilTargetable | TexCreate_ShaderResource),
		TEXT("UnrealCanvasAnnotationDepth"));

	const FViewInfo& ViewInfo = static_cast<const FViewInfo&>(InView);
	const FMatrix44f ViewProj = FMatrix44f(
		InView.ViewMatrices.GetWorldToView() * InView.ViewMatrices.ComputeProjectionNoAAMatrix());
	FRDGTextureSRVRef SceneDepthSRV = GraphBuilder.CreateSRV(
		FRDGTextureSRVDesc::CreateForMetaData(SceneDepthTex, ERDGTextureMetaDataAccess::Depth));

	const FIntRect SceneRect = (SceneDepthRect.Width() > 0 && SceneDepthRect.Height() > 0)
		? SceneDepthRect
		: ViewInfo.ViewRect;

	if (!GAnnotationPositionDecl.IsValid())
	{
		FVertexDeclarationElementList Elements;
		Elements.Add(FVertexElement(0, 0, VET_Float3, 0, sizeof(FVector3f)));
		GAnnotationPositionDecl = PipelineStateCache::GetOrCreateVertexDeclaration(Elements);
	}

	TShaderMapRef<FUnrealCanvasAnnotationMeshVS> VS(GetGlobalShaderMap(GMaxRHIShaderPlatform));
	TShaderMapRef<FUnrealCanvasAnnotationMeshPS> PS(GetGlobalShaderMap(GMaxRHIShaderPlatform));

	const float OutlineThickness = FMath::Max(0.0f, CVarUnrealCanvasAnnotationOutline.GetValueOnRenderThread());
	const bool  bOutline         = !bMatteMode && OutlineThickness > 1e-4f;
	const int32 OutlineColorHex  = CVarUnrealCanvasAnnotationOutlineColor.GetValueOnRenderThread();
	const FVector4f OutlineColor(
		static_cast<float>((OutlineColorHex >> 16) & 0xFF) / 255.0f,
		static_cast<float>((OutlineColorHex >> 8)  & 0xFF) / 255.0f,
		static_cast<float>( OutlineColorHex        & 0xFF) / 255.0f,
		1.0f);

	bool bAnyDrawn = false;
	for (const FUnrealCanvasProxyInstance& Instance : LocalInstances)
	{
		FRHIBuffer* PositionVB      = Instance.PositionVertexBuffer.GetReference();
		FRHIBuffer* IndexBuf        = Instance.IndexBuffer.GetReference();
		const uint32 NumVerts       = Instance.NumVertices;
		const uint32 NumIndices     = Instance.NumIndices;
		if (!PositionVB || !IndexBuf || NumVerts < 3 || NumIndices < 3)
		{
			continue;
		}
		const uint32 NumPrims = NumIndices / 3;

		for (int32 PassIndex = 0; PassIndex <= (bOutline ? 1 : 0); ++PassIndex)
		{
		const bool bOutlinePass = (PassIndex == 1);
		auto* PassParams = GraphBuilder.AllocParameters<FUnrealCanvasAnnotationMeshParams>();
		PassParams->LocalToWorld  = Instance.LocalToWorld;
		PassParams->ColorAlpha    = Instance.ColorAlpha;
		PassParams->MatteColor    = Instance.MatteColor;
		PassParams->Params        = Instance.Params;
		PassParams->ViewProj      = ViewProj;
		PassParams->SceneDepth    = SceneDepthSRV;
		PassParams->TargetW       = static_cast<uint32>(DrawSize.X);
		PassParams->TargetH       = static_cast<uint32>(DrawSize.Y);
		PassParams->SceneRectMinX = static_cast<uint32>(SceneRect.Min.X);
		PassParams->SceneRectMinY = static_cast<uint32>(SceneRect.Min.Y);
		PassParams->SceneRectW    = static_cast<uint32>(SceneRect.Width());
		PassParams->SceneRectH    = static_cast<uint32>(SceneRect.Height());
		PassParams->OutlineThickness = OutlineThickness;
		PassParams->OutlineColor     = OutlineColor;
		PassParams->OutlineMode      = bOutlinePass ? 1u : 0u;
		PassParams->MatteMode        = bMatteMode ? 1u : 0u;
		const bool bFirst = !bAnyDrawn;
		PassParams->RenderTargets[0] = FRenderTargetBinding(DrawTarget,
			(bFirst && !DrawComposite && !bMatteMode) ? ERenderTargetLoadAction::EClear : ERenderTargetLoadAction::ELoad);
		PassParams->RenderTargets.DepthStencil = FDepthStencilBinding(
			DepthTex,
			bFirst ? ERenderTargetLoadAction::EClear : ERenderTargetLoadAction::ELoad,
			ERenderTargetLoadAction::ENoAction,
			FExclusiveDepthStencil::DepthWrite_StencilNop);
		bAnyDrawn = true;

		GraphBuilder.AddPass(RDG_EVENT_NAME("UnrealCanvas::AnnotationMesh"), PassParams, ERDGPassFlags::Raster,
			[PassParams, VS, PS, Size = DrawSize, bCompositeOver = DrawComposite, bOutlinePass, PositionVB, IndexBuf, NumVerts, NumPrims](FRHICommandList& RHICmdList)
			{
				RHICmdList.SetViewport(0.0f, 0.0f, 0.0f, static_cast<float>(Size.X), static_cast<float>(Size.Y), 1.0f);

				FGraphicsPipelineStateInitializer PSOInit;
				RHICmdList.ApplyCachedRenderTargets(PSOInit);
				PSOInit.PrimitiveType = PT_TriangleList;
				PSOInit.BoundShaderState.VertexDeclarationRHI = GAnnotationPositionDecl;
				PSOInit.BoundShaderState.VertexShaderRHI = VS.GetVertexShader();
				PSOInit.BoundShaderState.PixelShaderRHI  = PS.GetPixelShader();
					const int32 BoxCull = CVarUnrealCanvasAnnotationCull.GetValueOnRenderThread();
					PSOInit.RasterizerState = bOutlinePass
						? TStaticRasterizerState<FM_Solid, CM_CCW>::GetRHI()
						: (BoxCull == 1) ? TStaticRasterizerState<FM_Solid, CM_CW>::GetRHI()
						: (BoxCull == 2) ? TStaticRasterizerState<FM_Solid, CM_CCW>::GetRHI()
						:                  TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
				PSOInit.DepthStencilState = bOutlinePass
					? TStaticDepthStencilState<false, CF_GreaterEqual>::GetRHI()
					: TStaticDepthStencilState<true, CF_GreaterEqual>::GetRHI();
				// The matte call site passes bCompositeOver false, landing on the byte-preserving state.
				PSOInit.BlendState = (bCompositeOver || bOutlinePass)
					? TStaticBlendState<CW_RGBA, BO_Add, BF_SourceAlpha, BF_InverseSourceAlpha, BO_Add, BF_One, BF_InverseSourceAlpha>::GetRHI()
					: TStaticBlendState<CW_RGBA>::GetRHI();
				SetGraphicsPipelineState(RHICmdList, PSOInit, 0);

				SetShaderParameters(RHICmdList, VS, VS.GetVertexShader(), *PassParams);
				SetShaderParameters(RHICmdList, PS, PS.GetPixelShader(), *PassParams);
				RHICmdList.SetStreamSource(0, PositionVB, 0);
				RHICmdList.DrawIndexedPrimitive(IndexBuf,  0,  0,
					NumVerts,  0, NumPrims,  1);
			});
		}
	}

	if (bAnyDrawn && SuperSample > 1)
	{
		AddUnrealCanvasAnnotationDownsamplePass(GraphBuilder, SuperSampledAOV, SuperSample, AnnTarget, Size, bCompositeOver);
	}
	return bAnyDrawn;
}

bool FUnrealCanvasGBufferCapture::EnqueueAnnotationReadback(FRDGBuilder& GraphBuilder, FRDGTexture* AnnTex, FIntPoint Size)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::EnqueueAnnotationReadback);
	const bool bFirstOrDone = (AnnotationSrcDims.load(std::memory_order_relaxed).X == 0)
	                        || (AnnotationReadback && AnnotationReadback->IsReady());
	if (!bFirstOrDone)
	{
		return false;
	}

	if (!DrainReadback(AnnotationReadback, AnnotationSrcDims, bAnnotationRawPending, AnnotationRawMutex,
			PendingAnnotationRaw, PendingAnnotationW, PendingAnnotationH, PendingAnnotationRowPitch, bDiscardAnnotationPending))
	{
		return false;
	}

	EnsureReadbackAndEnqueue(GraphBuilder, AnnotationReadback, AnnotationSrcDims,
		Size, TEXT("UnrealCanvasAnnotationReadback"), AnnTex);
	return true;
}

bool FUnrealCanvasGBufferCapture::EnqueueOfflineAnnotationReadback(FRDGBuilder& GraphBuilder, FRDGTexture* AnnTex, FIntPoint Size)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::EnqueueOfflineAnnotationReadback);
	static uint64 LastAnnEnqueueFrame = MAX_uint64;
	return EnqueueOfflineReadbackShared(GraphBuilder, AnnTex, Size,
		GOfflineAnnReadback, GOfflineAnnDims, LastAnnEnqueueFrame,
		TEXT("UnrealCanvasOfflineAnnReadback"));
}

bool FUnrealCanvasGBufferCapture::EnqueueOfflineMatteReadback(FRDGBuilder& GraphBuilder, FRDGTexture* MatteTex, FIntPoint Size)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::EnqueueOfflineMatteReadback);
	static uint64 LastMatteEnqueueFrame = MAX_uint64;
	return EnqueueOfflineReadbackShared(GraphBuilder, MatteTex, Size,
		GOfflineMatteReadback, GOfflineMatteDims, LastMatteEnqueueFrame,
		TEXT("UnrealCanvasOfflineMatteReadback"));
}

bool FUnrealCanvasGBufferCapture::TryConsumeOfflineAnnotation(TArray<FColor>& OutColor, FIntPoint& OutSize)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::TryConsumeOfflineAnnotation);
	return TryConsumeOfflineReadbackShared(OutColor, OutSize, GOfflineAnnReadback, GOfflineAnnDims);
}

bool FUnrealCanvasGBufferCapture::TryConsumeOfflineMatte(TArray<FColor>& OutColor, FIntPoint& OutSize)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::TryConsumeOfflineMatte);
	return TryConsumeOfflineReadbackShared(OutColor, OutSize, GOfflineMatteReadback, GOfflineMatteDims);
}

void FUnrealCanvasGBufferCapture::ReleaseOfflineStatics()
{
	if (!GIsRHIInitialized)
	{
		return;
	}
	ENQUEUE_RENDER_COMMAND(UnrealCanvasReleaseOfflineStatics)(
		[](FRHICommandListImmediate&)
		{
			GOfflineAnnReadback.Reset();
			GOfflineMatteReadback.Reset();
			GAnnotationPositionDecl.SafeRelease();
		});
	FlushRenderingCommands();
}

bool FUnrealCanvasGBufferCapture::TryConsumeColor(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight, int32 , int32 )
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::TryConsumeColor);
	return ConsumePending(bCaptureColor, bColorRawPending, ColorRawMutex,
		ColorConsumeScratch, PendingColorRaw,
		PendingColorW, PendingColorH, PendingColorRowPitch,
		OutRgba, OutWidth, OutHeight, &ColorCameras);
}

bool FUnrealCanvasGBufferCapture::TryGetConsumedColorCamera(FUnrealCanvasViewCamera& OutCamera)
{
	FScopeLock Lock(&ColorRawMutex);
	if (!ColorCameras.bHasConsumed)
	{
		return false;
	}
	OutCamera = ColorCameras.Consumed;
	return true;
}

bool FUnrealCanvasGBufferCapture::TryConsumeAnnotation(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::TryConsumeAnnotation);
	return ConsumePending(bCaptureAnnotations, bAnnotationRawPending, AnnotationRawMutex,
		AnnotationConsumeScratch, PendingAnnotationRaw,
		PendingAnnotationW, PendingAnnotationH, PendingAnnotationRowPitch,
		OutRgba, OutWidth, OutHeight);
}

bool FUnrealCanvasGBufferCapture::TryConsumeDepth(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::TryConsumeDepth);
	return ConsumePending(bCaptureDepth, bDepthRawPending, DepthRawMutex,
		DepthConsumeScratch, PendingDepthRaw,
		PendingDepthW, PendingDepthH, PendingDepthRowPitch,
		OutRgba, OutWidth, OutHeight);
}

bool FUnrealCanvasGBufferCapture::TryConsumeNormal(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::TryConsumeNormal);
	return ConsumePending(bCaptureNormal, bNormalRawPending, NormalRawMutex,
		NormalConsumeScratch, PendingNormalRaw,
		PendingNormalW, PendingNormalH, PendingNormalRowPitch,
		OutRgba, OutWidth, OutHeight);
}

void FUnrealCanvasGBufferCapture::SetStencilColorMap(const TArray<FUnrealCanvasStencilColorEntry>& InColorMap)
{
	FScopeLock Lock(&ColorMapMutex);
	StencilColorMap = InColorMap;
}

void FUnrealCanvasGBufferCapture::SetAnnotationColorMap(const TArray<FUnrealCanvasStencilColorEntry>& InColorMap)
{
	{
		FScopeLock Lock(&ColorMapMutex);
		AnnotationColorMap = InColorMap;
	}
	bHasAnnotationOverlay.store(InColorMap.Num() > 0, std::memory_order_relaxed);
}

bool FUnrealCanvasGBufferCapture::TryConsumeMatte(TArray<uint8>& OutRgba, int32& OutWidth, int32& OutHeight)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UnrealCanvas::TryConsumeMatte);
	// Gate is bCaptureStencil (there is no bCaptureMatte); pending is bMatteRawPending.
	return ConsumePending(bCaptureStencil, bMatteRawPending, MatteRawMutex,
		MatteConsumeScratch, PendingMatteRaw,
		PendingMatteW, PendingMatteH, PendingMatteRowPitch,
		OutRgba, OutWidth, OutHeight);
}
