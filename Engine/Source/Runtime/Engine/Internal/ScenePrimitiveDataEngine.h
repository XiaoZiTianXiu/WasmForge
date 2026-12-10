// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SceneData.h"



struct FPrimitiveSceneDataTraits
{
	using FIdType = FPersistentPrimitiveIndex;
	static FORCEINLINE int32 IdToIndex(FPersistentPrimitiveIndex Id) { return Id.Index; }
};

/**
 * Alias for the specialized type, for declaring data arrays linked to this manager.
 */
using FScenePrimitiveData = SceneData::TDataManager<FPrimitiveSceneDataTraits>;

/**
 * Scene data manager for any data that needs to be accessible at Engine module scope. The intention is to solve backwards compatibility for components and features implemented inside the Engine module.
 * By default data should go into the Renderer private module or into a scene extension.
 */
class FScenePrimitiveDataEngine : public FScenePrimitiveData
{
public:
	FScenePrimitiveDataEngine()
	{ 
	}
};
