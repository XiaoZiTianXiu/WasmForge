// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "UObject/ObjectMacros.h"
#include "Containers/Array.h"
#include "Templates/SubclassOf.h"

#include "IMovieSceneBlenderSystemSupport.generated.h"

class UMovieSceneBlenderSystem;

UINTERFACE(MinimalAPI)
class UMovieSceneBlenderSystemSupport : public UInterface
{
public:
	GENERATED_BODY()
};


/**
 * Interface that can be added to UMovieSceneTracks to enable user-selection of blender systems
 */
class IMovieSceneBlenderSystemSupport
{
public:
	GENERATED_BODY()

	virtual TSubclassOf<UMovieSceneBlenderSystem> GetBlenderSystem() const = 0;
	virtual void SetBlenderSystem(TSubclassOf<UMovieSceneBlenderSystem> BlenderSystemClass) = 0;
	virtual void GetSupportedBlenderSystems(TArray<TSubclassOf<UMovieSceneBlenderSystem>>& OutSystemClasses) const = 0;
};
