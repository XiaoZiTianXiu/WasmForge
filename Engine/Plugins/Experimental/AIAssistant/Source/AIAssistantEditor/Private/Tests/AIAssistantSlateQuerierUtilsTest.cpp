// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "AIAssistantSlateQuerierTestHarness.h"

#include "AIAssistantSlateQuerierUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::AIAssistant::SlateQuerier;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAIAssistantSlateQuerierTestFindChildText,
	"AIAssistant.Assistant.SlateQuerier.Utils.FindChildText",
	SlateQuerierTestFlags);

bool FAIAssistantSlateQuerierTestFindChildText::RunTest(const FString& UnusedParameters)
{
	FSlateTestHarness TestHarness(SNew(STestWidget));

	TestHarness.GenerateWidgetPathTo(TestHarness.TestWidget);
	FText FoundText = Utility::FindChildWidgetWithText(TestHarness.TestWidget);
	TestFalse(TEXT("Find non-empty child text in widget"), FoundText.IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAIAssistantSlateQuerierTestItemIsText,
	"AIAssistant.Assistant.SlateQuerier.Utils.ItemIsText",
	SlateQuerierTestFlags);

bool FAIAssistantSlateQuerierTestItemIsText::RunTest(const FString& UnusedParameters)
{
	FSlateTestHarness TestHarness(SNew(STestWidget));

	TestHarness.GenerateWidgetPathTo(TestHarness.TestWidget->TextBlock);
	FText FoundText = Utility::FindTextUnderCursor(TestHarness.WidgetPath);
	TestFalse(TEXT("Identify text block under cursor"), FoundText.IsEmpty());

	return true;
}

#endif	// WITH_DEV_AUTOMATION_TESTS
