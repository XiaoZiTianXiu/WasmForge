// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMetaHumanImportDummyTest, "MetaHuman.ProjectUtilities.UnitTests.DummyImportTest",
                                  EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMetaHumanImportDummyTest::RunTest(const FString& Parameters)
{
	return true;
}
