// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	VirtualShadowMapProjection.h
=============================================================================*/

#pragma once

#include "CoreTypes.h"
#include "Math/MathFwd.h"
#include "RenderGraphFwd.h"
#include "Templates/SharedPointerFwd.h"
#include "ShaderParameterMacros.h"
#include "VirtualShadowMapDefinitions.h"

class FLightSceneInfo;
class FViewInfo;
class FVirtualShadowMapArray;
class FVirtualShadowMapClipmap;
struct FMinimalSceneTextures;
class FGlobalShaderMap;

struct FTiledVSMProjection
{
	FRDGBufferRef DrawIndirectParametersBuffer;
	FRDGBufferRef DispatchIndirectParametersBuffer;
	FRDGBufferSRVRef TileListDataBufferSRV;
	uint32 TileSize;
};

// Note: Must match the definitions in VirtualShadowMapPageManagement.usf!
enum class EVirtualShadowMapProjectionInputType
{
	GBuffer = 0,
	HairStrands = 1
};
const TCHAR* ToString(EVirtualShadowMapProjectionInputType In);

void RenderVirtualShadowMapProjection(
	FRDGBuilder& GraphBuilder,
	const FMinimalSceneTextures& SceneTextures,
	const FViewInfo& View, int32 ViewIndex,
	FVirtualShadowMapArray& VirtualShadowMapArray,
	const FIntRect ScissorRect,
	EVirtualShadowMapProjectionInputType InputType,
	const TSharedPtr<FVirtualShadowMapClipmap>& Clipmap,
	bool bModulateRGB,
	FTiledVSMProjection* TiledVSMProjection,
	FRDGTextureRef OutputShadowMaskTexture,
	const TSharedPtr<FVirtualShadowMapClipmap>& FirstPersonClipmap,
	bool bDirectWrite = false);

void RenderVirtualShadowMapProjection(
	FRDGBuilder& GraphBuilder,
	const FMinimalSceneTextures& SceneTextures,
	const FViewInfo& View, int32 ViewIndex,
	FVirtualShadowMapArray& VirtualShadowMapArray,
	const FIntRect ScissorRect,
	EVirtualShadowMapProjectionInputType InputType,
	const FLightSceneInfo& LightSceneInfo,
	int32 VirtualShadowMapId,
	int32 NumVirtualShadowMaps, // Consecutive VSMs starting at VirtualShadowMapId, e.g. 6 cube faces
	FRDGTextureRef OutputShadowMaskTexture);

FRDGTextureRef CreateVirtualShadowMapMaskBits(
	FRDGBuilder& GraphBuilder,
	const FMinimalSceneTextures& SceneTextures,
	FVirtualShadowMapArray& VirtualShadowMapArray,
	const TCHAR* Name);

void RenderVirtualShadowMapProjectionOnePass(
	FRDGBuilder& GraphBuilder,
	const FMinimalSceneTextures& SceneTextures,
	const FViewInfo& View, int32 ViewIndex,
	FVirtualShadowMapArray& VirtualShadowMapArray,
	EVirtualShadowMapProjectionInputType InputType,
	FRDGTextureRef ShadowMaskBits);

void CompositeVirtualShadowMapMask(
	FRDGBuilder& GraphBuilder,
	const FViewInfo& View,
	const FIntRect ScissorRect,
	const FRDGTextureRef Input,
	bool bDirectionalLight,
	bool bModulateRGB,
	FTiledVSMProjection* TiledVSMProjection,
	FRDGTextureRef OutputShadowMaskTexture,
	float ResolutionScale = 1.0f,
	FRDGTextureRef SceneDepthTexture = nullptr);

void CompositeVirtualShadowMapFromMaskBits(
	FRDGBuilder& GraphBuilder,
	const FMinimalSceneTextures& SceneTextures,
	const FViewInfo& View, int32 ViewIndex,
	const FIntRect ScissorRect,
	FVirtualShadowMapArray& VirtualShadowMapArray,
	EVirtualShadowMapProjectionInputType InputType,
	int32 VirtualShadowMapId,
	FRDGTextureRef ShadowMaskBits,
	FRDGTextureRef OutputShadowMaskTexture);

DECLARE_UNIFORM_BUFFER_STRUCT(FVSMProjectionDataUB, );

BEGIN_SHADER_PARAMETER_STRUCT(FVSMProjectionDataUBParameters, RENDERER_API)
	SHADER_PARAMETER_RDG_UNIFORM_BUFFER(FVSMProjectionDataUB, ProjectionDataUB)
	SHADER_PARAMETER(uint32, ProjectionDataUBBaseId)
	SHADER_PARAMETER(uint32, ProjectionDataUBNumEntries)
END_SHADER_PARAMETER_STRUCT()

// Some platforms have a dedicated cache for uniform buffers.
// We can speed up lookups by copying data into a UB and reading from there.
class FVSMProjectionDataUniformBuffer
{
	static constexpr uint32 Float4sPerEntry = VSM_PSD_VEC4_STRIDE;
	static constexpr uint32 MaxUBOSizeInFloat4s = PLATFORM_MAX_UNIFORM_BUFFER_RANGE / 16u;
public:
	static constexpr uint32 MaxSupportedNumVSMs = MaxUBOSizeInFloat4s / Float4sPerEntry;
	inline static const TCHAR* const ShaderPrecompilerFlag = TEXT("VSM_PROJECTION_DATA_UB");

	static FVSMProjectionDataUniformBuffer Create(FRDGBuilder& GraphBuilder, int32 MaxNumVSMs);

	void CopyEntries(FRDGBuilder& GraphBuilder, const FGlobalShaderMap* ShaderMap, FRDGBufferRef ProjectionDataRDG, int32 BaseVSMId, int32 NumVSMs);

	FVSMProjectionDataUBParameters GetParameters(FRDGBuilder& GraphBuilder) const;

private:
	FRDGBufferRef Buffer = nullptr;
	FVSMProjectionDataUB* UniformBufferStruct = nullptr;
	int32 CurrentBaseId = INDEX_NONE;
	uint32 CurrentNumVSMs = 0;
	uint32 MaxNumVSMs = 0;
};

