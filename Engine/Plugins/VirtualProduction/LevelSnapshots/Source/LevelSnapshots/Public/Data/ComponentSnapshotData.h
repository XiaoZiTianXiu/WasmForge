// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ComponentInstanceDataCache.h"
#include "ComponentSnapshotData.generated.h"

USTRUCT()
struct LEVELSNAPSHOTS_API FComponentSnapshotData
{
	GENERATED_BODY()
	
	/** Describes how the component was created */
	UPROPERTY()
	EComponentCreationMethod CreationMethod {};
};