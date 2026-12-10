// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "HAL/PlatformProcess.h"

class FParent
{
	/** Children to be controlled */
	TArray< FProcHandle > Children;

	/** Total children to spawn */
	int NumTotalChildren;

	/** Max children at once */
	int MaxChildrenAtOnce;

	/** Launches the child, returns the launched process handle. */
	FProcHandle Launch(bool bDetached = false);

public:

	/** Spawns the children one by one */
	void Run();

	FParent(int InNumTotalChildren, int InMaxChildrenAtOnce);
};
