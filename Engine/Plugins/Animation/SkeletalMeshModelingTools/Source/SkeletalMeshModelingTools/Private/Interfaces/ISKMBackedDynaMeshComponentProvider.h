// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"

#include "ISKMBackedDynaMeshComponentProvider.generated.h"

class USkeletalMeshBackedDynamicMeshComponent;

UINTERFACE(MinimalAPI)
class USkeletalMeshBackedDynamicMeshComponentProvider :
	public UInterface
{
	GENERATED_BODY()
};


class ISkeletalMeshBackedDynamicMeshComponentProvider
{
	GENERATED_BODY()

public:
	virtual USkeletalMeshBackedDynamicMeshComponent* GetComponent(UObject* SourceObject) = 0;
};
