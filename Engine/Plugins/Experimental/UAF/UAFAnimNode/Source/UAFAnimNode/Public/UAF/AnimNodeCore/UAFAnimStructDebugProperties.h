// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

#include "UAFAnimStructDebugProperties.generated.h"

// Struct for displaying traced properties in the details panel
// Details customization will look up all the traced properties of this Struct Instance, at the current scrub time and display them
USTRUCT()
struct FUAFAnimStructDebugProperties
{
	GENERATED_BODY()

	// Struct Id (Anim Node or Anim Op)
	UPROPERTY()
	int64 Id = 0;

	// Owning RunAnimNode graph instance.
	UPROPERTY()
	int64 GraphInstanceId = 0;
};
