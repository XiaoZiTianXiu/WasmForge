// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestCommon/Initialization.h"

#include "TestHarness.h"

// Engine bootstrap for this LLT: InitAll brings up CoreUObject + Engine so that
// NewObject<USkeleton>(GetTransientPackage(), ...) and FAnimInstanceProxy can
// construct. Matches the pattern used by PCGTests (Engine/Plugins/PCG/Tests/Private/Init.cpp).
GROUP_BEFORE_GLOBAL(Catch::DefaultGroup)
{
	InitAll(true /*bAllowLogging*/, true /*bMultithreaded*/);
}

GROUP_AFTER_GLOBAL(Catch::DefaultGroup)
{
	CleanupAll();
	GIsRunning = false;
}
