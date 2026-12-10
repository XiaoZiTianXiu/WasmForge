// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "CommonUIFocusContextProvider.h"
#include "Misc/AutomationTest.h"
#include "NavLogTypes.h"

BEGIN_DEFINE_SPEC(
	FCommonUIFocusContextProviderTest,
	"Editor.SlateDebugger.CommonUI",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter | EAutomationTestFlags::CriticalPriority)
END_DEFINE_SPEC(FCommonUIFocusContextProviderTest)

void FCommonUIFocusContextProviderTest::Define()
{
	It("Adds no context without a PIE action router", [this]()
	{
		FCommonUIFocusContextProvider Provider;
		TArray<FNavLogContextEntry> Context;
		Provider.GatherFocusContext(0, Context);

		TestEqual(TEXT("No entries"), Context.Num(), 0);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
