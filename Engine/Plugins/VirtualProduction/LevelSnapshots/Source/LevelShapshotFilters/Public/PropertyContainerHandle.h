// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "PropertyContainerHandle.generated.h"

/* Blueprint wrapper for FProperty containers */
USTRUCT(BlueprintType)
struct LEVELSNAPSHOTFILTERS_API FPropertyContainerHandle
{
	GENERATED_BODY()
public:

	/* Pass this to FProperty::ContainerPtrToValuePtr(PropertyContainer). Never null. */
	void* PropertyContainerPtr;

	FPropertyContainerHandle() = default;
	FPropertyContainerHandle(void* InPropertyContainerPtr)
        : PropertyContainerPtr(InPropertyContainerPtr)
	{}
	
};


