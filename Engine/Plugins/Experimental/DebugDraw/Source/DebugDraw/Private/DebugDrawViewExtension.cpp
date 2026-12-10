// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DebugDrawViewExtension.h"

// Macro comes from DebugDrawViewExtension.h. When off, nothing below compiles into the target - no render/shader
// includes, no view extension, no shader types. (The shaders still cook: the cook commandlet runs WITH_EDITOR, where the macro is on.)
#if UE_DEBUG_RENDERING_ENABLED

#include "Algo/Sort.h"
#include "CommonRenderResources.h"
#include "DataDrivenShaderPlatformInfo.h"
#include "DebugDrawCVarNames.h"
#include "DebugDrawInternal.h"
#include "Engine/EngineTypes.h"
#include "FXRenderingUtils.h"
#include "GlobalShader.h"
#include "Misc/MemStack.h"
#include "PipelineStateCache.h"
#include "PixelShaderUtils.h"
#include "PooledRenderTarget.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RHIStaticStates.h"
#include "RHIStrings.h"
#include "SceneInterface.h"
#include "SceneRenderTargetParameters.h"
#include "SceneTexturesConfig.h"
#include "SceneView.h"
#include "ScreenPass.h"
#include "ShaderParameterStruct.h"
#include "Textures/SlateShaderResource.h"

namespace UE::DebugDraw::Private
{
	//------------------------------------------------------------------------------------------
	// Shader parameter structs

	// Projection uniforms use the engine's PreViewTranslation / TranslatedWorldToClip pattern (SceneView.h:401, FViewMatrices::GetTranslatedWorldToClip).
	// Per-vertex we compute TranslatedPos = WorldPos + PreViewTranslation in the shader, then project.
	// This catastrophic-cancellation in float keeps the projected-position precision tied to the camera-relative offset rather than the absolute world coordinate,
	// which is what scene rendering does and is what avoids the ground-flush clipping that absolute WorldToClip produces on maps with the camera far from world origin.
	BEGIN_SHADER_PARAMETER_STRUCT(FDebugDrawLineParameters,)
		// 'LineDataBuffer' / 'TriangleDataBuffer' to match the .usf rename:
		// PSSL (PS5) treats Line / Triangle as reserved geometry-shader primitive keywords and rejects identifiers like 'LineBuffer'. See DebugDrawLine.usf.
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FGpuLine>, LineDataBuffer)
		SHADER_PARAMETER(FMatrix44f, TranslatedWorldToClip)
		SHADER_PARAMETER(FVector3f, PreViewTranslation)
		SHADER_PARAMETER(FVector2f, ViewportSizePx)
		SHADER_PARAMETER(float, NearClippingDistance)
		SHADER_PARAMETER(uint32, LineCount)
		// Orthographic views have clip.w == 1 for every vertex, so the shader must skip the near-plane W clip for them; see MainVS in DebugDrawLine.usf.
		SHADER_PARAMETER(uint32, bIsPerspectiveProjection)
		// Orthographic thick lines billboard around this axis instead of toward the camera position.
		SHADER_PARAMETER(FVector3f, ViewForward)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	BEGIN_SHADER_PARAMETER_STRUCT(FDebugDrawTriangleParameters,)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FGpuTriangle>, TriangleDataBuffer)
		SHADER_PARAMETER(FMatrix44f, TranslatedWorldToClip)
		SHADER_PARAMETER(FVector3f, PreViewTranslation)
		SHADER_PARAMETER(uint32, TriangleCount)
		// Face-normal fake-light shading strength applied in the triangle PS (DebugDrawTriangle.usf).
		// 0 = no lighting (flat unlit), 0.3 = default.
		SHADER_PARAMETER(float, FakeLightingAmplitude)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	BEGIN_SHADER_PARAMETER_STRUCT(FDebugDrawTextParameters,)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FGpuTextGlyph>, TextGlyphBuffer)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, AtlasTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, AtlasSampler)
		SHADER_PARAMETER(FMatrix44f, TranslatedWorldToClip)
		SHADER_PARAMETER(FVector3f, PreViewTranslation)
		SHADER_PARAMETER(FVector2f, ViewportSizePx)
		SHADER_PARAMETER(FVector2f, AtlasPageSizePx)
		SHADER_PARAMETER(uint32, FirstGlyphIndex)
		SHADER_PARAMETER(uint32, GlyphCount)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	BEGIN_SHADER_PARAMETER_STRUCT(FCopySceneDepthParameters,)
		// SourcePixelScale + SourcePixelBias map our destination pixel (SV_Position.xy in dest space) to a texel coordinate in the SceneDepth buffer, accounting for dynamic resolution / TSR
		// where the scene was rasterized into a sub-rect of the SceneDepth buffer (e.g. 1622x691 inside a 2272x968 texture) while our copy target is at full output resolution.
		// Using integer Texture.Load avoids needing the SceneDepth buffer extent (which is only available via private renderer headers).
		SHADER_PARAMETER(FVector2f, SourcePixelScale)
		SHADER_PARAMETER(FVector2f, SourcePixelBias)
		SHADER_PARAMETER_RDG_UNIFORM_BUFFER(FSceneTextureUniformParameters, SceneTextures)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()

	//------------------------------------------------------------------------------------------
	// Shaders

	class FDebugDrawLineVS : public FGlobalShader
	{
	public:
		DECLARE_GLOBAL_SHADER(FDebugDrawLineVS);
		SHADER_USE_PARAMETER_STRUCT(FDebugDrawLineVS, FGlobalShader);
		using FParameters = FDebugDrawLineParameters;

		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
		{
			return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
		}
	};

	class FDebugDrawLinePS : public FGlobalShader
	{
	public:
		DECLARE_GLOBAL_SHADER(FDebugDrawLinePS);
		SHADER_USE_PARAMETER_STRUCT(FDebugDrawLinePS, FGlobalShader);
		using FParameters = FDebugDrawLineParameters;

		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
		{
			return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
		}
	};

	class FDebugDrawTriangleVS : public FGlobalShader
	{
	public:
		DECLARE_GLOBAL_SHADER(FDebugDrawTriangleVS);
		SHADER_USE_PARAMETER_STRUCT(FDebugDrawTriangleVS, FGlobalShader);
		using FParameters = FDebugDrawTriangleParameters;

		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
		{
			return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
		}
	};

	class FDebugDrawTrianglePS : public FGlobalShader
	{
	public:
		DECLARE_GLOBAL_SHADER(FDebugDrawTrianglePS);
		SHADER_USE_PARAMETER_STRUCT(FDebugDrawTrianglePS, FGlobalShader);
		using FParameters = FDebugDrawTriangleParameters;

		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
		{
			return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
		}
	};

	class FDebugDrawTextVS : public FGlobalShader
	{
	public:
		DECLARE_GLOBAL_SHADER(FDebugDrawTextVS);
		SHADER_USE_PARAMETER_STRUCT(FDebugDrawTextVS, FGlobalShader);
		using FParameters = FDebugDrawTextParameters;

		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
		{
			return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
		}
	};

	class FDebugDrawTextPS : public FGlobalShader
	{
	public:
		DECLARE_GLOBAL_SHADER(FDebugDrawTextPS);
		SHADER_USE_PARAMETER_STRUCT(FDebugDrawTextPS, FGlobalShader);
		using FParameters = FDebugDrawTextParameters;

		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
		{
			return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
		}
	};

	class FCopySceneDepthPS : public FGlobalShader
	{
	public:
		DECLARE_GLOBAL_SHADER(FCopySceneDepthPS);
		SHADER_USE_PARAMETER_STRUCT(FCopySceneDepthPS, FGlobalShader);
		using FParameters = FCopySceneDepthParameters;

		static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
		{
			return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
		}
	};

	IMPLEMENT_GLOBAL_SHADER(FDebugDrawLineVS,     "/Plugin/DebugDraw/Private/DebugDraw/DebugDrawLine.usf",           "MainVS", SF_Vertex);
	IMPLEMENT_GLOBAL_SHADER(FDebugDrawLinePS,     "/Plugin/DebugDraw/Private/DebugDraw/DebugDrawLine.usf",           "MainPS", SF_Pixel);
	IMPLEMENT_GLOBAL_SHADER(FDebugDrawTriangleVS, "/Plugin/DebugDraw/Private/DebugDraw/DebugDrawTriangle.usf",       "MainVS", SF_Vertex);
	IMPLEMENT_GLOBAL_SHADER(FDebugDrawTrianglePS, "/Plugin/DebugDraw/Private/DebugDraw/DebugDrawTriangle.usf",       "MainPS", SF_Pixel);
	IMPLEMENT_GLOBAL_SHADER(FDebugDrawTextVS,     "/Plugin/DebugDraw/Private/DebugDraw/DebugDrawText.usf",           "MainVS", SF_Vertex);
	IMPLEMENT_GLOBAL_SHADER(FDebugDrawTextPS,     "/Plugin/DebugDraw/Private/DebugDraw/DebugDrawText.usf",           "MainPS", SF_Pixel);
	IMPLEMENT_GLOBAL_SHADER(FCopySceneDepthPS,    "/Plugin/DebugDraw/Private/DebugDraw/DebugDrawCopySceneDepth.usf", "MainPS", SF_Pixel);

	//------------------------------------------------------------------------------------------
	// Helpers

	// All trace scopes / counters in this file use the DbgDraw_ keyword so the entire pipeline is easier to A/B.
	// Convention: DbgDraw_<Component>_<Operation>[_RT].
	// _RT suffix marks scopes exclusively on the render thread.
	static FRDGBufferRef UploadLineBuffer(FRDGBuilder& GraphBuilder, const TArrayView<const FGpuLine> Lines)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_ViewExtension_UploadLineBuffer_RT);
		const int32 Count = Lines.Num();
		const FRDGBufferRef Buffer = CreateStructuredBuffer(
			GraphBuilder,
			TEXT("DebugDraw.Lines"),
			sizeof(FGpuLine),
			Count,
			Lines.GetData(),
			Count * sizeof(FGpuLine));
		return Buffer;
	}

	static FRDGBufferRef UploadTriangleBuffer(FRDGBuilder& GraphBuilder, const TArrayView<const FGpuTriangle> Triangles)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_ViewExtension_UploadTriangleBuffer_RT);
		const int32 Count = Triangles.Num();
		const FRDGBufferRef Buffer = CreateStructuredBuffer(
			GraphBuilder,
			TEXT("DebugDraw.Triangles"),
			sizeof(FGpuTriangle),
			Count,
			Triangles.GetData(),
			Count * sizeof(FGpuTriangle));
		return Buffer;
	}

	static bool IsViewAllowed(const FSceneView& InView)
	{
		const FSceneViewFamily* Family = InView.Family;
		if (!Family || !Family->RenderTarget)
		{
			return false;
		}
		if (InView.bIsSceneCapture || InView.bIsReflectionCapture || InView.bIsPlanarReflection)
		{
			return false;
		}
		return true;
	}

	// Family-level capture gate applied by PostRenderViewFamily_RenderThread. Checks the per-view capture flags AND the family's SceneCaptureSource:
	// captures that rebuild views (e.g. Show Mesh Edges) drop the flags, leaving the source as the only discriminator.
	// Blocklist data-capture sources rather than allowlisting final color: nDisplay uses SCS_SceneColorHDR for real
	// display families (postprocess disabled or lightcard mode) that must keep debug draws.
	static bool IsFamilyAllowed(const FSceneViewFamily& Family)
	{
		for (const FSceneView* View : Family.Views)
		{
			if (View != nullptr && (View->bIsSceneCapture || View->bIsReflectionCapture || View->bIsPlanarReflection))
			{
				return false;
			}
		}
		switch (Family.SceneCaptureSource)
		{
		case SCS_SceneColorSceneDepth:
		case SCS_SceneDepth:
		case SCS_DeviceDepth:
		case SCS_Normal:
		case SCS_BaseColor:
			return false;
		default:
			return true;
		}
	}

	// Per-frame back-to-front sort of WD-Translucent primitives.
	// Without this, two overlapping translucents render in submission order and the second one paints over the first
	// - so a sphere submitted before a box always appears 'behind' the box even when geometrically in front of it.
	// WD-Opaque skips this (depth-write occludes) and AOT skips this (no depth at all).
	static int32 GSortTranslucent = 1;
	static FAutoConsoleVariableRef CVarSortTranslucent(
		CVarNames::SortTranslucent,
		GSortTranslucent,
		TEXT("Sort WorldDepth-Translucent triangles and lines back-to-front by camera distance before drawing.\n")
		TEXT("   1 = sort (default, correct alpha-blend order).\n")
		TEXT("   0 = preserve submission order (faster, but overlapping translucents will paint in submission order regardless of depth)."),
		ECVF_Default);

	// Triangle PS face-normal fake-lighting amplitude. The triangle shader computes:
	//   ShadingFactor = FakeLighting * Amplitude + (1 - Amplitude)
	// so Amplitude == 0 disables shading (ShadingFactor stays at 1.0 = unlit flat), Amplitude == 1 applies full Lambert-style attenuation.
	// Default 0.3 keeps the readability win of normal-driven shading on Solid* shapes.
	// Use TAutoConsoleVariable (not FAutoConsoleVariableRef) so the RT-side IssueTrianglePass path can call GetValueOnRenderThread()
	// and inherit the engine-managed game-thread -> render-thread publish, avoiding the race that a FAutoConsoleVariableRef binding would create.
	static TAutoConsoleVariable<float> CVarFakeLightingAmplitude(
		CVarNames::FakeLightingAmplitude,
		0.3f,
		TEXT("Strength of the face-normal fake-lighting term applied to solid (triangle) primitives by the DebugDraw shader pipeline.\n")
		TEXT("   0 = flat unlit.\n")
		TEXT("   0.3 = default (current readability bake).\n")
		TEXT("   1 = full Lambert-style attenuation [0..1] across the face normals.\n")
		TEXT("Affects Mesh / SolidPlane and Solid* (sphere, box, cylinder, capsule, cone) draw paths."),
		ECVF_Default);

	// Add the full-screen pass that copies SceneDepth into our local FrameDepthTexture_RT.
	// Centralized so PostRenderViewFamily and the per-view diagnostic path share one implementation.
	// Caller is responsible for having allocated DepthTarget already.
	//
	// Pixel scale/bias derivation: the scene was rasterized into View.ViewRect (e.g. (0,0)-(1622, 691) under TSR or DRS) inside a SceneDepth texture.
	// Our depth target is at FSceneViewFamily output extent (e.g. 2265x964).
	// For each destination pixel SV_Position.xy in [0.5..Extent-0.5], the corresponding source texel is:
	//   source_pixel = ViewRect.Min + SV_Position.xy * (ViewRect.Size / DestExtent)
	// The shader uses Texture.Load with integer coords so we don't need the source-buffer extent.
	static void AddCopySceneDepthPass(
		FRDGBuilder& GraphBuilder,
		const FRDGTextureRef DepthTarget,
		const FSceneView& View,
		const ERHIFeatureLevel::Type FeatureLevel)
	{
		const FIntPoint Extent = DepthTarget->Desc.Extent;
		// FSceneView::UnscaledViewRect is the display rect (output resolution).
		// The actual render rect (post-DRS / post-TSR, e.g. 1622x691) lives on the renderer-private FViewInfo and is exposed publicly via FXRenderingUtils::GetRawViewRectUnsafe.
		const FIntRect ViewRect = FXRenderingUtils::GetRawViewRectUnsafe(View);

		FCopySceneDepthParameters* CopyParameters = GraphBuilder.AllocParameters<FCopySceneDepthParameters>();
		CopyParameters->SourcePixelScale = FVector2f(
			static_cast<float>(ViewRect.Width()) / static_cast<float>(Extent.X),
			static_cast<float>(ViewRect.Height()) / static_cast<float>(Extent.Y));
		CopyParameters->SourcePixelBias = FVector2f(
			static_cast<float>(ViewRect.Min.X),
			static_cast<float>(ViewRect.Min.Y));
		const TConstStridedView<FSceneView> ViewStrided = MakeConstStridedView<FSceneView>((int32)sizeof(FSceneView), &View, 1);
		CopyParameters->SceneTextures = FXRenderingUtils::GetOrCreateSceneTextureUniformBuffer(
			GraphBuilder, ViewStrided, FeatureLevel, ESceneTextureSetupMode::SceneDepth);
		CopyParameters->RenderTargets.DepthStencil = FDepthStencilBinding(
			DepthTarget,
			ERenderTargetLoadAction::EClear,
			ERenderTargetLoadAction::ENoAction,
			FExclusiveDepthStencil::DepthWrite_StencilNop);

		const FGlobalShaderMap* GlobalShaderMap = GetGlobalShaderMap(FeatureLevel);
		const TShaderMapRef<FCopySceneDepthPS> CopyPS(GlobalShaderMap);

		FPixelShaderUtils::AddFullscreenPass(
			GraphBuilder,
			GlobalShaderMap,
			RDG_EVENT_NAME("DebugDraw.CopySceneDepth(%dx%d view=%dx%d)",
				Extent.X, Extent.Y,
				ViewRect.Width(), ViewRect.Height()),
			CopyPS,
			CopyParameters,
			FIntRect(FIntPoint::ZeroValue, Extent),
			/* BlendState  */ nullptr,
			/* RasterizerState */ nullptr,
			/* DepthStencilState */ TStaticDepthStencilState<true, CF_Always>::GetRHI());
	}

	static void SortTrianglesByCameraDistance(TArrayView<FGpuTriangle> Triangles, const FVector& ViewOrigin)
	{
		// Sort key = squared distance from camera to triangle centroid; descending so farther triangles draw first and closer ones alpha-blend over them.
		// Per-triangle granularity works fine for non-intersecting closed shapes (all triangles cluster at the shape's own depth range).
		// Intersecting translucents may show z-fighting at the intersection.
		const FVector3f ViewOriginF = FVector3f(ViewOrigin);
		Algo::Sort(Triangles, [ViewOriginF](const FGpuTriangle& A, const FGpuTriangle& B)
		{
			const FVector3f CenterA = (A.V0 + A.V1 + A.V2) * (1.0f / 3.0f);
			const FVector3f CenterB = (B.V0 + B.V1 + B.V2) * (1.0f / 3.0f);
			return FVector3f::DistSquared(CenterA, ViewOriginF) > FVector3f::DistSquared(CenterB, ViewOriginF);
		});
	}

	static void SortLinesByCameraDistance(TArrayView<FGpuLine> Lines, const FVector& ViewOrigin)
	{
		const FVector3f ViewOriginF = FVector3f(ViewOrigin);
		Algo::Sort(Lines, [ViewOriginF](const FGpuLine& A, const FGpuLine& B)
		{
			const FVector3f CenterA = (A.Start + A.End) * 0.5f;
			const FVector3f CenterB = (B.Start + B.End) * 0.5f;
			return FVector3f::DistSquared(CenterA, ViewOriginF) > FVector3f::DistSquared(CenterB, ViewOriginF);
		});
	}

	// Index sort for text glyph records. Drops the per-swap cost from 56 B (full record) to 4 B (int32 index).
	// The caller then scatters records into the upload buffer in sorted order via a linear pass.
	template <typename Comparator>
	static void IndexSortGlyphs(
		TConstArrayView<FGpuTextGlyph> Glyphs,
		TArray<int32, TMemStackAllocator<>>& OutIndices,
		Comparator&& Predicate)
	{
		const int32 Count = Glyphs.Num();
		OutIndices.SetNumUninitialized(Count);
		for (int32 i = 0; i < Count; ++i)
		{
			OutIndices[i] = i;
		}
		Algo::Sort(OutIndices, MoveTemp(Predicate));
	}
}

using namespace UE::DebugDraw::Private;

static_assert(FDebugDrawViewExtension::NumTiers == static_cast<int32>(EPoolTier::Count),
	"FDebugDrawViewExtension::NumTiers must match EPoolTier::Count.");

//------------------------------------------------------------------------------------------
// FDebugDrawViewExtension

FDebugDrawViewExtension::FDebugDrawViewExtension(const FAutoRegister& AutoReg)
	: FSceneViewExtensionBase(AutoReg)
{
}

bool FDebugDrawViewExtension::IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const
{
	// A null Scene carries no feature level to test; PostRenderViewFamily_RenderThread re-checks, and a family with no Scene
	// reports GMaxRHIFeatureLevel rather than letting an unsupported level through.
	return Context.Scene == nullptr || AreShadersSupported(Context.Scene->GetFeatureLevel());
}

void FDebugDrawViewExtension::PostRenderViewFamily_RenderThread(FRDGBuilder& GraphBuilder, FSceneViewFamily& InViewFamily)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_ViewExtension_PostRenderViewFamily_RT);

	for (int32 TierIdx = 0; TierIdx < NumTiers; ++TierIdx)
	{
		FrameLineBuffer_RT[TierIdx] = nullptr;
		FrameTriangleBuffer_RT[TierIdx] = nullptr;
		FrameTextGlyphBuffer_RT[TierIdx] = nullptr;
		FrameLineCount_RT[TierIdx] = 0;
		FrameTriangleCount_RT[TierIdx] = 0;
		FrameTextRanges_RT[TierIdx].Reset();
	}
	FrameTargetTexture_RT = nullptr;
	FrameDepthTexture_RT = nullptr;
	FrameAtlasPageTextures_RT.Reset();
	bAnyAtlasPageValid_RT = false;

	// Must bail after the reset above, not before: the Frame*_RT references belong to the previous builder and must not survive into this family.
	// Leaving FrameTargetTexture_RT null also returns PostRenderView_RenderThread through its own check, covering the line / triangle / text passes.
	const ERHIFeatureLevel::Type FeatureLevel = InViewFamily.GetFeatureLevel();
	if (!AreShadersSupported(FeatureLevel))
	{
		static bool bWarnedUnsupportedFeatureLevel = false;
		if (!bWarnedUnsupportedFeatureLevel)
		{
			bWarnedUnsupportedFeatureLevel = true;
			FString FeatureLevelName;
			GetFeatureLevelName(FeatureLevel, FeatureLevelName);
			UE_LOGF(LogDebugDraw, Log, "%hs: feature level %ls cannot run the DebugDraw shaders; shapes submitted to this view family are dropped.",
				__FUNCTION__, *FeatureLevelName);
		}
		return;
	}

	// Load-bearing for data-capture families: their rebuilt views carry no capture flags, so IsViewAllowed alone would let them draw. See IsFamilyAllowed.
	if (!IsFamilyAllowed(InViewFamily))
	{
		return;
	}

	const FFrameData_RT& FrameData = GetFrameData_RT();
	// FrameData persists across multiple PostRenderViewFamily calls within one frame so multi-window / multi-view-family rendering all sees the same data.
	// Each call still re-uploads to its own RDG builder because RDG buffers do not survive across builds.

	bool bAnyPrimitives = false;
	bool bAnyWorldDepth = false;
	bool bAnyTextGlyphs = false;
	for (int32 TierIdx = 0; TierIdx < NumTiers; ++TierIdx)
	{
		if (FrameData.Lines[TierIdx].Num() > 0 || FrameData.Triangles[TierIdx].Num() > 0)
		{
			bAnyPrimitives = true;
			if (TierIdx == static_cast<int32>(EPoolTier::WorldDepthOpaque) || TierIdx == static_cast<int32>(EPoolTier::WorldDepthTranslucent))
			{
				bAnyWorldDepth = true;
			}
		}
		if (FrameData.TextGlyphs[TierIdx].Num() > 0)
		{
			bAnyPrimitives = true;
			bAnyTextGlyphs = true;
			if (TierIdx == static_cast<int32>(EPoolTier::WorldDepthOpaque) || TierIdx == static_cast<int32>(EPoolTier::WorldDepthTranslucent))
			{
				bAnyWorldDepth = true;
			}
		}
	}

	// Publish the view-proj matrix + view origin + active view count for the next frame's GT submission-side
	// frustum / distance culls. Single-writer (this method runs serially per family on the render thread).
	//
	// For stereo view families InViewFamily.Views[0] is the left eye, not the camera origin.
	// Today this is benign because IsInFrustum / distance culls bypass themselves whenever ActiveViewCount > 1 (the multi-view branch returns "visible for all").
	// If a future consumer of the published origin starts treating it as the camera position in a stereo / split-screen context, expect a left-eye-biased anchor
	// and pick a different view source (e.g. ViewFamily.GetSceneViewExtensionContext.) at that point.
	{
		FMatrix44f ViewProjMatrix = FMatrix44f::Identity;
		FVector3f ViewOrigin = FVector3f::ZeroVector;
		if (InViewFamily.Views.Num() > 0 && InViewFamily.Views[0])
		{
			ViewProjMatrix = FMatrix44f(InViewFamily.Views[0]->ViewMatrices.GetWorldToClip());
			ViewOrigin = FVector3f(InViewFamily.Views[0]->ViewMatrices.GetViewOrigin());
		}
		PublishViewProj_RT(ViewProjMatrix, ViewOrigin, InViewFamily.Views.Num());
	}

	if (!bAnyPrimitives)
	{
		return;
	}

	FrameTargetTexture_RT = TryCreateViewFamilyTexture(GraphBuilder, InViewFamily);
	if (!FrameTargetTexture_RT)
	{
		return;
	}
	// Every pass below (shaders, PSOs, the scene-depth copy) is single-sample and cannot bind a multisampled target, so reject it here.
	// This guard is load-bearing, not merely defensive:
	// IsFamilyAllowed admits nDisplay display families (which can render into MSAA targets) without any per-view capture flag to catch them.
	if (FrameTargetTexture_RT->Desc.NumSamples > 1)
	{
		FrameTargetTexture_RT = nullptr;
		return;
	}

	// Sort key for WD-Translucent uses the primary view's origin.
	// Multi-view families (split-screen, editor viewport with asset preview) with vastly different camera positions will see slightly out-of-order overlaps
	// for non-primary views; acceptable trade-off for a debug pipeline.
	// AOT and WD-Op preserve submission order.
	// Emit a one-shot warning so users seeing wrong alpha-blend ordering know what they're looking at.
	FVector PrimaryViewOrigin = FVector::ZeroVector;
	if (InViewFamily.Views.Num() > 0 && InViewFamily.Views[0])
	{
		PrimaryViewOrigin = InViewFamily.Views[0]->ViewMatrices.GetViewOrigin();
	}
	const bool bSortTranslucent = (GSortTranslucent != 0);
	if (bSortTranslucent && InViewFamily.Views.Num() > 1)
	{
		static bool bWarnedMultiView = false;
		if (!bWarnedMultiView)
		{
			bWarnedMultiView = true;
			UE_LOGF(LogDebugDraw, Warning, "%hs: multi-view family detected (%d views); WD-Translucent shapes are sorted against the primary view's origin only."
				" Non-primary views may see out-of-order overlaps. Set UE.DebugDraw.SortTranslucent 0 to disable sorting.",
				__FUNCTION__, InViewFamily.Views.Num());
		}
	}

	// Per-family RT state (FrameLineBuffer_RT, FrameTriangleBuffer_RT, FrameLineCount_RT, FrameTriangleCount_RT, FrameTargetTexture_RT, FrameDepthTexture_RT)
	// is overwritten on every PostRenderViewFamily_RenderThread call.
	// RDG buffer lifetime is fine because the per-pass parameter blocks (see further down) capture the FRDGBuffer pointers up front; the lambdas do not read these members.
	// The hazard is interleaved RDG builders: if the renderer kicks two view families through different builders concurrently and our PostRenderView_RenderThread fires
	// for the first while PostRenderViewFamily_RenderThread is still mutating these for the second, View A would draw with Family B's state.
	// In practice the renderer issues family setup -> per-view passes -> next family in order on the render thread, so this does not happen today.

	// Scratch lives on FMemStack: avoids a regular-heap copy of up to ~32 MB lines + ~12 MB triangles
	// per family per frame (default pool budget) just to feed the back-to-front sort.
	// FMemStack is render-thread-safe; FMemMark drops everything allocated under it on scope exit.
	FMemMark MemMark(FMemStack::Get());

	for (int32 TierIdx = 0; TierIdx < NumTiers; ++TierIdx)
	{
		const TArray<FGpuLine>& Lines = FrameData.Lines[TierIdx];
		if (Lines.Num() > 0)
		{
			if (bSortTranslucent && TierIdx == static_cast<int32>(EPoolTier::WorldDepthTranslucent))
			{
				TArray<FGpuLine, TMemStackAllocator<>> SortedLines(Lines);
				SortLinesByCameraDistance(SortedLines, PrimaryViewOrigin);
				FrameLineBuffer_RT[TierIdx] = UploadLineBuffer(GraphBuilder, SortedLines);
			}
			else
			{
				FrameLineBuffer_RT[TierIdx] = UploadLineBuffer(GraphBuilder, Lines);
			}
			FrameLineCount_RT[TierIdx] = Lines.Num();
		}

		const TArray<FGpuTriangle>& Triangles = FrameData.Triangles[TierIdx];
		if (Triangles.Num() > 0)
		{
			if (bSortTranslucent && TierIdx == static_cast<int32>(EPoolTier::WorldDepthTranslucent))
			{
				TArray<FGpuTriangle, TMemStackAllocator<>> SortedTriangles(Triangles);
				SortTrianglesByCameraDistance(SortedTriangles, PrimaryViewOrigin);
				FrameTriangleBuffer_RT[TierIdx] = UploadTriangleBuffer(GraphBuilder, SortedTriangles);
			}
			else
			{
				FrameTriangleBuffer_RT[TierIdx] = UploadTriangleBuffer(GraphBuilder, Triangles);
			}
			FrameTriangleCount_RT[TierIdx] = Triangles.Num();
		}

		// Text glyphs. WD-Tr above the threshold sorts (DistSq desc, AtlasPage asc) for correct alpha blend + page-bind clustering;
		// everything else sorts by AtlasPage only. Index sort: 4 B per swap instead of 56 B.
		const TArray<FGpuTextGlyph>& Glyphs = FrameData.TextGlyphs[TierIdx];
		if (Glyphs.Num() > 0)
		{
			const int32 WdTrThreshold = GetTextWdTrSortThreshold();
			const bool bWdTrSort = bSortTranslucent
				&& TierIdx == static_cast<int32>(EPoolTier::WorldDepthTranslucent)
				&& Glyphs.Num() >= WdTrThreshold;

			TArray<int32, TMemStackAllocator<>> SortedIndices;
			if (bWdTrSort)
			{
				const FVector3f PrimaryViewOriginF(PrimaryViewOrigin);

				// Pre-cache DistSq so the comparator does an O(1) float load instead of recomputing per swap.
				TArray<float, TMemStackAllocator<>> DistSqCache;
				DistSqCache.SetNumUninitialized(Glyphs.Num());
				for (int32 i = 0; i < Glyphs.Num(); ++i)
				{
					DistSqCache[i] = FVector3f::DistSquared(Glyphs[i].AnchorWorld, PrimaryViewOriginF);
				}

				IndexSortGlyphs(Glyphs, SortedIndices,
					[&Glyphs, &DistSqCache](int32 IndexA, int32 IndexB)
					{
						const float DistSqA = DistSqCache[IndexA];
						const float DistSqB = DistSqCache[IndexB];
						if (DistSqA != DistSqB)
						{
							return DistSqA > DistSqB; // farther first
						}
						const uint8 PageA = Glyphs[IndexA].AtlasPage;
						const uint8 PageB = Glyphs[IndexB].AtlasPage;
						if (PageA != PageB)
						{
							return PageA < PageB; // tie-break: cluster page binds
						}
						return IndexA < IndexB; // deterministic final tie-break
					});
			}
			else
			{
				IndexSortGlyphs(Glyphs, SortedIndices,
					[&Glyphs](int32 IndexA, int32 IndexB)
					{
						const uint8 PageA = Glyphs[IndexA].AtlasPage;
						const uint8 PageB = Glyphs[IndexB].AtlasPage;
						if (PageA != PageB)
						{
							return PageA < PageB; // tie-break: cluster page binds
						}
						return IndexA < IndexB; // deterministic final tie-break
					});
			}

			// Scatter records into the upload buffer in sorted order.
			TArray<FGpuTextGlyph, TMemStackAllocator<>> SortedGlyphs;
			SortedGlyphs.SetNumUninitialized(Glyphs.Num());
			for (int32 i = 0; i < SortedIndices.Num(); ++i)
			{
				SortedGlyphs[i] = Glyphs[SortedIndices[i]];
			}

			FrameTextGlyphBuffer_RT[TierIdx] = CreateStructuredBuffer(
				GraphBuilder,
				TEXT("DebugDraw.TextGlyphs"),
				sizeof(FGpuTextGlyph),
				SortedGlyphs.Num(),
				SortedGlyphs.GetData(),
				SortedGlyphs.Num() * sizeof(FGpuTextGlyph));

			// Build per-page contiguous ranges. Each range becomes one DrawPrimitive call binding that page's atlas.
			uint8 CurrentPage = SortedGlyphs[0].AtlasPage;
			int32 RangeBase = 0;
			int32 RangeCount = 0;
			for (int32 i = 0; i < SortedGlyphs.Num(); ++i)
			{
				if (SortedGlyphs[i].AtlasPage != CurrentPage)
				{
					FrameTextRanges_RT[TierIdx].Add({ RangeBase, RangeCount, CurrentPage });
					CurrentPage = SortedGlyphs[i].AtlasPage;
					RangeBase = i;
					RangeCount = 0;
				}
				++RangeCount;
			}
			if (RangeCount > 0)
			{
				FrameTextRanges_RT[TierIdx].Add({ RangeBase, RangeCount, CurrentPage });
			}
		}
	}

	// Copy the bake-time FTextureRHIRef set into the per-frame raw-pointer array consumed by the per-range draws.
	// The RHI textures were uploaded by FontCache->UpdateCache() during the bake and are pinned by the module's
	// GPinnedAtlasPages strong refs for its lifetime, so the raw pointers stay valid even if Slate destroys its
	// FSlateShaderResource wrappers afterward.
	if (bAnyTextGlyphs)
	{
		const int32 NumPages = FrameData.TextAtlasPageTextures.Num();
		FrameAtlasPageTextures_RT.SetNum(NumPages);
		for (int32 i = 0; i < NumPages; ++i)
		{
			// Strong copy: keep the texture alive for the entire RT pass even if the next handoff reassigns
			// FrameData.TextAtlasPageTextures or ShutdownModule drops the module-side bake pins.
			FrameAtlasPageTextures_RT[i] = FrameData.TextAtlasPageTextures[i];
		}
		// Sentinel: any non-null page is enough to enable the text pass; per-range PerPageSizePx is computed at draw time.
		for (const FTextureRHIRef& PageTex : FrameAtlasPageTextures_RT)
		{
			if (PageTex.IsValid())
			{
				bAnyAtlasPageValid_RT = true;
				break;
			}
		}
	}

	// WorldDepth tier needs a depth attachment for hardware depth test + write so debug primitives occlude each other correctly.
	// Allocate a depth texture matching the color RT extent and seed it from scene depth via a fullscreen copy.
	// PostRenderView_RenderThread then binds this for the WD passes only.
	if (bAnyWorldDepth)
	{
		const FRDGTextureDesc ColorDesc = FrameTargetTexture_RT->Desc;
		const FRDGTextureDesc DepthDesc = FRDGTextureDesc::Create2D(
			ColorDesc.Extent,
			PF_DepthStencil,
			FClearValueBinding::DepthFar,
			TexCreate_DepthStencilTargetable | TexCreate_ShaderResource);
		FrameDepthTexture_RT = GraphBuilder.CreateTexture(DepthDesc, TEXT("DebugDraw.SceneDepthCopy"));

		// Per-view scene textures rather than the global GetSceneTextureExtracts().
		// The global is overwritten by whatever scene rendering happened LAST in this frame;
		// in a session with scene captures, reflection captures, thumbnail renders, or any secondary view family,
		// the global ends up holding depth from the wrong camera and our debug shapes get tested against a depth buffer from a different origin
		// (the user-visible "shapes occluded by phantom geometry" symptom).
		// UE::FXRenderingUtils::GetOrCreateSceneTextureUniformBuffer ties the depth to THIS view family's view,
		// so the depth attachment seeds correctly regardless of other render activity in the frame.
		const FSceneView* PrimaryView = InViewFamily.Views.Num() > 0 ? InViewFamily.Views[0] : nullptr;
		if (PrimaryView)
		{
			AddCopySceneDepthPass(GraphBuilder, FrameDepthTexture_RT, *PrimaryView, FeatureLevel);
		}
	}
}

void FDebugDrawViewExtension::PostRenderView_RenderThread(FRDGBuilder& GraphBuilder, FSceneView& InView)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_ViewExtension_PostRenderView_RT);

	const bool bViewAllowed = IsViewAllowed(InView);
	if (!FrameTargetTexture_RT || !bViewAllowed)
	{
		return;
	}

	bool bAnyPrimitives = false;
	for (int32 TierIdx = 0; TierIdx < NumTiers; ++TierIdx)
	{
		if (FrameLineCount_RT[TierIdx] > 0 || FrameTriangleCount_RT[TierIdx] > 0 || FrameTextRanges_RT[TierIdx].Num() > 0)
		{
			bAnyPrimitives = true;
			break;
		}
	}
	if (!bAnyPrimitives)
	{
		return;
	}

	FGlobalShaderMap* GlobalShaderMap = GetGlobalShaderMap(InView.GetFeatureLevel());
	// Strip the TAA jitter before projecting.
	// We render after temporal accumulation, so the final framebuffer is jitter-resolved;
	// using the jittered matrix would shift every line by sub-pixel amounts each frame and surface as visible jitter.
	FViewMatrices UnjitteredMatrices = InView.ViewMatrices;
	UnjitteredMatrices.HackRemoveTemporalAAProjectionJitter();
	// Use TranslatedWorldToClip + PreViewTranslation rather than absolute WorldToClip.
	// Per-vertex the shader subtracts PreViewTranslation (= -ViewOrigin) from each world position before projecting.
	// The catastrophic cancellation in single-precision float keeps the projected-z precision tied to the camera-relative offset rather than the absolute world coordinate
	// - which is what scene rendering does and what lets ground-flush debug shapes pass the depth test against scene depth without ULP-scale clipping on maps where the camera is far from world origin.
	// Matches FViewMatrices::GetTranslatedWorldToClip / GetPreViewTranslation (SceneView.h:401, 552).
	const FMatrix44f TranslatedWorldToClip(UnjitteredMatrices.GetTranslatedWorldToClip());
	const FVector3f PreViewTranslation(UnjitteredMatrices.GetPreViewTranslation());
	// UnscaledViewRect is in final/display pixel space, matching the post-upscale view family texture we bound as the render target.
	const FIntRect ViewRect = InView.UnscaledViewRect;
	const FVector2f ViewportSizePx(static_cast<float>(ViewRect.Width()), static_cast<float>(ViewRect.Height()));

	// Render order: WD-Opaque (test+write) -> WD-Translucent (test only) -> AOT (no depth).
	// Within WD-Opaque and AOT: triangles before lines, so line outlines overlay their fills.
	// Within WD-Translucent: lines BEFORE triangles, so user-submitted translucent wires get dimmed by the fill blending over them (matches the visual of an opaque wire behind a translucent foreground fill).
	// See the detailed comment block above the IssueTrianglePass / IssueLinePass calls for the full rationale.
	struct FTierRenderState
	{
		bool bAttachDepth; // bind FrameDepthTexture_RT as depth-stencil attachment
		bool bDepthTest; // CF_GreaterEqual (reverse-Z) when true, else CF_Always
		bool bDepthWrite; // depth-write enabled (only for fully-opaque WD primitives)
		bool bCullBackface; // triangle pass: cull back faces (CM_CW). Lines ignore this.
		const TCHAR* DebugTag;
	};

	// Back-face culling for both WorldDepth tiers.
	//
	// WD-Translucent: without culling, every pixel inside the silhouette receives an alpha blend from BOTH the front face AND the back face,
	// which compounds to ~75% saturation at alpha=0.5 instead of the expected 50%.
	//
	// WD-Opaque: the back-face fragment is naturally rejected by the depth test from outside the shape (back is farther = fails CF_GreaterEqual reverse-Z),
	//  but the fragment shader still runs before the depth test, wasting shader work that scales with shape coverage.
	// CM_CW elides the back-face fragment shader entirely, saving GPU on dense scenes (hundreds of solid capsules / spheres).
	// It also makes closed Solid* shapes invisible from inside (camera between front and back faces) instead of showing the inward-facing interior, which is what users expect from "I'm inside a debug box".
	// All Solid* helpers wind CCW outward by construction; user Triangle() / Mesh() callers with arbitrary winding should use MeshDoubleSided to opt in to both windings.
	//
	// AOT has no depth and CF_Always, so submission order alone determines visibility. CM_None keeps standalone "always visible" debug triangles visible from any angle regardless of submitted winding.
	auto GetTierState = [this](int32 TierIdx) -> FTierRenderState
	{
		switch (static_cast<EPoolTier>(TierIdx))
		{
		case EPoolTier::WorldDepthOpaque:
			return { /*bAttachDepth*/ FrameDepthTexture_RT != nullptr, /*bDepthTest*/ true, /*bDepthWrite*/ true, /*bCullBackface*/ true, TEXT("WD-Op") };
		case EPoolTier::WorldDepthTranslucent:
			return { /*bAttachDepth*/ FrameDepthTexture_RT != nullptr, /*bDepthTest*/ true, /*bDepthWrite*/ false, /*bCullBackface*/ true, TEXT("WD-Tr") };
		case EPoolTier::AlwaysOnTop:
		default:
			return { /*bAttachDepth*/ false, /*bDepthTest*/ false, /*bDepthWrite*/ false, /*bCullBackface*/ false, TEXT("AOT") };
		}
	};

	auto IssueTrianglePass = [this, &GraphBuilder, &TranslatedWorldToClip, &PreViewTranslation, &ViewRect, &GetTierState, GlobalShaderMap](const int32 TierIdx)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_ViewExtension_IssueTrianglePass_RT);
		const int32 TriangleCount = FrameTriangleCount_RT[TierIdx];
		if (TriangleCount <= 0 || FrameTriangleBuffer_RT[TierIdx] == nullptr)
		{
			return;
		}
		const FTierRenderState State = GetTierState(TierIdx);

		FDebugDrawTriangleParameters* Parameters = GraphBuilder.AllocParameters<FDebugDrawTriangleParameters>();
		Parameters->TriangleDataBuffer = GraphBuilder.CreateSRV(FrameTriangleBuffer_RT[TierIdx]);
		Parameters->TranslatedWorldToClip = TranslatedWorldToClip;
		Parameters->PreViewTranslation = PreViewTranslation;
		Parameters->TriangleCount = TriangleCount;
		Parameters->FakeLightingAmplitude = FMath::Clamp(CVarFakeLightingAmplitude.GetValueOnRenderThread(), 0.0f, 1.0f);
		Parameters->RenderTargets[0] = FRenderTargetBinding(FrameTargetTexture_RT, ERenderTargetLoadAction::ELoad);
		if (State.bAttachDepth)
		{
			Parameters->RenderTargets.DepthStencil = FDepthStencilBinding(
				FrameDepthTexture_RT,
				ERenderTargetLoadAction::ELoad,
				ERenderTargetLoadAction::ENoAction,
				State.bDepthWrite ? FExclusiveDepthStencil::DepthWrite_StencilNop : FExclusiveDepthStencil::DepthRead_StencilNop);
		}

		TShaderMapRef<FDebugDrawTriangleVS> VertexShader(GlobalShaderMap);
		TShaderMapRef<FDebugDrawTrianglePS> PixelShader(GlobalShaderMap);

		GraphBuilder.AddPass(
			RDG_EVENT_NAME("DebugDraw.Triangles[%s](%d)", State.DebugTag, TriangleCount),
			Parameters,
			ERDGPassFlags::Raster,
			[Parameters, VertexShader, PixelShader, TriangleCount, ViewRect, State](FRHICommandList& RHICmdList)
			{
				FGraphicsPipelineStateInitializer GraphicsPSOInit;
				RHICmdList.ApplyCachedRenderTargets(GraphicsPSOInit);
				GraphicsPSOInit.BlendState = TStaticBlendState<CW_RGB, BO_Add, BF_SourceAlpha, BF_InverseSourceAlpha>::GetRHI();
				GraphicsPSOInit.RasterizerState = State.bCullBackface
					? TStaticRasterizerState<FM_Solid, CM_CW>::GetRHI()
					: TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
				// 4 combinations: {test or always} x {write or no-write}.
				if (State.bDepthTest && State.bDepthWrite)
				{
					GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<true,  CF_GreaterEqual>::GetRHI();
				}
				else if (State.bDepthTest)
				{
					GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<false, CF_GreaterEqual>::GetRHI();
				}
				else
				{
					GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
				}
				GraphicsPSOInit.PrimitiveType = PT_TriangleList;
				GraphicsPSOInit.BoundShaderState.VertexDeclarationRHI = GEmptyVertexDeclaration.VertexDeclarationRHI;
				GraphicsPSOInit.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
				GraphicsPSOInit.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();

				SetGraphicsPipelineState(RHICmdList, GraphicsPSOInit, 0);
				SetShaderParameters(RHICmdList, VertexShader, VertexShader.GetVertexShader(), *Parameters);
				SetShaderParameters(RHICmdList, PixelShader, PixelShader.GetPixelShader(), *Parameters);

				RHICmdList.SetViewport(static_cast<float>(ViewRect.Min.X), static_cast<float>(ViewRect.Min.Y), 0.0f, static_cast<float>(ViewRect.Max.X), static_cast<float>(ViewRect.Max.Y), 1.0f);
				RHICmdList.DrawPrimitive(0, 1, TriangleCount);
			});
	};

	auto IssueLinePass = [this, &GraphBuilder, &TranslatedWorldToClip, &PreViewTranslation, &ViewportSizePx, &ViewRect, &GetTierState, &InView, GlobalShaderMap](const int32 TierIdx)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_ViewExtension_IssueLinePass_RT);
		const int32 LineCount = FrameLineCount_RT[TierIdx];
		if (LineCount <= 0 || FrameLineBuffer_RT[TierIdx] == nullptr)
		{
			return;
		}
		FTierRenderState State = GetTierState(TierIdx);
		// WD-Op lines write depth (per the FTierRenderState default).
		// Required so that opaque wires spatially in front of a translucent fill correctly occlude the fill at the wire pixel
		// - without this, the WD-Tr fill's depth test would always pass against scene depth
		// and the fill would alpha-blend over the wire regardless of spatial order (the user's "opaque wire dimmed by translucent in front" complaint).
		//
		// Trade-off: at internal edges of a translucent SolidBox, the auto-emitted opaque outline writes line.z at the box silhouette.
		// The line quad has constant z across its perpendicular extent, but the underlying triangle face's z varies with surface slope.
		// On the perpendicular side where the surface tilts away from the camera, surface.z < line.z and the WD-Tr fill fails its depth test against the line
		// - the outline reads as a thin asymmetric vibrant rim on one side.
		// For thickness=1 lines this is sub-pixel and effectively invisible; thicker outlines may show it.
		//
		// WD-Tr lines keep bDepthWrite=false (set by GetTierState) so translucent wires don't occlude translucent fills behind them
		// - preserves see-through semantics for alpha-blended wireframes.
		// AOT lines also stay bDepthWrite=false since AOT doesn't bind a depth attachment.

		FDebugDrawLineParameters* Parameters = GraphBuilder.AllocParameters<FDebugDrawLineParameters>();
		Parameters->LineDataBuffer = GraphBuilder.CreateSRV(FrameLineBuffer_RT[TierIdx]);
		Parameters->TranslatedWorldToClip = TranslatedWorldToClip;
		Parameters->PreViewTranslation = PreViewTranslation;
		Parameters->ViewportSizePx = ViewportSizePx;
		Parameters->NearClippingDistance = static_cast<float>(InView.NearClippingDistance);
		Parameters->LineCount = LineCount;
		Parameters->bIsPerspectiveProjection = InView.ViewMatrices.IsPerspectiveProjection() ? 1u : 0u;
		Parameters->ViewForward = FVector3f(InView.GetViewDirection());
		Parameters->RenderTargets[0] = FRenderTargetBinding(FrameTargetTexture_RT, ERenderTargetLoadAction::ELoad);
		if (State.bAttachDepth)
		{
			Parameters->RenderTargets.DepthStencil = FDepthStencilBinding(
				FrameDepthTexture_RT,
				ERenderTargetLoadAction::ELoad,
				ERenderTargetLoadAction::ENoAction,
				State.bDepthWrite ? FExclusiveDepthStencil::DepthWrite_StencilNop : FExclusiveDepthStencil::DepthRead_StencilNop);
		}

		TShaderMapRef<FDebugDrawLineVS> VertexShader(GlobalShaderMap);
		TShaderMapRef<FDebugDrawLinePS> PixelShader(GlobalShaderMap);

		GraphBuilder.AddPass(
			RDG_EVENT_NAME("DebugDraw.Lines[%s](%d)", State.DebugTag, LineCount),
			Parameters,
			ERDGPassFlags::Raster,
			[Parameters, VertexShader, PixelShader, LineCount, ViewRect, State](FRHICommandList& RHICmdList)
			{
				FGraphicsPipelineStateInitializer GraphicsPSOInit;
				RHICmdList.ApplyCachedRenderTargets(GraphicsPSOInit);
				GraphicsPSOInit.BlendState = TStaticBlendState<CW_RGB, BO_Add, BF_SourceAlpha, BF_InverseSourceAlpha>::GetRHI();
				GraphicsPSOInit.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
				if (State.bDepthTest && State.bDepthWrite)
				{
					GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<true,  CF_GreaterEqual>::GetRHI();
				}
				else if (State.bDepthTest)
				{
					GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<false, CF_GreaterEqual>::GetRHI();
				}
				else
				{
					GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
				}
				GraphicsPSOInit.PrimitiveType = PT_TriangleStrip;
				GraphicsPSOInit.BoundShaderState.VertexDeclarationRHI = GEmptyVertexDeclaration.VertexDeclarationRHI;
				GraphicsPSOInit.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
				GraphicsPSOInit.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();

				SetGraphicsPipelineState(RHICmdList, GraphicsPSOInit, 0);
				SetShaderParameters(RHICmdList, VertexShader, VertexShader.GetVertexShader(), *Parameters);
				SetShaderParameters(RHICmdList, PixelShader, PixelShader.GetPixelShader(), *Parameters);

				RHICmdList.SetViewport(static_cast<float>(ViewRect.Min.X), static_cast<float>(ViewRect.Min.Y), 0.0f, static_cast<float>(ViewRect.Max.X), static_cast<float>(ViewRect.Max.Y), 1.0f);
				RHICmdList.DrawPrimitive(0, 2, LineCount);
			});
	};

	// One FRDGTextureRef per atlas page, cached across the three tier passes (WD-Op / WD-Tr / AOT) and across all ranges within each pass.
	// Without this cache, every range re-wraps the same FRHITexture into a new FPooledRenderTarget and re-registers it with the GraphBuilder;
	// RDG dedup of repeated registration isn't guaranteed across separate FExternalTextureRef wrappers.
	TArray<FRDGTextureRef, TInlineAllocator<8>> AtlasPageRDGCache;
	AtlasPageRDGCache.SetNum(FrameAtlasPageTextures_RT.Num());

	auto IssueTextPass = [this, &GraphBuilder, &TranslatedWorldToClip, &PreViewTranslation, &ViewportSizePx, &ViewRect, &GetTierState, &AtlasPageRDGCache, GlobalShaderMap](const int32 TierIdx)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(DbgDraw_ViewExtension_IssueTextPass_RT);
		const TArray<FTextPageRange, TInlineAllocator<8>>& Ranges = FrameTextRanges_RT[TierIdx];
		if (Ranges.Num() == 0 || FrameTextGlyphBuffer_RT[TierIdx] == nullptr || !bAnyAtlasPageValid_RT)
		{
			return;
		}
		const FTierRenderState State = GetTierState(TierIdx);

		// One DrawPrimitive per atlas-page run; same VS+PS+SRV, only AtlasTexture and FirstGlyphIndex change.
		TShaderMapRef<FDebugDrawTextVS> VertexShader(GlobalShaderMap);
		TShaderMapRef<FDebugDrawTextPS> PixelShader(GlobalShaderMap);

		for (const FTextPageRange& Range : Ranges)
		{
			if (Range.AtlasPage >= FrameAtlasPageTextures_RT.Num() || !FrameAtlasPageTextures_RT[Range.AtlasPage].IsValid())
			{
				// One-shot warn when an atlas page slot is null (Slate page not yet initialized, or ResolveAtlasPageTexture cast failed).
				static bool bWarnedNullAtlasPage = false;
				if (!bWarnedNullAtlasPage)
				{
					bWarnedNullAtlasPage = true;
					UE_LOGF(LogDebugDraw, Warning, "%hs: text pass skipped range (page=%u, instances=%d, total pages=%d) - atlas page texture is null.",
						__FUNCTION__, Range.AtlasPage, Range.NumInstances, FrameAtlasPageTextures_RT.Num());
				}
				continue;
			}

			// Each atlas page may have its own dimensions; a single global size would mis-normalize UVs on other pages.
			const FRHITexture* PageTex = FrameAtlasPageTextures_RT[Range.AtlasPage].GetReference();
			const FIntVector PerPageDims = PageTex->GetSizeXYZ();
			const FVector2f PerPageSizePx(static_cast<float>(PerPageDims.X), static_cast<float>(PerPageDims.Y));

			// Lazy-init the per-page FRDGTextureRef.
			// First range that touches a page does the wrap + registration; subsequent ranges (same tier or later tiers) reuse the cached ref.
			FRDGTextureRef& CachedAtlasRDG = AtlasPageRDGCache[Range.AtlasPage];
			if (CachedAtlasRDG == nullptr)
			{
				CachedAtlasRDG = GraphBuilder.RegisterExternalTexture(
					CreateRenderTarget(FrameAtlasPageTextures_RT[Range.AtlasPage], TEXT("DebugDraw.TextAtlasPage")));
			}

			FDebugDrawTextParameters* Parameters = GraphBuilder.AllocParameters<FDebugDrawTextParameters>();
			Parameters->TextGlyphBuffer = GraphBuilder.CreateSRV(FrameTextGlyphBuffer_RT[TierIdx]);
			Parameters->AtlasTexture = CachedAtlasRDG;
			Parameters->AtlasSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
			Parameters->TranslatedWorldToClip = TranslatedWorldToClip;
			Parameters->PreViewTranslation = PreViewTranslation;
			Parameters->ViewportSizePx = ViewportSizePx;
			Parameters->AtlasPageSizePx = PerPageSizePx;
			// All per-page draws bind the same sorted SRV; FirstGlyphIndex slides the per-instance read window for this page.
			Parameters->FirstGlyphIndex = static_cast<uint32>(Range.BaseInstance);
			Parameters->GlyphCount = static_cast<uint32>(Range.NumInstances);
			Parameters->RenderTargets[0] = FRenderTargetBinding(FrameTargetTexture_RT, ERenderTargetLoadAction::ELoad);
			if (State.bAttachDepth)
			{
				Parameters->RenderTargets.DepthStencil = FDepthStencilBinding(
					FrameDepthTexture_RT,
					ERenderTargetLoadAction::ELoad,
					ERenderTargetLoadAction::ENoAction,
					State.bDepthWrite ? FExclusiveDepthStencil::DepthWrite_StencilNop : FExclusiveDepthStencil::DepthRead_StencilNop);
			}

			const int32 NumInstances = Range.NumInstances;

			GraphBuilder.AddPass(
				RDG_EVENT_NAME("DebugDraw.Text[%s page=%u](%d)", State.DebugTag, Range.AtlasPage, NumInstances),
				Parameters,
				ERDGPassFlags::Raster,
				[Parameters, VertexShader, PixelShader, NumInstances, ViewRect, State](FRHICommandList& RHICmdList)
				{
					FGraphicsPipelineStateInitializer GraphicsPSOInit;
					RHICmdList.ApplyCachedRenderTargets(GraphicsPSOInit);
					// Premultiplied-alpha blending: shader writes Color.rgb*Alpha + Color.a*Alpha as the output.
					GraphicsPSOInit.BlendState = TStaticBlendState<CW_RGB, BO_Add, BF_One, BF_InverseSourceAlpha>::GetRHI();
					GraphicsPSOInit.RasterizerState = TStaticRasterizerState<FM_Solid, CM_None>::GetRHI();
					// Text writes one Z per label, matching the line/triangle depth-test contract. Within WD-Op text
					// can depth-write because every quad corner shares the anchor Z (per-pixel depth-write degenerates
					// to a single Z per glyph quad - acceptable; labels never depth-fight within a string).
					if (State.bDepthTest && State.bDepthWrite)
					{
						GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<true,  CF_GreaterEqual>::GetRHI();
					}
					else if (State.bDepthTest)
					{
						GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<false, CF_GreaterEqual>::GetRHI();
					}
					else
					{
						GraphicsPSOInit.DepthStencilState = TStaticDepthStencilState<false, CF_Always>::GetRHI();
					}
					GraphicsPSOInit.PrimitiveType = PT_TriangleStrip;
					GraphicsPSOInit.BoundShaderState.VertexDeclarationRHI = GEmptyVertexDeclaration.VertexDeclarationRHI;
					GraphicsPSOInit.BoundShaderState.VertexShaderRHI = VertexShader.GetVertexShader();
					GraphicsPSOInit.BoundShaderState.PixelShaderRHI = PixelShader.GetPixelShader();

					SetGraphicsPipelineState(RHICmdList, GraphicsPSOInit, 0);
					SetShaderParameters(RHICmdList, VertexShader, VertexShader.GetVertexShader(), *Parameters);
					SetShaderParameters(RHICmdList, PixelShader, PixelShader.GetPixelShader(), *Parameters);

					RHICmdList.SetViewport(static_cast<float>(ViewRect.Min.X), static_cast<float>(ViewRect.Min.Y), 0.0f, static_cast<float>(ViewRect.Max.X), static_cast<float>(ViewRect.Max.Y), 1.0f);
					// Triangle strip, 4 verts per glyph. DrawPrimitive has no BaseInstance arg; the VS reads the per-page window via Parameters->FirstGlyphIndex.
					RHICmdList.DrawPrimitive(0, 2, NumInstances);
				});
		}
	};

	// Opaque first (writes depth so translucents test correctly), then translucent (read-only depth, stacks via blend), finally AOT painted on top.
	//
	// Within WD-Translucent: lines drawn BEFORE fills.
	// Reasoning: user-submitted translucent wires (UE_VLOG_WIREBOX with alpha<255) of shapes that are spatially behind a translucent foreground fill
	// should be DIMMED by the fill blending over them - exactly the same way an opaque wire behind the foreground fill gets dimmed.
	// If lines drew after fills, the translucent wire would paint on top of the fill regardless of spatial order
	// and read as MORE prominent than the opaque wire it's compared against.
	// Putting lines first lets the fill alpha-blend over them, which produces the natural 'wire is behind' visual.
	//
	// Within WD-Opaque and AOT: tris first, lines on top.
	// Required so SolidBox/SolidSphere/etc outlines (auto-clamped to alpha=255 and routed to WD-Op lines) stay visible on top of their own fills,
	// and so AOT 'always on top' wireframe overlays work as expected.
	//
	// Text always last within each tier: labels overlay their own shape geometry.
	IssueTrianglePass(static_cast<int32>(EPoolTier::WorldDepthOpaque));
	IssueLinePass(static_cast<int32>(EPoolTier::WorldDepthOpaque));
	IssueTextPass(static_cast<int32>(EPoolTier::WorldDepthOpaque));
	IssueLinePass(static_cast<int32>(EPoolTier::WorldDepthTranslucent));
	IssueTrianglePass(static_cast<int32>(EPoolTier::WorldDepthTranslucent));
	IssueTextPass(static_cast<int32>(EPoolTier::WorldDepthTranslucent));
	IssueTrianglePass(static_cast<int32>(EPoolTier::AlwaysOnTop));
	IssueLinePass(static_cast<int32>(EPoolTier::AlwaysOnTop));
	IssueTextPass(static_cast<int32>(EPoolTier::AlwaysOnTop));
}

#endif // UE_DEBUG_RENDERING_ENABLED
