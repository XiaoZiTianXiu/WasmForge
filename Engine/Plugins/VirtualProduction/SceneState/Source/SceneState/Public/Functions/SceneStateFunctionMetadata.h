// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Guid.h"
#include "SceneStateFunctionMetadata.generated.h"

/** Metadata information about the function. Its data is meant to be available/accessible in editor-only builds */
USTRUCT()
struct FSceneStateFunctionMetadata
{
	GENERATED_BODY()

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	FGuid FunctionId;
#endif
};
