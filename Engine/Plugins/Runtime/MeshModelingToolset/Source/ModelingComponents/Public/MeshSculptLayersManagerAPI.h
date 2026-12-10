// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"

#include "GeometryBase.h"

#include "MeshSculptLayersManagerAPI.generated.h"


UINTERFACE(MinimalAPI)
class UMeshSculptLayersManager : public UInterface
{
	GENERATED_BODY()
};

// API to provide control over mesh sculpt layer support
class IMeshSculptLayersManager
{
	GENERATED_BODY()

public:

	virtual bool HasSculptLayers() const
	{
		return false;
	}

	// @return A number of base sculpt layers which should not be edited, or 0 if all layers can be edited
	virtual int32 NumLockedBaseSculptLayers() const
	{
		return 0;
	}
	
};
