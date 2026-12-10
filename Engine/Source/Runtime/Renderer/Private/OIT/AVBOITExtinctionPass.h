// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AVBOIT.h"
#include "BasePassRendering.h"
#include "MeshMaterialShader.h"

class FSceneRenderer;
class FViewInfo;

// Uniform buffer bound to both the non-Nanite extinction mesh pass and the Nanite extinction bin replay.
// SceneTextures is required by translucent materials that sample depth (depth fade etc); NaniteTranslucency 
// feeds the Nanite vertex factory's cluster fetch.
BEGIN_GLOBAL_SHADER_PARAMETER_STRUCT(FAVBOITExtinctionPassUniformParameters, )
	SHADER_PARAMETER_STRUCT(FSceneTextureUniformParameters, SceneTextures)
	SHADER_PARAMETER_STRUCT(FAVBOITParameters, AVBOIT)
	SHADER_PARAMETER_STRUCT(FNaniteTranslucencyParameters, NaniteTranslucency)
	SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture3D<uint>, RWScalarExtinction)
	SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture3D<uint>, RWRGBExtinction)
	SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2DArray<uint>, RWOverflowSlice)
	// Debug-only per-froxel SW/HW splat marker (r.AVBOIT.Visualize raster-mode overlay)
	SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<uint>, RWRasterModeMarker)
	SHADER_PARAMETER(uint32, RWRasterModeMarkerEnabled)
END_GLOBAL_SHADER_PARAMETER_STRUCT()

// Slim material shaders that evaluate opacity only and splat extinction into the froxel volume. 
// Compiled for regular vertex factories and for FNaniteTranslucencyFactory (vertex shader cluster path).
class FAVBOITExtinctionVS : public FMeshMaterialShader
{
	DECLARE_SHADER_TYPE(FAVBOITExtinctionVS, MeshMaterial);

public:
	static bool ShouldCompilePermutation(const FMeshMaterialShaderPermutationParameters& Parameters);
	static void ModifyCompilationEnvironment(const FMeshMaterialShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment);

	FAVBOITExtinctionVS(const ShaderMetaType::CompiledShaderInitializerType& Initializer)
		: FMeshMaterialShader(Initializer)
	{}
	FAVBOITExtinctionVS() = default;
};

class FAVBOITExtinctionPS : public FMeshMaterialShader
{
	DECLARE_SHADER_TYPE(FAVBOITExtinctionPS, MeshMaterial);

public:
	static bool ShouldCompilePermutation(const FMeshMaterialShaderPermutationParameters& Parameters);
	static void ModifyCompilationEnvironment(const FMeshMaterialShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment);

	FAVBOITExtinctionPS(const ShaderMetaType::CompiledShaderInitializerType& Initializer)
		: FMeshMaterialShader(Initializer)
	{}
	FAVBOITExtinctionPS() = default;
};

// Whether a material contributes extinction (additive materials never attenuate and are skipped entirely).
bool ShouldRenderInAVBOITExtinctionPass(bool bShouldRenderInMainPass, const FMaterial& Material);

bool GetAVBOITExtinctionShaders(
	const FMaterial& Material,
	const FVertexFactoryType* VertexFactoryType,
	TShaderRef<FAVBOITExtinctionVS>& VertexShader,
	TShaderRef<FAVBOITExtinctionPS>& PixelShader
);

TRDGUniformBufferRef<FAVBOITExtinctionPassUniformParameters> CreateAVBOITExtinctionPassUniformBuffer(
	FRDGBuilder& GraphBuilder,
	const FScene* Scene,
	const FViewInfo& View,
	int32 ViewIndex,
	const TArrayView<Nanite::FRasterResults>& NaniteRasterResults
);

// Renders EMeshPass::AVBOITExtinction at the froxel grid resolution.
void RenderAVBOITExtinctionMeshPass(
	FRDGBuilder& GraphBuilder,
	const FSceneRenderer& SceneRenderer,
	FViewInfo& View,
	TRDGUniformBufferRef<FAVBOITExtinctionPassUniformParameters> PassUniformBuffer
);
