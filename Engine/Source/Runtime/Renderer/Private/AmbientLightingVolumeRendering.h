// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EngineDefines.h"
#include "RenderGraph.h"
#include "RenderResource.h"
#include "RenderGraphResources.h"
#include "SceneView.h"
#include "Containers/Array.h"
#include "Components/AmbientLightingVolumeComponent.h"

class FScene;
class FViewInfo;
struct FMinimalSceneTextures;



/*=============================================================================
	Ambient lighting volume rendering GPU data
=============================================================================*/

BEGIN_SHADER_PARAMETER_STRUCT(FAmbientLightingVolumeCommonParameters, )
	SHADER_PARAMETER_RDG_BUFFER_SRV(Buffer<float4>, AmbientLightingVolumeInstances)
	SHADER_PARAMETER(FUintVector2, AmbientLightingVolumeTileDataTextureResolution)
	SHADER_PARAMETER(uint32, AmbientLightingVolumeInstanceCount)
	SHADER_PARAMETER(uint32, AmbientLightingVolumeTilePixelSize)
END_SHADER_PARAMETER_STRUCT()

BEGIN_SHADER_PARAMETER_STRUCT(FAmbientLightingVolumeUniformParameters, )
	SHADER_PARAMETER_STRUCT_INCLUDE(FAmbientLightingVolumeCommonParameters, AmbientLightingVolumeCommon)
	SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2DArray<uint>, AmbientLightingVolumeTileDataTexture)
END_SHADER_PARAMETER_STRUCT()

/*=============================================================================
	Ambient lighting volume rendering common data
=============================================================================*/

// Per-instance GPU data uploaded for each ambient lighting volume.
// Layout matches the shader-side struct defined in AmbientLightingVolumeCommon.ush.
class FAmbientLightingVolumeGPUInstanceData
{
public:
	uint32 Data0[4]; // XYZ = X axis, W = TranslatedWorldPosition X
	uint32 Data1[4]; // XYZ = Y axis, W = TranslatedWorldPosition Y
	uint32 Data2[4]; // XYZ = Z axis, W = TranslatedWorldPosition Z
	uint32 Data3[4]; // XYZ = Scales, W = SoftTransitionDistance
	uint32 Data4[4]; // XYZ=Tint	, W = volume shape

	float GetMaximumScale()
	{
		auto AsFloat = [](uint32 X)
		{
			union { uint32 U; float F; } FU = { X };
			return FU.F;
		};

		if (Data4[3] == uint32(UAmbientLightingVolumeComponentShape::Sphere))
		{
			// Bounding sphere over the AABB.
			return FMath::Max3(AsFloat(Data3[0]), AsFloat(Data3[1]), AsFloat(Data3[2]));
		}

		// Box as AABB so bounding sphere of radius matching the diagonal.
		float BoxX = AsFloat(Data3[0]);
		float BoxY = AsFloat(Data3[1]);
		float BoxZ = AsFloat(Data3[2]);
		return FMath::Sqrt(BoxX * BoxX + BoxY * BoxY + BoxZ * BoxZ);
		
	}
};

class FAmbientLightingVolumeSortKey
{
public:
	union
	{
		uint64 PackedData;

		struct
		{
			uint64 Index : 16; // Index of the volume
			uint64 Distance : 32; // then by distance
			uint64 Priority : 16; // First order by priority
		} AmbientLightVolume;
	};

	FORCEINLINE bool operator!=(FAmbientLightingVolumeSortKey B) const
	{
		return PackedData != B.PackedData;
	}

	FORCEINLINE bool operator<(FAmbientLightingVolumeSortKey B) const
	{
		return PackedData > B.PackedData;
	}
};

struct FAmbientLightingVolumeViewData
{
	uint32 GPUInstanceCount = 0;

	FRDGBufferRef GPUInstanceDataBuffer = nullptr;
	FRDGBufferSRVRef GPUInstanceDataBufferSRV = nullptr;

	FRDGBufferRef GPUInstanceCullingDataBuffer = nullptr;
	FRDGBufferSRVRef GPUInstanceCullingDataBufferSRV = nullptr;

	TRDGUniformBufferRef<FAmbientLightingVolumeUniformParameters> UniformBuffer = nullptr;
	FAmbientLightingVolumeUniformParameters UniformParametersStruct;

	FRDGTextureRef		TileDataTextureArray = nullptr;		// First slice is the instance count, later slices are instance indices.
	FRDGTextureSRVRef	TileDataTextureArraySRV = nullptr;
	FRDGTextureUAVRef	TileDataTextureArrayUAV = nullptr;
};


/*=============================================================================
	Ambient lighting volume rendering functions
=============================================================================*/

bool ProjectSupportsAmbientLightingVolumes();
bool ShouldRenderAmbientLightingVolume(const FScene* Scene, const FSceneViewFamily& SceneViewFamily);
bool ShouldRenderAmbientLightingVolumeVisualizationPass(const FScene* Scene, const FSceneViewFamily& SceneViewFamily);

void SetDummyAmbientLightingVolumeForView(FRDGBuilder& GraphBuilder, FViewInfo& View);
void SetDummyAmbientLightingVolumeForViews(FRDGBuilder& GraphBuilder, TArray<FViewInfo>& Views);
void SetDummyAmbientLightingVolumeForViews(FRDGBuilder& GraphBuilder, TArray<FViewInfo*>& Views);

void InitAmbientLightingVolumesForViews(
	const FScene* Scene,
	TArray<FViewInfo>& Views,
	const FSceneViewFamily& SceneViewFamily,
	FRDGBuilder& GraphBuilder);

struct FScreenPassTexture;
struct FScreenPassRenderTarget;

FScreenPassTexture RenderAmbientLightingVolumeVisualizationPostProcess(
	FRDGBuilder& GraphBuilder,
	const FViewInfo& View,
	const FScreenPassTexture& ScreenPassSceneColor,
	const FScreenPassTexture& SceneDepth,
	const FScreenPassRenderTarget& OverrideOutput);
