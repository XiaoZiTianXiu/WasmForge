// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "UtilsCommon.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::PixelStreaming2
{
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2IsSFU, "System.Plugins.PixelStreaming2.FPS2IsSFU", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2IsSFU::RunTest(const FString& Parameters)
	{
		TestTrue(TEXT("SFU_12345 is an SFU player id"), IsSFU(TEXT("SFU_12345")));
		TestTrue(TEXT("SFU_ (prefix boundary) is an SFU player id"), IsSFU(TEXT("SFU_")));

		TestFalse(TEXT("empty string is not SFU"), IsSFU(TEXT("")));
		TestFalse(TEXT("'SFU' without trailing underscore is not SFU"), IsSFU(TEXT("SFU")));
		TestFalse(TEXT("SFU_ in the middle does not count"), IsSFU(TEXT("player_SFU_1")));

		return true;
	}
} // namespace UE::PixelStreaming2

#endif // WITH_DEV_AUTOMATION_TESTS
