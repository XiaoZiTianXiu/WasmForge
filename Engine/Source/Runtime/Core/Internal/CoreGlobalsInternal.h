// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreTypes.h"
#include "Misc/Build.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"

#if WITH_EDITOR
extern CORE_API bool PRIVATE_GIsRunningHybridCookedEditor;
extern CORE_API bool PRIVATE_GHasInitializedHybridCookedEditor;
#endif

/**
 * Check if the editor is running in Hybrid Cooked Editor mode (where it can dynamically choose between cooked assets and uncooked files
 */
FORCEINLINE bool IsRunningHybridCookedEditor()
{
#if WITH_EDITOR
	if (!PRIVATE_GHasInitializedHybridCookedEditor)
	{
		PRIVATE_GIsRunningHybridCookedEditor = FParse::Param(FCommandLine::Get(), TEXT("hybridcookededitor"));
		PRIVATE_GHasInitializedHybridCookedEditor = true;
	}
	return PRIVATE_GIsRunningHybridCookedEditor;
#else
	return false;
#endif
}
