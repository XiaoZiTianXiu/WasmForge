// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestSelfTests_PassBoundary.h"

void USelfTest_RunCountResetsState::RunTest_Implementation(UModularTestSuite* Suite)
{
	AssertTrue(TEXT("Test instance is fresh on entry (bAlreadyRan must be false)"), !bAlreadyRan);
	bAlreadyRan = true;
}
