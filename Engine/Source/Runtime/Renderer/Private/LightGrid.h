// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SceneExtensions.h"
#include "PrimitiveSceneProxy.h"

namespace WorldLightGrid
{
	bool ShouldCompileShaders(EShaderPlatform ShaderPlatform);
}

namespace LightCulling
{
	float GetMinSampleWeight();
	float GetMinSampleWeightIrradiance();
	float GetMinSampleWeightEstimate(float PreExposure);
}

class FLightGridSceneExtension : public ISceneExtension
{
	DECLARE_SCENE_EXTENSION(RENDERER_API, FLightGridSceneExtension);

	friend class FLightGridSceneExtensionUpdater;

public:
	using ISceneExtension::ISceneExtension;

	//~ Begin ISceneExtension Interface.
	virtual ISceneExtensionUpdater* CreateUpdater() override;
	//~ End ISceneExtension Interface.

	struct FViewData
	{
		// Map from Light ID in GPU Scene to index in the View's ForwardLightData array
		// This is cached between frames so we can access previous frame mapping
		TArray<int32> LightSceneIdToForwardLightIndex;

		// Similar to LightSceneIdToForwardLightIndex but for simple lights
		TMap<FSimpleLightId, int32> SimpleLightIdToForwardLightIndex;
	};

	FViewData* GetViewData(const FViewInfo& View);

private:

	// Indexed by persistent view ID
	TSparseArray<FViewData> ViewDatas;
};
