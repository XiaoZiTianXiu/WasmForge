// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "Engine/StaticMesh.h"
#include "UObject/Interface.h"
#include "TargetInterfaces/AssetBackedTarget.h"

#include "StaticMeshBackedTarget.generated.h"

UINTERFACE(MinimalAPI)
class UStaticMeshBackedTarget : public UAssetBackedTarget
{
	GENERATED_BODY()
};

class IStaticMeshBackedTarget : public IAssetBackedTarget
{
	GENERATED_BODY()

public:
	/**
	 * @return the underlying source asset for this Target.
	 */
	virtual UObject* GetSourceData() const override
	{
		return GetStaticMesh();
	}

	/**
	 * @return the underlying source StaticMesh asset for this Target
	 */
	virtual UStaticMesh* GetStaticMesh() const = 0;
};
