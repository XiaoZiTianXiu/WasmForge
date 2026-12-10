// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Factory.h"
#include "SceneImportFactory.generated.h"

/*
 * Base class for all factories that import objects into a scene (e.g in a level)
 */
UCLASS(abstract, MinimalAPI)
class USceneImportFactory : public UFactory
{
	GENERATED_BODY()

public:
	/**
	* @returns whether or not this scene importer can also create assets and thus must ask the user where they want to place content
	*/
	virtual bool ImportsAssets() const
	{
		return false;
	}
};
