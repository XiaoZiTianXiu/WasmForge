// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MovieSceneCompletionMode.generated.h"

/** Enumeration specifying how to handle state when this section is no longer evaluated */
UENUM(BlueprintType)
enum class EMovieSceneCompletionMode : uint8
{
	KeepState,

	RestoreState,

	ProjectDefault,
};