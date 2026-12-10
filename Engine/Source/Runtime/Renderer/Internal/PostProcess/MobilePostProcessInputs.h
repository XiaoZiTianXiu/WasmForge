// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PostProcess/PostProcessVisualizeCSMDepthBuffers.h"

class FMobileSceneTextureUniformParameters;

struct FMobilePostProcessingInputs
{
	TRDGUniformBufferRef<FMobileSceneTextureUniformParameters> SceneTextures = nullptr;
	FRDGTextureRef ViewFamilyTexture = nullptr;
	FRDGTextureRef ViewFamilyDepthTexture = nullptr;
	TArray<FVisualizeCSMDepthBufferTile> CSMDepthBufferTiles;

	void Validate() const
	{
		check(ViewFamilyTexture);
		check(SceneTextures);
	}
};
