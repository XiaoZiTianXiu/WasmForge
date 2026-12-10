// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/UnrealString.h"
#include "MarkingMenuTypes.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkingMenuSlotNamesTest, "Editor.MarkingMenus.Types.SlotNames", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMarkingMenuSlotNamesTest::RunTest(const FString& Parameters)
{
	for (const EMarkingMenuSlot Slot : { EMarkingMenuSlot::N, EMarkingMenuSlot::NE, EMarkingMenuSlot::E, EMarkingMenuSlot::SE, EMarkingMenuSlot::S,
		EMarkingMenuSlot::SW, EMarkingMenuSlot::W, EMarkingMenuSlot::NW, EMarkingMenuSlot::Overflow })
	{
		EMarkingMenuSlot Parsed = EMarkingMenuSlot::N;
		TestTrue(FString::Printf(TEXT("%s parses"), LexToString(Slot)), LexTryParseString(Parsed, LexToString(Slot)));
		TestEqual(FString::Printf(TEXT("%s round trips"), LexToString(Slot)), Parsed, Slot);
	}
	TestEqual(TEXT("N name"), FString(LexToString(EMarkingMenuSlot::N)), FString(TEXT("N")));
	TestEqual(TEXT("Overflow name"), FString(LexToString(EMarkingMenuSlot::Overflow)), FString(TEXT("Overflow")));
	EMarkingMenuSlot Unused;
	TestFalse(TEXT("lowercase rejected"), LexTryParseString(Unused, TEXT("n")));
	TestFalse(TEXT("other section rejected"), LexTryParseString(Unused, TEXT("Misc")));
	TestFalse(TEXT("empty rejected"), LexTryParseString(Unused, TEXT("")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
