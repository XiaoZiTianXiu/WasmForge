// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/NameTypes.h"
#include "SceneStateConduitLink.generated.h"

/**
 * Holds information about the conduit that is only used in conduit link time
 * @see FSceneStateConduitLink::Link
 */
USTRUCT()
struct FSceneStateConduitLink
{
	GENERATED_BODY()

	/** Name to lookup and set the Event Function */
	UPROPERTY()
	FName EventName;

	/** Name of the Result Property the Event function sets */
	UPROPERTY()
	FName ResultPropertyName;
};
