// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*
	Low resolution extinction splat prepass for non-Nanite translucent meshes.

	Every visible translucent draw is rendered at the froxel grid resolution with a slim material shader that 
	evaluates opacity only and accumulates extinction into the froxel volume with UAV atomics (no render target
	output, no ROVs).
*/

#include "AVBOITExtinctionPass.h"
#include "AVBOIT.h"
#include "DeferredShadingRenderer.h"
#include "MeshPassProcessor.inl"
#include "Nanite/NaniteTranslucency.h"
#include "ScenePrivate.h"
#include "SceneRendering.h"
#include "SceneTextures.h"
#include "SystemTextures.h"
#include "TranslucentRendering.h"

IMPLEMENT_STATIC_UNIFORM_BUFFER_STRUCT(FAVBOITExtinctionPassUniformParameters, "AVBOITExtinctionPass", SceneTextures);

static bool ShouldCompileAVBOITExtinctionShaders(const FMeshMaterialShaderPermutationParameters& Parameters)
{
	return AVBOIT::IsSupportedForProject(Parameters.Platform)
		&& IsTranslucentBlendMode(Parameters.MaterialParameters)
		// Additive events never attenuate anything behind them, so they neither splat extinction nor occupy froxel slices.
		&& Parameters.MaterialParameters.BlendMode != BLEND_Additive
		&& Parameters.MaterialParameters.MaterialDomain == MD_Surface;
}

bool FAVBOITExtinctionVS::ShouldCompilePermutation(const FMeshMaterialShaderPermutationParameters& Parameters)
{
	return ShouldCompileAVBOITExtinctionShaders(Parameters);
}

void FAVBOITExtinctionVS::ModifyCompilationEnvironment(const FMeshMaterialShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
{
	FMeshMaterialShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
	OutEnvironment.SetDefine(TEXT("AVBOIT_EXTINCTION_PASS"), 1);
}

bool FAVBOITExtinctionPS::ShouldCompilePermutation(const FMeshMaterialShaderPermutationParameters& Parameters)
{
	return ShouldCompileAVBOITExtinctionShaders(Parameters);
}

void FAVBOITExtinctionPS::ModifyCompilationEnvironment(const FMeshMaterialShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
{
	FMeshMaterialShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
	OutEnvironment.SetDefine(TEXT("AVBOIT_EXTINCTION_PASS"), 1);

	// The wave-merge splat is only correct when helper lanes are excluded from wave intrinsics, which is guaranteed
	// from shader model 6.6 onward. There is no direct SM6.6 query, so gate on platforms that guarantee wave operations
	// at runtime (RuntimeDependent platforms may run pre-6.6 semantics where helper lanes leak into WaveActiveSum).
	const bool bWaveMergeSupported = FDataDrivenShaderPlatformInfo::GetSupportsWaveOperations(Parameters.Platform) == ERHIFeatureSupport::RuntimeGuaranteed;
	OutEnvironment.SetDefine(TEXT("AVBOIT_WAVE_MERGE_SUPPORTED"), bWaveMergeSupported ? 1 : 0);
}

IMPLEMENT_MATERIAL_SHADER_TYPE(, FAVBOITExtinctionVS, TEXT("/Engine/Private/AVBOIT/AVBOITExtinctionPass.usf"), TEXT("MainVS"), SF_Vertex);
IMPLEMENT_MATERIAL_SHADER_TYPE(, FAVBOITExtinctionPS, TEXT("/Engine/Private/AVBOIT/AVBOITExtinctionPass.usf"), TEXT("MainPS"), SF_Pixel);

bool ShouldRenderInAVBOITExtinctionPass(bool bShouldRenderInMainPass, const FMaterial& Material)
{
	return bShouldRenderInMainPass
		&& ShouldIncludeDomainInMeshPass(Material.GetMaterialDomain())
		&& IsTranslucentBlendMode(Material)
		&& Material.GetBlendMode() != BLEND_Additive;
}

bool GetAVBOITExtinctionShaders(
	const FMaterial& Material,
	const FVertexFactoryType* VertexFactoryType,
	TShaderRef<FAVBOITExtinctionVS>& VertexShader,
	TShaderRef<FAVBOITExtinctionPS>& PixelShader)
{
	FMaterialShaderTypes ShaderTypes;
	ShaderTypes.AddShaderType<FAVBOITExtinctionVS>();
	ShaderTypes.AddShaderType<FAVBOITExtinctionPS>();

	FMaterialShaders Shaders;
	if (!Material.TryGetShaders(ShaderTypes, VertexFactoryType, Shaders))
	{
		return false;
	}

	Shaders.TryGetVertexShader(VertexShader);
	Shaders.TryGetPixelShader(PixelShader);
	return true;
}

class FAVBOITExtinctionMeshProcessor : public FSceneRenderingAllocatorObject<FAVBOITExtinctionMeshProcessor>, public FMeshPassProcessor
{
public:
	FAVBOITExtinctionMeshProcessor(const FScene* Scene, ERHIFeatureLevel::Type InFeatureLevel, const FSceneView* InViewIfDynamicMeshCommand, const FMeshPassProcessorRenderState& InPassDrawRenderState, FMeshPassDrawListContext* InDrawListContext)
		: FMeshPassProcessor(EMeshPass::AVBOITExtinction, Scene, InFeatureLevel, InViewIfDynamicMeshCommand, InDrawListContext)
		, PassDrawRenderState(InPassDrawRenderState)
	{}

	virtual void AddMeshBatch(const FMeshBatch& RESTRICT MeshBatch, uint64 BatchElementMask, const FPrimitiveSceneProxy* RESTRICT PrimitiveSceneProxy, int32 StaticMeshId = -1) override final;
	
	virtual void CollectPSOInitializers(
		const FSceneTexturesConfig& SceneTexturesConfig,
		const FMaterial& Material,
		const FPSOPrecacheVertexFactoryData& VertexFactoryData,
		const FPSOPrecacheParams& PreCacheParams,
		TArray<FPSOPrecacheData>& PSOInitializers) override final
	{
		if (!AVBOIT::IsSupportedForProject(GetFeatureLevelShaderPlatform(FeatureLevel))
			|| !ShouldRenderInAVBOITExtinctionPass(PreCacheParams.bRenderInMainPass, Material))
		{
			return;
		}

		TMeshProcessorShaders<FAVBOITExtinctionVS, FAVBOITExtinctionPS> PassShaders;
		if (!GetAVBOITExtinctionShaders(Material, VertexFactoryData.VertexFactoryType, PassShaders.VertexShader, PassShaders.PixelShader))
		{
			return;
		}

		const FMeshDrawingPolicyOverrideSettings OverrideSettings = ComputeMeshOverrideSettings(PreCacheParams);
		const ERasterizerFillMode MeshFillMode = ComputeMeshFillMode(Material, OverrideSettings);
		const ERasterizerCullMode MeshCullMode = ComputeMeshCullMode(Material, OverrideSettings);

		// Matches the dummy viewport target in RenderAVBOITExtinctionMeshPass (MSAA with AVBOIT_SPLAT_COVERAGE);
		// all real output goes through UAVs.
		FGraphicsPipelineRenderTargetsInfo RenderTargetsInfo;
		RenderTargetsInfo.NumSamples = AVBOIT_SPLAT_MSAA_SAMPLES;
		AddRenderTargetInfo(PF_R8, TexCreate_RenderTargetable | TexCreate_ShaderResource, RenderTargetsInfo);

		AddGraphicsPipelineStateInitializer(
			VertexFactoryData,
			Material,
			PassDrawRenderState,
			RenderTargetsInfo,
			PassShaders,
			MeshFillMode,
			MeshCullMode,
			(EPrimitiveType)PreCacheParams.PrimitiveType,
			EMeshPassFeatures::Default,
			true /*bRequired*/,
			PSOInitializers);
	}

	FMeshPassProcessorRenderState PassDrawRenderState;
};

void FAVBOITExtinctionMeshProcessor::AddMeshBatch(const FMeshBatch& RESTRICT MeshBatch, uint64 BatchElementMask, const FPrimitiveSceneProxy* RESTRICT PrimitiveSceneProxy, int32 StaticMeshId)
{
	if (!MeshBatch.bUseForMaterial || !PrimitiveSceneProxy)
	{
		return;
	}

	const FMaterialRenderProxy* MaterialRenderProxy = MeshBatch.MaterialRenderProxy;
	while (MaterialRenderProxy)
	{
		const FMaterial* Material = MaterialRenderProxy->GetMaterialNoFallback(FeatureLevel);
		if (Material)
		{
			if (!ShouldRenderInAVBOITExtinctionPass(PrimitiveSceneProxy->ShouldRenderInMainPass(), *Material))
			{
				return;
			}

			const FVertexFactory* VertexFactory = MeshBatch.VertexFactory;

			TMeshProcessorShaders<FAVBOITExtinctionVS, FAVBOITExtinctionPS> PassShaders;
			if (GetAVBOITExtinctionShaders(*Material, VertexFactory->GetType(), PassShaders.VertexShader, PassShaders.PixelShader))
			{
				FMeshMaterialShaderElementData ShaderElementData;
				ShaderElementData.InitializeMeshMaterialData(ViewIfDynamicMeshCommand, PrimitiveSceneProxy, MeshBatch, StaticMeshId, false);

				const FMeshDrawingPolicyOverrideSettings OverrideSettings = ComputeMeshOverrideSettings(MeshBatch);
				const ERasterizerFillMode MeshFillMode = ComputeMeshFillMode(*Material, OverrideSettings);
				// Splats accumulate additively, so backfaces matter as much as front faces for closed translucent geometry; keep the
				// material's cull mode to match what the main pass will shade.
				const ERasterizerCullMode MeshCullMode = ComputeMeshCullMode(*Material, OverrideSettings);
				const FMeshDrawCommandSortKey SortKey = CalculateMeshStaticSortKey(PassShaders.VertexShader, PassShaders.PixelShader);

				BuildMeshDrawCommands(
					MeshBatch,
					BatchElementMask,
					PrimitiveSceneProxy,
					*MaterialRenderProxy,
					*Material,
					PassDrawRenderState,
					PassShaders,
					MeshFillMode,
					MeshCullMode,
					SortKey,
					EMeshPassFeatures::Default,
					ShaderElementData);
				return;
			}
		}

		MaterialRenderProxy = MaterialRenderProxy->GetFallback(FeatureLevel);
	}
}

FMeshPassProcessor* CreateAVBOITExtinctionPassProcessor(ERHIFeatureLevel::Type FeatureLevel, const FScene* Scene, const FSceneView* InViewIfDynamicMeshCommand, FMeshPassDrawListContext* InDrawListContext)
{
	FMeshPassProcessorRenderState PassState;
	// UAV-only pass: no depth target at the froxel resolution, no color writes.
	PassState.SetDepthStencilState(TStaticDepthStencilState<false, CF_Always>::GetRHI());
	PassState.SetBlendState(TStaticBlendState<CW_NONE>::GetRHI());

	return new FAVBOITExtinctionMeshProcessor(Scene, FeatureLevel, InViewIfDynamicMeshCommand, PassState, InDrawListContext);
}

REGISTER_MESHPASSPROCESSOR_AND_PSOCOLLECTOR(AVBOITExtinctionPass, CreateAVBOITExtinctionPassProcessor, EShadingPath::Deferred, EMeshPass::AVBOITExtinction, EMeshPassFlags::MainView);

TRDGUniformBufferRef<FAVBOITExtinctionPassUniformParameters> CreateAVBOITExtinctionPassUniformBuffer(
	FRDGBuilder& GraphBuilder,
	const FScene* Scene,
	const FViewInfo& View,
	int32 ViewIndex,
	const TArrayView<Nanite::FRasterResults>& NaniteRasterResults)
{
	const FAVBOITViewResources& Resources = View.AVBOIT;
	check(Resources.IsValid());

	FAVBOITExtinctionPassUniformParameters& PassParameters = *GraphBuilder.AllocParameters<FAVBOITExtinctionPassUniformParameters>();
	SetupSceneTextureUniformParameters(GraphBuilder, View.GetSceneTexturesChecked(), View.FeatureLevel, ESceneTextureSetupMode::All, PassParameters.SceneTextures);

	// The transmittance LUT is not integrated yet at splat time; the splat shaders only use the grid math (curve + warp), never the LUT itself.
	// Bind a dummy in its place so RDG doesn't see a read of an unwritten resource (the LUT is produced by the integration pass afterwards).
	AVBOIT::SetParameters(GraphBuilder, View, PassParameters.AVBOIT);
	PassParameters.AVBOIT.TransmittanceLUT = GSystemTextures.GetVolumetricBlackDummy(GraphBuilder);

	const Nanite::FRasterResults* NaniteRaster = NaniteRasterResults.IsValidIndex(ViewIndex) ? &NaniteRasterResults[ViewIndex] : nullptr;
	Nanite::SetTranslucencyParameters(GraphBuilder, Scene, View, NaniteRaster, PassParameters.NaniteTranslucency);

	PassParameters.RWScalarExtinction = GraphBuilder.CreateUAV(Resources.ScalarExtinction);
	FRDGTextureRef RGBExtinction = Resources.RGBExtinction;
	if (!RGBExtinction)
	{
		RGBExtinction = GraphBuilder.CreateTexture(
			FRDGTextureDesc::Create3D(FIntVector(1, 1, 1), PF_R32_UINT, FClearValueBinding::None, TexCreate_ShaderResource | TexCreate_UAV),
			TEXT("AVBOIT.RGBExtinction.Placeholder"));
	}
	PassParameters.RWRGBExtinction = GraphBuilder.CreateUAV(RGBExtinction);
	PassParameters.RWOverflowSlice = GraphBuilder.CreateUAV(Resources.OverflowSlice);

	// Debug SW/HW splat marker. Present only when the raster-mode overlay is active; otherwise bind a
	// throwaway 1x1 UAV and disable the write so the splat path is unaffected.
	FRDGTextureRef RasterModeMarker = Resources.RasterModeMarker;
	PassParameters.RWRasterModeMarkerEnabled = RasterModeMarker != nullptr ? 1u : 0u;
	if (!RasterModeMarker)
	{
		RasterModeMarker = GraphBuilder.CreateTexture(
			FRDGTextureDesc::Create2D(FIntPoint(1, 1), PF_R32_UINT, FClearValueBinding::None, TexCreate_ShaderResource | TexCreate_UAV),
			TEXT("AVBOIT.RasterModeMarker.Placeholder"));
	}
	PassParameters.RWRasterModeMarker = GraphBuilder.CreateUAV(RasterModeMarker);

	return GraphBuilder.CreateUniformBuffer(&PassParameters);
}

BEGIN_SHADER_PARAMETER_STRUCT(FAVBOITExtinctionMeshPassParameters, )
	SHADER_PARAMETER_STRUCT_INCLUDE(FViewShaderParameters, View)
	SHADER_PARAMETER_RDG_UNIFORM_BUFFER(FAVBOITExtinctionPassUniformParameters, ExtinctionPass)
	SHADER_PARAMETER_STRUCT_INCLUDE(FInstanceCullingDrawParams, InstanceCullingDrawParams)
	RENDER_TARGET_BINDING_SLOTS()
END_SHADER_PARAMETER_STRUCT()

void RenderAVBOITExtinctionMeshPass(
	FRDGBuilder& GraphBuilder,
	const FSceneRenderer& SceneRenderer,
	FViewInfo& View,
	TRDGUniformBufferRef<FAVBOITExtinctionPassUniformParameters> PassUniformBuffer)
{
	auto* Pass = View.ParallelMeshDrawCommandPasses[EMeshPass::AVBOITExtinction];
	if (!Pass)
	{
		return;
	}

	const FAVBOITViewResources& Resources = View.AVBOIT;
	const FIntPoint GridSizeXY = Resources.GridSizeXY;
	const FIntRect GridViewRect(FIntPoint::ZeroValue, GridSizeXY);

	View.BeginRenderView();

	FAVBOITExtinctionMeshPassParameters* PassParameters = GraphBuilder.AllocParameters<FAVBOITExtinctionMeshPassParameters>();
	PassParameters->ExtinctionPass = PassUniformBuffer;

	// A small dummy target keeps viewport/raster state well defined on all RHIs even though every output goes through UAVs.
	// MSAA with AVBOIT_SPLAT_COVERAGE (SV_Coverage).
	FRDGTextureRef DummyTarget = GraphBuilder.CreateTexture(
		FRDGTextureDesc::Create2D(GridSizeXY, PF_R8, FClearValueBinding::Black, TexCreate_RenderTargetable | TexCreate_ShaderResource, 1, AVBOIT_SPLAT_MSAA_SAMPLES),
		TEXT("AVBOIT.ExtinctionDummyTarget"));
	PassParameters->RenderTargets[0] = FRenderTargetBinding(DummyTarget, ERenderTargetLoadAction::ENoAction);

	// View uniform buffer remapped to the froxel grid so SvPosition.xy is the grid coordinate directly (same pattern as downsampled translucency).
	{
		FViewUniformShaderParameters GridViewParameters = *View.CachedViewUniformShaderParameters;

		FViewMatrices ViewMatrices = View.ViewMatrices;
		FViewMatrices PrevViewMatrices = View.PrevViewInfo.ViewMatrices;
		View.SetupViewRectUniformBufferParameters(GridViewParameters, GridSizeXY, GridViewRect, ViewMatrices, PrevViewMatrices);

		PassParameters->View.View = TUniformBufferRef<FViewUniformShaderParameters>::CreateUniformBufferImmediate(GridViewParameters, UniformBuffer_SingleFrame);

		if (View.bShouldBindInstancedViewUB)
		{
			FInstancedViewUniformShaderParameters LocalInstancedViewUniformShaderParameters;
			InstancedViewParametersUtils::CopyIntoInstancedViewParameters(LocalInstancedViewUniformShaderParameters, GridViewParameters, 0);
			PassParameters->View.InstancedView = TUniformBufferRef<FInstancedViewUniformShaderParameters>::CreateUniformBufferImmediate(
				reinterpret_cast<const FInstancedViewUniformShaderParameters&>(LocalInstancedViewUniformShaderParameters),
				UniformBuffer_SingleFrame);
		}
	}

	Pass->BuildRenderingCommands(GraphBuilder, SceneRenderer.Scene->GPUScene, PassParameters->InstanceCullingDrawParams);

	GraphBuilder.AddPass(
		RDG_EVENT_NAME("AVBOIT::ExtinctionSplat(Meshes) %dx%d", GridSizeXY.X, GridSizeXY.Y),
		PassParameters,
		ERDGPassFlags::Raster,
		[Pass, PassParameters, GridViewRect](FRDGAsyncTask, FRHICommandList& RHICmdList)
		{
			RHICmdList.SetViewport(GridViewRect.Min.X, GridViewRect.Min.Y, 0.0f, GridViewRect.Max.X, GridViewRect.Max.Y, 1.0f);
			Pass->Draw(RHICmdList, &PassParameters->InstanceCullingDrawParams);
		});
}
