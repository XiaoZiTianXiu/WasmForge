// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/PCGTestsCommon.h"
#include "Elements/PCGCollapseElement.h"

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGCollapseElementSmokeTest, FPCGTestBaseClass, "Plugins.PCG.Collapse.Smoke", PCGTestsCommon::TestFlags)

bool FPCGCollapseElementSmokeTest::RunTest(const FString& Parameters)
{
	UPCGCollapseSettings* Settings = NewObject<UPCGCollapseSettings>();
	return SmokeTestAnyValidInput(Settings);
}