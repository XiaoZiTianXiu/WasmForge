// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestAIContext.h"
#include "Misc/AutomationTest.h"
#include "ModularTestRunnerUITests.h"
#include "ModularTestRunnerUIWidgetSpec.h"
#include "TestItems.h"

#if WITH_MODULAR_TEST_RUNNER

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestAIContextTestNewSuiteMentionsPluginName,
	"ModularTestFramework.ModularTestRunnerUI.ModularTestAIContext.NewSuiteMentionsPluginName",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestAIContextTestNewSuiteMentionsPluginName::RunTest(const FString& UnusedParameters)
{
	const FModularTestUnresolvedPluginRef Ref(TEXT("OtherCompanionRef"));
	FPluginItem Plugin(TEXT("SomeTestCompanion"), EPluginMountState::Mounted, Ref, /*bInAllEntryRefsLocal=*/true);

	UModularTestRunnerUISuite* Suite = NewObject<UModularTestRunnerUISuite>();
	Plugin.AddChild(MakeShared<FSuiteItem>(TEXT("SomeTestCompanion"), Suite));

	const FString Context = ModularTestAIContext::BuildContextForNewSuite(Plugin);
	TestTrue("Context mentions the plugin name", Context.Contains(TEXT("SomeTestCompanion")));
	TestTrue("Context mentions the declared sibling suite", Context.Contains(Suite->GetDisplayName().ToString()));
	TestTrue("Context mentions an overridable lifecycle method", Context.Contains(TEXT("SetupTestSuite")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestAIContextTestNewTestMentionsSuiteAndSibling,
	"ModularTestFramework.ModularTestRunnerUI.ModularTestAIContext.NewTestMentionsSuiteAndSibling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestAIContextTestNewTestMentionsSuiteAndSibling::RunTest(const FString& UnusedParameters)
{
	UModularTestRunnerUISuite* Suite = NewObject<UModularTestRunnerUISuite>();
	UModularTestRunnerUISmokeTest* Test = NewObject<UModularTestRunnerUISmokeTest>();

	FSuiteItem SuiteItem(TEXT("SomeTestCompanion"), Suite);
	SuiteItem.AddChild(MakeShared<FTestCaseItem>(TEXT("SomeTestCompanion"), Suite, Test));

	const FString Context = ModularTestAIContext::BuildContextForNewTest(SuiteItem);
	TestTrue("Context mentions the suite name", Context.Contains(Suite->GetDisplayName().ToString()));
	TestTrue("Context mentions the plugin name", Context.Contains(TEXT("SomeTestCompanion")));
	TestTrue("Context mentions the sibling test name", Context.Contains(Test->GetDisplayName().ToString()));
	TestTrue("Context mentions an overridable suite method", Context.Contains(TEXT("SetupTestSuite")));
	return true;
}

// InSuite can be null when a suite item is recomputed before its class resolves;
// BuildContextForNewTest's fallback ternary must not crash on it.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestAIContextTestNewTestNullSuiteClassFallback,
	"ModularTestFramework.ModularTestRunnerUI.ModularTestAIContext.NewTestNullSuiteClassFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestAIContextTestNewTestNullSuiteClassFallback::RunTest(const FString& UnusedParameters)
{
	FSuiteItem SuiteItem(TEXT("SomeTestCompanion"), nullptr);

	const FString Context = ModularTestAIContext::BuildContextForNewTest(SuiteItem);
	TestTrue("Context still mentions the plugin name with a null suite class", Context.Contains(TEXT("SomeTestCompanion")));
	return true;
}

// UModularTestRunnerUISpacedSuite's display name ("Spaced Suite Name") is not a valid class identifier;
// the context must also carry the suite's resolvable class path for EDA to pass to CreateTest.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FModularTestAIContextTestNewTestMentionsResolvableClassPath,
	"ModularTestFramework.ModularTestRunnerUI.ModularTestAIContext.NewTestMentionsResolvableClassPath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FModularTestAIContextTestNewTestMentionsResolvableClassPath::RunTest(const FString& UnusedParameters)
{
	const UModularTestRunnerUISpacedSuite* Suite = GetDefault<UModularTestRunnerUISpacedSuite>();
	FSuiteItem SuiteItem(TEXT("SomeTestCompanion"), Suite);

	const FString Context = ModularTestAIContext::BuildContextForNewTest(SuiteItem);
	TestTrue("Context mentions the display name", Context.Contains(TEXT("Spaced Suite Name")));
	TestTrue("Context mentions the suite's resolvable class path, not just its display name", Context.Contains(Suite->GetClass()->GetPathName()));
	return true;
}

#endif // WITH_MODULAR_TEST_RUNNER
