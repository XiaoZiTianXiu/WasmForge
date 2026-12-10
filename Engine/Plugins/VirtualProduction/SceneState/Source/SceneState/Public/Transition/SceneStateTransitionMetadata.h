// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Guid.h"
#include "SceneStateTransitionMetadata.generated.h"

/** Metadata information about the Transition. Available only in editor */
USTRUCT()
struct FSceneStateTransitionMetadata
{
	GENERATED_BODY()

#if WITH_EDITORONLY_DATA
	/** Parameter id of the Transition, if any */
	UPROPERTY()
	FGuid ParametersId;
#endif
};
