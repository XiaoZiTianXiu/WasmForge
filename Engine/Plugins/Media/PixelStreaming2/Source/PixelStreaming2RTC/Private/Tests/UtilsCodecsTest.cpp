// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/Set.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "UtilsCodecs.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::PixelStreaming2
{
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2H264ProfileLevelToString, "System.Plugins.PixelStreaming2.FPS2H264ProfileLevelToString", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2H264ProfileLevelToString::RunTest(const FString& Parameters)
	{
		// Standard conversion
		TestEqual("EH264Profile::ConstrainedBaseline and EH264Level::Level_3_1 returns \"42e01f\"", "42e01f", *H264ProfileLevelToString(EH264Profile::ConstrainedBaseline, EH264Level::Level_3_1));
		TestEqual("EH264Profile::Baseline and EH264Level::Level_1 returns \"42000a\"", "42000a", *H264ProfileLevelToString(EH264Profile::Baseline, EH264Level::Level_1));
		TestEqual("EH264Profile::Main and EH264Level::Level_3_1 returns \"4d001f\"", "4d001f", *H264ProfileLevelToString(EH264Profile::Main, EH264Level::Level_3_1));
		TestEqual("EH264Profile::ConstrainedHigh and EH264Level::Level_4_2 returns \"640c2a\"", "640c2a", *H264ProfileLevelToString(EH264Profile::ConstrainedHigh, EH264Level::Level_4_2));
		TestEqual("EH264Profile::High and EH264Level::Level_4_2 returns \"64002a\"", "64002a", *H264ProfileLevelToString(EH264Profile::High, EH264Level::Level_4_2));

		// Special case for Level 1b
		TestEqual("EH264Profile::ConstrainedBaseline and EH264Level::Level_1b returns \"42f00b\"", "42f00b", *H264ProfileLevelToString(EH264Profile::ConstrainedBaseline, EH264Level::Level_1b));
		TestEqual("EH264Profile::Baseline and EH264Level::Level_1b returns \"42100b\"", "42100b", *H264ProfileLevelToString(EH264Profile::Baseline, EH264Level::Level_1b));
		TestEqual("EH264Profile::Main and EH264Level::Level_1b returns \"4d100b\"", "4d100b", *H264ProfileLevelToString(EH264Profile::Main, EH264Level::Level_1b));

		// Test known invalid cases
		TestFalse("EH264Profile::High and EH264Level::Level_1b doesn't return a valid profile", H264ProfileLevelToString(EH264Profile::High, EH264Level::Level_1b).IsSet());
		TestFalse("EH264Profile::ConstrainedHigh and EH264Level::Level_1b doesn't return a valid profile", H264ProfileLevelToString(EH264Profile::ConstrainedHigh, EH264Level::Level_1b).IsSet());
		TestFalse("EH264Profile::(255) and EH264Level::Level_3_1 returns doesn't return a valid profile", H264ProfileLevelToString(static_cast<EH264Profile>(255), EH264Level::Level_3_1).IsSet());

		return true;
	}
	
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2H264LevelToString, "System.Plugins.PixelStreaming2.FPS2H264LevelToString", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2H264LevelToString::RunTest(const FString& Parameters)
	{
		TestEqual(TEXT("Level_1b"), H264LevelToString(EH264Level::Level_1b), FString(TEXT("Level_1b")));
		TestEqual(TEXT("Level_1"), H264LevelToString(EH264Level::Level_1), FString(TEXT("Level_1")));
		TestEqual(TEXT("Level_1_1"), H264LevelToString(EH264Level::Level_1_1), FString(TEXT("Level_1_1")));
		TestEqual(TEXT("Level_1_2"), H264LevelToString(EH264Level::Level_1_2), FString(TEXT("Level_1_2")));
		TestEqual(TEXT("Level_1_3"), H264LevelToString(EH264Level::Level_1_3), FString(TEXT("Level_1_3")));
		TestEqual(TEXT("Level_2"), H264LevelToString(EH264Level::Level_2), FString(TEXT("Level_2")));
		TestEqual(TEXT("Level_2_1"), H264LevelToString(EH264Level::Level_2_1), FString(TEXT("Level_2_1")));
		TestEqual(TEXT("Level_2_2"), H264LevelToString(EH264Level::Level_2_2), FString(TEXT("Level_2_2")));
		TestEqual(TEXT("Level_3"), H264LevelToString(EH264Level::Level_3), FString(TEXT("Level_3")));
		TestEqual(TEXT("Level_3_1"), H264LevelToString(EH264Level::Level_3_1), FString(TEXT("Level_3_1")));
		TestEqual(TEXT("Level_3_2"), H264LevelToString(EH264Level::Level_3_2), FString(TEXT("Level_3_2")));
		TestEqual(TEXT("Level_4"), H264LevelToString(EH264Level::Level_4), FString(TEXT("Level_4")));
		TestEqual(TEXT("Level_4_1"), H264LevelToString(EH264Level::Level_4_1), FString(TEXT("Level_4_1")));
		TestEqual(TEXT("Level_4_2"), H264LevelToString(EH264Level::Level_4_2), FString(TEXT("Level_4_2")));
		TestEqual(TEXT("Level_5"), H264LevelToString(EH264Level::Level_5), FString(TEXT("Level_5")));
		TestEqual(TEXT("Level_5_1"), H264LevelToString(EH264Level::Level_5_1), FString(TEXT("Level_5_1")));
		TestEqual(TEXT("Level_5_2"), H264LevelToString(EH264Level::Level_5_2), FString(TEXT("Level_5_2")));
		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPS2AllScalabilityModesTable, "System.Plugins.PixelStreaming2.FPS2AllScalabilityModesTable", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
	bool FPS2AllScalabilityModesTable::RunTest(const FString& Parameters)
	{
		TestTrue(TEXT("AllScalabilityModes is non-empty"), AllScalabilityModes.Num() > 0);
		TestEqual(TEXT("First entry is L1T1"), static_cast<int32>(AllScalabilityModes[0]), static_cast<int32>(EScalabilityMode::L1T1));
		TestEqual(TEXT("Last entry is None (documented invariant)"), static_cast<int32>(AllScalabilityModes.Last()), static_cast<int32>(EScalabilityMode::None));

		TSet<EScalabilityMode> Unique;
		for (EScalabilityMode Mode : AllScalabilityModes)
		{
			Unique.Add(Mode);
		}
		TestEqual(TEXT("No duplicate entries"), Unique.Num(), AllScalabilityModes.Num());

		return true;
	}
} // namespace UE::PixelStreaming2

#endif // WITH_DEV_AUTOMATION_TESTS
