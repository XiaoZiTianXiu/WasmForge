// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaTransitionTabFactory.h"

FTabSpawnerEntry& FAvaTransitionTabFactory::RegisterTabSpawner(TSharedRef<FTabManager> InTabManager, const FApplicationMode* InCurrentApplicationMode) const
{
	return FWorkflowTabFactory::RegisterTabSpawner(InTabManager, InCurrentApplicationMode)
		.SetReadOnlyBehavior(ReadOnlyBehavior);
}
