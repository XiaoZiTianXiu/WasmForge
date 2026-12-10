// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "StructUtils/PropertyBag.h"
#include "SceneStateTransitionInstance.generated.h"

/** Instance data of a transition */
USTRUCT()
struct FSceneStateTransitionInstance
{
	GENERATED_BODY()

	/** The parameters to pass to the evaluation event */
	UPROPERTY()
	FInstancedPropertyBag Parameters;
};
