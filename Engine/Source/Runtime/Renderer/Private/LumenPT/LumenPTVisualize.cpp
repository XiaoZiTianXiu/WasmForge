// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LumenPTVisualize.h"
#include "RenderUtils.h"
#include "ScenePrivate.h"
#include "ScreenPass.h"
#include "UnrealEngine.h"
#include "CanvasTypes.h"
#include "StochasticLighting/StochasticLightingVisualize.h"
#include "DeferredShadingRenderer.h"
#include "SceneTextures.h"
#include "Nanite/NaniteRayTracing.h"
#include "Lumen/LumenTracingUtils.h"
#include "Lumen/LumenHardwareRayTracingCommon.h"
#include "LumenPT.h"
#include "LumenPTInternal.h"
#include "LumenPTWorldCache.h"

// Visualization modes for r.LumenPT.Visualize. Keep in sync with the CVar help text below.
#define LUMEN_PT_VISUALIZE_OVERVIEW					1
#define LUMEN_PT_VISUALIZE_GEOMETRY_NORMALS			2
#define LUMEN_PT_VISUALIZE_DIRECT_LIGHTING			3
#define LUMEN_PT_VISUALIZE_WORLD_CACHE				4
#define LUMEN_PT_VISUALIZE_WORLD_CACHE_BASE_COLOR	5

#define LUMEN_PT_VISUALIZE_MIN LUMEN_PT_VISUALIZE_OVERVIEW
#define LUMEN_PT_VISUALIZE_MAX LUMEN_PT_VISUALIZE_WORLD_CACHE_BASE_COLOR

static TAutoConsoleVariable<int32> CVarLumenPTVisualize(
	TEXT("r.LumenPT.Visualize"),
	0,
	TEXT("LumenPT visualization mode:\n")
	TEXT("0 - Disable\n")
	TEXT("1 - ## Overview ##\n")
	TEXT("2 - Geometry Normals\n")
	TEXT("3 - Direct Lighting\n")
	TEXT("4 - World Cache\n")
	TEXT("5 - World Cache Base Color"),
	ECVF_RenderThreadSafe
);

namespace LumenPT
{
	bool IsVisualizeModeValid(int32 VisualizeMode)
	{
		return VisualizeMode >= LUMEN_PT_VISUALIZE_MIN && VisualizeMode <= LUMEN_PT_VISUALIZE_MAX;
	}

	int32 GetVisualizeMode()
	{
		const int32 VisualizeMode = CVarLumenPTVisualize.GetValueOnRenderThread();
		return IsVisualizeModeValid(VisualizeMode) ? VisualizeMode : 0;
	}

	bool IsOverviewVisualizeMode(int32 VisualizeMode)
	{
		return VisualizeMode == LUMEN_PT_VISUALIZE_OVERVIEW;
	}

	bool ShouldAddVisualizePass(const FSceneViewFamily& ViewFamily)
	{
		return LumenPT::IsEnabled(ViewFamily) && GetVisualizeMode() > 0;
	}

	bool ShouldAddVisualizePostProcessingPass(const FViewInfo& View, int32 ViewIndex, const TSharedPtr<FLumenPTFrameTemporaries>& FrameTemporaries, bool bOverview)
	{
		return ShouldAddVisualizePass(*View.Family)
			&& FrameTemporaries.IsValid()
			&& FrameTemporaries->ViewContexts[ViewIndex].WorldCacheHashTable
			&& IsOverviewVisualizeMode(GetVisualizeMode()) == bOverview;
	}
}

#if RHI_RAYTRACING

class FLumenPTVisualizeHardwareRayTracing : public FLumenHardwareRayTracingShaderBase
{
	DECLARE_LUMEN_RAYTRACING_SHADER(FLumenPTVisualizeHardwareRayTracing)

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenPTRayTracingParameters, RayTracingParameters)
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenPTParameters, LumenPTParameters)
		SHADER_PARAMETER_STRUCT_INCLUDE(FLumenPTWorldCacheParameters, LumenPTWorldCacheParameters)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, LumenPTWorldCacheHashTable)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, LumenPTWorldCacheHeader)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint4>, LumenPTWorldCacheData)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint2>, LumenPTWorldCacheMaterial)
		SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<float3>, LumenPTWorldCacheLighting)
		SHADER_PARAMETER_STRUCT_INCLUDE(StochasticLightingVisualize::FTonemappingParameters, TonemappingParameters)
		SHADER_PARAMETER(FIntPoint, OutputViewSize)
		SHADER_PARAMETER(FIntPoint, OutputViewOffset)
		SHADER_PARAMETER(uint32, VisualizeMode)
		SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float3>, RWSceneColor)
	END_SHADER_PARAMETER_STRUCT()

	using FPermutationDomain = TShaderPermutationDomain<FLumenHardwareRayTracingShaderBase::FBasePermutationDomain>;

	static Lumen::EThreadGroupShape GetThreadGroupShape()
	{
		return Lumen::EThreadGroupShape::Tile2D;
	}

	static FPermutationDomain RemapPermutation(FPermutationDomain PermutationVector)
	{
		return PermutationVector;
	}

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters, Lumen::ERayTracingShaderDispatchType ShaderDispatchType)
	{
		FPermutationDomain PermutationVector(Parameters.PermutationId);
		if (RemapPermutation(PermutationVector) != PermutationVector)
		{
			return false;
		}

		return LumenPT::ShouldCompileShaders(Parameters.Platform)
			&& FLumenHardwareRayTracingShaderBase::ShouldCompilePermutation(Parameters, ShaderDispatchType);
	}

	static EShaderPermutationPrecacheRequest ShouldPrecachePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return EShaderPermutationPrecacheRequest::NotPrecached;
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, Lumen::ERayTracingShaderDispatchType ShaderDispatchType, FShaderCompilerEnvironment& OutEnvironment)
	{
		FLumenHardwareRayTracingShaderBase::ModifyCompilationEnvironment(Parameters, ShaderDispatchType, Lumen::ESurfaceCacheSampling::AlwaysResidentPagesWithoutFeedback, OutEnvironment);
		LumenPT::ModifyCompilationEnvironment(Parameters.Platform, OutEnvironment);
	}

	static ERayTracingPayloadType GetRayTracingPayloadType(const int32 PermutationId)
	{
		return ERayTracingPayloadType::RayTracingMaterial;
	}
};

IMPLEMENT_LUMEN_PT_RAYGEN_RAYTRACING_SHADER(FLumenPTVisualizeHardwareRayTracing)

IMPLEMENT_GLOBAL_SHADER(FLumenPTVisualizeHardwareRayTracingRGS, "/Engine/Private/LumenPT/LumenPTVisualize.usf", "LumenPTVisualizeHardwareRayTracingRGS", SF_RayGen);

void LumenPTVisualize::PrepareHardwareRayTracing(const FViewInfo& View, TArray<FRHIRayTracingShader*>& OutRayGenShaders)
{
	if (LumenPT::IsEnabled(*View.Family) && LumenPT::ShouldAddVisualizePass(*View.Family))
	{
		FLumenPTVisualizeHardwareRayTracingRGS::FPermutationDomain PermutationVector;
		PermutationVector = FLumenPTVisualizeHardwareRayTracingRGS::MakePermutationVector(PermutationVector, View);
		PermutationVector = FLumenPTVisualizeHardwareRayTracingRGS::RemapPermutation(PermutationVector);

		TShaderRef<FLumenPTVisualizeHardwareRayTracingRGS> RayGenerationShader = View.ShaderMap->GetShader<FLumenPTVisualizeHardwareRayTracingRGS>(PermutationVector);
		OutRayGenShaders.Add(RayGenerationShader.GetRayTracingShader());
	}
}

#endif // RHI_RAYTRACING

void LumenPTVisualizeTile(
	FRDGBuilder& GraphBuilder,
	const FViewInfo& View,
	const FLumenPTViewContext& LumenPTContext,
	FScreenPassTexture Output,
	int32 VisualizeMode,
	int32 VisualizeTileIndex,
	uint32 NumOverviewTilesPerRow)
{
	FIntPoint OutputViewOffset;
	FIntPoint OutputViewSize;
	StochasticLightingVisualize::GetTileOutputView(Output.ViewRect, VisualizeTileIndex, OutputViewOffset, OutputViewSize, NumOverviewTilesPerRow);

#if RHI_RAYTRACING
	if (View.HasRayTracingScene())
	{
		FLumenPTVisualizeHardwareRayTracing::FParameters* PassParameters = GraphBuilder.AllocParameters<FLumenPTVisualizeHardwareRayTracing::FParameters>();

		PassParameters->LumenPTParameters = LumenPTContext.LumenPTParameters;
		LumenPT::SetRayTracingParameters(GraphBuilder, View, PassParameters->RayTracingParameters);

		// World cache
		PassParameters->LumenPTWorldCacheParameters = LumenPTContext.WorldCacheParameters;
		PassParameters->LumenPTWorldCacheHashTable = GraphBuilder.CreateSRV(LumenPTContext.WorldCacheHashTable);
		PassParameters->LumenPTWorldCacheHeader = GraphBuilder.CreateSRV(LumenPTContext.WorldCacheHeader);
		PassParameters->LumenPTWorldCacheData = GraphBuilder.CreateSRV(LumenPTContext.WorldCacheData);
		PassParameters->LumenPTWorldCacheMaterial = GraphBuilder.CreateSRV(LumenPTContext.WorldCacheMaterial);
		PassParameters->LumenPTWorldCacheLighting = GraphBuilder.CreateSRV(LumenPTContext.WorldCacheLighting, LumenPTContext.WorldCacheLightingFormat);

		PassParameters->TonemappingParameters = StochasticLightingVisualize::GetTonemappingParameters(GraphBuilder, View, /*bAllowTonemapping*/ true);

		PassParameters->OutputViewOffset = OutputViewOffset;
		PassParameters->OutputViewSize = OutputViewSize;
		PassParameters->VisualizeMode = VisualizeMode;
		PassParameters->RWSceneColor = GraphBuilder.CreateUAV(Output.Texture);

		FLumenPTVisualizeHardwareRayTracing::FPermutationDomain PermutationVector;
		PermutationVector = FLumenPTVisualizeHardwareRayTracing::RemapPermutation(PermutationVector);

		const FIntPoint DispatchResolution = OutputViewSize;

		FLumenPTVisualizeHardwareRayTracingRGS::AddLumenPTRayTracingDispatch(
			GraphBuilder,
			RDG_EVENT_NAME("LumenPTVisualize"),
			View,
			PermutationVector,
			PassParameters,
			DispatchResolution,
			ERDGPassFlags::Compute);
	}
#endif

	FString LabelText;
	switch (VisualizeMode)
	{
		case LUMEN_PT_VISUALIZE_GEOMETRY_NORMALS:
			LabelText = TEXT("Geometry Normals");
			break;

		case LUMEN_PT_VISUALIZE_DIRECT_LIGHTING:
			LabelText = TEXT("Direct Lighting");
			break;

		case LUMEN_PT_VISUALIZE_WORLD_CACHE:
			LabelText = TEXT("World Cache Lighting, Yellow - unused, Pink - hash collision");
			break;

		case LUMEN_PT_VISUALIZE_WORLD_CACHE_BASE_COLOR:
			LabelText = TEXT("World Cache Base Color");
			break;
	}

	if (!LabelText.IsEmpty())
	{
		AddDrawCanvasPass(GraphBuilder, RDG_EVENT_NAME("LumenPTVisualizeLabel"), View, FScreenPassRenderTarget(Output, ERenderTargetLoadAction::ELoad),
			[&ViewRect = Output.ViewRect, VisualizeTileIndex, NumOverviewTilesPerRow, LabelText](FCanvas& Canvas)
			{
				const float DPIScale = Canvas.GetDPIScale();
				Canvas.SetBaseTransform(FMatrix(FScaleMatrix(DPIScale) * Canvas.CalcBaseTransform2D(Canvas.GetViewRect().Width(), Canvas.GetViewRect().Height())));

				const FLinearColor LabelColor(1, 1, 0);

				FIntPoint OutputViewSize;
				FIntPoint OutputViewOffset;
				StochasticLightingVisualize::GetTileOutputView(ViewRect, VisualizeTileIndex, OutputViewOffset, OutputViewSize, NumOverviewTilesPerRow);

				FIntPoint LabelLocation(OutputViewOffset.X + 2 * StochasticLightingVisualize::OverviewTileMargin, OutputViewOffset.Y + OutputViewSize.Y - 20);
				Canvas.DrawShadowedString(LabelLocation.X / DPIScale, LabelLocation.Y / DPIScale, LabelText, GetStatsFont(), LabelColor);
			});
	}
}

FScreenPassTexture LumenPT::AddVisualizePass(
	FRDGBuilder& GraphBuilder,
	const FViewInfo& View,
	int32 ViewIndex,
	FScreenPassTexture SceneColor,
	FScreenPassTexture SceneDepth,
	FScreenPassRenderTarget OverrideOutput,
	const TSharedPtr<FLumenPTFrameTemporaries>& LumenPTFrameTemporaries)
{
	check(SceneColor.IsValid());

	FScreenPassTexture Output = SceneColor;

	if (LumenPT::IsEnabled(*View.Family))
	{
		RDG_EVENT_SCOPE(GraphBuilder, "LumenPTVisualize");

		const int32 VisualizeMode = LumenPT::GetVisualizeMode();
		check(VisualizeMode > 0);

		FRDGTextureDesc VisualizeOutputDesc = SceneColor.Texture->Desc;
		VisualizeOutputDesc.Flags |= TexCreate_UAV | TexCreate_RenderTargetable;
		Output = FScreenPassTexture(GraphBuilder.CreateTexture(VisualizeOutputDesc, TEXT("VisualizeLumenPT")), SceneColor.ViewRect);

		if (IsOverviewVisualizeMode(VisualizeMode))
		{
			FRHICopyTextureInfo CopyInfo;
			AddCopyTexturePass(GraphBuilder, SceneColor.Texture, Output.Texture, CopyInfo);
		}

		if (VisualizeMode == LUMEN_PT_VISUALIZE_OVERVIEW)
		{
			const int32 VisualizeTiles[] = { LUMEN_PT_VISUALIZE_GEOMETRY_NORMALS, LUMEN_PT_VISUALIZE_WORLD_CACHE_BASE_COLOR, LUMEN_PT_VISUALIZE_WORLD_CACHE };

			for (int32 TileIndex = 0; TileIndex < UE_ARRAY_COUNT(VisualizeTiles); ++TileIndex)
			{
				LumenPTVisualizeTile(GraphBuilder, View, LumenPTFrameTemporaries->ViewContexts[ViewIndex], Output, VisualizeTiles[TileIndex], TileIndex, /*NumOverviewTilesPerRow*/ 3);
			}
		}
		else
		{
			LumenPTVisualizeTile(GraphBuilder, View, LumenPTFrameTemporaries->ViewContexts[ViewIndex], Output, VisualizeMode, /*VisualizeTileIndex*/ -1, /*NumOverviewTilesPerRow*/ 1);
		}
	}

	if (OverrideOutput.IsValid())
	{
		AddDrawTexturePass(GraphBuilder, View, Output, OverrideOutput);
		return OverrideOutput;
	}

	return MoveTemp(Output);
}
