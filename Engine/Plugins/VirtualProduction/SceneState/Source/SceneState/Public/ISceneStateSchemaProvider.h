// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#include "ISceneStateSchemaProvider.generated.h"

class USceneStateSchema;

UINTERFACE(MinimalAPI, meta=(CannotImplementInterfaceInBlueprint))
class USceneStateSchemaProvider : public UInterface
{
	GENERATED_BODY()
};

class ISceneStateSchemaProvider
{
	GENERATED_BODY()

public:
	/** Returns the schema used for the scene state */
	virtual TSubclassOf<USceneStateSchema> GetSceneStateSchemaClass() const = 0;
};
