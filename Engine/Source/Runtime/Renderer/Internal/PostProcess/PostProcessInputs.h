// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "TranslucentPassResource.h"
#include "PathTracingResources.h"
#include "PostProcess/PostProcessVisualizeCSMDepthBuffers.h"

struct FPostProcessingInputs
{
	TRDGUniformBufferRef<FSceneTextureUniformParameters> SceneTextures = nullptr;
	FRDGTextureRef ViewFamilyTexture = nullptr;
	FRDGTextureRef ViewFamilyDepthTexture = nullptr;
	FRDGTextureRef CustomDepthTexture = nullptr;
	FRDGTextureRef ExposureIlluminance = nullptr;
	FRDGTextureRef OriginalSceneDepthForStencil = nullptr;
	FTranslucencyViewResourcesMap TranslucencyViewResourcesMap;
	FPathTracingResources PathTracingResources;

	bool bSeparateCustomStencil = false;
	TArray<FVisualizeCSMDepthBufferTile> CSMDepthBufferTiles;

	void Validate() const
	{
		check(SceneTextures);
		check(ViewFamilyTexture);
		check(TranslucencyViewResourcesMap.IsValid());
	}
};
