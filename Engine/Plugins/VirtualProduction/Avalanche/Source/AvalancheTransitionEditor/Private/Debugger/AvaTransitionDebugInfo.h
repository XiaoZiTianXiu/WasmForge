// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AvaTransitionDebugDefinitions.h"

#if UE_AVA_WITH_TRANSITION_DEBUG

#include "Containers/UnrealString.h"
#include "Math/Color.h"
#include "StateTreeExecutionTypes.h"

/** Debug Information to identify a Tree Debug Instance */
struct FAvaTransitionDebugInfo
{
	FStateTreeInstanceDebugId Id;

	FString Name;

	FLinearColor Color;
};

#endif // UE_AVA_WITH_TRANSITION_DEBUG
