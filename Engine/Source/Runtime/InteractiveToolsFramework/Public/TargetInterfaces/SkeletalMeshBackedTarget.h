// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "Engine/SkeletalMesh.h"
#include "TargetInterfaces/AssetBackedTarget.h"

#include "SkeletalMeshBackedTarget.generated.h"

UINTERFACE(MinimalAPI)
class USkeletalMeshBackedTarget : public UAssetBackedTarget
{
	GENERATED_BODY()
};

class ISkeletalMeshBackedTarget : public IAssetBackedTarget
{
	GENERATED_BODY()

	public:
	/**
	* @return the underlying source asset for this Target.
	*/
	virtual UObject* GetSourceData() const override
	{
		return GetSkeletalMesh();
	}

	/**
	* @return the underlying source USkeletalMesh asset for this Target
	*/
	virtual USkeletalMesh* GetSkeletalMesh() const = 0;
};
