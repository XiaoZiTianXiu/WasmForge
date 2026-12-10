// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/EnumAsByte.h"
#include "Containers/UnrealString.h"
#include "Engine/EngineTypes.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ObjectPtr.h"

#include "SceneCaptureWorldInfo.generated.h"

class UWorld;

/** Live world and its basic capture prerequisites. */
USTRUCT()
struct FSceneCaptureWorldInfo
{
	GENERATED_BODY()

	/** World reference to pass to Capture or ListViews. */
	UPROPERTY()
	TObjectPtr<UWorld> World;

	/** Editor, PIE, or Game (other world types are not listed). */
	UPROPERTY()
	TEnumAsByte<EWorldType::Type> WorldType = EWorldType::None;

	/** Package path of the map, including any PIE prefix. */
	UPROPERTY()
	FString MapPath;

	/** PIE instance index, or INDEX_NONE outside PIE. */
	UPROPERTY()
	int32 PIEInstance = INDEX_NONE;

	/** Whether the world is live, has a scene and runs in a render-capable host. Does not check mode support. */
	UPROPERTY()
	bool bCanCapture = false;
};
