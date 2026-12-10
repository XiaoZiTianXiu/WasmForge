// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Devices/LiveLinkUnrealDevice.h"
#include "Misc/AutomationTest.h"


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealDeviceTest, "LiveLinkHub.UnrealDevice",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)


bool FUnrealDeviceTest::RunTest(const FString& Parameters)
{
	ULiveLinkUnrealDevice* Device = NewObject<ULiveLinkUnrealDevice>();

	return true;
}
