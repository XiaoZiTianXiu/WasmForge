// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestRunnerUITests.h"
#include "ModularTestRunnerUICore.h"
#include "ModularTestRunnerUIModule.h"
#include "ModularTestViewModel.h"
#include "TestItems.h"
#include "TestItemDetails.h"
#include "ModularTestConfig.h"
#include "ModularTestLiveEvents.h"
#include "ModularTestLiveStatus.h"
#include "ModularTestRunner.h"
#include "MTFAutomationShim.h"
#include "Containers/VersePath.h"
#include "Framework/Docking/TabManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FilterCollection.h"
#include "Misc/Guid.h"
#include "Misc/Parse.h"
#include "Misc/TextFilter.h"
#include "Modules/ModuleManager.h"
#include "Widgets/Docking/SDockTab.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ModularTestRunnerUITests)

IMPLEMENT_MODULE(FDefaultModuleImpl, ModularTestRunnerUITests)

TSubclassOf<UModularTestSuite> UModularTestRunnerUISmokeTest::GetTestSuite_Implementation() const
{
	return UModularTestRunnerUISuite::StaticClass();
}

void UModularTestRunnerUISmokeTest::RunTest_Implementation(UModularTestSuite* Suite)
{
	AssertEqual_String(TEXT("Broadcast key replaces spaces with underscores"), ModularTestRunnerUICore::MakeBroadcastKey(TEXT("Plugin Suite Test")), TEXT("Plugin_Suite_Test"));

	AssertEqual_String(TEXT("Broadcast key without spaces is unchanged"), ModularTestRunnerUICore::MakeBroadcastKey(TEXT("PluginSuiteTest")), TEXT("PluginSuiteTest"));
}

FString UModularTestRunnerUITaggedSmoke::GetTags_Implementation() const
{
	return TEXT("[Smoke]");
}

void UModularTestRunnerUITaggedSmoke::RunTest_Implementation(UModularTestSuite* Suite)
{
}

FString UModularTestRunnerUITaggedSlow::GetTags_Implementation() const
{
	return TEXT("[Slow]");
}

void UModularTestRunnerUITaggedSlow::RunTest_Implementation(UModularTestSuite* Suite)
{
}

FString UModularTestRunnerUITaggedSmokeFast::GetTags_Implementation() const
{
	return TEXT("[Smoke][Fast]");
}

void UModularTestRunnerUITaggedSmokeFast::RunTest_Implementation(UModularTestSuite* Suite)
{
}

#if WITH_MODULAR_TEST_RUNNER

namespace
{
	FModularTestConfig MakeConfigWithCompanions(const TArray<FString>& CompanionNames)
	{
		FModularTestConfig Config;

		for (const FString& CompanionName : CompanionNames)
		{
			FModularTestConfigEntry Entry;
			Entry.TestPlugin = FModularTestUnresolvedPluginRef(CompanionName);
			Config.Entries.Add(Entry);
		}

		return Config;
	}
}

#endif // WITH_MODULAR_TEST_RUNNER

TSubclassOf<UModularTestSuite> UModularTestRunnerUIClassificationSpec::GetTestSuite_Implementation() const
{
	return UModularTestRunnerUISuite::StaticClass();
}

void UModularTestRunnerUIClassificationSpec::Define()
{
#if WITH_MODULAR_TEST_RUNNER
	Describe(TEXT("ClassifyParentMountStates"), [this]()
	{
		It(TEXT("Classify_InListIsMounted"), [this]()
		{
			const TArray<FString> RegisteredParents = { TEXT("ParentInList") };

			TMap<FString, FModularTestConfig> ConfigsByParent;
			ConfigsByParent.Add(TEXT("ParentInList"), MakeConfigWithCompanions({ TEXT("SomeCompanion") }));

			const TSet<FModularTestUnresolvedPluginRef> EmptyMountedRefSet;
			const TFunction<bool(const FModularTestConfig&)> NeverHasCompanion = [](const FModularTestConfig&)
			{
				return false;
			};

			const TFunction<bool(const FModularTestConfig&)> NeverHasFailedCompanion = [](const FModularTestConfig&)
			{
				return false;
			};

			const TMap<FString, EPluginMountState> States = ModularTestRunnerUICore::ClassifyParentMountStates(RegisteredParents, ConfigsByParent, EmptyMountedRefSet, NeverHasCompanion, NeverHasFailedCompanion);

			const EPluginMountState* State = States.Find(TEXT("ParentInList"));
			TEST_ASSERT_TRUE(TEXT("Registered parent classifies as Mounted regardless of mounted-ref or companion state"), State != nullptr && *State == EPluginMountState::Mounted);
		});

		It(TEXT("Classify_AbsentWithMountedCompanion_Mounted"), [this]()
		{
			const TArray<FString> RegisteredParents;

			TMap<FString, FModularTestConfig> ConfigsByParent;
			ConfigsByParent.Add(TEXT("AbsentParent"), MakeConfigWithCompanions({ TEXT("AbsentCompanion") }));

			const FModularTestUnresolvedPluginRef ParentRef(TEXT("AbsentParent"));
			const TSet<FModularTestUnresolvedPluginRef> MountedRefSet = { ParentRef };

			const TSet<FString> MountedCompanions = { TEXT("AbsentCompanion") };
			const TFunction<bool(const FModularTestConfig&)> HasMountedCompanion = [&MountedCompanions](const FModularTestConfig& Config)
			{
				for (const FModularTestConfigEntry& Entry : Config.Entries)
				{
					if (MountedCompanions.Contains(Entry.TestPlugin.ToString()))
					{
						return true;
					}
				}

				return false;
			};

			const TFunction<bool(const FModularTestConfig&)> NeverHasFailedCompanion = [](const FModularTestConfig&)
			{
				return false;
			};

			const TMap<FString, EPluginMountState> States = ModularTestRunnerUICore::ClassifyParentMountStates(RegisteredParents, ConfigsByParent, MountedRefSet, HasMountedCompanion, NeverHasFailedCompanion);

			const EPluginMountState* State = States.Find(TEXT("AbsentParent"));
			TEST_ASSERT_TRUE(TEXT("List-absent parent with a mounted companion classifies as Mounted"), State != nullptr && *State == EPluginMountState::Mounted);
		});

		It(TEXT("Classify_AbsentMountedUnderResolvedRef_Mounted"), [this]()
		{
			// Mounting records the row's resolved ref (a Verse path when the plugin has one), not the bare plugin name.
			const TArray<FString> RegisteredParents;

			TMap<FString, FModularTestConfig> ConfigsByParent;
			ConfigsByParent.Add(TEXT("AbsentParent"), MakeConfigWithCompanions({ TEXT("AbsentCompanion") }));

			const FModularTestUnresolvedPluginRef ResolvedRef(TEXT("/Studio/AbsentParent"));
			const TSet<FModularTestUnresolvedPluginRef> MountedRefSet = { ResolvedRef };

			const TFunction<bool(const FModularTestConfig&)> AlwaysHasCompanion = [](const FModularTestConfig&) { return true; };
			const TFunction<bool(const FModularTestConfig&)> NeverHasFailedCompanion = [](const FModularTestConfig&) { return false; };
			const TFunction<FModularTestUnresolvedPluginRef(const FString&)> ResolveParentRef = [&ResolvedRef](const FString&) { return ResolvedRef; };

			const TMap<FString, EPluginMountState> States = ModularTestRunnerUICore::ClassifyParentMountStates(RegisteredParents, ConfigsByParent, MountedRefSet, AlwaysHasCompanion, NeverHasFailedCompanion, ResolveParentRef);

			const EPluginMountState* State = States.Find(TEXT("AbsentParent"));
			TEST_ASSERT_TRUE(TEXT("A no-tests parent mounted under its resolved ref classifies as Mounted"), State != nullptr && *State == EPluginMountState::Mounted);
		});

		It(TEXT("Classify_AbsentNoCompanion_MountFailed"), [this]()
		{
			const TArray<FString> RegisteredParents;

			TMap<FString, FModularTestConfig> ConfigsByParent;
			ConfigsByParent.Add(TEXT("AbsentParent"), MakeConfigWithCompanions({ TEXT("FirstCompanion"), TEXT("SecondCompanion") }));

			const FModularTestUnresolvedPluginRef ParentRef(TEXT("AbsentParent"));
			const TSet<FModularTestUnresolvedPluginRef> MountedRefSet = { ParentRef };

			// The mounted-companion check is per parent config, not per entry.
			const TSet<FString> MountedCompanions;
			const TFunction<bool(const FModularTestConfig&)> HasMountedCompanion = [&MountedCompanions](const FModularTestConfig& Config)
			{
				for (const FModularTestConfigEntry& Entry : Config.Entries)
				{
					if (MountedCompanions.Contains(Entry.TestPlugin.ToString()))
					{
						return true;
					}
				}

				return false;
			};

			const TFunction<bool(const FModularTestConfig&)> NeverHasFailedCompanion = [](const FModularTestConfig&)
			{
				return false;
			};

			const TMap<FString, EPluginMountState> States = ModularTestRunnerUICore::ClassifyParentMountStates(RegisteredParents, ConfigsByParent, MountedRefSet, HasMountedCompanion, NeverHasFailedCompanion);

			const EPluginMountState* State = States.Find(TEXT("AbsentParent"));
			TEST_ASSERT_TRUE(TEXT("List-absent parent in the mounted set with no mounted companion classifies as MountFailed"), State != nullptr && *State == EPluginMountState::MountFailed);
		});

		It(TEXT("Classify_AbsentNotInMountedSet_FailedCompanion_MountFailed"), [this]()
		{
			// The parent was never dispatched through MountPlugins() (so it's absent from MountedRefSet),
			// but a resolver genuinely tried and failed one of its companions.
			const TArray<FString> RegisteredParents;

			TMap<FString, FModularTestConfig> ConfigsByParent;
			ConfigsByParent.Add(TEXT("AbsentParent"), MakeConfigWithCompanions({ TEXT("FailedCompanion") }));

			const TSet<FModularTestUnresolvedPluginRef> EmptyMountedRefSet;

			const TFunction<bool(const FModularTestConfig&)> NeverHasCompanion = [](const FModularTestConfig&)
			{
				return false;
			};

			const TSet<FString> FailedCompanions = { TEXT("FailedCompanion") };
			const TFunction<bool(const FModularTestConfig&)> HasFailedCompanion = [&FailedCompanions](const FModularTestConfig& Config)
			{
				for (const FModularTestConfigEntry& Entry : Config.Entries)
				{
					if (FailedCompanions.Contains(Entry.TestPlugin.ToString()))
					{
						return true;
					}
				}

				return false;
			};

			const TMap<FString, EPluginMountState> States = ModularTestRunnerUICore::ClassifyParentMountStates(RegisteredParents, ConfigsByParent, EmptyMountedRefSet, NeverHasCompanion, HasFailedCompanion);

			const EPluginMountState* State = States.Find(TEXT("AbsentParent"));
			TEST_ASSERT_TRUE(TEXT("A recorded companion failure classifies as MountFailed even with an empty MountedRefSet"), State != nullptr && *State == EPluginMountState::MountFailed);
		});
	});

	Describe(TEXT("BuildParentLogMessages"), [this]()
	{
		It(TEXT("Messages_SiblingSlicesOfOneCompanionLogItOnce"), [this]()
		{
			const FModularTestUnresolvedPluginRef ParentRef(TEXT("MountedParent"));

			TSharedPtr<FTestItemBase> Root = MakeShared<FPluginItem>(TEXT("MountedParent"), EPluginMountState::Mounted, ParentRef, true);
			const TArray<TSharedPtr<FTestItemBase>> RootItems = { Root };

			const TSet<FModularTestUnresolvedPluginRef> MountedRefSet = { ParentRef };

			TMap<FString, FModularTestConfig> ConfigsByParent;
			ConfigsByParent.Add(TEXT("MountedParent"), MakeConfigWithCompanions({ TEXT("CompanionA"), TEXT("CompanionA"), TEXT("CompanionA") }));

			TMap<FString, FString> CompanionSkipReasons;
			CompanionSkipReasons.Add(TEXT("CompanionA"), TEXT("no tests discovered"));

			const TMap<FString, FString> NoFailureReasons;

			ModularTestRunnerUICore::BuildParentLogMessages(RootItems, MountedRefSet, ConfigsByParent, CompanionSkipReasons, NoFailureReasons);

			const TArray<TSharedRef<FTestLogMessage>> Messages = Root->GetMessageLogs();
			TEST_REQUIRE_EQUAL_INT(TEXT("Three slices of one companion still log one message"), Messages.Num(), 1);

			TEST_ASSERT_TRUE(TEXT("The surviving row is the skip Warning"), Messages[0]->Type == EAutomationEventType::Warning);
			TEST_ASSERT_TRUE(TEXT("And it names the companion and its reason"), Messages[0]->Text.Contains(TEXT("CompanionA")) && Messages[0]->Text.Contains(TEXT("no tests discovered")));
		});

		It(TEXT("Messages_SiblingSlicesOfOneFailedCompanionLogItOnce"), [this]()
		{
			const FModularTestUnresolvedPluginRef ParentRef(TEXT("MountedParent"));

			TSharedPtr<FTestItemBase> Root = MakeShared<FPluginItem>(TEXT("MountedParent"), EPluginMountState::Mounted, ParentRef, true);
			const TArray<TSharedPtr<FTestItemBase>> RootItems = { Root };

			const TSet<FModularTestUnresolvedPluginRef> MountedRefSet = { ParentRef };

			TMap<FString, FModularTestConfig> ConfigsByParent;
			ConfigsByParent.Add(TEXT("MountedParent"), MakeConfigWithCompanions({ TEXT("CompanionA"), TEXT("CompanionA") }));

			TMap<FString, FString> CompanionFailureReasons;
			CompanionFailureReasons.Add(TEXT("CompanionA"), TEXT("module never loaded"));

			const TMap<FString, FString> NoSkipReasons;

			ModularTestRunnerUICore::BuildParentLogMessages(RootItems, MountedRefSet, ConfigsByParent, NoSkipReasons, CompanionFailureReasons);

			const TArray<TSharedRef<FTestLogMessage>> Messages = Root->GetMessageLogs();
			TEST_REQUIRE_EQUAL_INT(TEXT("Two slices of one failed companion still log one message"), Messages.Num(), 1);

			TEST_ASSERT_TRUE(TEXT("The surviving row is the failure Error, not a skip Warning"), Messages[0]->Type == EAutomationEventType::Error);
			TEST_ASSERT_TRUE(TEXT("And it names the companion and its reason"), Messages[0]->Text.Contains(TEXT("CompanionA")) && Messages[0]->Text.Contains(TEXT("module never loaded")));
		});

		It(TEXT("Messages_DistinctCompanionsStillLogSeparately"), [this]()
		{
			const FModularTestUnresolvedPluginRef ParentRef(TEXT("MountedParent"));

			TSharedPtr<FTestItemBase> Root = MakeShared<FPluginItem>(TEXT("MountedParent"), EPluginMountState::Mounted, ParentRef, true);
			const TArray<TSharedPtr<FTestItemBase>> RootItems = { Root };

			const TSet<FModularTestUnresolvedPluginRef> MountedRefSet = { ParentRef };

			TMap<FString, FModularTestConfig> ConfigsByParent;
			ConfigsByParent.Add(TEXT("MountedParent"), MakeConfigWithCompanions({ TEXT("CompanionA"), TEXT("CompanionB") }));

			// One reason text shared by both, so a dedupe keyed on the message rather than the companion also fails here.
			TMap<FString, FString> CompanionSkipReasons;
			CompanionSkipReasons.Add(TEXT("CompanionA"), TEXT("no tests discovered"));
			CompanionSkipReasons.Add(TEXT("CompanionB"), TEXT("no tests discovered"));

			const TMap<FString, FString> NoFailureReasons;

			ModularTestRunnerUICore::BuildParentLogMessages(RootItems, MountedRefSet, ConfigsByParent, CompanionSkipReasons, NoFailureReasons);

			const TArray<TSharedRef<FTestLogMessage>> Messages = Root->GetMessageLogs();
			TEST_REQUIRE_EQUAL_INT(TEXT("Deduplication is per companion, not across the whole parent"), Messages.Num(), 2);

			const bool bNamesBoth = (Messages[0]->Text.Contains(TEXT("CompanionA")) && Messages[1]->Text.Contains(TEXT("CompanionB")))
				|| (Messages[0]->Text.Contains(TEXT("CompanionB")) && Messages[1]->Text.Contains(TEXT("CompanionA")));

			TEST_ASSERT_TRUE(TEXT("The two rows name the two different companions"), bNamesBoth);
		});

		It(TEXT("Messages_TwoParentsSharingACompanionEachLogItOnce"), [this]()
		{
			const FModularTestUnresolvedPluginRef ParentARef(TEXT("ParentA"));
			const FModularTestUnresolvedPluginRef ParentBRef(TEXT("ParentB"));

			TSharedPtr<FTestItemBase> RootA = MakeShared<FPluginItem>(TEXT("ParentA"), EPluginMountState::Mounted, ParentARef, true);
			TSharedPtr<FTestItemBase> RootB = MakeShared<FPluginItem>(TEXT("ParentB"), EPluginMountState::Mounted, ParentBRef, true);
			const TArray<TSharedPtr<FTestItemBase>> RootItems = { RootA, RootB };

			const TSet<FModularTestUnresolvedPluginRef> MountedRefSet = { ParentARef, ParentBRef };

			TMap<FString, FModularTestConfig> ConfigsByParent;
			ConfigsByParent.Add(TEXT("ParentA"), MakeConfigWithCompanions({ TEXT("CompanionA"), TEXT("CompanionA") }));
			ConfigsByParent.Add(TEXT("ParentB"), MakeConfigWithCompanions({ TEXT("CompanionA"), TEXT("CompanionA") }));

			TMap<FString, FString> CompanionSkipReasons;
			CompanionSkipReasons.Add(TEXT("CompanionA"), TEXT("no tests discovered"));

			const TMap<FString, FString> NoFailureReasons;

			ModularTestRunnerUICore::BuildParentLogMessages(RootItems, MountedRefSet, ConfigsByParent, CompanionSkipReasons, NoFailureReasons);

			// Dedupe state is per parent: hoisting it out of the per-parent block would silence the second parent.
			TEST_ASSERT_EQUAL_INT(TEXT("The first parent states the reason once"), RootA->GetMessageLogs().Num(), 1);
			TEST_ASSERT_EQUAL_INT(TEXT("And the second parent still states it too"), RootB->GetMessageLogs().Num(), 1);
		});

		It(TEXT("Messages_SkipReasonsJoinPerParentEntry"), [this]()
		{
			const FModularTestUnresolvedPluginRef ParentRef(TEXT("MountedParent"));

			TSharedPtr<FTestItemBase> Root = MakeShared<FPluginItem>(TEXT("MountedParent"), EPluginMountState::Mounted, ParentRef, true);
			const TArray<TSharedPtr<FTestItemBase>> RootItems = { Root };

			const TSet<FModularTestUnresolvedPluginRef> MountedRefSet = { ParentRef };

			TMap<FString, FModularTestConfig> ConfigsByParent;
			ConfigsByParent.Add(TEXT("MountedParent"), MakeConfigWithCompanions({ TEXT("CompanionA"), TEXT("CompanionB") }));

			TMap<FString, FString> CompanionSkipReasons;
			CompanionSkipReasons.Add(TEXT("CompanionA"), TEXT("no tests discovered"));

			const TMap<FString, FString> NoFailureReasons;

			ModularTestRunnerUICore::BuildParentLogMessages(RootItems, MountedRefSet, ConfigsByParent, CompanionSkipReasons, NoFailureReasons);

			const TArray<TSharedRef<FTestLogMessage>> Messages = Root->GetMessageLogs();
			TEST_REQUIRE_EQUAL_INT(TEXT("Only the skipped entry logs a message"), Messages.Num(), 1);

			TEST_ASSERT_TRUE(TEXT("Skip message is a Warning"), Messages[0]->Type == EAutomationEventType::Warning);
			TEST_ASSERT_TRUE(TEXT("Skip message names the skipped companion and its reason"), Messages[0]->Text.Contains(TEXT("CompanionA")) && Messages[0]->Text.Contains(TEXT("no tests discovered")));
			TEST_ASSERT_FALSE(TEXT("Companion without a skip reason is not logged"), Messages[0]->Text.Contains(TEXT("CompanionB")));
		});

		It(TEXT("Messages_MountFailedNoReason_Generic"), [this]()
		{
			const FModularTestUnresolvedPluginRef ParentRef(TEXT("FailedParent"));

			TSharedPtr<FTestItemBase> Root = MakeShared<FPluginItem>(TEXT("FailedParent"), EPluginMountState::MountFailed, ParentRef, true);
			const TArray<TSharedPtr<FTestItemBase>> RootItems = { Root };

			const TSet<FModularTestUnresolvedPluginRef> MountedRefSet = { ParentRef };

			TMap<FString, FModularTestConfig> ConfigsByParent;
			ConfigsByParent.Add(TEXT("FailedParent"), MakeConfigWithCompanions({ TEXT("FailedCompanion") }));

			const TMap<FString, FString> NoSkipReasons;
			const TMap<FString, FString> NoFailureReasons;

			ModularTestRunnerUICore::BuildParentLogMessages(RootItems, MountedRefSet, ConfigsByParent, NoSkipReasons, NoFailureReasons);

			const TArray<TSharedRef<FTestLogMessage>> Messages = Root->GetMessageLogs();
			TEST_REQUIRE_EQUAL_INT(TEXT("Mount failure with no companion reason logs one generic line"), Messages.Num(), 1);

			TEST_ASSERT_TRUE(TEXT("Generic mount-failure message is an Error"), Messages[0]->Type == EAutomationEventType::Error);
			TEST_ASSERT_EQUAL_STRING(TEXT("Generic mount-failure text"), Messages[0]->Text, TEXT("No resolver could load this plugin's test companions."));
		});

		It(TEXT("Messages_MountFailedWithReason_UsesRealText"), [this]()
		{
			const FModularTestUnresolvedPluginRef ParentRef(TEXT("FailedParent"));

			TSharedPtr<FTestItemBase> Root = MakeShared<FPluginItem>(TEXT("FailedParent"), EPluginMountState::MountFailed, ParentRef, true);
			const TArray<TSharedPtr<FTestItemBase>> RootItems = { Root };

			const TSet<FModularTestUnresolvedPluginRef> MountedRefSet = { ParentRef };

			TMap<FString, FModularTestConfig> ConfigsByParent;
			ConfigsByParent.Add(TEXT("FailedParent"), MakeConfigWithCompanions({ TEXT("FailedCompanion") }));

			const TMap<FString, FString> NoSkipReasons;

			TMap<FString, FString> CompanionFailureReasons;
			CompanionFailureReasons.Add(TEXT("FailedCompanion"), TEXT("Could not find project (project_not_found)"));

			ModularTestRunnerUICore::BuildParentLogMessages(RootItems, MountedRefSet, ConfigsByParent, NoSkipReasons, CompanionFailureReasons);

			const TArray<TSharedRef<FTestLogMessage>> Messages = Root->GetMessageLogs();
			TEST_REQUIRE_EQUAL_INT(TEXT("A recorded failure reason logs one message and skips the generic fallback"), Messages.Num(), 1);

			TEST_ASSERT_TRUE(TEXT("Real-reason message is an Error"), Messages[0]->Type == EAutomationEventType::Error);
			TEST_ASSERT_TRUE(TEXT("Real-reason message names the companion and the actual resolver text"), Messages[0]->Text.Contains(TEXT("FailedCompanion")) && Messages[0]->Text.Contains(TEXT("project_not_found")));
		});

		It(TEXT("Messages_MountFailedNotInMountedRefSet_UsesRealText"), [this]()
		{
			// The parent was never dispatched through MountPlugins() (so it's absent from MountedRefSet),
			// but ClassifyParentMountStates still classified it MountFailed from a recorded companion failure.
			// The MountedRefSet gate must not swallow this item's message the way it used to.
			const FModularTestUnresolvedPluginRef ParentRef(TEXT("AbsentFailedParent"));

			TSharedPtr<FTestItemBase> Root = MakeShared<FPluginItem>(TEXT("AbsentFailedParent"), EPluginMountState::MountFailed, ParentRef, true);
			const TArray<TSharedPtr<FTestItemBase>> RootItems = { Root };

			const TSet<FModularTestUnresolvedPluginRef> EmptyMountedRefSet;

			TMap<FString, FModularTestConfig> ConfigsByParent;
			ConfigsByParent.Add(TEXT("AbsentFailedParent"), MakeConfigWithCompanions({ TEXT("FailedCompanion") }));

			const TMap<FString, FString> NoSkipReasons;

			TMap<FString, FString> CompanionFailureReasons;
			CompanionFailureReasons.Add(TEXT("FailedCompanion"), TEXT("Could not find project (project_not_found)"));

			ModularTestRunnerUICore::BuildParentLogMessages(RootItems, EmptyMountedRefSet, ConfigsByParent, NoSkipReasons, CompanionFailureReasons);

			const TArray<TSharedRef<FTestLogMessage>> Messages = Root->GetMessageLogs();
			TEST_REQUIRE_EQUAL_INT(TEXT("A MountFailed item outside MountedRefSet still gets its failure message"), Messages.Num(), 1);

			TEST_ASSERT_TRUE(TEXT("Real-reason message is an Error"), Messages[0]->Type == EAutomationEventType::Error);
			TEST_ASSERT_TRUE(TEXT("Real-reason message names the companion and the actual resolver text"), Messages[0]->Text.Contains(TEXT("FailedCompanion")) && Messages[0]->Text.Contains(TEXT("project_not_found")));
		});

		It(TEXT("Messages_FailureOutranksSkip"), [this]()
		{
			// A ref can end up in both maps across the two resolve passes (config discovery vs plugin mount);
			// the failure is the more actionable fact and must win over an earlier, now-superseded skip note.
			const FModularTestUnresolvedPluginRef ParentRef(TEXT("MountedParent"));

			TSharedPtr<FTestItemBase> Root = MakeShared<FPluginItem>(TEXT("MountedParent"), EPluginMountState::Mounted, ParentRef, true);
			const TArray<TSharedPtr<FTestItemBase>> RootItems = { Root };

			const TSet<FModularTestUnresolvedPluginRef> MountedRefSet = { ParentRef };

			TMap<FString, FModularTestConfig> ConfigsByParent;
			ConfigsByParent.Add(TEXT("MountedParent"), MakeConfigWithCompanions({ TEXT("BothCompanion") }));

			TMap<FString, FString> CompanionSkipReasons;
			CompanionSkipReasons.Add(TEXT("BothCompanion"), TEXT("no tests discovered"));

			TMap<FString, FString> CompanionFailureReasons;
			CompanionFailureReasons.Add(TEXT("BothCompanion"), TEXT("resolver error"));

			ModularTestRunnerUICore::BuildParentLogMessages(RootItems, MountedRefSet, ConfigsByParent, CompanionSkipReasons, CompanionFailureReasons);

			const TArray<TSharedRef<FTestLogMessage>> Messages = Root->GetMessageLogs();
			TEST_REQUIRE_EQUAL_INT(TEXT("A companion present in both maps logs exactly one message"), Messages.Num(), 1);

			TEST_ASSERT_TRUE(TEXT("The failure wins over the skip"), Messages[0]->Type == EAutomationEventType::Error);
			TEST_ASSERT_TRUE(TEXT("The message carries the failure text, not the skip text"), Messages[0]->Text.Contains(TEXT("resolver error")));
			TEST_ASSERT_FALSE(TEXT("The skip text is suppressed"), Messages[0]->Text.Contains(TEXT("no tests discovered")));
		});

		It(TEXT("Messages_UnmountedParentsUntouched"), [this]()
		{
			const FModularTestUnresolvedPluginRef ParentRef(TEXT("UnmountedParent"));

			TSharedPtr<FTestItemBase> Root = MakeShared<FPluginItem>(TEXT("UnmountedParent"), EPluginMountState::Unmounted, ParentRef, true);
			const TArray<TSharedPtr<FTestItemBase>> RootItems = { Root };

			// A skip reason that would fire if the parent were processed proves the empty mounted set is the gate that spares it.
			const TSet<FModularTestUnresolvedPluginRef> MountedRefSet;

			TMap<FString, FModularTestConfig> ConfigsByParent;
			ConfigsByParent.Add(TEXT("UnmountedParent"), MakeConfigWithCompanions({ TEXT("WouldSkipCompanion") }));

			TMap<FString, FString> CompanionSkipReasons;
			CompanionSkipReasons.Add(TEXT("WouldSkipCompanion"), TEXT("would have logged if touched"));

			const TMap<FString, FString> NoFailureReasons;

			ModularTestRunnerUICore::BuildParentLogMessages(RootItems, MountedRefSet, ConfigsByParent, CompanionSkipReasons, NoFailureReasons);

			TEST_ASSERT_TRUE(TEXT("List-absent parent gets no messages"), Root->GetMessageLogs().IsEmpty());
		});
	});

	Describe(TEXT("ShouldAutoExpandLogPanel"), [this]()
	{
		It(TEXT("AutoExpand_EmptyLogs_False"), [this]()
		{
			const TArray<TSharedRef<FTestLogMessage>> Logs;
			TEST_ASSERT_FALSE(TEXT("No logs never asks to expand"), ModularTestRunnerUICore::ShouldAutoExpandLogPanel(Logs));
		});

		It(TEXT("AutoExpand_InfoOnly_False"), [this]()
		{
			TArray<TSharedRef<FTestLogMessage>> Logs;
			Logs.Add(MakeShared<FTestLogMessage>(FTestLogMessage{ TEXT("Mounting..."), EAutomationEventType::Info }));
			TEST_ASSERT_FALSE(TEXT("Info-only logs never ask to expand"), ModularTestRunnerUICore::ShouldAutoExpandLogPanel(Logs));
		});

		It(TEXT("AutoExpand_HasError_True"), [this]()
		{
			TArray<TSharedRef<FTestLogMessage>> Logs;
			Logs.Add(MakeShared<FTestLogMessage>(FTestLogMessage{ TEXT("Mounting..."), EAutomationEventType::Info }));
			Logs.Add(MakeShared<FTestLogMessage>(FTestLogMessage{ TEXT("Could not resolve content."), EAutomationEventType::Error }));
			TEST_ASSERT_TRUE(TEXT("An Error entry anywhere in the log asks to expand"), ModularTestRunnerUICore::ShouldAutoExpandLogPanel(Logs));
		});

		It(TEXT("AutoExpand_HasWarning_True"), [this]()
		{
			TArray<TSharedRef<FTestLogMessage>> Logs;
			Logs.Add(MakeShared<FTestLogMessage>(FTestLogMessage{ TEXT("Companion skipped."), EAutomationEventType::Warning }));
			TEST_ASSERT_TRUE(TEXT("A Warning entry asks to expand"), ModularTestRunnerUICore::ShouldAutoExpandLogPanel(Logs));
		});
	});
#endif // WITH_MODULAR_TEST_RUNNER
}

#if WITH_MODULAR_TEST_RUNNER

namespace
{
	struct FTestTree
	{
		TSharedPtr<FTestItemBase> Plugin;
		TSharedPtr<FTestItemBase> Suite;
		TSharedPtr<FTestItemBase> Test;
	};

	FTestTree BuildPluginSuiteTestTree(const FString& PluginName, EPluginMountState MountState, const FModularTestUnresolvedPluginRef& Ref, const UModularTestSuite* Suite, const UModularTest* Test)
	{
		FTestTree Tree;
		Tree.Plugin = MakeShared<FPluginItem>(PluginName, MountState, Ref, true);
		Tree.Suite = MakeShared<FSuiteItem>(PluginName, Suite);
		Tree.Test = MakeShared<FTestCaseItem>(PluginName, Suite, Test);

		Tree.Suite->AddChild(Tree.Test);
		Tree.Plugin->AddChild(Tree.Suite);

		return Tree;
	}

	TSharedPtr<FTestItemBase> BuildLoggedPlugin(const FString& PluginName, EPluginMountState MountState, const FModularTestUnresolvedPluginRef& Ref, const FString& LogText)
	{
		TSharedPtr<FTestItemBase> Plugin = MakeShared<FPluginItem>(PluginName, MountState, Ref, true);
		Plugin->AddMessageLog(FTestLogMessage{ LogText, EAutomationEventType::Info });

		return Plugin;
	}
}

#endif // WITH_MODULAR_TEST_RUNNER

TSubclassOf<UModularTestSuite> UModularTestRunnerUIStateSpec::GetTestSuite_Implementation() const
{
	return UModularTestRunnerUISuite::StaticClass();
}

void UModularTestRunnerUIStateSpec::Define()
{
#if WITH_MODULAR_TEST_RUNNER
	Describe(TEXT("FPluginItemMountState"), [this]()
	{
		It(TEXT("MountState_MountingRecordsPrior_Unmounted"), [this]()
		{
			const FModularTestUnresolvedPluginRef Ref(TEXT("Plugin"));
			FPluginItem Plugin(TEXT("Plugin"), EPluginMountState::MountFailed, Ref, true);

			// A non-Mounting transition must not record the rollback target; only entering Mounting captures it.
			Plugin.SetMountState(EPluginMountState::Unmounted);
			Plugin.SetMountState(EPluginMountState::Mounting);

			TEST_ASSERT_TRUE(TEXT("Entering Mounting reports the Mounting state"), Plugin.GetMountState() == EPluginMountState::Mounting);

			Plugin.ResetMountStateToPrior();
			TEST_ASSERT_TRUE(TEXT("Reset restores the Unmounted state captured when mounting began, not the constructed MountFailed"), Plugin.GetMountState() == EPluginMountState::Unmounted);
		});

		It(TEXT("MountState_MountingRecordsPrior_MountFailed"), [this]()
		{
			const FModularTestUnresolvedPluginRef Ref(TEXT("Plugin"));
			FPluginItem Plugin(TEXT("Plugin"), EPluginMountState::Unmounted, Ref, true);

			Plugin.SetMountState(EPluginMountState::MountFailed);
			Plugin.SetMountState(EPluginMountState::Mounting);

			TEST_ASSERT_TRUE(TEXT("Entering Mounting reports the Mounting state"), Plugin.GetMountState() == EPluginMountState::Mounting);

			Plugin.ResetMountStateToPrior();
			TEST_ASSERT_TRUE(TEXT("Reset restores the MountFailed state captured when mounting began, not the constructed Unmounted"), Plugin.GetMountState() == EPluginMountState::MountFailed);
		});

		It(TEXT("MountState_CanMountTruthTable"), [this]()
		{
			const FModularTestUnresolvedPluginRef Ref(TEXT("Plugin"));
			FPluginItem Plugin(TEXT("Plugin"), EPluginMountState::Unmounted, Ref, true);

			TEST_ASSERT_TRUE(TEXT("Unmounted can mount"), Plugin.CanMount());

			Plugin.SetMountState(EPluginMountState::Mounting);
			TEST_ASSERT_FALSE(TEXT("Mounting cannot mount"), Plugin.CanMount());

			Plugin.SetMountState(EPluginMountState::Mounted);
			TEST_ASSERT_FALSE(TEXT("Mounted cannot mount"), Plugin.CanMount());

			Plugin.SetMountState(EPluginMountState::MountFailed);
			TEST_ASSERT_TRUE(TEXT("MountFailed can mount"), Plugin.CanMount());
		});
	});

	Describe(TEXT("ApplyPreservedState"), [this]()
	{
		It(TEXT("Preserve_TestStateSurvivesRebuildByPathKey"), [this]()
		{
			UModularTestRunnerUISuite* Suite = NewObject<UModularTestRunnerUISuite>();
			UModularTestRunnerUISmokeTest* Test = NewObject<UModularTestRunnerUISmokeTest>();

			const FModularTestUnresolvedPluginRef Ref(TEXT("Plugin"));
			const TSet<FModularTestUnresolvedPluginRef> MountedRefSet = { Ref };

			FTestTree Old = BuildPluginSuiteTestTree(TEXT("Plugin"), EPluginMountState::Mounted, Ref, Suite, Test);
			Old.Test->SetChecked(false);
			Old.Test->SetStatus(EAutomationState::Fail);
			Old.Test->AddMessageLog(FTestLogMessage{ TEXT("test failure detail"), EAutomationEventType::Error });

			const ModularTestRunnerUICore::FPreservedTreeState Preserved = ModularTestRunnerUICore::CapturePreservedState({ Old.Plugin });

			FTestTree Fresh = BuildPluginSuiteTestTree(TEXT("Plugin"), EPluginMountState::Mounted, Ref, Suite, Test);
			ModularTestRunnerUICore::ApplyPreservedState({ Fresh.Plugin }, Preserved, MountedRefSet);

			TEST_ASSERT_FALSE(TEXT("Preserved unchecked state survives the rebuild"), Fresh.Test->IsChecked());
			TEST_ASSERT_TRUE(TEXT("Preserved Fail status survives the rebuild"), Fresh.Test->GetStatus() == EAutomationState::Fail);

			const TArray<TSharedRef<FTestLogMessage>> Messages = Fresh.Test->GetMessageLogs();
			TEST_REQUIRE_EQUAL_INT(TEXT("Preserved log survives the rebuild"), Messages.Num(), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("Preserved log text is intact"), Messages[0]->Text, TEXT("test failure detail"));
		});

		It(TEXT("Preserve_PluginSuiteStateRecomputedNotForced"), [this]()
		{
			UModularTestRunnerUISuite* Suite = NewObject<UModularTestRunnerUISuite>();
			UModularTestRunnerUISmokeTest* Test = NewObject<UModularTestRunnerUISmokeTest>();

			const FModularTestUnresolvedPluginRef Ref(TEXT("Plugin"));
			const TSet<FModularTestUnresolvedPluginRef> MountedRefSet = { Ref };

			FTestTree Old = BuildPluginSuiteTestTree(TEXT("Plugin"), EPluginMountState::Mounted, Ref, Suite, Test);
			Old.Test->SetChecked(false);
			Old.Test->SetStatus(EAutomationState::Fail);

			const ModularTestRunnerUICore::FPreservedTreeState Preserved = ModularTestRunnerUICore::CapturePreservedState({ Old.Plugin });

			FTestTree Fresh = BuildPluginSuiteTestTree(TEXT("Plugin"), EPluginMountState::Mounted, Ref, Suite, Test);

			TEST_ASSERT_TRUE(TEXT("Fresh plugin defaults to Checked from its default children"), Fresh.Plugin->GetCheckState() == ECheckBoxState::Checked);
			TEST_ASSERT_TRUE(TEXT("Fresh plugin defaults to NotRun from its default children"), Fresh.Plugin->GetStatus() == EAutomationState::NotRun);

			ModularTestRunnerUICore::ApplyPreservedState({ Fresh.Plugin }, Preserved, MountedRefSet);

			TEST_ASSERT_FALSE(TEXT("Child test restored to unchecked"), Fresh.Test->IsChecked());
			TEST_ASSERT_TRUE(TEXT("Child test restored to Fail"), Fresh.Test->GetStatus() == EAutomationState::Fail);

			TEST_ASSERT_TRUE(TEXT("Plugin check state recomputes to Unchecked from the restored child"), Fresh.Plugin->GetCheckState() == ECheckBoxState::Unchecked);
			TEST_ASSERT_TRUE(TEXT("Plugin status recomputes to Fail from the restored child"), Fresh.Plugin->GetStatus() == EAutomationState::Fail);
			TEST_ASSERT_TRUE(TEXT("Suite check state recomputes to Unchecked from the restored child"), Fresh.Suite->GetCheckState() == ECheckBoxState::Unchecked);
			TEST_ASSERT_TRUE(TEXT("Suite status recomputes to Fail from the restored child"), Fresh.Suite->GetStatus() == EAutomationState::Fail);
		});

		It(TEXT("Preserve_PathKeyMissImpliesDefaults"), [this]()
		{
			UModularTestRunnerUISuite* Suite = NewObject<UModularTestRunnerUISuite>();
			UModularTestRunnerUISmokeTest* Test = NewObject<UModularTestRunnerUISmokeTest>();

			const FModularTestUnresolvedPluginRef OldRef(TEXT("PluginOld"));
			FTestTree Old = BuildPluginSuiteTestTree(TEXT("PluginOld"), EPluginMountState::Mounted, OldRef, Suite, Test);
			Old.Test->SetChecked(false);
			Old.Test->SetStatus(EAutomationState::Fail);
			Old.Test->AddMessageLog(FTestLogMessage{ TEXT("stale detail"), EAutomationEventType::Error });

			const ModularTestRunnerUICore::FPreservedTreeState Preserved = ModularTestRunnerUICore::CapturePreservedState({ Old.Plugin });

			// A different plugin segment gives every fresh row a PathKey that the preserved map cannot hit.
			const FModularTestUnresolvedPluginRef FreshRef(TEXT("PluginNew"));
			const TSet<FModularTestUnresolvedPluginRef> MountedRefSet = { FreshRef };

			FTestTree Fresh = BuildPluginSuiteTestTree(TEXT("PluginNew"), EPluginMountState::Mounted, FreshRef, Suite, Test);
			ModularTestRunnerUICore::ApplyPreservedState({ Fresh.Plugin }, Preserved, MountedRefSet);

			TEST_ASSERT_TRUE(TEXT("Unmatched key leaves the default checked state"), Fresh.Test->IsChecked());
			TEST_ASSERT_TRUE(TEXT("Unmatched key leaves the default NotRun status"), Fresh.Test->GetStatus() == EAutomationState::NotRun);
			TEST_ASSERT_TRUE(TEXT("Unmatched key leaves the log empty"), Fresh.Test->GetMessageLogs().IsEmpty());
		});

		It(TEXT("Preserve_PluginLogRestoreOnlyMountedAndStillReferenced"), [this]()
		{
			const FModularTestUnresolvedPluginRef MountedReferencedRef(TEXT("MountedReferenced"));
			const FModularTestUnresolvedPluginRef MountedUnreferencedRef(TEXT("MountedUnreferenced"));
			const FModularTestUnresolvedPluginRef FailedReferencedRef(TEXT("FailedReferenced"));

			TSharedPtr<FTestItemBase> OldMountedReferenced = BuildLoggedPlugin(TEXT("MountedReferenced"), EPluginMountState::Mounted, MountedReferencedRef, TEXT("mount note"));
			TSharedPtr<FTestItemBase> OldMountedUnreferenced = BuildLoggedPlugin(TEXT("MountedUnreferenced"), EPluginMountState::Mounted, MountedUnreferencedRef, TEXT("mount note"));
			TSharedPtr<FTestItemBase> OldFailedReferenced = BuildLoggedPlugin(TEXT("FailedReferenced"), EPluginMountState::Mounted, FailedReferencedRef, TEXT("mount note"));

			const ModularTestRunnerUICore::FPreservedTreeState Preserved = ModularTestRunnerUICore::CapturePreservedState({ OldMountedReferenced, OldMountedUnreferenced, OldFailedReferenced });

			const TSet<FModularTestUnresolvedPluginRef> MountedRefSet = { MountedReferencedRef, FailedReferencedRef };

			TSharedPtr<FTestItemBase> FreshMountedReferenced = MakeShared<FPluginItem>(TEXT("MountedReferenced"), EPluginMountState::Mounted, MountedReferencedRef, true);
			TSharedPtr<FTestItemBase> FreshMountedUnreferenced = MakeShared<FPluginItem>(TEXT("MountedUnreferenced"), EPluginMountState::Mounted, MountedUnreferencedRef, true);
			TSharedPtr<FTestItemBase> FreshFailedReferenced = MakeShared<FPluginItem>(TEXT("FailedReferenced"), EPluginMountState::MountFailed, FailedReferencedRef, true);

			ModularTestRunnerUICore::ApplyPreservedState({ FreshMountedReferenced, FreshMountedUnreferenced, FreshFailedReferenced }, Preserved, MountedRefSet);

			TEST_ASSERT_EQUAL_INT(TEXT("Mounted and referenced plugin restores its log"), FreshMountedReferenced->GetMessageLogs().Num(), 1);
			TEST_ASSERT_TRUE(TEXT("Mounted but unreferenced plugin restores nothing"), FreshMountedUnreferenced->GetMessageLogs().IsEmpty());
			TEST_ASSERT_TRUE(TEXT("Referenced but not Mounted plugin restores nothing"), FreshFailedReferenced->GetMessageLogs().IsEmpty());
		});

		It(TEXT("Preserve_ItLeavesSurviveIndependentlyByPathKey"), [this]()
		{
			const UModularTestSuite* Suite = GetDefault<UModularTestRunnerUISuite>();
			const UModularTest* Test = GetDefault<UModularTestRunnerUISmokeTest>();

			TSharedPtr<FTestItemBase> Plugin = MakeShared<FPluginItem>(TEXT("Plugin"), EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(TEXT("Plugin")), true);
			TSharedPtr<FTestItemBase> SuiteItem = MakeShared<FSuiteItem>(TEXT("Plugin"), Suite);
			Plugin->AddChild(SuiteItem);

			const TSharedPtr<FTestCaseItem> FirstIt = MakeShared<FTestCaseItem>(TEXT("Plugin"), Suite, Test, TEXT("Group.First case"));
			const TSharedPtr<FTestCaseItem> SecondIt = MakeShared<FTestCaseItem>(TEXT("Plugin"), Suite, Test, TEXT("Group.Second case"));
			SuiteItem->AddChild(FirstIt);
			SuiteItem->AddChild(SecondIt);

			FirstIt->SetStatus(EAutomationState::Fail);
			SecondIt->SetChecked(false);

			const ModularTestRunnerUICore::FPreservedTreeState Preserved = ModularTestRunnerUICore::CapturePreservedState({ Plugin });

			TSharedPtr<FTestItemBase> FreshPlugin = MakeShared<FPluginItem>(TEXT("Plugin"), EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(TEXT("Plugin")), true);
			TSharedPtr<FTestItemBase> FreshSuite = MakeShared<FSuiteItem>(TEXT("Plugin"), Suite);
			FreshPlugin->AddChild(FreshSuite);
			const TSharedPtr<FTestCaseItem> FreshFirst = MakeShared<FTestCaseItem>(TEXT("Plugin"), Suite, Test, TEXT("Group.First case"));
			const TSharedPtr<FTestCaseItem> FreshSecond = MakeShared<FTestCaseItem>(TEXT("Plugin"), Suite, Test, TEXT("Group.Second case"));
			FreshSuite->AddChild(FreshFirst);
			FreshSuite->AddChild(FreshSecond);

			ModularTestRunnerUICore::ApplyPreservedState({ FreshPlugin }, Preserved, {});

			TEST_ASSERT_TRUE(TEXT("The failed It restores its own status by PathKey"), FreshFirst->GetStatus() == EAutomationState::Fail);
			TEST_ASSERT_TRUE(TEXT("The sibling It restores its own checked state"), !FreshSecond->IsChecked() && FreshFirst->IsChecked());
		});
	});
#endif // WITH_MODULAR_TEST_RUNNER
}

#if WITH_MODULAR_TEST_RUNNER

using FTestItemPtr = ModularTestRunnerUICore::FTestItemPtr;

namespace
{
	// Fixture items carry no UObject, so display names are empty; the plugin name is the only controllable match string.
	TSharedRef<TTextFilter<FTestItemPtr>> MakePluginNameTextFilter()
	{
		return MakeShared<TTextFilter<FTestItemPtr>>(TTextFilter<FTestItemPtr>::FItemToStringArray::CreateLambda(
			[](FTestItemPtr Item, TArray<FString>& OutSearchStrings)
			{
				if (Item.IsValid())
				{
					OutSearchStrings.Add(Item->GetPluginName());
				}
			}));
	}

	TSharedRef<TTextFilter<FTestItemPtr>> MakeTagTokensTextFilter()
	{
		return MakeShared<TTextFilter<FTestItemPtr>>(TTextFilter<FTestItemPtr>::FItemToStringArray::CreateLambda(
			[](FTestItemPtr Item, TArray<FString>& OutSearchStrings)
			{
				if (Item.IsValid())
				{
					OutSearchStrings.Append(Item->GetTagTokens());
				}
			}));
	}

	FTestItemPtr MakeChildlessPlugin(const FString& PluginName, EPluginMountState MountState)
	{
		return MakeShared<FPluginItem>(PluginName, MountState, FModularTestUnresolvedPluginRef(PluginName), true);
	}

	FTestItemPtr MakeTaggedTest(const FString& PluginName, const FString& Tags)
	{
		const UModularTestSuite* Suite = GetDefault<UModularTestRunnerUISuite>();

		const UModularTest* Test = nullptr;
		if (Tags == TEXT("[Smoke]"))
		{
			Test = GetDefault<UModularTestRunnerUITaggedSmoke>();
		}
		else if (Tags == TEXT("[Slow]"))
		{
			Test = GetDefault<UModularTestRunnerUITaggedSlow>();
		}
		else if (Tags == TEXT("[Smoke][Fast]"))
		{
			Test = GetDefault<UModularTestRunnerUITaggedSmokeFast>();
		}

		checkf(Test != nullptr, TEXT("MakeTaggedTest: no fixture for tag string '%s'"), *Tags);

		return MakeShared<FTestCaseItem>(PluginName, Suite, Test);
	}

	TFunction<bool(const FString&)> MakeLivePluginValidator()
	{
		return [](const FString& CandidateName)
		{
			return IPluginManager::Get().FindPlugin(CandidateName).IsValid();
		};
	}

	bool IsItemVisible(const ModularTestRunnerUICore::FFilteredItemsBuilder& Builder, const FTestItemPtr& Item)
	{
		const bool* Visible = Builder.FilteredItems.Find(Item);
		return Visible != nullptr && *Visible;
	}
}

#endif // WITH_MODULAR_TEST_RUNNER

TSubclassOf<UModularTestSuite> UModularTestRunnerUIFilterSpec::GetTestSuite_Implementation() const
{
	return UModularTestRunnerUISuite::StaticClass();
}

void UModularTestRunnerUIFilterSpec::Define()
{
#if WITH_MODULAR_TEST_RUNNER
	Describe(TEXT("ResolveRefToLocalPluginName"), [this]()
	{
		It(TEXT("Verb_VersePathUnmatchedIsNotLocal_NoRawFallback"), [this]()
		{
			UE::Core::FVersePath MappedPath;
			TEST_REQUIRE_TRUE(TEXT("Mapped Verse path fixture parses"), UE::Core::FVersePath::TryMake(MappedPath, TEXT("/user@domain.com/MappedPackage")));

			TMap<UE::Core::FVersePath, FString> VersePathToName;
			VersePathToName.Add(MappedPath, TEXT("MappedPluginName"));

			const FModularTestUnresolvedPluginRef UnmatchedVerseRef(TEXT("/user@domain.com/UnmatchedPackage"));
			const FString UnmatchedResolved = ModularTestRunnerUICore::ResolveRefToLocalPluginName(UnmatchedVerseRef, VersePathToName);
			TEST_ASSERT_TRUE(TEXT("A parseable Verse path absent from the map resolves to empty, never the raw ref"), UnmatchedResolved.IsEmpty());

			const FModularTestUnresolvedPluginRef MappedVerseRef(TEXT("/user@domain.com/MappedPackage"));
			const FString MappedResolved = ModularTestRunnerUICore::ResolveRefToLocalPluginName(MappedVerseRef, VersePathToName);
			TEST_ASSERT_EQUAL_STRING(TEXT("A Verse path present in the map resolves to its plugin name"), MappedResolved, TEXT("MappedPluginName"));

			const FModularTestUnresolvedPluginRef RawRef(TEXT("PlainPluginName"));
			const FString RawResolved = ModularTestRunnerUICore::ResolveRefToLocalPluginName(RawRef, VersePathToName);
			TEST_ASSERT_EQUAL_STRING(TEXT("A non-Verse ref passes through as the raw plugin name"), RawResolved, TEXT("PlainPluginName"));
		});
	});

	Describe(TEXT("IsRefLocallyResolvable"), [this]()
	{
		It(TEXT("Verb_RawNameResolvesViaPluginManager"), [this]()
		{
			const TMap<UE::Core::FVersePath, FString> VersePathToName = ModularTestRunnerUICore::BuildVersePathToPluginNameMap();
			const TFunction<bool(const FString&)> IsPluginValid = MakeLivePluginValidator();

			const FModularTestUnresolvedPluginRef FrameworkRef(TEXT("ModularTestFramework"));
			TEST_ASSERT_TRUE(TEXT("The raw ModularTestFramework name resolves against the live plugin manager"), ModularTestRunnerUICore::IsRefLocallyResolvable(FrameworkRef, VersePathToName, IsPluginValid));

			const FModularTestUnresolvedPluginRef GuidRef(TEXT("A1B2C3D4E5F6A7B8C9D0E1F2A3B4C5D6"));
			TEST_ASSERT_FALSE(TEXT("A GUID-named plugin absent locally is not resolvable"), ModularTestRunnerUICore::IsRefLocallyResolvable(GuidRef, VersePathToName, IsPluginValid));
		});
	});

	Describe(TEXT("AreAllEntryRefsLocal"), [this]()
	{
		It(TEXT("Verb_AllEntriesLocalRequiresEveryEntry"), [this]()
		{
			const TMap<UE::Core::FVersePath, FString> VersePathToName = ModularTestRunnerUICore::BuildVersePathToPluginNameMap();
			const TFunction<bool(const FString&)> IsPluginValid = MakeLivePluginValidator();

			FModularTestConfigEntry LocalEntry;
			LocalEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("ModularTestFramework"));

			FModularTestConfig AllLocalConfig;
			AllLocalConfig.Entries.Add(LocalEntry);
			TEST_ASSERT_TRUE(TEXT("A config whose only entry resolves locally is all-local"), ModularTestRunnerUICore::AreAllEntryRefsLocal(AllLocalConfig, VersePathToName, IsPluginValid));

			FModularTestConfigEntry UnresolvableEntry;
			UnresolvableEntry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("A1B2C3D4E5F6A7B8C9D0E1F2A3B4C5D6"));

			FModularTestConfig MixedConfig;
			MixedConfig.Entries.Add(LocalEntry);
			MixedConfig.Entries.Add(UnresolvableEntry);
			TEST_ASSERT_FALSE(TEXT("One unresolvable entry makes the whole config not all-local"), ModularTestRunnerUICore::AreAllEntryRefsLocal(MixedConfig, VersePathToName, IsPluginValid));
		});
	});

	Describe(TEXT("FFilteredItemsBuilder"), [this]()
	{
		It(TEXT("Filter_ColdStartAllChildlessRootsVisible"), [this]()
		{
			const TSharedRef<TFilterCollection<FTestItemPtr>> CustomFilters = MakeShared<TFilterCollection<FTestItemPtr>>();
			const TSharedRef<TTextFilter<FTestItemPtr>> TextFilter = MakePluginNameTextFilter();

			const TArray<FTestItemPtr> Roots =
			{
				MakeChildlessPlugin(TEXT("UnmountedPlugin"), EPluginMountState::Unmounted),
				MakeChildlessPlugin(TEXT("FailedPlugin"), EPluginMountState::MountFailed),
				MakeChildlessPlugin(TEXT("MountedNoTestsPlugin"), EPluginMountState::Mounted)
			};

			ModularTestRunnerUICore::FFilteredItemsBuilder Builder(CustomFilters, TextFilter);
			Builder.Build(Roots);

			for (const FTestItemPtr& Root : Roots)
			{
				TEST_ASSERT_TRUE(TEXT("Every childless root is visible at cold start with an empty text filter"), IsItemVisible(Builder, Root));
			}
		});

		It(TEXT("Filter_ChildlessPluginTextMatchContract"), [this]()
		{
			const TSharedRef<TFilterCollection<FTestItemPtr>> CustomFilters = MakeShared<TFilterCollection<FTestItemPtr>>();
			const TSharedRef<TTextFilter<FTestItemPtr>> TextFilter = MakePluginNameTextFilter();

			const FTestItemPtr Root = MakeChildlessPlugin(TEXT("SearchablePlugin"), EPluginMountState::Unmounted);
			const TArray<FTestItemPtr> Roots = { Root };

			TextFilter->SetRawFilterText(FText::FromString(TEXT("Nonmatching")));
			ModularTestRunnerUICore::FFilteredItemsBuilder HiddenBuilder(CustomFilters, TextFilter);
			HiddenBuilder.Build(Roots);
			TEST_ASSERT_FALSE(TEXT("A non-matching text filter hides a childless plugin row"), IsItemVisible(HiddenBuilder, Root));

			TextFilter->SetRawFilterText(FText::FromString(TEXT("Searchable")));
			ModularTestRunnerUICore::FFilteredItemsBuilder ShownBuilder(CustomFilters, TextFilter);
			ShownBuilder.Build(Roots);
			TEST_ASSERT_TRUE(TEXT("A matching text filter reveals the childless plugin row"), IsItemVisible(ShownBuilder, Root));
		});

		It(TEXT("Filter_MountedParentVisibleOnlyThroughMatchingChild"), [this]()
		{
			const TSharedRef<TFilterCollection<FTestItemPtr>> CustomFilters = MakeShared<TFilterCollection<FTestItemPtr>>();
			const TSharedRef<TTextFilter<FTestItemPtr>> TextFilter = MakePluginNameTextFilter();

			const FTestItemPtr Parent = MakeShared<FPluginItem>(TEXT("MountedParent"), EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(TEXT("MountedParent")), true);
			const FTestItemPtr Suite = MakeShared<FSuiteItem>(TEXT("MountedParent"), nullptr);
			const FTestItemPtr MatchingChild = MakeShared<FTestCaseItem>(TEXT("MatchToken"), nullptr, nullptr);
			const FTestItemPtr OtherChild = MakeShared<FTestCaseItem>(TEXT("OtherToken"), nullptr, nullptr);

			Suite->AddChild(MatchingChild);
			Suite->AddChild(OtherChild);
			Parent->AddChild(Suite);

			const TArray<FTestItemPtr> Roots = { Parent };

			TextFilter->SetRawFilterText(FText::FromString(TEXT("MatchToken")));
			ModularTestRunnerUICore::FFilteredItemsBuilder Builder(CustomFilters, TextFilter);
			Builder.Build(Roots);

			TEST_ASSERT_TRUE(TEXT("The matching child test is visible"), IsItemVisible(Builder, MatchingChild));
			TEST_ASSERT_FALSE(TEXT("The non-matching sibling test is hidden"), IsItemVisible(Builder, OtherChild));
			TEST_ASSERT_TRUE(TEXT("The mounted parent is visible through its matching child"), IsItemVisible(Builder, Parent));

			TextFilter->SetRawFilterText(FText::FromString(TEXT("NoChildMatchesThis")));
			ModularTestRunnerUICore::FFilteredItemsBuilder MissBuilder(CustomFilters, TextFilter);
			MissBuilder.Build(Roots);

			TEST_ASSERT_FALSE(TEXT("With no matching child the mounted parent is hidden"), IsItemVisible(MissBuilder, Parent));
		});

		It(TEXT("Filter_MountedParentStaysVisibleWhenSearchedByName"), [this]()
		{
			const TSharedRef<TFilterCollection<FTestItemPtr>> CustomFilters = MakeShared<TFilterCollection<FTestItemPtr>>();
			const TSharedRef<TTextFilter<FTestItemPtr>> TextFilter = MakePluginNameTextFilter();

			const FTestItemPtr Parent = MakeShared<FPluginItem>(TEXT("SearchedPlugin"), EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(TEXT("SearchedPlugin")), true);
			const FTestItemPtr Suite = MakeShared<FSuiteItem>(TEXT("SearchedPlugin"), nullptr);
			const FTestItemPtr Child = MakeShared<FTestCaseItem>(TEXT("UnrelatedToken"), nullptr, nullptr);

			Suite->AddChild(Child);
			Parent->AddChild(Suite);

			const TArray<FTestItemPtr> Roots = { Parent };

			TextFilter->SetRawFilterText(FText::FromString(TEXT("SearchedPlugin")));
			ModularTestRunnerUICore::FFilteredItemsBuilder Builder(CustomFilters, TextFilter);
			Builder.Build(Roots);

			TEST_ASSERT_TRUE(TEXT("Mounting does not drop a plugin the filter matches by name"), IsItemVisible(Builder, Parent));
			TEST_ASSERT_TRUE(TEXT("The matched plugin's tests are shown even though their names differ"), IsItemVisible(Builder, Child));
		});

		It(TEXT("Filter_SuiteNeverIndependentlyVisible"), [this]()
		{
			const TSharedRef<TFilterCollection<FTestItemPtr>> CustomFilters = MakeShared<TFilterCollection<FTestItemPtr>>();
			const TSharedRef<TTextFilter<FTestItemPtr>> TextFilter = MakePluginNameTextFilter();

			const FTestItemPtr Parent = MakeShared<FPluginItem>(TEXT("SuiteHostPlugin"), EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(TEXT("SuiteHostPlugin")), true);
			const FTestItemPtr Suite = MakeShared<FSuiteItem>(TEXT("SuiteOwnToken"), nullptr);
			const FTestItemPtr Child = MakeShared<FTestCaseItem>(TEXT("ChildToken"), nullptr, nullptr);

			Suite->AddChild(Child);
			Parent->AddChild(Suite);

			const TArray<FTestItemPtr> Roots = { Parent };

			TextFilter->SetRawFilterText(FText::FromString(TEXT("SuiteOwnToken")));
			ModularTestRunnerUICore::FFilteredItemsBuilder SuiteMatchBuilder(CustomFilters, TextFilter);
			SuiteMatchBuilder.Build(Roots);

			TEST_ASSERT_FALSE(TEXT("A suite whose own text matches is still hidden without a matching child"), IsItemVisible(SuiteMatchBuilder, Suite));
			TEST_ASSERT_FALSE(TEXT("The parent stays hidden when only the suite's own text matches"), IsItemVisible(SuiteMatchBuilder, Parent));

			TextFilter->SetRawFilterText(FText::FromString(TEXT("ChildToken")));
			ModularTestRunnerUICore::FFilteredItemsBuilder ChildMatchBuilder(CustomFilters, TextFilter);
			ChildMatchBuilder.Build(Roots);

			TEST_ASSERT_TRUE(TEXT("The suite is visible only through its matching child"), IsItemVisible(ChildMatchBuilder, Suite));
		});
	});

	Describe(TEXT("ParseBracketTags"), [this]()
	{
		It(TEXT("Parse_BracketTokensSplitTrimAndDedup"), [this]()
		{
			const TArray<FString> Two = ModularTestRunnerUICore::ParseBracketTags(TEXT("[Smoke][JIP]"));
			TEST_ASSERT_EQUAL_INT(TEXT("Two adjacent bracket tokens split"), Two.Num(), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("First token retains brackets"), Two[0], TEXT("[Smoke]"));
			TEST_ASSERT_EQUAL_STRING(TEXT("Second token retains brackets"), Two[1], TEXT("[JIP]"));

			TEST_ASSERT_EQUAL_INT(TEXT("Empty string yields no tokens"), ModularTestRunnerUICore::ParseBracketTags(TEXT("")).Num(), 0);
			TEST_ASSERT_EQUAL_INT(TEXT("Unterminated bracket yields no tokens"), ModularTestRunnerUICore::ParseBracketTags(TEXT("[Smoke")).Num(), 0);

			const TArray<FString> Spaced = ModularTestRunnerUICore::ParseBracketTags(TEXT("[Smoke] [JIP]"));
			TEST_ASSERT_EQUAL_INT(TEXT("Whitespace between tokens is tolerated"), Spaced.Num(), 2);
		});
	});

	Describe(TEXT("CollectDistinctTags"), [this]()
	{
		It(TEXT("Collect_UnionsSortsAndDedupsTestTags"), [this]()
		{
			const FTestItemPtr Plugin = MakeShared<FPluginItem>(TEXT("P"), EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(TEXT("P")), true);
			const FTestItemPtr Suite = MakeShared<FSuiteItem>(TEXT("P"), nullptr);
			Suite->AddChild(MakeTaggedTest(TEXT("P"), TEXT("[Smoke][Fast]")));
			Suite->AddChild(MakeTaggedTest(TEXT("P"), TEXT("[Smoke]")));
			Plugin->AddChild(Suite);

			const TArray<FString> Tags = ModularTestRunnerUICore::CollectDistinctTags({ Plugin });
			TEST_ASSERT_EQUAL_INT(TEXT("Distinct union across tests"), Tags.Num(), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("Sorted first"), Tags[0], TEXT("[Fast]"));
			TEST_ASSERT_EQUAL_STRING(TEXT("Sorted second"), Tags[1], TEXT("[Smoke]"));
			TEST_ASSERT_EQUAL_INT(TEXT("Empty tree yields none"), ModularTestRunnerUICore::CollectDistinctTags({}).Num(), 0);
		});
	});

	Describe(TEXT("TagsFilter"), [this]()
	{
		It(TEXT("Tags_PositiveExpressionGatesTestRowsOnly"), [this]()
		{
			const TSharedRef<TFilterCollection<FTestItemPtr>> CustomFilters = MakeShared<TFilterCollection<FTestItemPtr>>();
			const TSharedRef<TTextFilter<FTestItemPtr>> NameFilter = MakePluginNameTextFilter();
			const TSharedRef<TTextFilter<FTestItemPtr>> TagsFilter = MakeTagTokensTextFilter();

			const FTestItemPtr Plugin = MakeShared<FPluginItem>(TEXT("P"), EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(TEXT("P")), true);
			const FTestItemPtr Suite = MakeShared<FSuiteItem>(TEXT("P"), nullptr);
			const FTestItemPtr Smoke = MakeTaggedTest(TEXT("P"), TEXT("[Smoke]"));
			const FTestItemPtr Slow = MakeTaggedTest(TEXT("P"), TEXT("[Slow]"));
			Suite->AddChild(Smoke);
			Suite->AddChild(Slow);
			Plugin->AddChild(Suite);

			TagsFilter->SetRawFilterText(FText::FromString(TEXT("[Smoke]")));
			ModularTestRunnerUICore::FFilteredItemsBuilder Builder(CustomFilters, NameFilter, TagsFilter);
			Builder.Build({ Plugin });

			TEST_ASSERT_TRUE(TEXT("Smoke test visible under [Smoke]"), IsItemVisible(Builder, Smoke));
			TEST_ASSERT_FALSE(TEXT("Slow test hidden under [Smoke]"), IsItemVisible(Builder, Slow));
			TEST_ASSERT_TRUE(TEXT("Parent visible through the matching child"), IsItemVisible(Builder, Plugin));
		});

		It(TEXT("Tags_NegationShowsUntaggedTest"), [this]()
		{
			const TSharedRef<TFilterCollection<FTestItemPtr>> CustomFilters = MakeShared<TFilterCollection<FTestItemPtr>>();
			const TSharedRef<TTextFilter<FTestItemPtr>> NameFilter = MakePluginNameTextFilter();
			const TSharedRef<TTextFilter<FTestItemPtr>> TagsFilter = MakeTagTokensTextFilter();

			const FTestItemPtr Plugin = MakeShared<FPluginItem>(TEXT("P"), EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(TEXT("P")), true);
			const FTestItemPtr Suite = MakeShared<FSuiteItem>(TEXT("P"), nullptr);
			const FTestItemPtr Untagged = MakeShared<FTestCaseItem>(TEXT("P"), GetDefault<UModularTestRunnerUISuite>(), NewObject<UModularTestRunnerUISmokeTest>(GetTransientPackage()));
			Suite->AddChild(Untagged);
			Plugin->AddChild(Suite);

			TagsFilter->SetRawFilterText(FText::FromString(TEXT("NOT [Slow]")));
			ModularTestRunnerUICore::FFilteredItemsBuilder Builder(CustomFilters, NameFilter, TagsFilter);
			Builder.Build({ Plugin });

			TEST_ASSERT_TRUE(TEXT("An untagged test is SHOWN under NOT [Slow] (negation of a no-match)"), IsItemVisible(Builder, Untagged));
		});

		It(TEXT("Tags_ChildlessPluginNotHiddenByTagFilter"), [this]()
		{
			const TSharedRef<TFilterCollection<FTestItemPtr>> CustomFilters = MakeShared<TFilterCollection<FTestItemPtr>>();
			const TSharedRef<TTextFilter<FTestItemPtr>> NameFilter = MakePluginNameTextFilter();
			const TSharedRef<TTextFilter<FTestItemPtr>> TagsFilter = MakeTagTokensTextFilter();

			const FTestItemPtr Childless = MakeChildlessPlugin(TEXT("UnmountedPlugin"), EPluginMountState::Unmounted);

			TagsFilter->SetRawFilterText(FText::FromString(TEXT("[Smoke]")));
			ModularTestRunnerUICore::FFilteredItemsBuilder Positive(CustomFilters, NameFilter, TagsFilter);
			Positive.Build({ Childless });
			TEST_ASSERT_TRUE(TEXT("Childless plugin stays visible under a positive tag filter"), IsItemVisible(Positive, Childless));

			TagsFilter->SetRawFilterText(FText::FromString(TEXT("NOT [Legacy]")));
			ModularTestRunnerUICore::FFilteredItemsBuilder Negative(CustomFilters, NameFilter, TagsFilter);
			Negative.Build({ Childless });
			TEST_ASSERT_TRUE(TEXT("Childless plugin also visible under a negation (no polarity flicker)"), IsItemVisible(Negative, Childless));
		});

		It(TEXT("Tags_CountEqualsDispatchUnderVisibility"), [this]()
		{
			const FString PluginName = TEXT("P");

			const FTestItemPtr Plugin = MakeShared<FPluginItem>(PluginName, EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(PluginName), true);
			const FTestItemPtr Suite = MakeShared<FSuiteItem>(PluginName, nullptr);
			Plugin->AddChild(Suite);

			const FTestItemPtr FirstLeaf = MakeTaggedTest(PluginName, TEXT("[Smoke]"));
			const FTestItemPtr SecondLeaf = MakeTaggedTest(PluginName, TEXT("[Slow]"));
			const FTestItemPtr ThirdLeaf = MakeTaggedTest(PluginName, TEXT("[Smoke][Fast]"));

			FirstLeaf->SetChecked(true);
			SecondLeaf->SetChecked(true);
			ThirdLeaf->SetChecked(true);

			Suite->AddChild(FirstLeaf);
			Suite->AddChild(SecondLeaf);
			Suite->AddChild(ThirdLeaf);

			const TArray<FTestItemPtr> Roots = { Plugin };

			// Key the dispatch map the way the view model does: MakeBroadcastKey over each leaf's path, holding the same instances.
			TMap<FString, TSharedPtr<FTestItemBase>> TestItemsByBroadcastKey;
			TestItemsByBroadcastKey.Add(ModularTestRunnerUICore::MakeBroadcastKey(TEXT("ModularTest.P.Suite.First")), FirstLeaf);
			TestItemsByBroadcastKey.Add(ModularTestRunnerUICore::MakeBroadcastKey(TEXT("ModularTest.P.Suite.Second")), SecondLeaf);
			TestItemsByBroadcastKey.Add(ModularTestRunnerUICore::MakeBroadcastKey(TEXT("ModularTest.P.Suite.Third")), ThirdLeaf);

			const TFunction<bool(const FTestCaseItem&)> IsApplicable = [](const FTestCaseItem&)
			{
				return true;
			};

			const int32 CountUnbound = ModularTestRunnerUICore::ComputeRunConfigCounts(Roots, EMTFBackend::InProcess, IsApplicable, {}).Checked;
			const TSet<FString> BuildUnbound = ModularTestRunnerUICore::BuildCheckedRunPaths(TestItemsByBroadcastKey, IsApplicable, {});
			TEST_ASSERT_EQUAL_INT(TEXT("Unbound visibility counts every checked leaf"), CountUnbound, 3);
			TEST_ASSERT_EQUAL_INT(TEXT("Unbound visibility keeps dispatch equal to the count"), BuildUnbound.Num(), CountUnbound);

			const FTestItemBase* HiddenLeaf = SecondLeaf.Get();
			const TFunction<bool(const TSharedPtr<FTestItemBase>&)> HidesSecond = [HiddenLeaf](const TSharedPtr<FTestItemBase>& Item)
			{
				return Item.Get() != HiddenLeaf;
			};

			const int32 CountSubset = ModularTestRunnerUICore::ComputeRunConfigCounts(Roots, EMTFBackend::InProcess, IsApplicable, HidesSecond).Checked;
			const TSet<FString> BuildSubset = ModularTestRunnerUICore::BuildCheckedRunPaths(TestItemsByBroadcastKey, IsApplicable, HidesSecond);
			TEST_ASSERT_EQUAL_INT(TEXT("Hiding one leaf drops the count by the hidden leaf"), CountSubset, 2);
			TEST_ASSERT_EQUAL_INT(TEXT("Hiding one leaf keeps dispatch equal to the count"), BuildSubset.Num(), CountSubset);

			const TFunction<bool(const TSharedPtr<FTestItemBase>&)> HidesAll = [](const TSharedPtr<FTestItemBase>&)
			{
				return false;
			};

			const int32 CountNone = ModularTestRunnerUICore::ComputeRunConfigCounts(Roots, EMTFBackend::InProcess, IsApplicable, HidesAll).Checked;
			const TSet<FString> BuildNone = ModularTestRunnerUICore::BuildCheckedRunPaths(TestItemsByBroadcastKey, IsApplicable, HidesAll);
			TEST_ASSERT_EQUAL_INT(TEXT("Hiding every leaf counts zero"), CountNone, 0);
			TEST_ASSERT_EQUAL_INT(TEXT("Hiding every leaf empties dispatch, still equal to the count"), BuildNone.Num(), CountNone);
		});
	});
#endif // WITH_MODULAR_TEST_RUNNER
}

#if WITH_MODULAR_TEST_RUNNER

namespace
{
	TSharedPtr<FTestItemBase> MakeMountedPlugin()
	{
		return MakeShared<FPluginItem>(TEXT("Plugin"), EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(TEXT("Plugin")), true);
	}

	TSharedPtr<FTestItemBase> MakeSuite(const UModularTestSuite* Suite)
	{
		return MakeShared<FSuiteItem>(TEXT("Plugin"), Suite);
	}

	TSharedPtr<FTestCaseItem> MakeTestCase(const UModularTestSuite* Suite, const UModularTest* Test, bool bChecked)
	{
		TSharedPtr<FTestCaseItem> TestCase = MakeShared<FTestCaseItem>(TEXT("Plugin"), Suite, Test);
		TestCase->SetChecked(bChecked);

		return TestCase;
	}

	// Count/build Its that don't exercise context exclusion inject this so every checked leaf contributes.
	bool AllLeavesApplicable(const FTestCaseItem&)
	{
		return true;
	}
}

#endif // WITH_MODULAR_TEST_RUNNER

void UModularTestRunnerUICountMultiProcessOnlySuite::DeclareTopology(FMTFEnvBuilder& Builder)
{
	Builder.RequireBackend(EMTFBackend::MultiProcess);
}

bool UModularTestRunnerUIOptOutTest::ShouldRunByDefault_Implementation() const
{
	return false;
}

bool UModularTestRunnerUIOptOutSuite::ShouldRunByDefault_Implementation() const
{
	return false;
}

TSubclassOf<UModularTestSuite> UModularTestRunnerUICheckSpec::GetTestSuite_Implementation() const
{
	return UModularTestRunnerUISuite::StaticClass();
}

void UModularTestRunnerUICheckSpec::Define()
{
#if WITH_MODULAR_TEST_RUNNER
	Describe(TEXT("ApplyCheckCascade"), [this]()
	{
		It(TEXT("Check_CascadeDeclinesOptOut_DirectForces_UncheckNeverDeclines"), [this]()
		{
			const UModularTestSuite* Suite = GetDefault<UModularTestRunnerUISuite>();

			TSharedPtr<FTestItemBase> SuiteItem = MakeSuite(Suite);
			TSharedPtr<FTestCaseItem> RunByDefaultTest = MakeTestCase(Suite, GetDefault<UModularTestRunnerUISmokeTest>(), false);
			TSharedPtr<FTestCaseItem> OptOutTest = MakeTestCase(Suite, GetDefault<UModularTestRunnerUIOptOutTest>(), false);

			SuiteItem->AddChild(RunByDefaultTest);
			SuiteItem->AddChild(OptOutTest);

			const TFunction<bool(const ModularTestRunnerUICore::FTestItemPtr&)> PassesEverything = [](const ModularTestRunnerUICore::FTestItemPtr&)
			{
				return true;
			};

			ModularTestRunnerUICore::ApplyCheckCascade(SuiteItem, /*bChecked=*/true, /*bIsCascade=*/false, /*bRespectFilters=*/false, PassesEverything);

			TEST_ASSERT_TRUE(TEXT("A cascaded check reaches a run-by-default test"), RunByDefaultTest->IsChecked());
			TEST_ASSERT_FALSE(TEXT("A cascaded check declines an opt-out test"), OptOutTest->IsChecked());

			ModularTestRunnerUICore::ApplyCheckCascade(OptOutTest, /*bChecked=*/true, /*bIsCascade=*/false, /*bRespectFilters=*/false, PassesEverything);
			TEST_ASSERT_TRUE(TEXT("A direct click force-checks the opt-out test"), OptOutTest->IsChecked());

			ModularTestRunnerUICore::ApplyCheckCascade(SuiteItem, /*bChecked=*/false, /*bIsCascade=*/false, /*bRespectFilters=*/false, PassesEverything);
			TEST_ASSERT_FALSE(TEXT("A cascaded uncheck never declines the opt-out test"), OptOutTest->IsChecked());
			TEST_ASSERT_FALSE(TEXT("A cascaded uncheck clears the run-by-default test"), RunByDefaultTest->IsChecked());
		});

		It(TEXT("Check_CascadeForcesOptOut_WhenItIsTheSubtreesOnlyTest"), [this]()
		{
			const UModularTestSuite* Suite = GetDefault<UModularTestRunnerUISuite>();

			TSharedPtr<FTestItemBase> SuiteItem = MakeSuite(Suite);
			TSharedPtr<FTestCaseItem> OnlyTest = MakeTestCase(Suite, GetDefault<UModularTestRunnerUIOptOutTest>(), false);

			SuiteItem->AddChild(OnlyTest);

			const TFunction<bool(const ModularTestRunnerUICore::FTestItemPtr&)> PassesEverything = [](const ModularTestRunnerUICore::FTestItemPtr&)
			{
				return true;
			};

			ModularTestRunnerUICore::ApplyCheckCascade(SuiteItem, /*bChecked=*/true, /*bIsCascade=*/false, /*bRespectFilters=*/false, PassesEverything);

			TEST_ASSERT_TRUE(TEXT("A cascaded check forces the only test on when it is the suite's sole opt-out leaf"), OnlyTest->IsChecked());
		});

		It(TEXT("Check_CascadeForcesOptOut_ChildlessSiblingSuiteDoesNotMaskIt"), [this]()
		{
			const UModularTestSuite* Suite = GetDefault<UModularTestRunnerUISuite>();

			TSharedPtr<FTestItemBase> Plugin = MakeMountedPlugin();
			TSharedPtr<FTestItemBase> EmptySuite = MakeSuite(Suite);
			TSharedPtr<FTestItemBase> OptOutSuite = MakeSuite(Suite);
			TSharedPtr<FTestCaseItem> OnlyTest = MakeTestCase(Suite, GetDefault<UModularTestRunnerUIOptOutTest>(), false);

			Plugin->AddChild(EmptySuite);
			Plugin->AddChild(OptOutSuite);
			OptOutSuite->AddChild(OnlyTest);

			const TFunction<bool(const ModularTestRunnerUICore::FTestItemPtr&)> PassesEverything = [](const ModularTestRunnerUICore::FTestItemPtr&)
			{
				return true;
			};

			ModularTestRunnerUICore::ApplyCheckCascade(Plugin, /*bChecked=*/true, /*bIsCascade=*/false, /*bRespectFilters=*/false, PassesEverything);

			TEST_ASSERT_TRUE(TEXT("A childless sibling suite must not read as a run-by-default descendant and mask the real opt-out leaf"), OnlyTest->IsChecked());
		});

		It(TEXT("Check_RespectFiltersThreadsThroughRecursion"), [this]()
		{
			const UModularTestSuite* Suite = GetDefault<UModularTestRunnerUISuite>();
			const UModularTest* Test = GetDefault<UModularTestRunnerUISmokeTest>();

			TSharedPtr<FTestItemBase> Plugin = MakeMountedPlugin();
			TSharedPtr<FTestItemBase> SuiteItem = MakeSuite(Suite);
			TSharedPtr<FTestCaseItem> MatchingLeaf = MakeTestCase(Suite, Test, false);
			TSharedPtr<FTestCaseItem> NonMatchingLeaf = MakeTestCase(Suite, Test, false);

			Plugin->AddChild(SuiteItem);
			SuiteItem->AddChild(MatchingLeaf);
			SuiteItem->AddChild(NonMatchingLeaf);

			const ModularTestRunnerUICore::FTestItemPtr MatchTarget = MatchingLeaf;
			const TFunction<bool(const ModularTestRunnerUICore::FTestItemPtr&)> PassesOnlyMatch = [MatchTarget](const ModularTestRunnerUICore::FTestItemPtr& Item)
			{
				return Item == MatchTarget;
			};

			ModularTestRunnerUICore::ApplyCheckCascade(Plugin, /*bChecked=*/true, /*bIsCascade=*/false, /*bRespectFilters=*/false, PassesOnlyMatch);
			TEST_ASSERT_TRUE(TEXT("Filters off, the cascade checks the matching leaf"), MatchingLeaf->IsChecked());
			TEST_ASSERT_TRUE(TEXT("Filters off, the cascade checks the non-matching leaf too"), NonMatchingLeaf->IsChecked());

			MatchingLeaf->SetChecked(false);
			NonMatchingLeaf->SetChecked(false);

			ModularTestRunnerUICore::ApplyCheckCascade(Plugin, /*bChecked=*/true, /*bIsCascade=*/false, /*bRespectFilters=*/true, PassesOnlyMatch);
			TEST_ASSERT_TRUE(TEXT("Filters on, the cascade still reaches the matching leaf beneath filtered-out ancestors"), MatchingLeaf->IsChecked());
			TEST_ASSERT_FALSE(TEXT("Filters on, the cascade gates out the non-matching leaf"), NonMatchingLeaf->IsChecked());
		});
	});

	Describe(TEXT("GetCheckState"), [this]()
	{
		It(TEXT("Check_TriStateReadout"), [this]()
		{
			const UModularTestSuite* Suite = GetDefault<UModularTestRunnerUISuite>();
			const UModularTest* Test = GetDefault<UModularTestRunnerUISmokeTest>();

			TSharedPtr<FTestItemBase> SuiteItem = MakeSuite(Suite);
			TSharedPtr<FTestCaseItem> FirstTest = MakeTestCase(Suite, Test, true);
			TSharedPtr<FTestCaseItem> SecondTest = MakeTestCase(Suite, Test, true);

			SuiteItem->AddChild(FirstTest);
			SuiteItem->AddChild(SecondTest);

			TEST_ASSERT_TRUE(TEXT("All children checked reads as Checked"), SuiteItem->GetCheckState() == ECheckBoxState::Checked);

			FirstTest->SetChecked(false);
			SecondTest->SetChecked(false);
			TEST_ASSERT_TRUE(TEXT("No children checked reads as Unchecked"), SuiteItem->GetCheckState() == ECheckBoxState::Unchecked);

			FirstTest->SetChecked(true);
			TEST_ASSERT_TRUE(TEXT("A mix of checked and unchecked children reads as Undetermined"), SuiteItem->GetCheckState() == ECheckBoxState::Undetermined);
		});
	});

	Describe(TEXT("ComputeAllItemsCheckState"), [this]()
	{
		It(TEXT("AllItems_UniformCheckedLeavesReadChecked"), [this]()
		{
			const TSharedPtr<FPluginItem> Plugin = MakeShared<FPluginItem>(TEXT("PluginA"), EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(TEXT("PluginA")), true);
			const TSharedPtr<FSuiteItem> Suite = MakeShared<FSuiteItem>(TEXT("PluginA"), GetDefault<UModularTestRunnerUISuite>());
			const TSharedPtr<FTestCaseItem> FirstLeaf = MakeShared<FTestCaseItem>(TEXT("PluginA"), GetDefault<UModularTestRunnerUISuite>(), GetDefault<UModularTestRunnerUISmokeTest>());
			const TSharedPtr<FTestCaseItem> SecondLeaf = MakeShared<FTestCaseItem>(TEXT("PluginA"), GetDefault<UModularTestRunnerUISuite>(), GetDefault<UModularTestRunnerUITaggedSmoke>());

			Plugin->AddChild(Suite);
			Suite->AddChild(FirstLeaf);
			Suite->AddChild(SecondLeaf);

			const TArray<TSharedPtr<FTestItemBase>> Roots = { Plugin };

			const TOptional<ECheckBoxState> AllChecked = ModularTestRunnerUICore::ComputeAllItemsCheckState(Roots);
			TEST_REQUIRE_TRUE(TEXT("A tree with checkable leaves folds to a set state"), AllChecked.IsSet());
			TEST_ASSERT_TRUE(TEXT("Uniformly checked leaves read Checked"), AllChecked.GetValue() == ECheckBoxState::Checked);

			FirstLeaf->SetChecked(false);
			SecondLeaf->SetChecked(false);

			const TOptional<ECheckBoxState> NoneChecked = ModularTestRunnerUICore::ComputeAllItemsCheckState(Roots);
			TEST_REQUIRE_TRUE(TEXT("The unchecked fold still reads a set state"), NoneChecked.IsSet());
			TEST_ASSERT_TRUE(TEXT("Uniformly unchecked leaves read Unchecked"), NoneChecked.GetValue() == ECheckBoxState::Unchecked);
		});

		It(TEXT("AllItems_MixedLeavesReadUndetermined"), [this]()
		{
			const TSharedPtr<FPluginItem> Plugin = MakeShared<FPluginItem>(TEXT("PluginA"), EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(TEXT("PluginA")), true);
			const TSharedPtr<FSuiteItem> Suite = MakeShared<FSuiteItem>(TEXT("PluginA"), GetDefault<UModularTestRunnerUISuite>());
			const TSharedPtr<FTestCaseItem> CheckedLeaf = MakeShared<FTestCaseItem>(TEXT("PluginA"), GetDefault<UModularTestRunnerUISuite>(), GetDefault<UModularTestRunnerUISmokeTest>());
			const TSharedPtr<FTestCaseItem> UncheckedLeaf = MakeShared<FTestCaseItem>(TEXT("PluginA"), GetDefault<UModularTestRunnerUISuite>(), GetDefault<UModularTestRunnerUITaggedSmoke>());

			UncheckedLeaf->SetChecked(false);

			Plugin->AddChild(Suite);
			Suite->AddChild(CheckedLeaf);
			Suite->AddChild(UncheckedLeaf);

			const TArray<TSharedPtr<FTestItemBase>> Roots = { Plugin };

			const TOptional<ECheckBoxState> Mixed = ModularTestRunnerUICore::ComputeAllItemsCheckState(Roots);
			TEST_REQUIRE_TRUE(TEXT("A mixed tree folds to a set state"), Mixed.IsSet());
			TEST_ASSERT_TRUE(TEXT("Mixed leaves read Undetermined"), Mixed.GetValue() == ECheckBoxState::Undetermined);
		});

		It(TEXT("AllItems_FilterScopesTheFold"), [this]()
		{
			const TSharedPtr<FPluginItem> Plugin = MakeShared<FPluginItem>(TEXT("PluginA"), EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(TEXT("PluginA")), true);
			const TSharedPtr<FSuiteItem> Suite = MakeShared<FSuiteItem>(TEXT("PluginA"), GetDefault<UModularTestRunnerUISuite>());
			const TSharedPtr<FTestCaseItem> VisibleLeaf = MakeShared<FTestCaseItem>(TEXT("PluginA"), GetDefault<UModularTestRunnerUISuite>(), GetDefault<UModularTestRunnerUISmokeTest>());
			const TSharedPtr<FTestCaseItem> HiddenLeaf = MakeShared<FTestCaseItem>(TEXT("PluginA"), GetDefault<UModularTestRunnerUISuite>(), GetDefault<UModularTestRunnerUITaggedSmoke>());

			HiddenLeaf->SetChecked(false);

			Plugin->AddChild(Suite);
			Suite->AddChild(VisibleLeaf);
			Suite->AddChild(HiddenLeaf);

			const TArray<TSharedPtr<FTestItemBase>> Roots = { Plugin };

			const TFunction<bool(const TSharedPtr<FTestItemBase>&)> OnlyVisibleLeaf = [VisibleLeaf](const TSharedPtr<FTestItemBase>& Item)
			{
				return Item == VisibleLeaf;
			};

			const TOptional<ECheckBoxState> Filtered = ModularTestRunnerUICore::ComputeAllItemsCheckState(Roots, OnlyVisibleLeaf);
			TEST_REQUIRE_TRUE(TEXT("The filtered fold reads a set state"), Filtered.IsSet());
			TEST_ASSERT_TRUE(TEXT("A hidden unchecked leaf does not dilute the visible fold"), Filtered.GetValue() == ECheckBoxState::Checked);
		});

		It(TEXT("AllItems_OptOutLeafFoldsOnlyOnceArmed"), [this]()
		{
			const TSharedPtr<FPluginItem> Plugin = MakeShared<FPluginItem>(TEXT("PluginA"), EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(TEXT("PluginA")), true);
			const TSharedPtr<FSuiteItem> Suite = MakeShared<FSuiteItem>(TEXT("PluginA"), GetDefault<UModularTestRunnerUISuite>());
			const TSharedPtr<FTestCaseItem> ArmedLeaf = MakeShared<FTestCaseItem>(TEXT("PluginA"), GetDefault<UModularTestRunnerUISuite>(), GetDefault<UModularTestRunnerUISmokeTest>());
			const TSharedPtr<FTestCaseItem> OptOutLeaf = MakeShared<FTestCaseItem>(TEXT("PluginA"), GetDefault<UModularTestRunnerUISuite>(), GetDefault<UModularTestRunnerUIOptOutTest>());

			Plugin->AddChild(Suite);
			Suite->AddChild(ArmedLeaf);
			Suite->AddChild(OptOutLeaf);

			const TArray<TSharedPtr<FTestItemBase>> Roots = { Plugin };

			TEST_REQUIRE_TRUE(TEXT("The opt-out leaf starts unchecked and outside run-by-default"), !OptOutLeaf->IsChecked() && !OptOutLeaf->IsRunByDefault());

			const TOptional<ECheckBoxState> WithDormantOptOut = ModularTestRunnerUICore::ComputeAllItemsCheckState(Roots);
			TEST_REQUIRE_TRUE(TEXT("The fold reads a set state while an opt-out leaf sits dormant"), WithDormantOptOut.IsSet());
			TEST_ASSERT_TRUE(TEXT("A dormant opt-out leaf stays out of the fold, so armed leaves read Checked"), WithDormantOptOut.GetValue() == ECheckBoxState::Checked);

			OptOutLeaf->SetChecked(true);

			const TOptional<ECheckBoxState> WithArmedOptOut = ModularTestRunnerUICore::ComputeAllItemsCheckState(Roots);
			TEST_REQUIRE_TRUE(TEXT("The fold still reads a set state once the opt-out leaf is armed"), WithArmedOptOut.IsSet());
			TEST_ASSERT_TRUE(TEXT("An armed opt-out leaf agrees with the armed leaves"), WithArmedOptOut.GetValue() == ECheckBoxState::Checked);

			ArmedLeaf->SetChecked(false);

			const TOptional<ECheckBoxState> MixedWithArmedOptOut = ModularTestRunnerUICore::ComputeAllItemsCheckState(Roots);
			TEST_REQUIRE_TRUE(TEXT("The mixed fold reads a set state"), MixedWithArmedOptOut.IsSet());
			TEST_ASSERT_TRUE(TEXT("A manually armed opt-out leaf is represented, so it dilutes an unchecked neighbour"), MixedWithArmedOptOut.GetValue() == ECheckBoxState::Undetermined);
		});

		It(TEXT("AllItems_FilterFailingParentsDoNotPruneTheirLeaf"), [this]()
		{
			const TSharedPtr<FPluginItem> Plugin = MakeShared<FPluginItem>(TEXT("PluginA"), EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(TEXT("PluginA")), true);
			const TSharedPtr<FSuiteItem> Suite = MakeShared<FSuiteItem>(TEXT("PluginA"), GetDefault<UModularTestRunnerUISuite>());
			const TSharedPtr<FTestCaseItem> VisibleLeaf = MakeShared<FTestCaseItem>(TEXT("PluginA"), GetDefault<UModularTestRunnerUISuite>(), GetDefault<UModularTestRunnerUISmokeTest>());

			Plugin->AddChild(Suite);
			Suite->AddChild(VisibleLeaf);

			const TArray<TSharedPtr<FTestItemBase>> Roots = { Plugin };

			const TFunction<bool(const TSharedPtr<FTestItemBase>&)> OnlyVisibleLeaf = [VisibleLeaf](const TSharedPtr<FTestItemBase>& Item)
			{
				return Item == VisibleLeaf;
			};

			const TOptional<ECheckBoxState> Filtered = ModularTestRunnerUICore::ComputeAllItemsCheckState(Roots, OnlyVisibleLeaf);
			TEST_REQUIRE_TRUE(TEXT("A leaf under filter-failing parents still reaches the fold"), Filtered.IsSet());
			TEST_ASSERT_TRUE(TEXT("The reachable leaf decides the fold on its own"), Filtered.GetValue() == ECheckBoxState::Checked);
		});

		It(TEXT("AllItems_NoCheckableItemsReadsUnset"), [this]()
		{
			const TSharedPtr<FPluginItem> UnmountedPlugin = MakeShared<FPluginItem>(TEXT("PluginA"), EPluginMountState::Unmounted, FModularTestUnresolvedPluginRef(TEXT("PluginA")), true);

			const TArray<TSharedPtr<FTestItemBase>> Roots = { UnmountedPlugin };

			const TOptional<ECheckBoxState> Empty = ModularTestRunnerUICore::ComputeAllItemsCheckState(Roots);
			TEST_ASSERT_FALSE(TEXT("A tree with nothing checkable folds to unset"), Empty.IsSet());
		});
	});

	Describe(TEXT("IsRunByDefault"), [this]()
	{
		It(TEXT("Check_RunByDefaultIsSuiteAndTestConjunction"), [this]()
		{
			const UModularTestSuite* RunByDefaultSuite = GetDefault<UModularTestRunnerUISuite>();
			const UModularTestSuite* OptOutSuite = GetDefault<UModularTestRunnerUIOptOutSuite>();
			const UModularTest* RunByDefaultTest = GetDefault<UModularTestRunnerUISmokeTest>();
			const UModularTest* OptOutTest = GetDefault<UModularTestRunnerUIOptOutTest>();

			const FTestCaseItem SuiteAndTestRun(TEXT("Plugin"), RunByDefaultSuite, RunByDefaultTest);
			const FTestCaseItem SuiteOptsOut(TEXT("Plugin"), OptOutSuite, RunByDefaultTest);
			const FTestCaseItem TestOptsOut(TEXT("Plugin"), RunByDefaultSuite, OptOutTest);
			const FTestCaseItem NeitherRuns(TEXT("Plugin"), OptOutSuite, OptOutTest);

			TEST_ASSERT_TRUE(TEXT("A run-by-default suite and test conjoin to run by default"), SuiteAndTestRun.IsRunByDefault());
			TEST_ASSERT_FALSE(TEXT("An opt-out suite withholds run-by-default from a run-by-default test"), SuiteOptsOut.IsRunByDefault());
			TEST_ASSERT_FALSE(TEXT("An opt-out test withholds run-by-default under a run-by-default suite"), TestOptsOut.IsRunByDefault());
			TEST_ASSERT_FALSE(TEXT("Neither opting in is not run by default"), NeitherRuns.IsRunByDefault());
		});
	});

	Describe(TEXT("SpecItLeafConstruction"), [this]()
	{
		It(TEXT("ItLeaf_ClassQualifiedNameAndClassFlags"), [this]()
		{
			const UModularTestSuite* Suite = GetDefault<UModularTestRunnerUISuite>();
			const UModularTest* OptOutTest = GetDefault<UModularTestRunnerUIOptOutTest>();

			const FTestCaseItem ItLeaf(TEXT("Plugin"), Suite, OptOutTest, TEXT("Registration.Echoes the parent"));

			const FString ExpectedName = OptOutTest->GetClass()->GetName() + TEXT(".Registration.Echoes the parent");
			TEST_ASSERT_EQUAL_STRING(TEXT("An It leaf is named by class-qualified inner path"), ItLeaf.GetDisplayName(), ExpectedName);
			TEST_ASSERT_EQUAL_STRING(TEXT("The details panel shows the per-It name, not the class display name"), ItLeaf.GetDetails().TestName, ExpectedName);
			TEST_ASSERT_FALSE(TEXT("An It leaf inherits the class opt-out"), ItLeaf.IsRunByDefault());
			TEST_ASSERT_FALSE(TEXT("Opt-out leaves start unchecked"), ItLeaf.IsChecked());
		});
	});

	Describe(TEXT("ComputeRunConfigCounts applicability"), [this]()
	{
		It(TEXT("Count_CountsCheckedApplicableLeaves"), [this]()
		{
			const UModularTestSuite* Suite = GetDefault<UModularTestRunnerUISuite>();
			const UModularTest* Test = GetDefault<UModularTestRunnerUISmokeTest>();

			TSharedPtr<FTestItemBase> Plugin = MakeMountedPlugin();
			TSharedPtr<FTestItemBase> SuiteItem = MakeSuite(Suite);
			Plugin->AddChild(SuiteItem);

			SuiteItem->AddChild(MakeTestCase(Suite, Test, true));
			SuiteItem->AddChild(MakeTestCase(Suite, Test, true));
			SuiteItem->AddChild(MakeTestCase(Suite, Test, false));

			TEST_ASSERT_EQUAL_INT(TEXT("Two checked leaves count 2; the unchecked leaf is excluded"), ModularTestRunnerUICore::ComputeRunConfigCounts({ Plugin }, EMTFBackend::InProcess, AllLeavesApplicable).Checked, 2);
		});

		It(TEXT("Count_LifecyclePairsNeverCounted"), [this]()
		{
			const UModularTestSuite* Suite = GetDefault<UModularTestRunnerUISuite>();
			const UModularTest* Test = GetDefault<UModularTestRunnerUISmokeTest>();

			TSharedPtr<FTestItemBase> Plugin = MakeMountedPlugin();
			TSharedPtr<FTestItemBase> SuiteItem = MakeSuite(Suite);
			Plugin->AddChild(SuiteItem);

			SuiteItem->AddChild(MakeTestCase(Suite, Test, true));

			// The executor still dispatches a SuiteSetup/SuiteTeardown pair, but the label promises tests, not paths.
			TEST_ASSERT_EQUAL_INT(TEXT("A lone checked leaf counts exactly 1"), ModularTestRunnerUICore::ComputeRunConfigCounts({ Plugin }, EMTFBackend::InProcess, AllLeavesApplicable).Checked, 1);
		});

		It(TEXT("Count_ContextExcludedLeafNotCounted"), [this]()
		{
			const UModularTestSuite* Suite = GetDefault<UModularTestRunnerUISuite>();
			const UModularTest* Test = GetDefault<UModularTestRunnerUISmokeTest>();

			TSharedPtr<FTestItemBase> Plugin = MakeMountedPlugin();
			TSharedPtr<FTestItemBase> SuiteItem = MakeSuite(Suite);
			Plugin->AddChild(SuiteItem);

			TSharedPtr<FTestCaseItem> AppliesLeaf = MakeTestCase(Suite, Test, true);
			TSharedPtr<FTestCaseItem> ExcludedLeaf = MakeTestCase(Suite, Test, true);

			SuiteItem->AddChild(AppliesLeaf);
			SuiteItem->AddChild(ExcludedLeaf);

			const FTestCaseItem* ExcludedLeafPtr = ExcludedLeaf.Get();
			const TFunction<bool(const FTestCaseItem&)> ExcludesSecondLeaf = [ExcludedLeafPtr](const FTestCaseItem& Leaf)
			{
				return &Leaf != ExcludedLeafPtr;
			};

			// The applicable leaf counts 1; the excluded leaf never dispatches, so it is not counted.
			TEST_ASSERT_EQUAL_INT(TEXT("A context-excluded checked leaf is not counted"), ModularTestRunnerUICore::ComputeRunConfigCounts({ Plugin }, EMTFBackend::InProcess, ExcludesSecondLeaf).Checked, 1);
		});

		It(TEXT("Count_ContextExcludedOnlyLeafCountsZero"), [this]()
		{
			const UModularTestSuite* Suite = GetDefault<UModularTestRunnerUISuite>();
			const UModularTest* Test = GetDefault<UModularTestRunnerUISmokeTest>();

			TSharedPtr<FTestItemBase> Plugin = MakeMountedPlugin();
			TSharedPtr<FTestItemBase> SuiteItem = MakeSuite(Suite);
			Plugin->AddChild(SuiteItem);

			TSharedPtr<FTestCaseItem> OnlyLeaf = MakeTestCase(Suite, Test, true);
			SuiteItem->AddChild(OnlyLeaf);

			const FTestCaseItem* OnlyLeafPtr = OnlyLeaf.Get();
			const TFunction<bool(const FTestCaseItem&)> ExcludesOnlyLeaf = [OnlyLeafPtr](const FTestCaseItem& Leaf)
			{
				return &Leaf != OnlyLeafPtr;
			};

			TEST_ASSERT_EQUAL_INT(TEXT("Excluding a suite's only checked leaf counts zero"), ModularTestRunnerUICore::ComputeRunConfigCounts({ Plugin }, EMTFBackend::InProcess, ExcludesOnlyLeaf).Checked, 0);
		});
	});

	Describe(TEXT("OriginGrouping"), [this]()
	{
		It(TEXT("Origin_ClassifiesEngineFrameworkAndFallsBackToSelfTest"), [this]()
		{
			TEST_ASSERT_TRUE(TEXT("A plugin whose folder is under the engine plugins dir classifies as Engine"), ModularTestRunnerUICore::ClassifyPluginOrigin(TEXT("ModularTestFramework")) == EPluginOrigin::Engine);
			TEST_ASSERT_TRUE(TEXT("A name the plugin manager cannot place is neither engine nor project, so it falls to Self Tests"), ModularTestRunnerUICore::ClassifyPluginOrigin(TEXT("NoSuchPlugin_OriginProbe")) == EPluginOrigin::SelfTest);
		});

		It(TEXT("Origin_BucketsByOriginInFixedOrderOmittingEmpty"), [this]()
		{
			const TSharedPtr<FTestItemBase> EnginePlugin = MakeShared<FPluginItem>(TEXT("EnginePlugin"), EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(TEXT("EnginePlugin")), true);
			const TSharedPtr<FTestItemBase> ProjectPlugin = MakeShared<FPluginItem>(TEXT("ProjectPlugin"), EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(TEXT("ProjectPlugin")), true);
			const TSharedPtr<FTestItemBase> SelfTestPlugin = MakeShared<FPluginItem>(TEXT("SelfTestPlugin"), EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(TEXT("SelfTestPlugin")), true);

			const auto Classify = [](const FString& CandidateName) -> EPluginOrigin
			{
				if (CandidateName == TEXT("EnginePlugin"))
				{
					return EPluginOrigin::Engine;
				}

				if (CandidateName == TEXT("SelfTestPlugin"))
				{
					return EPluginOrigin::SelfTest;
				}

				return EPluginOrigin::Project;
			};

			// Passed out of display order to prove the grouping order is fixed, not the input order.
			const TArray<TSharedPtr<FTestItemBase>> Groups = ModularTestRunnerUICore::BuildOriginGroups({ SelfTestPlugin, ProjectPlugin, EnginePlugin }, Classify);

			TEST_REQUIRE_EQUAL_INT(TEXT("Three populated origins yield three groups"), Groups.Num(), 3);
			TEST_ASSERT_TRUE(TEXT("Group rows report the Group type"), Groups[0]->GetType() == FTestItemBase::Group);
			TEST_ASSERT_EQUAL_STRING(TEXT("Engine group is first"), Groups[0]->GetDisplayName(), TEXT("Engine"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The project group is second and carries the project name"), Groups[1]->GetDisplayName(), FApp::GetProjectName());
			TEST_ASSERT_EQUAL_STRING(TEXT("Self Tests group is third"), Groups[2]->GetDisplayName(), TEXT("Self Tests"));
			TEST_REQUIRE_EQUAL_INT(TEXT("The Engine group holds its one plugin"), Groups[0]->GetChildren().Num(), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("The Engine plugin nests under the Engine group"), Groups[0]->GetChildren()[0]->GetDisplayName(), TEXT("EnginePlugin"));
		});

		It(TEXT("Origin_OmitsEmptyGroupsAndPreservesChildOrder"), [this]()
		{
			const TSharedPtr<FTestItemBase> FirstProject = MakeShared<FPluginItem>(TEXT("Alpha"), EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(TEXT("Alpha")), true);
			const TSharedPtr<FTestItemBase> SecondProject = MakeShared<FPluginItem>(TEXT("Beta"), EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(TEXT("Beta")), true);

			const auto AllProject = [](const FString&) -> EPluginOrigin { return EPluginOrigin::Project; };

			const TArray<TSharedPtr<FTestItemBase>> Groups = ModularTestRunnerUICore::BuildOriginGroups({ FirstProject, SecondProject }, AllProject);

			TEST_REQUIRE_EQUAL_INT(TEXT("A single populated origin yields one group"), Groups.Num(), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("The lone group is the populated project origin, labelled with the project name"), Groups[0]->GetDisplayName(), FApp::GetProjectName());
			TEST_REQUIRE_EQUAL_INT(TEXT("Both project plugins nest under it"), Groups[0]->GetChildren().Num(), 2);
			TEST_ASSERT_EQUAL_STRING(TEXT("Child order is the input order"), Groups[0]->GetChildren()[0]->GetDisplayName(), TEXT("Alpha"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The second child follows"), Groups[0]->GetChildren()[1]->GetDisplayName(), TEXT("Beta"));
		});

		It(TEXT("Origin_ExpandGroupRootsDescendsGroupsAndPassesFlatThrough"), [this]()
		{
			const TSharedPtr<FTestItemBase> FlatPlugin = MakeShared<FPluginItem>(TEXT("Flat"), EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(TEXT("Flat")), true);

			const TArray<TSharedPtr<FTestItemBase>> FlatPassthrough = ModularTestRunnerUICore::ExpandGroupRoots({ FlatPlugin });
			TEST_REQUIRE_EQUAL_INT(TEXT("A flat plugin root passes through unchanged"), FlatPassthrough.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("The passed-through item is the same plugin"), FlatPassthrough[0] == FlatPlugin);

			const auto AllProject = [](const FString&) -> EPluginOrigin { return EPluginOrigin::Project; };
			const TArray<TSharedPtr<FTestItemBase>> Groups = ModularTestRunnerUICore::BuildOriginGroups({ FlatPlugin }, AllProject);
			const TArray<TSharedPtr<FTestItemBase>> Descended = ModularTestRunnerUICore::ExpandGroupRoots(Groups);

			TEST_REQUIRE_EQUAL_INT(TEXT("Expanding a group yields its plugin child"), Descended.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("The descended item is the grouped plugin"), Descended[0] == FlatPlugin);
		});

		It(TEXT("Origin_CountsAndCascadeAreEquivalentGroupedOrFlat"), [this]()
		{
			const UModularTestSuite* PlainSuite = GetDefault<UModularTestRunnerUISuite>();
			const UModularTest* Test = GetDefault<UModularTestRunnerUISmokeTest>();

			const TSharedPtr<FTestItemBase> Plugin = MakeMountedPlugin();
			const TSharedPtr<FTestItemBase> SuiteItem = MakeSuite(PlainSuite);
			Plugin->AddChild(SuiteItem);
			SuiteItem->AddChild(MakeTestCase(PlainSuite, Test, true));
			SuiteItem->AddChild(MakeTestCase(PlainSuite, Test, true));

			const auto AllProject = [](const FString&) -> EPluginOrigin { return EPluginOrigin::Project; };
			const TArray<TSharedPtr<FTestItemBase>> Grouped = ModularTestRunnerUICore::BuildOriginGroups({ Plugin }, AllProject);

			const int32 FlatChecked = ModularTestRunnerUICore::ComputeRunConfigCounts({ Plugin }, EMTFBackend::InProcess, AllLeavesApplicable).Checked;
			const int32 GroupedChecked = ModularTestRunnerUICore::ComputeRunConfigCounts(Grouped, EMTFBackend::InProcess, AllLeavesApplicable).Checked;

			TEST_ASSERT_EQUAL_INT(TEXT("A grouped tree counts the same checked leaves as the flat tree"), GroupedChecked, FlatChecked);
			TEST_REQUIRE_EQUAL_INT(TEXT("Both checked leaves are counted through the group"), GroupedChecked, 2);

			const TFunction<bool(const TSharedPtr<FTestItemBase>&)> AlwaysVisible = [](const TSharedPtr<FTestItemBase>&) { return true; };
			ModularTestRunnerUICore::ApplyCheckCascade(Grouped[0], false, false, false, AlwaysVisible);

			TEST_ASSERT_EQUAL_INT(TEXT("Unchecking the group unchecks every leaf beneath it"), ModularTestRunnerUICore::ComputeRunConfigCounts(Grouped, EMTFBackend::InProcess, AllLeavesApplicable).Checked, 0);
			TEST_ASSERT_TRUE(TEXT("The group reads Unchecked after the cascade"), Grouped[0]->GetCheckState() == ECheckBoxState::Unchecked);
		});

		It(TEXT("Origin_SelectMountablePluginsDescendsGroups"), [this]()
		{
			const TSharedPtr<FTestItemBase> UnmountedPlugin = MakeShared<FPluginItem>(TEXT("Mountable"), EPluginMountState::Unmounted, FModularTestUnresolvedPluginRef(TEXT("Mountable")), true);

			const auto AllProject = [](const FString&) -> EPluginOrigin { return EPluginOrigin::Project; };
			const TArray<TSharedPtr<FTestItemBase>> Grouped = ModularTestRunnerUICore::BuildOriginGroups({ UnmountedPlugin }, AllProject);

			const TArray<FPluginItem*> Mountable = ModularTestRunnerUICore::SelectMountablePlugins(Grouped);

			TEST_REQUIRE_EQUAL_INT(TEXT("Mount-all over groups still finds the mountable plugin"), Mountable.Num(), 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("It is the plugin nested under the group"), Mountable[0]->GetDisplayName(), TEXT("Mountable"));
		});
	});

	Describe(TEXT("ComputeRunConfigCounts"), [this]()
	{
		It(TEXT("Counts_MixedSelectionSplitsWillRunAndSkip"), [this]()
		{
			const UModularTestSuite* PlainSuite = GetDefault<UModularTestRunnerUISuite>();
			const UModularTestSuite* MultiProcessSuite = GetDefault<UModularTestRunnerUICountMultiProcessOnlySuite>();
			const UModularTest* Test = GetDefault<UModularTestRunnerUISmokeTest>();

			TSharedPtr<FTestItemBase> Plugin = MakeMountedPlugin();
			TSharedPtr<FTestItemBase> PlainItem = MakeSuite(PlainSuite);
			TSharedPtr<FTestItemBase> MultiProcessItem = MakeSuite(MultiProcessSuite);
			Plugin->AddChild(PlainItem);
			Plugin->AddChild(MultiProcessItem);

			PlainItem->AddChild(MakeTestCase(PlainSuite, Test, true));
			PlainItem->AddChild(MakeTestCase(PlainSuite, Test, true));
			MultiProcessItem->AddChild(MakeTestCase(MultiProcessSuite, Test, true));
			MultiProcessItem->AddChild(MakeTestCase(MultiProcessSuite, Test, true));
			MultiProcessItem->AddChild(MakeTestCase(MultiProcessSuite, Test, false));

			TArray<ModularTestRunnerUICore::FRunConfigSuiteRow> SuiteRows;
			const ModularTestRunnerUICore::FRunConfigCounts Counts = ModularTestRunnerUICore::ComputeRunConfigCounts({ Plugin }, EMTFBackend::InProcess, AllLeavesApplicable, {}, &SuiteRows);

			TEST_ASSERT_EQUAL_INT(TEXT("Every visible checked leaf is counted"), Counts.Checked, 4);
			TEST_ASSERT_EQUAL_INT(TEXT("Only the backend-compatible suite's leaves will run"), Counts.WillRun, 2);
			TEST_ASSERT_EQUAL_INT(TEXT("The mismatched suite counts as one skipping suite"), Counts.SkippedSuites, 1);
			TEST_ASSERT_EQUAL_INT(TEXT("The mismatched suite's checked leaves count as skipped"), Counts.SkippedTests, 2);
			TEST_ASSERT_TRUE(TEXT("A requiring suite gives the selection the backend concept"), Counts.bAnyBackendConcept);
			TEST_REQUIRE_EQUAL_INT(TEXT("Both suites holding checked tests get a row"), SuiteRows.Num(), 2);
			TEST_ASSERT_FALSE(TEXT("The compatible suite's row will not skip"), SuiteRows[0].bWillSkip);
			TEST_ASSERT_EQUAL_INT(TEXT("The compatible suite's row carries its checked count"), SuiteRows[0].CheckedTests, 2);
			TEST_ASSERT_TRUE(TEXT("The mismatched suite's row will skip"), SuiteRows[1].bWillSkip);
			TEST_ASSERT_TRUE(TEXT("The skipping row names the backend it requires"), SuiteRows[1].RequiredBackend.IsSet());
			TEST_ASSERT_EQUAL_STRING(TEXT("The skipping row names its suite"), SuiteRows[1].SuiteDisplayName, TEXT("ModularTestRunnerUICountMultiProcessOnlySuite"));
		});

		It(TEXT("Counts_BackendFlipMovesSkipsButNeverCheckedOrConcept"), [this]()
		{
			const UModularTestSuite* PlainSuite = GetDefault<UModularTestRunnerUISuite>();
			const UModularTestSuite* MultiProcessSuite = GetDefault<UModularTestRunnerUICountMultiProcessOnlySuite>();
			const UModularTest* Test = GetDefault<UModularTestRunnerUISmokeTest>();

			TSharedPtr<FTestItemBase> Plugin = MakeMountedPlugin();
			TSharedPtr<FTestItemBase> PlainItem = MakeSuite(PlainSuite);
			TSharedPtr<FTestItemBase> MultiProcessItem = MakeSuite(MultiProcessSuite);
			Plugin->AddChild(PlainItem);
			Plugin->AddChild(MultiProcessItem);

			PlainItem->AddChild(MakeTestCase(PlainSuite, Test, true));
			MultiProcessItem->AddChild(MakeTestCase(MultiProcessSuite, Test, true));

			const ModularTestRunnerUICore::FRunConfigCounts InProcessCounts = ModularTestRunnerUICore::ComputeRunConfigCounts({ Plugin }, EMTFBackend::InProcess, AllLeavesApplicable);
			const ModularTestRunnerUICore::FRunConfigCounts MultiProcessCounts = ModularTestRunnerUICore::ComputeRunConfigCounts({ Plugin }, EMTFBackend::MultiProcess, AllLeavesApplicable);

			TEST_ASSERT_EQUAL_INT(TEXT("Checked is invariant across the flip"), InProcessCounts.Checked, MultiProcessCounts.Checked);
			TEST_ASSERT_EQUAL_INT(TEXT("The concept bit is invariant across the flip"), InProcessCounts.bAnyBackendConcept ? 1 : 0, MultiProcessCounts.bAnyBackendConcept ? 1 : 0);
			TEST_ASSERT_EQUAL_INT(TEXT("InProcess skips the requiring suite's leaf"), InProcessCounts.WillRun, 1);
			TEST_ASSERT_EQUAL_INT(TEXT("MultiProcess runs everything checked"), MultiProcessCounts.WillRun, 2);
			TEST_ASSERT_EQUAL_INT(TEXT("MultiProcess skips nothing"), MultiProcessCounts.SkippedSuites, 0);
		});

		It(TEXT("Counts_HiddenCheckedLeafDropsFromEveryCount"), [this]()
		{
			const UModularTestSuite* MultiProcessSuite = GetDefault<UModularTestRunnerUICountMultiProcessOnlySuite>();
			const UModularTest* Test = GetDefault<UModularTestRunnerUISmokeTest>();

			TSharedPtr<FTestItemBase> Plugin = MakeMountedPlugin();
			TSharedPtr<FTestItemBase> MultiProcessItem = MakeSuite(MultiProcessSuite);
			Plugin->AddChild(MultiProcessItem);

			TSharedPtr<FTestCaseItem> VisibleLeaf = MakeTestCase(MultiProcessSuite, Test, true);
			TSharedPtr<FTestCaseItem> HiddenLeaf = MakeTestCase(MultiProcessSuite, Test, true);
			MultiProcessItem->AddChild(VisibleLeaf);
			MultiProcessItem->AddChild(HiddenLeaf);

			const FTestItemBase* HiddenLeafPtr = HiddenLeaf.Get();
			const TFunction<bool(const TSharedPtr<FTestItemBase>&)> HidesOneLeaf = [HiddenLeafPtr](const TSharedPtr<FTestItemBase>& Item)
			{
				return Item.Get() != HiddenLeafPtr;
			};

			const ModularTestRunnerUICore::FRunConfigCounts Counts = ModularTestRunnerUICore::ComputeRunConfigCounts({ Plugin }, EMTFBackend::InProcess, AllLeavesApplicable, HidesOneLeaf);

			TEST_ASSERT_EQUAL_INT(TEXT("The hidden checked leaf is not counted"), Counts.Checked, 1);
			TEST_ASSERT_EQUAL_INT(TEXT("The hidden leaf is not part of the skip total either"), Counts.SkippedTests, 1);
		});

		It(TEXT("Counts_ZeroCheckedSuiteNeverGivesTheConcept"), [this]()
		{
			const UModularTestSuite* PlainSuite = GetDefault<UModularTestRunnerUISuite>();
			const UModularTestSuite* MultiProcessSuite = GetDefault<UModularTestRunnerUICountMultiProcessOnlySuite>();
			const UModularTest* Test = GetDefault<UModularTestRunnerUISmokeTest>();

			TSharedPtr<FTestItemBase> Plugin = MakeMountedPlugin();
			TSharedPtr<FTestItemBase> PlainItem = MakeSuite(PlainSuite);
			TSharedPtr<FTestItemBase> MultiProcessItem = MakeSuite(MultiProcessSuite);
			Plugin->AddChild(PlainItem);
			Plugin->AddChild(MultiProcessItem);

			PlainItem->AddChild(MakeTestCase(PlainSuite, Test, true));
			MultiProcessItem->AddChild(MakeTestCase(MultiProcessSuite, Test, false));

			const ModularTestRunnerUICore::FRunConfigCounts Counts = ModularTestRunnerUICore::ComputeRunConfigCounts({ Plugin }, EMTFBackend::InProcess, AllLeavesApplicable);

			TEST_ASSERT_EQUAL_INT(TEXT("Only the plain suite's leaf is checked"), Counts.Checked, 1);
			TEST_ASSERT_FALSE(TEXT("A suite with no checked leaves never gives the selection the concept"), Counts.bAnyBackendConcept);
		});

		It(TEXT("Counts_SuiteRowsAreThisWalksBreakdown"), [this]()
		{
			const UModularTestSuite* MultiProcessSuite = GetDefault<UModularTestRunnerUICountMultiProcessOnlySuite>();
			const UModularTest* Test = GetDefault<UModularTestRunnerUISmokeTest>();

			TSharedPtr<FTestItemBase> Plugin = MakeMountedPlugin();

			for (int32 SuiteIndex = 0; SuiteIndex < 6; ++SuiteIndex)
			{
				TSharedPtr<FTestItemBase> MultiProcessItem = MakeSuite(MultiProcessSuite);
				MultiProcessItem->AddChild(MakeTestCase(MultiProcessSuite, Test, true));

				Plugin->AddChild(MultiProcessItem);
			}

			TArray<ModularTestRunnerUICore::FRunConfigSuiteRow> SuiteRows;
			SuiteRows.AddDefaulted();
			SuiteRows[0].SuiteDisplayName = TEXT("stale row from an earlier walk");

			const ModularTestRunnerUICore::FRunConfigCounts Counts = ModularTestRunnerUICore::ComputeRunConfigCounts({ Plugin }, EMTFBackend::InProcess, AllLeavesApplicable, {}, &SuiteRows);

			TEST_ASSERT_EQUAL_INT(TEXT("Every skipping suite row is counted"), Counts.SkippedSuites, 6);
			TEST_REQUIRE_EQUAL_INT(TEXT("The out-param is reset, so the rows are this walk's breakdown"), SuiteRows.Num(), 6);
			TEST_ASSERT_EQUAL_STRING(TEXT("Stale caller content is replaced by this walk's rows"), SuiteRows[0].SuiteDisplayName, TEXT("ModularTestRunnerUICountMultiProcessOnlySuite"));
		});

		It(TEXT("Counts_NonSuiteMiddleItemContributesNothing"), [this]()
		{
			const UModularTestSuite* PlainSuite = GetDefault<UModularTestRunnerUISuite>();
			const UModularTest* Test = GetDefault<UModularTestRunnerUISmokeTest>();

			TSharedPtr<FTestItemBase> Plugin = MakeMountedPlugin();
			TSharedPtr<FTestItemBase> PluginTypedMiddle = MakeMountedPlugin();
			Plugin->AddChild(PluginTypedMiddle);

			PluginTypedMiddle->AddChild(MakeTestCase(PlainSuite, Test, true));

			const ModularTestRunnerUICore::FRunConfigCounts Counts = ModularTestRunnerUICore::ComputeRunConfigCounts({ Plugin }, EMTFBackend::InProcess, AllLeavesApplicable);

			TEST_ASSERT_EQUAL_INT(TEXT("A leaf under a non-suite middle item is not counted"), Counts.Checked, 0);
			TEST_ASSERT_FALSE(TEXT("A non-suite middle item never gives the concept"), Counts.bAnyBackendConcept);
		});
	});

	Describe(TEXT("ComputeRunButtonMode"), [this]()
	{
		It(TEXT("RunButtonMode_EmptySelectionIsRunMode"), [this]()
		{
			const ModularTestRunnerUICore::FRunButtonMode Mode = ModularTestRunnerUICore::ComputeRunButtonMode({});

			TEST_ASSERT_FALSE(TEXT("An empty selection stays in run mode"), Mode.bMountMode);
			TEST_ASSERT_EQUAL_INT(TEXT("An empty selection counts zero mountables"), Mode.SelectedMountableCount, 0);
		});

		It(TEXT("RunButtonMode_SingleMountablePluginIsMountMode"), [this]()
		{
			const TSharedPtr<FTestItemBase> UnmountedPlugin = MakeShared<FPluginItem>(TEXT("Plugin"), EPluginMountState::Unmounted, FModularTestUnresolvedPluginRef(TEXT("Plugin")), true);

			const ModularTestRunnerUICore::FRunButtonMode Mode = ModularTestRunnerUICore::ComputeRunButtonMode({ UnmountedPlugin });

			TEST_ASSERT_TRUE(TEXT("A mountable selection flips to mount mode"), Mode.bMountMode);
			TEST_ASSERT_EQUAL_INT(TEXT("One mountable plugin counts one"), Mode.SelectedMountableCount, 1);
		});

		It(TEXT("RunButtonMode_CountsOnlySelectedMountablePlugins"), [this]()
		{
			const UModularTestSuite* Suite = GetDefault<UModularTestRunnerUISuite>();
			const UModularTest* Test = GetDefault<UModularTestRunnerUISmokeTest>();

			const TSharedPtr<FTestItemBase> FirstMountable = MakeShared<FPluginItem>(TEXT("FirstPlugin"), EPluginMountState::Unmounted, FModularTestUnresolvedPluginRef(TEXT("FirstPlugin")), true);
			const TSharedPtr<FTestItemBase> SecondMountable = MakeShared<FPluginItem>(TEXT("SecondPlugin"), EPluginMountState::MountFailed, FModularTestUnresolvedPluginRef(TEXT("SecondPlugin")), true);
			const TSharedPtr<FTestItemBase> MountedPlugin = MakeMountedPlugin();
			const TSharedPtr<FTestItemBase> SuiteRow = MakeSuite(Suite);
			const TSharedPtr<FTestItemBase> TestLeaf = MakeTestCase(Suite, Test, true);

			const ModularTestRunnerUICore::FRunButtonMode Mode = ModularTestRunnerUICore::ComputeRunButtonMode({ FirstMountable, SecondMountable, MountedPlugin, SuiteRow, TestLeaf });

			TEST_ASSERT_TRUE(TEXT("A mixed selection with mountables is mount mode"), Mode.bMountMode);
			TEST_ASSERT_EQUAL_INT(TEXT("Only the mountable plugins count"), Mode.SelectedMountableCount, 2);
		});

		It(TEXT("RunButtonMode_NoMountablesIsRunMode"), [this]()
		{
			const UModularTestSuite* Suite = GetDefault<UModularTestRunnerUISuite>();

			const ModularTestRunnerUICore::FRunButtonMode Mode = ModularTestRunnerUICore::ComputeRunButtonMode({ MakeMountedPlugin(), MakeSuite(Suite) });

			TEST_ASSERT_FALSE(TEXT("Mounted plugins and non-plugin rows stay in run mode"), Mode.bMountMode);
			TEST_ASSERT_EQUAL_INT(TEXT("Nothing mountable counts zero"), Mode.SelectedMountableCount, 0);
		});

	});

	Describe(TEXT("BuildCheckedRunPaths"), [this]()
	{
		It(TEXT("RunFilter_PathExactExcludesDisplayNameTwins"), [this]()
		{
			const UModularTestSuite* Suite = GetDefault<UModularTestRunnerUISuite>();
			const UModularTest* Test = GetDefault<UModularTestRunnerUISmokeTest>();

			// Both leaves share a display name (same test class) but register under different paths.
			TSharedPtr<FTestItemBase> CheckedTwin = MakeTestCase(Suite, Test, true);
			TSharedPtr<FTestItemBase> UncheckedTwin = MakeTestCase(Suite, Test, false);

			TSharedPtr<FTestItemBase> CheckedSuiteRow = MakeSuite(Suite);
			CheckedSuiteRow->SetChecked(true);

			TMap<FString, TSharedPtr<FTestItemBase>> TestItemsByBroadcastKey;
			TestItemsByBroadcastKey.Add(TEXT("ModularTest.Plugin.SuiteA.Twin"), CheckedTwin);
			TestItemsByBroadcastKey.Add(TEXT("ModularTest.Plugin.SuiteB.Twin"), UncheckedTwin);
			TestItemsByBroadcastKey.Add(TEXT("ModularTest.Plugin.SuiteA"), CheckedSuiteRow);

			const TSet<FString> CheckedRunPaths = ModularTestRunnerUICore::BuildCheckedRunPaths(TestItemsByBroadcastKey, AllLeavesApplicable);

			TEST_ASSERT_EQUAL_INT(TEXT("Only the checked test leaf yields a run path"), CheckedRunPaths.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("The checked twin's exact registered path is present"), CheckedRunPaths.Contains(TEXT("ModularTest.Plugin.SuiteA.Twin")));
			TEST_ASSERT_FALSE(TEXT("The unchecked display-name twin's path does not leak in"), CheckedRunPaths.Contains(TEXT("ModularTest.Plugin.SuiteB.Twin")));
			TEST_ASSERT_FALSE(TEXT("A checked non-test row is excluded"), CheckedRunPaths.Contains(TEXT("ModularTest.Plugin.SuiteA")));
		});

		It(TEXT("RunFilter_ContextExcludedLeafDropsFromPaths"), [this]()
		{
			const UModularTestSuite* Suite = GetDefault<UModularTestRunnerUISuite>();
			const UModularTest* Test = GetDefault<UModularTestRunnerUISmokeTest>();

			TSharedPtr<FTestCaseItem> AppliesLeaf = MakeTestCase(Suite, Test, true);
			TSharedPtr<FTestCaseItem> ExcludedLeaf = MakeTestCase(Suite, Test, true);

			TMap<FString, TSharedPtr<FTestItemBase>> TestItemsByBroadcastKey;
			TestItemsByBroadcastKey.Add(TEXT("ModularTest.Plugin.SuiteA.Applies"), AppliesLeaf);
			TestItemsByBroadcastKey.Add(TEXT("ModularTest.Plugin.SuiteB.Excluded"), ExcludedLeaf);

			const FTestCaseItem* ExcludedLeafPtr = ExcludedLeaf.Get();
			const TFunction<bool(const FTestCaseItem&)> ExcludesSecondLeaf = [ExcludedLeafPtr](const FTestCaseItem& Leaf)
			{
				return &Leaf != ExcludedLeafPtr;
			};

			const TSet<FString> CheckedRunPaths = ModularTestRunnerUICore::BuildCheckedRunPaths(TestItemsByBroadcastKey, ExcludesSecondLeaf);

			TEST_ASSERT_EQUAL_INT(TEXT("Only the applicable checked leaf yields a run path"), CheckedRunPaths.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("The applicable leaf's registered path is present"), CheckedRunPaths.Contains(TEXT("ModularTest.Plugin.SuiteA.Applies")));
			TEST_ASSERT_FALSE(TEXT("The context-excluded leaf's path is dropped from dispatch"), CheckedRunPaths.Contains(TEXT("ModularTest.Plugin.SuiteB.Excluded")));
		});
	});
#endif // WITH_MODULAR_TEST_RUNNER
}

#if WITH_MODULAR_TEST_RUNNER

namespace
{
	TSharedPtr<FTestItemBase> MakeTestCase(const UModularTestSuite* Suite, const UModularTest* Test)
	{
		return MakeShared<FTestCaseItem>(TEXT("Plugin"), Suite, Test);
	}
}

#endif // WITH_MODULAR_TEST_RUNNER

TSubclassOf<UModularTestSuite> UModularTestRunnerUIRoutingSpec::GetTestSuite_Implementation() const
{
	return UModularTestRunnerUISuite::StaticClass();
}

void UModularTestRunnerUIRoutingSpec::Define()
{
#if WITH_MODULAR_TEST_RUNNER
	Describe(TEXT("MakeBroadcastKey"), [this]()
	{
		It(TEXT("BroadcastKey_MatchesShimNamingContract"), [this]()
		{
			// The shim ctor unregisters by name unconditionally; a GUID suffix stops the fixture from evicting a live test.
			const FString SpacedFullName = TEXT("ModularTest.Fixture Plugin.Fixture Suite.Fixture Test ") + FGuid::NewGuid().ToString(EGuidFormats::Digits);

			FMTFAutomationShim Shim(SpacedFullName, EAutomationTestFlags::None);

			const FString BroadcastKey = ModularTestRunnerUICore::MakeBroadcastKey(SpacedFullName);

			TEST_ASSERT_FALSE(TEXT("The spaced fixture path carries spaces for the key transform to act on"), BroadcastKey.Contains(TEXT(" ")));
			TEST_ASSERT_EQUAL_STRING(TEXT("MakeBroadcastKey matches the shim's registered full name for the same spaced path"), BroadcastKey, Shim.GetTestFullName());
		});
	});

	Describe(TEXT("LookupByBroadcastKey"), [this]()
	{
		It(TEXT("Routing_LookupByBroadcastKeyRawFindAsymmetry"), [this]()
		{
			const UModularTestSuite* Suite = GetDefault<UModularTestRunnerUISuite>();
			const UModularTest* Test = GetDefault<UModularTestRunnerUISmokeTest>();

			const FString SpacedFullName = TEXT("ModularTest.Plugin.Fixture Suite.Fixture Test");
			const FString BroadcastKey = ModularTestRunnerUICore::MakeBroadcastKey(SpacedFullName);

			const TSharedPtr<FTestItemBase> RoutedItem = MakeTestCase(Suite, Test);

			TMap<FString, TSharedPtr<FTestItemBase>> TestItemsByBroadcastKey;
			TestItemsByBroadcastKey.Add(BroadcastKey, RoutedItem);

			TEST_ASSERT_TRUE(TEXT("The lookup's raw FindRef misses the un-normalized spaced name"), ModularTestRunnerUICore::LookupByBroadcastKey(TestItemsByBroadcastKey, SpacedFullName) == nullptr);
			TEST_ASSERT_TRUE(TEXT("The already-underscored broadcast name hits its item"), ModularTestRunnerUICore::LookupByBroadcastKey(TestItemsByBroadcastKey, BroadcastKey) == RoutedItem);
		});

		It(TEXT("Routing_TwoItLeavesResolveIndependently"), [this]()
		{
			const UModularTestSuite* Suite = GetDefault<UModularTestRunnerUISuite>();
			const UModularTest* Test = GetDefault<UModularTestRunnerUISmokeTest>();

			const TSharedPtr<FTestCaseItem> FirstIt = MakeShared<FTestCaseItem>(TEXT("Plugin"), Suite, Test, TEXT("Group.First case"));
			const TSharedPtr<FTestCaseItem> SecondIt = MakeShared<FTestCaseItem>(TEXT("Plugin"), Suite, Test, TEXT("Group.Second case"));

			TMap<FString, TSharedPtr<FTestItemBase>> Map;
			TEST_ASSERT_TRUE(TEXT("First It path inserts"), ModularTestRunnerUICore::TryAddBroadcastKey(Map, TEXT("ModularTest.Plugin.Suite.Spec.Group.First case"), FirstIt));
			TEST_ASSERT_TRUE(TEXT("Second It path inserts"), ModularTestRunnerUICore::TryAddBroadcastKey(Map, TEXT("ModularTest.Plugin.Suite.Spec.Group.Second case"), SecondIt));

			const TSharedPtr<FTestItemBase> FirstHit = ModularTestRunnerUICore::LookupByBroadcastKey(Map, TEXT("ModularTest.Plugin.Suite.Spec.Group.First_case"));
			TEST_ASSERT_TRUE(TEXT("An It broadcast resolves to its own leaf, not a sibling"), FirstHit == FirstIt);
		});

		It(TEXT("Routing_UnderscoreTwinItPathsCollideDetectably"), [this]()
		{
			const UModularTestSuite* Suite = GetDefault<UModularTestRunnerUISuite>();
			const UModularTest* Test = GetDefault<UModularTestRunnerUISmokeTest>();

			const TSharedPtr<FTestCaseItem> SpacedIt = MakeShared<FTestCaseItem>(TEXT("Plugin"), Suite, Test, TEXT("round trip"));
			const TSharedPtr<FTestCaseItem> UnderscoredIt = MakeShared<FTestCaseItem>(TEXT("Plugin"), Suite, Test, TEXT("round_trip"));

			TMap<FString, TSharedPtr<FTestItemBase>> Map;
			TEST_ASSERT_TRUE(TEXT("The spaced path inserts"), ModularTestRunnerUICore::TryAddBroadcastKey(Map, TEXT("ModularTest.Plugin.Suite.Spec.round trip"), SpacedIt));
			TEST_ASSERT_FALSE(TEXT("The underscore twin is rejected, not silently overwritten"), ModularTestRunnerUICore::TryAddBroadcastKey(Map, TEXT("ModularTest.Plugin.Suite.Spec.round_trip"), UnderscoredIt));
			TEST_ASSERT_TRUE(TEXT("The first leaf keeps its routing"), ModularTestRunnerUICore::LookupByBroadcastKey(Map, TEXT("ModularTest.Plugin.Suite.Spec.round_trip")) == SpacedIt);
		});
	});

	Describe(TEXT("MergeTestStatus"), [this]()
	{
		It(TEXT("Status_MergePrecedence"), [this]()
		{
			TEST_ASSERT_TRUE(TEXT("A prior Fail stays sticky when a later Success arrives"), ModularTestRunnerUICore::MergeTestStatus(EAutomationState::Fail, EAutomationState::Success) == EAutomationState::Fail);
			TEST_ASSERT_TRUE(TEXT("A new Fail overrides a prior Success"), ModularTestRunnerUICore::MergeTestStatus(EAutomationState::Success, EAutomationState::Fail) == EAutomationState::Fail);
			TEST_ASSERT_TRUE(TEXT("Success is not overwritten by a later Skipped"), ModularTestRunnerUICore::MergeTestStatus(EAutomationState::Success, EAutomationState::Skipped) == EAutomationState::Success);
		});
	});

	Describe(TEXT("HasSkipEntry"), [this]()
	{
		It(TEXT("Skip_InfoEntryMarkerExactMatch"), [this]()
		{
			FAutomationTestExecutionInfo BareSkip;
			BareSkip.AddEvent(FAutomationEvent(EAutomationEventType::Info, TEXT("Skipped")), 0, false);
			TEST_ASSERT_TRUE(TEXT("A bare 'Skipped' Info entry marks a skip"), ModularTestRunnerUICore::HasSkipEntry(BareSkip));

			FAutomationTestExecutionInfo ReasonedSkip;
			ReasonedSkip.AddEvent(FAutomationEvent(EAutomationEventType::Info, TEXT("Skipped: fixture reason")), 0, false);
			TEST_ASSERT_TRUE(TEXT("A 'Skipped: reason' Info entry marks a skip"), ModularTestRunnerUICore::HasSkipEntry(ReasonedSkip));

			FAutomationTestExecutionInfo NonSkip;
			NonSkip.AddEvent(FAutomationEvent(EAutomationEventType::Info, TEXT("Completed cleanly")), 0, false);
			TEST_ASSERT_FALSE(TEXT("A non-skip Info entry does not mark a skip"), ModularTestRunnerUICore::HasSkipEntry(NonSkip));

			FAutomationTestExecutionInfo ErrorTypedSkip;
			ErrorTypedSkip.AddEvent(FAutomationEvent(EAutomationEventType::Error, TEXT("Skipped")), 0, false);
			TEST_ASSERT_FALSE(TEXT("An Error-typed 'Skipped' entry does not mark a skip"), ModularTestRunnerUICore::HasSkipEntry(ErrorTypedSkip));
		});

		It(TEXT("Skip_WarningEntryMarkerMatchesTheCascadeShape"), [this]()
		{
			FAutomationTestExecutionInfo BareCascade;
			BareCascade.AddEvent(FAutomationEvent(EAutomationEventType::Warning, TEXT("Skipped")), 0, false);
			TEST_ASSERT_TRUE(TEXT("A bare 'Skipped' Warning entry marks a skip"), ModularTestRunnerUICore::HasSkipEntry(BareCascade));

			FAutomationTestExecutionInfo ReasonedCascade;
			ReasonedCascade.AddEvent(FAutomationEvent(EAutomationEventType::Warning, TEXT("Skipped: SuiteSetup failed")), 0, false);
			TEST_ASSERT_TRUE(TEXT("A 'Skipped: reason' Warning entry marks a skip, which is the shape a cascaded skip reports"), ModularTestRunnerUICore::HasSkipEntry(ReasonedCascade));

			FAutomationTestExecutionInfo PlainWarning;
			PlainWarning.AddEvent(FAutomationEvent(EAutomationEventType::Warning, TEXT("looked sideways")), 0, false);
			TEST_ASSERT_FALSE(TEXT("An unrelated Warning entry does not mark a skip"), ModularTestRunnerUICore::HasSkipEntry(PlainWarning));
		});
	});

	Describe(TEXT("HasXFailEntry"), [this]()
	{
		It(TEXT("XFail_InfoEntryMarkerPrefixMatch"), [this]()
		{
			FAutomationTestExecutionInfo XFailInfo;
			XFailInfo.AddEvent(FAutomationEvent(EAutomationEventType::Info, TEXT("XFAIL: an expected failure")), 0, false);
			TEST_ASSERT_TRUE(TEXT("An 'XFAIL: ' Info entry marks an expected failure"), ModularTestRunnerUICore::HasXFailEntry(XFailInfo));

			FAutomationTestExecutionInfo NonXFail;
			NonXFail.AddEvent(FAutomationEvent(EAutomationEventType::Info, TEXT("Completed cleanly")), 0, false);
			TEST_ASSERT_FALSE(TEXT("A non-xfail Info entry does not mark an expected failure"), ModularTestRunnerUICore::HasXFailEntry(NonXFail));

			FAutomationTestExecutionInfo ErrorTypedXFail;
			ErrorTypedXFail.AddEvent(FAutomationEvent(EAutomationEventType::Error, TEXT("XFAIL: still an error")), 0, false);
			TEST_ASSERT_FALSE(TEXT("An 'XFAIL:'-texted entry that is not Info-typed does not mark an expected failure"), ModularTestRunnerUICore::HasXFailEntry(ErrorTypedXFail));
		});
	});

	Describe(TEXT("FSuiteItem"), [this]()
	{
		It(TEXT("SuiteLifecycle_FailStickyWithinRun_ResetOnRerun"), [this]()
		{
			const UModularTestSuite* Suite = GetDefault<UModularTestRunnerUISuite>();
			FSuiteItem SuiteItem(TEXT("Plugin"), Suite);

			SuiteItem.SetStatus(EAutomationState::Fail);
			TEST_ASSERT_TRUE(TEXT("A lifecycle Fail records"), SuiteItem.GetLifecycleStatus() == EAutomationState::Fail);

			SuiteItem.SetStatus(EAutomationState::Success);
			TEST_ASSERT_TRUE(TEXT("A later Success cannot clear the sticky lifecycle Fail within the run"), SuiteItem.GetLifecycleStatus() == EAutomationState::Fail);

			SuiteItem.ResetLifecycleStatus();
			TEST_ASSERT_TRUE(TEXT("Reset clears the lifecycle status for the rerun"), SuiteItem.GetLifecycleStatus() == EAutomationState::NotRun);

			SuiteItem.SetStatus(EAutomationState::Success);
			TEST_ASSERT_TRUE(TEXT("After reset the lifecycle accepts a fresh Success"), SuiteItem.GetLifecycleStatus() == EAutomationState::Success);
		});

		It(TEXT("SuiteStatus_RollupPrefersLifecycleFail"), [this]()
		{
			const UModularTestSuite* Suite = GetDefault<UModularTestRunnerUISuite>();
			const UModularTest* Test = GetDefault<UModularTestRunnerUISmokeTest>();

			TSharedPtr<FTestItemBase> PassingChild = MakeTestCase(Suite, Test);
			PassingChild->SetStatus(EAutomationState::Success);

			FSuiteItem SuiteItem(TEXT("Plugin"), Suite);
			SuiteItem.AddChild(PassingChild);

			SuiteItem.SetStatus(EAutomationState::Fail);
			TEST_ASSERT_TRUE(TEXT("A lifecycle Fail outranks a passing child aggregate"), SuiteItem.GetStatus() == EAutomationState::Fail);

			SuiteItem.ResetLifecycleStatus();
			TEST_ASSERT_TRUE(TEXT("With no lifecycle Fail the rollup falls back to the child aggregate"), SuiteItem.GetStatus() == EAutomationState::Success);
		});
	});

	Describe(TEXT("FTestItemBase"), [this]()
	{
		It(TEXT("Status_BaseRollupPrecedenceIncludingInProcess"), [this]()
		{
			const UModularTestSuite* Suite = GetDefault<UModularTestRunnerUISuite>();
			const UModularTest* Test = GetDefault<UModularTestRunnerUISmokeTest>();

			FPluginItem Parent(TEXT("Plugin"), EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(TEXT("Plugin")), true);

			const TSharedPtr<FTestItemBase> FirstChild = MakeTestCase(Suite, Test);
			const TSharedPtr<FTestItemBase> SecondChild = MakeTestCase(Suite, Test);
			Parent.AddChild(FirstChild);
			Parent.AddChild(SecondChild);

			FirstChild->SetStatus(EAutomationState::Fail);
			SecondChild->SetStatus(EAutomationState::InProcess);
			TEST_ASSERT_TRUE(TEXT("Fail outranks InProcess"), Parent.GetStatus() == EAutomationState::Fail);

			FirstChild->SetStatus(EAutomationState::InProcess);
			SecondChild->SetStatus(EAutomationState::Success);
			TEST_ASSERT_TRUE(TEXT("InProcess outranks Success"), Parent.GetStatus() == EAutomationState::InProcess);

			FirstChild->SetStatus(EAutomationState::Success);
			SecondChild->SetStatus(EAutomationState::Skipped);
			TEST_ASSERT_TRUE(TEXT("Success outranks Skipped"), Parent.GetStatus() == EAutomationState::Success);

			FirstChild->SetStatus(EAutomationState::Skipped);
			SecondChild->SetStatus(EAutomationState::NotRun);
			TEST_ASSERT_TRUE(TEXT("Skipped outranks NotRun"), Parent.GetStatus() == EAutomationState::Skipped);

			FirstChild->SetStatus(EAutomationState::NotRun);
			SecondChild->SetStatus(EAutomationState::NotRun);
			TEST_ASSERT_TRUE(TEXT("All NotRun children roll up to NotRun"), Parent.GetStatus() == EAutomationState::NotRun);
		});
	});

	Describe(TEXT("TranslateExecutionEntries"), [this]()
	{
		It(TEXT("Routing_EntryToLogMessagePreservesTypeAndOrder"), [this]()
		{
			FAutomationTestExecutionInfo Info;
			Info.AddEvent(FAutomationEvent(EAutomationEventType::Info, TEXT("first info")), 0, false);
			Info.AddEvent(FAutomationEvent(EAutomationEventType::Warning, TEXT("second warning")), 0, false);
			Info.AddEvent(FAutomationEvent(EAutomationEventType::Error, TEXT("third error")), 0, false);

			const TArray<FTestLogMessage> Messages = ModularTestRunnerUICore::TranslateExecutionEntries(Info);

			TEST_REQUIRE_EQUAL_INT(TEXT("Every execution entry translates to a log message"), Messages.Num(), 3);

			TEST_ASSERT_TRUE(TEXT("First message keeps the Info type in order"), Messages[0].Type == EAutomationEventType::Info);
			TEST_ASSERT_EQUAL_STRING(TEXT("First message keeps its text in order"), Messages[0].Text, TEXT("first info"));

			TEST_ASSERT_TRUE(TEXT("Second message keeps the Warning type in order"), Messages[1].Type == EAutomationEventType::Warning);
			TEST_ASSERT_EQUAL_STRING(TEXT("Second message keeps its text in order"), Messages[1].Text, TEXT("second warning"));

			TEST_ASSERT_TRUE(TEXT("Third message keeps the Error type in order"), Messages[2].Type == EAutomationEventType::Error);
			TEST_ASSERT_EQUAL_STRING(TEXT("Third message keeps its text in order"), Messages[2].Text, TEXT("third error"));
		});
	});
#endif // WITH_MODULAR_TEST_RUNNER
}

#if WITH_MODULAR_TEST_RUNNER

namespace
{
	TSharedPtr<FTestItemBase> MakePlugin(const FString& Name, EPluginMountState MountState, bool bAllEntryRefsLocal)
	{
		return MakeShared<FPluginItem>(Name, MountState, FModularTestUnresolvedPluginRef(Name), bAllEntryRefsLocal);
	}
}

#endif // WITH_MODULAR_TEST_RUNNER

TSubclassOf<UModularTestSuite> UModularTestRunnerUIRunSpec::GetTestSuite_Implementation() const
{
	return UModularTestRunnerUISuite::StaticClass();
}

void UModularTestRunnerUIRunSpec::Define()
{
#if WITH_MODULAR_TEST_RUNNER
	Describe(TEXT("RunTally"), [this]()
	{
		It(TEXT("Tally_AccumulateEmitReset"), [this]()
		{
			TSharedPtr<FTestItemBase> ParticipatingRoot = MakePlugin(TEXT("ParticipatingPlugin"), EPluginMountState::Mounted, true);
			TSharedPtr<FTestItemBase> OtherRoot = MakePlugin(TEXT("OtherPlugin"), EPluginMountState::Mounted, true);
			const TArray<TSharedPtr<FTestItemBase>> RootItems = { ParticipatingRoot, OtherRoot };

			ModularTestRunnerUICore::FRunTally Tally;
			ModularTestRunnerUICore::AccumulateTestEnd(Tally, EAutomationState::Success, TEXT("ParticipatingPlugin"), false);
			ModularTestRunnerUICore::AccumulateTestEnd(Tally, EAutomationState::Fail, TEXT("ParticipatingPlugin"), false);
			ModularTestRunnerUICore::AccumulateTestEnd(Tally, EAutomationState::Skipped, TEXT("ParticipatingPlugin"), false);

			TEST_ASSERT_EQUAL_INT(TEXT("Three ends accumulate into the total"), Tally.Total, 3);
			TEST_ASSERT_EQUAL_INT(TEXT("One passing end tallies as passed"), Tally.Passed, 1);
			TEST_ASSERT_EQUAL_INT(TEXT("One failing end tallies as failed"), Tally.Failed, 1);
			TEST_ASSERT_EQUAL_INT(TEXT("One skipped end tallies as skipped"), Tally.Skipped, 1);
			TEST_ASSERT_EQUAL_INT(TEXT("No expected failure leaves the xfail count zero"), Tally.XFail, 0);

			const bool bEmitted = ModularTestRunnerUICore::EmitAndResetSummary(Tally, RootItems);
			TEST_ASSERT_TRUE(TEXT("A non-empty tally emits its summary"), bEmitted);

			const TArray<TSharedRef<FTestLogMessage>> ParticipatingMessages = ParticipatingRoot->GetMessageLogs();
			TEST_REQUIRE_EQUAL_INT(TEXT("The participating root gets exactly one summary line"), ParticipatingMessages.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("A run with a failure logs the summary as an Error"), ParticipatingMessages[0]->Type == EAutomationEventType::Error);
			TEST_ASSERT_TRUE(TEXT("The summary carries the accumulated counts"), ParticipatingMessages[0]->Text.Contains(TEXT("3 total")) && ParticipatingMessages[0]->Text.Contains(TEXT("1 passed")) && ParticipatingMessages[0]->Text.Contains(TEXT("1 failed")) && ParticipatingMessages[0]->Text.Contains(TEXT("1 skipped")));
			TEST_ASSERT_TRUE(TEXT("The summary reports the split-out xfail count"), ParticipatingMessages[0]->Text.Contains(TEXT("0 xfail")));
			TEST_ASSERT_FALSE(TEXT("With nothing excluded the summary omits the excluded tail"), ParticipatingMessages[0]->Text.Contains(TEXT("excluded")));

			TEST_ASSERT_TRUE(TEXT("A root outside the run's plugin set gets no summary"), OtherRoot->GetMessageLogs().IsEmpty());

			TEST_ASSERT_EQUAL_INT(TEXT("Emitting zeroes the tally total"), Tally.Total, 0);

			const bool bSecondEmit = ModularTestRunnerUICore::EmitAndResetSummary(Tally, RootItems);
			TEST_ASSERT_FALSE(TEXT("A spent tally does not re-emit for a foreign session"), bSecondEmit);
			TEST_ASSERT_EQUAL_INT(TEXT("The second emit appends nothing to the participating root"), ParticipatingRoot->GetMessageLogs().Num(), 1);
		});
	});

	Describe(TEXT("RunSummaryReporting"), [this]()
	{
		It(TEXT("Summary_ExpectedFailureSplitsFromPassed"), [this]()
		{
			TSharedPtr<FTestItemBase> ParticipatingRoot = MakePlugin(TEXT("ParticipatingPlugin"), EPluginMountState::Mounted, true);
			const TArray<TSharedPtr<FTestItemBase>> RootItems = { ParticipatingRoot };

			ModularTestRunnerUICore::FRunTally Tally;
			ModularTestRunnerUICore::AccumulateTestEnd(Tally, EAutomationState::Success, TEXT("ParticipatingPlugin"), false);
			ModularTestRunnerUICore::AccumulateTestEnd(Tally, EAutomationState::Success, TEXT("ParticipatingPlugin"), true);

			TEST_ASSERT_EQUAL_INT(TEXT("Both ends count toward the total"), Tally.Total, 2);
			TEST_ASSERT_EQUAL_INT(TEXT("Only the plain success tallies as passed"), Tally.Passed, 1);
			TEST_ASSERT_EQUAL_INT(TEXT("The expected failure tallies as xfail, not passed"), Tally.XFail, 1);

			ModularTestRunnerUICore::EmitAndResetSummary(Tally, RootItems);

			const TArray<TSharedRef<FTestLogMessage>> Messages = ParticipatingRoot->GetMessageLogs();
			TEST_REQUIRE_EQUAL_INT(TEXT("The participating root gets one summary line"), Messages.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("The summary splits the expected failure out of passed"), Messages[0]->Text.Contains(TEXT("1 passed")) && Messages[0]->Text.Contains(TEXT("1 xfail")));
		});

		It(TEXT("Summary_ExcludedTailAppearsWhenPositive"), [this]()
		{
			TSharedPtr<FTestItemBase> ParticipatingRoot = MakePlugin(TEXT("ParticipatingPlugin"), EPluginMountState::Mounted, true);
			const TArray<TSharedPtr<FTestItemBase>> RootItems = { ParticipatingRoot };

			ModularTestRunnerUICore::FRunTally Tally;
			ModularTestRunnerUICore::AccumulateTestEnd(Tally, EAutomationState::Success, TEXT("ParticipatingPlugin"), false);
			Tally.Excluded = 2;

			ModularTestRunnerUICore::EmitAndResetSummary(Tally, RootItems);

			const TArray<TSharedRef<FTestLogMessage>> Messages = ParticipatingRoot->GetMessageLogs();
			TEST_REQUIRE_EQUAL_INT(TEXT("The participating root gets one summary line"), Messages.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("A positive excluded count appends the context-excluded tail"), Messages[0]->Text.Contains(TEXT("2 excluded (context)")));
		});

		It(TEXT("Summary_AllExcludedRunStillEmits"), [this]()
		{
			TSharedPtr<FTestItemBase> ParticipatingRoot = MakePlugin(TEXT("ParticipatingPlugin"), EPluginMountState::Mounted, true);
			const TArray<TSharedPtr<FTestItemBase>> RootItems = { ParticipatingRoot };

			// No test dispatches when every armed leaf is context-excluded, so the summary must still report what was filtered out.
			ModularTestRunnerUICore::FRunTally Tally;
			Tally.PluginNames.Add(TEXT("ParticipatingPlugin"));
			Tally.Excluded = 3;

			const bool bEmitted = ModularTestRunnerUICore::EmitAndResetSummary(Tally, RootItems);
			TEST_ASSERT_TRUE(TEXT("An all-excluded run still emits its summary"), bEmitted);

			const TArray<TSharedRef<FTestLogMessage>> Messages = ParticipatingRoot->GetMessageLogs();
			TEST_REQUIRE_EQUAL_INT(TEXT("The participating root gets one summary line"), Messages.Num(), 1);
			TEST_ASSERT_TRUE(TEXT("The all-excluded summary reports zero total with the context-excluded tail"), Messages[0]->Text.Contains(TEXT("0 total")) && Messages[0]->Text.Contains(TEXT("3 excluded (context)")));

			const bool bSecondEmit = ModularTestRunnerUICore::EmitAndResetSummary(Tally, RootItems);
			TEST_ASSERT_FALSE(TEXT("The spent all-excluded tally does not re-emit for a foreign session"), bSecondEmit);
		});
	});

	Describe(TEXT("ResetForRun"), [this]()
	{
		It(TEXT("ResetForRun_SweepScope"), [this]()
		{
			const UModularTestSuite* SuiteDefault = GetDefault<UModularTestRunnerUISuite>();
			const UModularTest* TestDefault = GetDefault<UModularTestRunnerUISmokeTest>();

			TSharedPtr<FTestItemBase> ParticipatingRoot = MakePlugin(TEXT("ParticipatingPlugin"), EPluginMountState::Mounted, true);
			ParticipatingRoot->AddMessageLog(FTestLogMessage{ TEXT("plugin row log"), EAutomationEventType::Info });

			TSharedPtr<FSuiteItem> SuiteWithChecked = MakeShared<FSuiteItem>(TEXT("ParticipatingPlugin"), SuiteDefault);
			TSharedPtr<FTestItemBase> CheckedTest = MakeShared<FTestCaseItem>(TEXT("ParticipatingPlugin"), SuiteDefault, TestDefault);
			CheckedTest->SetChecked(true);
			CheckedTest->SetStatus(EAutomationState::Fail);
			CheckedTest->AddMessageLog(FTestLogMessage{ TEXT("checked test log"), EAutomationEventType::Error });
			SuiteWithChecked->AddChild(CheckedTest);
			SuiteWithChecked->SetStatus(EAutomationState::Fail);
			SuiteWithChecked->AddMessageLog(FTestLogMessage{ TEXT("checked suite log"), EAutomationEventType::Error });

			TSharedPtr<FSuiteItem> SuiteWithoutChecked = MakeShared<FSuiteItem>(TEXT("ParticipatingPlugin"), SuiteDefault);
			TSharedPtr<FTestItemBase> UncheckedTest = MakeShared<FTestCaseItem>(TEXT("ParticipatingPlugin"), SuiteDefault, TestDefault);
			UncheckedTest->SetChecked(false);
			UncheckedTest->SetStatus(EAutomationState::Fail);
			UncheckedTest->AddMessageLog(FTestLogMessage{ TEXT("unchecked test log"), EAutomationEventType::Error });
			SuiteWithoutChecked->AddChild(UncheckedTest);
			SuiteWithoutChecked->SetStatus(EAutomationState::Fail);
			SuiteWithoutChecked->AddMessageLog(FTestLogMessage{ TEXT("unchecked suite log"), EAutomationEventType::Error });

			ParticipatingRoot->AddChild(SuiteWithChecked);
			ParticipatingRoot->AddChild(SuiteWithoutChecked);

			TSharedPtr<FTestItemBase> OtherRoot = MakePlugin(TEXT("OtherPlugin"), EPluginMountState::Mounted, true);
			OtherRoot->AddMessageLog(FTestLogMessage{ TEXT("other plugin log"), EAutomationEventType::Info });

			const TArray<TSharedPtr<FTestItemBase>> RootItems = { ParticipatingRoot, OtherRoot };
			const TArray<TSharedPtr<FTestItemBase>> CheckedTests = { CheckedTest };
			const TSet<FString> CheckedPluginNames = { TEXT("ParticipatingPlugin") };

			ModularTestRunnerUICore::FRunTally Tally;
			ModularTestRunnerUICore::AccumulateTestEnd(Tally, EAutomationState::Fail, TEXT("ParticipatingPlugin"), false);

			ModularTestRunnerUICore::ResetForRun(Tally, RootItems, CheckedTests, CheckedPluginNames);

			TEST_ASSERT_TRUE(TEXT("A checked test's status resets to NotRun"), CheckedTest->GetStatus() == EAutomationState::NotRun);
			TEST_ASSERT_TRUE(TEXT("A checked test's logs clear"), CheckedTest->GetMessageLogs().IsEmpty());
			TEST_ASSERT_TRUE(TEXT("A participating plugin row's logs clear"), ParticipatingRoot->GetMessageLogs().IsEmpty());
			TEST_ASSERT_TRUE(TEXT("A suite with a checked child resets its lifecycle status"), SuiteWithChecked->GetLifecycleStatus() == EAutomationState::NotRun);
			TEST_ASSERT_TRUE(TEXT("A suite with a checked child clears its logs"), SuiteWithChecked->GetMessageLogs().IsEmpty());

			TEST_ASSERT_TRUE(TEXT("A suite with no checked child keeps its lifecycle Fail"), SuiteWithoutChecked->GetLifecycleStatus() == EAutomationState::Fail);
			TEST_ASSERT_FALSE(TEXT("A suite with no checked child keeps its logs"), SuiteWithoutChecked->GetMessageLogs().IsEmpty());
			TEST_ASSERT_TRUE(TEXT("An unchecked test keeps its Fail status"), UncheckedTest->GetStatus() == EAutomationState::Fail);
			TEST_ASSERT_FALSE(TEXT("An unchecked test keeps its logs"), UncheckedTest->GetMessageLogs().IsEmpty());
			TEST_ASSERT_FALSE(TEXT("A non-participating plugin row keeps its logs"), OtherRoot->GetMessageLogs().IsEmpty());
			TEST_ASSERT_EQUAL_INT(TEXT("ResetForRun zeroes the tally total"), Tally.Total, 0);
		});
	});

	Describe(TEXT("MountSelection"), [this]()
	{
		It(TEXT("Mount_FilterAndAccumulation"), [this]()
		{
			TSharedPtr<FTestItemBase> UnmountedLocal = MakePlugin(TEXT("UnmountedLocal"), EPluginMountState::Unmounted, true);
			TSharedPtr<FTestItemBase> FailedRemote = MakePlugin(TEXT("FailedRemote"), EPluginMountState::MountFailed, false);
			TSharedPtr<FTestItemBase> AlreadyMounted = MakePlugin(TEXT("AlreadyMounted"), EPluginMountState::Mounted, true);
			TSharedPtr<FTestItemBase> InFlight = MakePlugin(TEXT("InFlight"), EPluginMountState::Mounting, true);
			TSharedPtr<FTestItemBase> NonPlugin = MakeShared<FSuiteItem>(TEXT("UnmountedLocal"), GetDefault<UModularTestRunnerUISuite>());

			const TArray<TSharedPtr<FTestItemBase>> Items = { UnmountedLocal, FailedRemote, AlreadyMounted, InFlight, NonPlugin };

			const TArray<FPluginItem*> Mountable = ModularTestRunnerUICore::SelectMountablePlugins(Items);

			TEST_REQUIRE_EQUAL_INT(TEXT("Only the two CanMount plugins pass the filter"), Mountable.Num(), 2);
			TEST_ASSERT_TRUE(TEXT("Every selected plugin reports CanMount"), Mountable[0]->CanMount() && Mountable[1]->CanMount());

			TArray<FModularTestUnresolvedPluginRef> MountedRefs;
			const bool bFirstAllLocal = ModularTestRunnerUICore::MarkMountingAndAccumulate(Mountable, MountedRefs, EPluginMountState::Mounting);

			TEST_ASSERT_FALSE(TEXT("A batch with a non-local ref reports not-all-local"), bFirstAllLocal);
			TEST_ASSERT_EQUAL_INT(TEXT("The first mount accumulates both refs"), MountedRefs.Num(), 2);
			TEST_ASSERT_TRUE(TEXT("Selected plugins transition to Mounting"), static_cast<FPluginItem&>(*UnmountedLocal).GetMountState() == EPluginMountState::Mounting && static_cast<FPluginItem&>(*FailedRemote).GetMountState() == EPluginMountState::Mounting);

			TSharedPtr<FTestItemBase> AnotherLocal = MakePlugin(TEXT("AnotherLocal"), EPluginMountState::Unmounted, true);
			const TArray<TSharedPtr<FTestItemBase>> SecondItems = { AnotherLocal };
			const TArray<FPluginItem*> SecondMountable = ModularTestRunnerUICore::SelectMountablePlugins(SecondItems);

			const bool bSecondAllLocal = ModularTestRunnerUICore::MarkMountingAndAccumulate(SecondMountable, MountedRefs, EPluginMountState::MountQueued);

			TEST_ASSERT_TRUE(TEXT("A second all-local batch reports all-local"), bSecondAllLocal);
			TEST_ASSERT_EQUAL_INT(TEXT("The second mount accumulates onto the prior refs"), MountedRefs.Num(), 3);
			TEST_ASSERT_TRUE(TEXT("The requested pending state is what the row lands in"), static_cast<FPluginItem&>(*AnotherLocal).GetMountState() == EPluginMountState::MountQueued);

			ModularTestRunnerUICore::PromoteQueuedMountsToMounting(SecondItems);

			TEST_ASSERT_TRUE(TEXT("The boundary promotes a queued row to Mounting"), static_cast<FPluginItem&>(*AnotherLocal).GetMountState() == EPluginMountState::Mounting);
		});
	});

	Describe(TEXT("DetailsVisitor"), [this]()
	{
		It(TEXT("Details_ObjectPerItemTypeWithCopiedFields"), [this]()
		{
			// GetDetailsObject is the only public reach to the module-private per-type details visitor.
			FModularTestViewModel ViewModel;

			TSharedPtr<FTestItemBase> PluginA = MakePlugin(TEXT("AliasPluginA"), EPluginMountState::Mounted, true);
			TSharedPtr<FTestItemBase> PluginB = MakePlugin(TEXT("AliasPluginB"), EPluginMountState::Mounted, true);

			UObject* DetailsA = ViewModel.GetDetailsObject(PluginA);
			UPluginDetailsObject* TypedA = Cast<UPluginDetailsObject>(DetailsA);
			TEST_REQUIRE_TRUE(TEXT("A plugin item yields a plugin details object"), TypedA != nullptr);
			TEST_ASSERT_EQUAL_STRING(TEXT("The details object copies the first plugin's fields"), TypedA->Details.PluginName, TEXT("AliasPluginA"));

			UObject* DetailsB = ViewModel.GetDetailsObject(PluginB);
			TEST_ASSERT_TRUE(TEXT("Same-type items alias the one cached details object"), DetailsB == DetailsA);

			UPluginDetailsObject* TypedB = Cast<UPluginDetailsObject>(DetailsB);
			TEST_REQUIRE_TRUE(TEXT("The aliased object still casts to plugin details"), TypedB != nullptr);
			TEST_ASSERT_EQUAL_STRING(TEXT("The second call overwrites the shared object's fields"), TypedB->Details.PluginName, TEXT("AliasPluginB"));
			TEST_ASSERT_EQUAL_STRING(TEXT("The earlier result now reflects the later item through the alias"), TypedA->Details.PluginName, TEXT("AliasPluginB"));
		});
	});

	Describe(TEXT("PluginTestConfigDetails"), [this]()
	{
		// Real .testconfig.json files are all project-scoped and need -MTFProject= to discover, so the registry-integration path has no hermetic coverage here.
		It(TEXT("TestConfigEntries_EmptyWhenPluginHasNoTestConfig"), [this]()
		{
			const TSharedPtr<FTestItemBase> Plugin = MakePlugin(TEXT("NoSuchPluginHasATestConfig"), EPluginMountState::Mounted, true);
			const FPluginItem& PluginItem = static_cast<const FPluginItem&>(*Plugin);
			const FPluginDetails Details = PluginItem.GetDetails();

			TEST_ASSERT_TRUE(TEXT("A plugin with no TestConfig yields an empty entry list"), Details.TestConfigEntries.IsEmpty());
		});

		// DescribeTestConfigEntry is a pure formatter over a synthetic entry, so these two cover the formatting itself hermetically.
		It(TEXT("DescribeTestConfigEntry_FormatsCompanionSuitesTagsAndDependency"), [this]()
		{
			FModularTestConfigEntry Entry;
			Entry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("MyTestCompanion"));
			Entry.Suites = { TEXT("SuiteA"), TEXT("SuiteB") };
			Entry.TagFilter = TEXT("+Smoke");
			Entry.DependsOnCompanion = FModularTestUnresolvedPluginRef(TEXT("EarlierCompanion"));

			const FString Description = ModularTestItems::DescribeTestConfigEntryForTest(Entry);

			TEST_ASSERT_EQUAL_STRING(TEXT("Formats companion, suites, tag filter, and dependency in one line"), Description, TEXT("MyTestCompanion (suites: SuiteA, SuiteB) [tags: +Smoke] (after EarlierCompanion)"));
		});

		It(TEXT("DescribeTestConfigEntry_OmitsOptionalSectionsWhenUnset"), [this]()
		{
			FModularTestConfigEntry Entry;
			Entry.TestPlugin = FModularTestUnresolvedPluginRef(TEXT("MyTestCompanion"));

			const FString Description = ModularTestItems::DescribeTestConfigEntryForTest(Entry);

			TEST_ASSERT_EQUAL_STRING(TEXT("A top-level entry with no suite/tag/dependency restrictions is just the companion name"), Description, TEXT("MyTestCompanion"));
		});
	});

	Describe(TEXT("ClearResults"), [this]()
	{
		It(TEXT("ClearResults_CascadesAndResetsLifecycle"), [this]()
		{
			const UModularTestSuite* SuiteDefault = GetDefault<UModularTestRunnerUISuite>();
			const UModularTest* TestDefault = GetDefault<UModularTestRunnerUISmokeTest>();

			TSharedPtr<FTestItemBase> Plugin = MakePlugin(TEXT("Plugin"), EPluginMountState::Mounted, true);
			TSharedPtr<FSuiteItem> Suite = MakeShared<FSuiteItem>(TEXT("Plugin"), SuiteDefault);
			TSharedPtr<FTestItemBase> Test = MakeShared<FTestCaseItem>(TEXT("Plugin"), SuiteDefault, TestDefault);

			Suite->AddChild(Test);
			Plugin->AddChild(Suite);

			Test->SetStatus(EAutomationState::Fail);
			Suite->SetStatus(EAutomationState::Fail);

			TEST_ASSERT_TRUE(TEXT("The child test starts Failed"), Test->GetStatus() == EAutomationState::Fail);
			TEST_ASSERT_TRUE(TEXT("The suite starts with a lifecycle Fail"), Suite->GetLifecycleStatus() == EAutomationState::Fail);

			Plugin->ClearResults();

			TEST_ASSERT_TRUE(TEXT("ClearResults cascades to the child test"), Test->GetStatus() == EAutomationState::NotRun);
			TEST_ASSERT_TRUE(TEXT("ClearResults resets the suite lifecycle status"), Suite->GetLifecycleStatus() == EAutomationState::NotRun);
			TEST_ASSERT_TRUE(TEXT("The suite rolls up to NotRun after the cascade"), Suite->GetStatus() == EAutomationState::NotRun);
		});
	});

	Describe(TEXT("FindItemByPathKey"), [this]()
	{
		It(TEXT("Window_FindItemByPathKey"), [this]()
		{
			const UModularTestSuite* SuiteDefault = GetDefault<UModularTestRunnerUISuite>();
			const UModularTest* TestDefault = GetDefault<UModularTestRunnerUISmokeTest>();

			TSharedPtr<FTestItemBase> Plugin = MakePlugin(TEXT("RootPlugin"), EPluginMountState::Mounted, true);
			TSharedPtr<FTestItemBase> Suite = MakeShared<FSuiteItem>(TEXT("RootPlugin"), SuiteDefault);
			TSharedPtr<FTestItemBase> Leaf = MakeShared<FTestCaseItem>(TEXT("RootPlugin"), SuiteDefault, TestDefault);

			Suite->AddChild(Leaf);
			Plugin->AddChild(Suite);
			const TArray<TSharedPtr<FTestItemBase>> RootItems = { Plugin };

			TEST_ASSERT_TRUE(TEXT("A top-level path key finds its root"), ModularTestRunnerUICore::FindItemByPathKey(RootItems, Plugin->GetPathKey()) == Plugin);
			TEST_ASSERT_TRUE(TEXT("A deep path key recurses to the leaf test"), ModularTestRunnerUICore::FindItemByPathKey(RootItems, Leaf->GetPathKey()) == Leaf);
			TEST_ASSERT_TRUE(TEXT("An absent path key returns null"), ModularTestRunnerUICore::FindItemByPathKey(RootItems, FName(TEXT("NoSuchPathKey"))) == nullptr);
		});
	});

	Describe(TEXT("PluginDisplayPredicates"), [this]()
	{
		It(TEXT("Window_RunnableContentAndStatusSuffix"), [this]()
		{
			TSharedPtr<FTestItemBase> EmptyMounted = MakePlugin(TEXT("EmptyMounted"), EPluginMountState::Mounted, true);

			TSharedPtr<FTestItemBase> PopulatedMounted = MakePlugin(TEXT("PopulatedMounted"), EPluginMountState::Mounted, true);
			PopulatedMounted->AddChild(MakeShared<FSuiteItem>(TEXT("PopulatedMounted"), GetDefault<UModularTestRunnerUISuite>()));

			TSharedPtr<FTestItemBase> Unmounted = MakePlugin(TEXT("Unmounted"), EPluginMountState::Unmounted, true);
			TSharedPtr<FTestItemBase> NonPlugin = MakeShared<FSuiteItem>(TEXT("PopulatedMounted"), GetDefault<UModularTestRunnerUISuite>());

			TEST_ASSERT_FALSE(TEXT("A mounted plugin with no children has no runnable content"), ModularTestRunnerUICore::HasRunnableContent(EmptyMounted));
			TEST_ASSERT_TRUE(TEXT("A mounted plugin with children has runnable content"), ModularTestRunnerUICore::HasRunnableContent(PopulatedMounted));
			TEST_ASSERT_FALSE(TEXT("An unmounted plugin has no runnable content"), ModularTestRunnerUICore::HasRunnableContent(Unmounted));
			TEST_ASSERT_TRUE(TEXT("A non-plugin row always has runnable content"), ModularTestRunnerUICore::HasRunnableContent(NonPlugin));

			TEST_ASSERT_EQUAL_STRING(TEXT("An empty mounted plugin shows the no-tests suffix"), ModularTestRunnerUICore::GetPluginStatusSuffix(EmptyMounted).ToString(), TEXT("(no tests)"));
			TEST_ASSERT_TRUE(TEXT("A populated mounted plugin shows no suffix"), ModularTestRunnerUICore::GetPluginStatusSuffix(PopulatedMounted).IsEmpty());
			TEST_ASSERT_EQUAL_STRING(TEXT("An unmounted plugin shows the not-mounted suffix"), ModularTestRunnerUICore::GetPluginStatusSuffix(Unmounted).ToString(), TEXT("(not mounted)"));
			TEST_ASSERT_TRUE(TEXT("A non-plugin row shows no suffix"), ModularTestRunnerUICore::GetPluginStatusSuffix(NonPlugin).IsEmpty());
		});

		It(TEXT("Window_QueuedMountSuffixDoesNotClaimInFlightWork"), [this]()
		{
			TSharedPtr<FTestItemBase> QueuedRemote = MakePlugin(TEXT("QueuedRemote"), EPluginMountState::MountQueued, false);
			TSharedPtr<FTestItemBase> QueuedLocal = MakePlugin(TEXT("QueuedLocal"), EPluginMountState::MountQueued, true);
			TSharedPtr<FTestItemBase> ResolvingRemote = MakePlugin(TEXT("ResolvingRemote"), EPluginMountState::Mounting, false);

			// A parked request has started no download, so the remote and local rows read the same waiting text.
			TEST_ASSERT_EQUAL_STRING(TEXT("A queued remote mount reads as waiting, not resolving"), ModularTestRunnerUICore::GetPluginStatusSuffix(QueuedRemote).ToString(), TEXT("(mount queued)"));
			TEST_ASSERT_EQUAL_STRING(TEXT("A queued local mount reads the same waiting text"), ModularTestRunnerUICore::GetPluginStatusSuffix(QueuedLocal).ToString(), TEXT("(mount queued)"));
			TEST_ASSERT_EQUAL_STRING(TEXT("An in-flight remote mount still claims the download"), ModularTestRunnerUICore::GetPluginStatusSuffix(ResolvingRemote).ToString(), TEXT("Resolving (may download)..."));
		});

		It(TEXT("MountState_QueuedRollsBackToPriorAndBlocksRemount"), [this]()
		{
			const FModularTestUnresolvedPluginRef Ref(TEXT("Plugin"));
			FPluginItem Plugin(TEXT("Plugin"), EPluginMountState::MountFailed, Ref, true);

			Plugin.SetMountState(EPluginMountState::MountQueued);
			TEST_ASSERT_FALSE(TEXT("A queued mount cannot be requested again"), Plugin.CanMount());

			// The queued row promotes to Mounting at the boundary, which must not overwrite the rollback target.
			Plugin.SetMountState(EPluginMountState::Mounting);
			Plugin.ResetMountStateToPrior();

			TEST_ASSERT_TRUE(TEXT("Reset restores the state captured when the mount was queued"), Plugin.GetMountState() == EPluginMountState::MountFailed);
		});
	});
#endif // WITH_MODULAR_TEST_RUNNER
}

#if WITH_MODULAR_TEST_RUNNER

namespace
{
	FPluginItem* FindPluginRoot(const TArray<TSharedPtr<FTestItemBase>>& RootItems, const FString& PluginName)
	{
		for (const TSharedPtr<FTestItemBase>& Root : ModularTestRunnerUICore::ExpandGroupRoots(RootItems))
		{
			if (Root.IsValid() && Root->GetType() == FTestItemBase::Plugin && Root->GetPluginName() == PluginName)
			{
				return static_cast<FPluginItem*>(Root.Get());
			}
		}

		return nullptr;
	}
}

#endif // WITH_MODULAR_TEST_RUNNER

TSubclassOf<UModularTestSuite> UModularTestRunnerUILiveSpec::GetTestSuite_Implementation() const
{
	return UModularTestRunnerUISuite::StaticClass();
}

#if WITH_MODULAR_TEST_RUNNER

// The viewmodel befriends this class so tests seed its tree and drive its live-event handler without a live run.
class FModularTestViewModelTestAccessor
{
public:
	static void SeedTree(FModularTestViewModel& ViewModel, TArray<TSharedPtr<FTestItemBase>> Roots, TMap<FString, TSharedPtr<FTestItemBase>> ItemsByBroadcastKey)
	{
		ViewModel.RootItems = MoveTemp(Roots);
		ViewModel.TestItems = MoveTemp(ItemsByBroadcastKey);
	}

	static void HandlePhaseEvent(FModularTestViewModel& ViewModel, const FModularTestPhaseEvent& Event)
	{
		ViewModel.HandlePhaseEvent(Event);
	}

	static void OnTestEnd(const FModularTestViewModel& ViewModel, FAutomationTestBase* CompletedTest)
	{
		ViewModel.OnTestEnd(CompletedTest);
	}

	static const TArray<FModularTestUnresolvedPluginRef>& GetMountedRefs(const FModularTestViewModel& ViewModel)
	{
		return ViewModel.MountedRefs;
	}
};

#endif // WITH_MODULAR_TEST_RUNNER

void UModularTestRunnerUILiveSpec::Define()
{
#if WITH_MODULAR_TEST_RUNNER
	Describe(TEXT("IsAutomationDispatchBusyForUI"), [this]()
	{
		It(TEXT("Guard_DispatchBusyTrueDuringMTFRun"), [this]()
		{
			TEST_ASSERT_TRUE(TEXT("An active MTF run keeps the dispatch-busy guard true, walling the UI off mount and run flows"), ModularTestRunnerUICore::IsAutomationDispatchBusyForUI());

			// MTF dispatches through its executor, never StartTestByName, so the framework's CurrentTest stays null; the run-active limbs are what trip the guard.
			TEST_ASSERT_TRUE(TEXT("GetCurrentTest is null inside an MTF test body, so the guard's busy state comes from the run-active limbs"), FAutomationTestFramework::Get().GetCurrentTest() == nullptr);
		});
	});

	Describe(TEXT("FModularTestViewModel"), [this]()
	{
		It(TEXT("Refresh_ListsRegistryParentsUnmountedWithoutMounting"), [this]()
		{
			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			ViewModel->Refresh();

			const TArray<TSharedPtr<FTestItemBase>>& RootItems = ViewModel->GetRootItems();

			const FPluginItem* FrameworkRoot = FindPluginRoot(RootItems, TEXT("ModularTestFramework"));
			TEST_REQUIRE_TRUE(TEXT("ModularTestFramework lists as a registry-parent root"), FrameworkRoot != nullptr);
			TEST_ASSERT_TRUE(TEXT("An empty Refresh leaves ModularTestFramework Unmounted and childless"), FrameworkRoot->GetMountState() == EPluginMountState::Unmounted && FrameworkRoot->GetChildren().IsEmpty());

			const FPluginItem* CompanionParentRoot = FindPluginRoot(RootItems, TEXT("ModularTestRunnerEditor"));
			TEST_REQUIRE_TRUE(TEXT("The companion's own parent lists as a registry-parent root"), CompanionParentRoot != nullptr);
			TEST_ASSERT_TRUE(TEXT("The empty-MountedRefs fast path never mounts the companion parent"), CompanionParentRoot->GetMountState() == EPluginMountState::Unmounted);
		});

		// Initialize seeds MountedRefs straight from the registration snapshot; asserting that directly keeps
		// this out of Refresh's asynchronous RegisterMountedUnion path, which cannot be awaited from a spec.
		It(TEXT("InitializeSeedsMountedRefsFromRegisteredParents"), [this]()
		{
			const TArray<FModularTestRegisteredParentRecord> Records = FModularTestRunner::GetRegisteredParentRecords();
			TEST_REQUIRE_TRUE(TEXT("This run registered at least one parent to seed from"), Records.Num() > 0);

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			ViewModel->Initialize();

			const TArray<FModularTestUnresolvedPluginRef>& MountedRefs = FModularTestViewModelTestAccessor::GetMountedRefs(*ViewModel);

			TEST_ASSERT_EQUAL_INT(TEXT("Initialize seeds one mounted ref per registered parent, so a reopened panel starts from the live snapshot"), MountedRefs.Num(), Records.Num());

			for (const FModularTestRegisteredParentRecord& Record : Records)
			{
				TEST_ASSERT_TRUE(TEXT("Every registered parent's ref is seeded"), MountedRefs.Contains(Record.Ref));
			}
		});
	});

	Describe(TEXT("HubRunnerTab"), [this]()
	{
		It(TEXT("Hub_CommandLineRunLeavesTheRunnerTabClosed"), [this]()
		{
			const TCHAR* const Cmdline = FCommandLine::Get();

			FString RunValue;
			const bool bRunRequested = FParse::Value(Cmdline, TEXT("ModularTest.Run="), RunValue) || FParse::Param(Cmdline, TEXT("ModularTest.RunAll"));

			// Only the Hub skips the tab for a command-line run; an editor host restores the nomad tab from its saved layout.
			if (!bRunRequested || FApp::GetName() != TEXT("ModularTestHub"))
			{
				return;
			}

			const TSharedPtr<SDockTab> RunnerTab = FGlobalTabmanager::Get()->FindExistingLiveTab(FTabId(FModularTestRunnerUIModule::TabName));
			TEST_ASSERT_FALSE(TEXT("A command-line test run leaves the Runner tab unspawned, so no interactive mount can replace the run's registration"), RunnerTab.IsValid());
		});
	});
#endif // WITH_MODULAR_TEST_RUNNER
}

#if WITH_MODULAR_TEST_RUNNER

namespace
{
	constexpr double LiveStatusRunStartSeconds = 500.0;
	constexpr double LiveStatusPhaseStartSeconds = 1000.0;
	const TCHAR* const RoutedPluginName = TEXT("RoutedParent");
	const TCHAR* const UnroutedPluginName = TEXT("OtherParent");

	FModularTestPhaseEvent MakePhaseEvent(EModularTestPhaseEventType Type, const FString& SuiteDisplayName, const FString& PhaseDisplayName)
	{
		FModularTestPhaseEvent Event;
		Event.Type = Type;
		Event.SuiteDisplayName = SuiteDisplayName;
		Event.PhaseDisplayName = PhaseDisplayName;

		return Event;
	}

	FModularTestLiveStatus MakeLiveStatus(const FString& PhaseDisplayName, double PhaseBudgetSeconds)
	{
		FModularTestLiveStatus Status;
		Status.bRunning = true;
		Status.CompletedTests = 2;
		Status.TotalTests = 12;
		Status.PhaseDisplayName = PhaseDisplayName;
		Status.PhaseStartSeconds = LiveStatusPhaseStartSeconds;
		Status.PhaseBudgetSeconds = PhaseBudgetSeconds;
		Status.RunStartSeconds = LiveStatusRunStartSeconds;

		return Status;
	}

	// Routing reads only the plugin and suite names, so the bucket key stays unset here as it does on a real run boundary.
	FModularTestPhaseEvent MakeRoutedEvent(EModularTestPhaseEventType Type, const FString& PluginName, const FString& SuiteDisplayName, const FString& PhaseDisplayName)
	{
		FModularTestPhaseEvent Event = MakePhaseEvent(Type, SuiteDisplayName, PhaseDisplayName);
		Event.PluginName = PluginName;

		return Event;
	}

	struct FRoutingFixture
	{
		TSharedPtr<FModularTestViewModel> ViewModel;
		TSharedPtr<FTestItemBase> RoutedRoot;
		TSharedPtr<FTestItemBase> UnroutedRoot;
		TSharedPtr<FTestItemBase> SuiteRow;
		FString SuiteDisplayName;
	};

	FRoutingFixture MakeRoutingFixture()
	{
		FRoutingFixture Fixture;
		Fixture.ViewModel = MakeShared<FModularTestViewModel>();
		Fixture.RoutedRoot = MakeShared<FPluginItem>(RoutedPluginName, EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(RoutedPluginName), true);
		Fixture.UnroutedRoot = MakeShared<FPluginItem>(UnroutedPluginName, EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(UnroutedPluginName), true);
		Fixture.SuiteRow = MakeShared<FSuiteItem>(RoutedPluginName, GetDefault<UModularTestRunnerUISuite>());
		Fixture.SuiteDisplayName = Fixture.SuiteRow->GetDisplayName();

		Fixture.RoutedRoot->AddChild(Fixture.SuiteRow);

		// Mirror the tree build: both lifecycle paths register the same suite row under normalized keys.
		TMap<FString, TSharedPtr<FTestItemBase>> ItemsByBroadcastKey;
		ItemsByBroadcastKey.Add(ModularTestRunnerUICore::MakeBroadcastKey(FString::Printf(TEXT("ModularTest.%ls.%ls.SuiteSetup"), RoutedPluginName, *Fixture.SuiteDisplayName)), Fixture.SuiteRow);
		ItemsByBroadcastKey.Add(ModularTestRunnerUICore::MakeBroadcastKey(FString::Printf(TEXT("ModularTest.%ls.%ls.SuiteTeardown"), RoutedPluginName, *Fixture.SuiteDisplayName)), Fixture.SuiteRow);

		FModularTestViewModelTestAccessor::SeedTree(*Fixture.ViewModel, { Fixture.RoutedRoot, Fixture.UnroutedRoot }, MoveTemp(ItemsByBroadcastKey));

		return Fixture;
	}
}

#endif // WITH_MODULAR_TEST_RUNNER

TSubclassOf<UModularTestSuite> UModularTestRunnerUILiveStatusSpec::GetTestSuite_Implementation() const
{
	return UModularTestRunnerUISuite::StaticClass();
}

void UModularTestRunnerUILiveStatusSpec::Define()
{
#if WITH_MODULAR_TEST_RUNNER
	Describe(TEXT("FormatPhaseEventBody"), [this]()
	{
		It(TEXT("LiveStatus_PhaseLineShapePerEventType"), [this]()
		{
			const FModularTestPhaseEvent Started = MakePhaseEvent(EModularTestPhaseEventType::PhaseStarted, TEXT("FixtureSuite"), TEXT("SuiteSetup"));
			TEST_ASSERT_EQUAL_STRING(TEXT("A phase start reads suite bracket, phase name, started"), ModularTestRunnerUICore::FormatPhaseEventBody(Started), TEXT("[FixtureSuite] SuiteSetup started"));

			FModularTestPhaseEvent Milestone = MakePhaseEvent(EModularTestPhaseEventType::Milestone, TEXT("FixtureSuite"), TEXT("SuiteSetup"));
			Milestone.MilestoneText = TEXT("backend init complete");
			Milestone.DurationSeconds = 42.3;
			TEST_ASSERT_EQUAL_STRING(TEXT("A milestone reads its own text and elapsed instead of the phase name"), ModularTestRunnerUICore::FormatPhaseEventBody(Milestone), TEXT("[FixtureSuite] backend init complete (42.3s)"));

			FModularTestPhaseEvent Failed = MakePhaseEvent(EModularTestPhaseEventType::PhaseCompleted, TEXT("FixtureSuite"), TEXT("SuiteSetup"));
			Failed.Outcome = EModularTestPhaseOutcome::Failed;
			Failed.DurationSeconds = 145.0;
			TEST_ASSERT_EQUAL_STRING(TEXT("A failed completion reads the outcome and duration"), ModularTestRunnerUICore::FormatPhaseEventBody(Failed), TEXT("[FixtureSuite] SuiteSetup FAILED (145.0s)"));

			const FModularTestPhaseEvent RunStarted = MakePhaseEvent(EModularTestPhaseEventType::RunStarted, TEXT("FixtureSuite"), TEXT("SuiteSetup"));
			TEST_ASSERT_EQUAL_STRING(TEXT("A run start carries no suite bracket even when the event names one"), ModularTestRunnerUICore::FormatPhaseEventBody(RunStarted), TEXT("Run started"));

			FModularTestPhaseEvent RunCompleted = MakePhaseEvent(EModularTestPhaseEventType::RunCompleted, TEXT("FixtureSuite"), TEXT("SuiteSetup"));
			RunCompleted.DurationSeconds = 300.0;
			TEST_ASSERT_EQUAL_STRING(TEXT("A run completion carries no suite bracket and no phase name"), ModularTestRunnerUICore::FormatPhaseEventBody(RunCompleted), TEXT("Run complete (300.0s)"));
		});

		It(TEXT("LiveStatus_PhaseLineOmitsEmptySuiteBrackets"), [this]()
		{
			FModularTestPhaseEvent Completed = MakePhaseEvent(EModularTestPhaseEventType::PhaseCompleted, FString(), TEXT("SuiteTeardown"));
			Completed.DurationSeconds = 1.5;

			const FString CompletedBody = ModularTestRunnerUICore::FormatPhaseEventBody(Completed);
			TEST_ASSERT_EQUAL_STRING(TEXT("A completion with no suite name reads the bare phase"), CompletedBody, TEXT("SuiteTeardown complete (1.5s)"));
			TEST_ASSERT_FALSE(TEXT("An empty suite name leaves no bracket pair behind"), CompletedBody.Contains(TEXT("[")));

			const FModularTestPhaseEvent Started = MakePhaseEvent(EModularTestPhaseEventType::PhaseStarted, FString(), TEXT("SuiteSetup"));
			TEST_ASSERT_EQUAL_STRING(TEXT("A start with no suite name reads the bare phase"), ModularTestRunnerUICore::FormatPhaseEventBody(Started), TEXT("SuiteSetup started"));

			FModularTestPhaseEvent Milestone = MakePhaseEvent(EModularTestPhaseEventType::Milestone, FString(), TEXT("SuiteSetup"));
			Milestone.MilestoneText = TEXT("worker pool warm");
			Milestone.DurationSeconds = 3.0;
			TEST_ASSERT_EQUAL_STRING(TEXT("A milestone with no suite name reads its bare text"), ModularTestRunnerUICore::FormatPhaseEventBody(Milestone), TEXT("worker pool warm (3.0s)"));
		});

		It(TEXT("LiveStatus_PhaseLineOutcomeTextPerOutcome"), [this]()
		{
			const auto RunBodyFor = [](EModularTestPhaseOutcome Outcome)
			{
				FModularTestPhaseEvent Event = MakePhaseEvent(EModularTestPhaseEventType::RunCompleted, FString(), FString());
				Event.Outcome = Outcome;
				Event.DurationSeconds = 2.0;

				return ModularTestRunnerUICore::FormatPhaseEventBody(Event);
			};

			TEST_ASSERT_EQUAL_STRING(TEXT("Completed reads as complete"), RunBodyFor(EModularTestPhaseOutcome::Completed), TEXT("Run complete (2.0s)"));
			TEST_ASSERT_EQUAL_STRING(TEXT("Failed reads loud"), RunBodyFor(EModularTestPhaseOutcome::Failed), TEXT("Run FAILED (2.0s)"));
			TEST_ASSERT_EQUAL_STRING(TEXT("TimedOut reads loud"), RunBodyFor(EModularTestPhaseOutcome::TimedOut), TEXT("Run TIMED OUT (2.0s)"));
			TEST_ASSERT_EQUAL_STRING(TEXT("Cancelled reads quiet"), RunBodyFor(EModularTestPhaseOutcome::Cancelled), TEXT("Run cancelled (2.0s)"));
			TEST_ASSERT_EQUAL_STRING(TEXT("Skipped reads quiet"), RunBodyFor(EModularTestPhaseOutcome::Skipped), TEXT("Run skipped (2.0s)"));
		});
	});

	Describe(TEXT("ComputeBudgetFraction"), [this]()
	{
		It(TEXT("LiveStatus_BudgetFractionUnsetWithoutBudgetElseClamped"), [this]()
		{
			TEST_ASSERT_FALSE(TEXT("A zero budget leaves the fraction unset so the caller marquees"), ModularTestRunnerUICore::ComputeBudgetFraction(1000.0, 0.0, 1450.0).IsSet());
			TEST_ASSERT_FALSE(TEXT("An unstamped phase leaves the fraction unset"), ModularTestRunnerUICore::ComputeBudgetFraction(0.0, 900.0, 1450.0).IsSet());

			const TOptional<float> Half = ModularTestRunnerUICore::ComputeBudgetFraction(1000.0, 900.0, 1450.0);
			TEST_REQUIRE_TRUE(TEXT("A budgeted, stamped phase sets the fraction"), Half.IsSet());
			TEST_ASSERT_EQUAL_FLOAT(TEXT("450 elapsed of 900 reads half"), Half.GetValue(), 0.5f);

			const TOptional<float> Over = ModularTestRunnerUICore::ComputeBudgetFraction(1000.0, 900.0, 2200.0);
			TEST_REQUIRE_TRUE(TEXT("An over-budget phase still sets the fraction"), Over.IsSet());
			TEST_ASSERT_EQUAL_FLOAT(TEXT("1200 elapsed of 900 clamps to full"), Over.GetValue(), 1.0f);

			const TOptional<float> Backwards = ModularTestRunnerUICore::ComputeBudgetFraction(1000.0, 900.0, 900.0);
			TEST_REQUIRE_TRUE(TEXT("A clock reading before the phase start still sets the fraction"), Backwards.IsSet());
			TEST_ASSERT_EQUAL_FLOAT(TEXT("Negative elapsed clamps to empty"), Backwards.GetValue(), 0.0f);
		});
	});

	Describe(TEXT("IsOverBudget"), [this]()
	{
		It(TEXT("LiveStatus_OverBudgetOnlyPastOneMultiple"), [this]()
		{
			TEST_ASSERT_FALSE(TEXT("Just under one budget multiple is not over"), ModularTestRunnerUICore::IsOverBudget(1000.0, 900.0, 1891.0));
			TEST_ASSERT_FALSE(TEXT("Exactly one budget multiple is not over"), ModularTestRunnerUICore::IsOverBudget(1000.0, 900.0, 1900.0));
			TEST_ASSERT_TRUE(TEXT("Just past one budget multiple is over"), ModularTestRunnerUICore::IsOverBudget(1000.0, 900.0, 1909.0));

			TEST_ASSERT_FALSE(TEXT("An unbudgeted phase is never over budget"), ModularTestRunnerUICore::IsOverBudget(1000.0, 0.0, 99000.0));
			TEST_ASSERT_FALSE(TEXT("An unstamped phase is never over budget"), ModularTestRunnerUICore::IsOverBudget(0.0, 900.0, 99000.0));
		});
	});

	Describe(TEXT("RunFraction"), [this]()
	{
		It(TEXT("LiveStatus_RunFractionCountsCompletedTests"), [this]()
		{
			TEST_ASSERT_FALSE(TEXT("A run counting no tests leaves the fraction unset so the caller marquees"), ModularTestRunnerUICore::ComputeRunFraction(0, 0).IsSet());

			const TOptional<float> Quarter = ModularTestRunnerUICore::ComputeRunFraction(3, 12);
			TEST_REQUIRE_TRUE(TEXT("A counted run sets the fraction"), Quarter.IsSet());
			TEST_ASSERT_EQUAL_FLOAT(TEXT("3 of 12 complete reads a quarter"), Quarter.GetValue(), 0.25f);

			const TOptional<float> Empty = ModularTestRunnerUICore::ComputeRunFraction(0, 12);
			TEST_REQUIRE_TRUE(TEXT("A run with nothing finished yet still sets the fraction"), Empty.IsSet());
			TEST_ASSERT_EQUAL_FLOAT(TEXT("Nothing complete reads empty"), Empty.GetValue(), 0.0f);

			const TOptional<float> Full = ModularTestRunnerUICore::ComputeRunFraction(12, 12);
			TEST_REQUIRE_TRUE(TEXT("A finished count sets the fraction"), Full.IsSet());
			TEST_ASSERT_EQUAL_FLOAT(TEXT("Every test complete reads full"), Full.GetValue(), 1.0f);

			const TOptional<float> Overshoot = ModularTestRunnerUICore::ComputeRunFraction(13, 12);
			TEST_REQUIRE_TRUE(TEXT("A count past the total still sets the fraction"), Overshoot.IsSet());
			TEST_ASSERT_EQUAL_FLOAT(TEXT("A count past the total clamps to full"), Overshoot.GetValue(), 1.0f);
		});

		It(TEXT("LiveStatus_BarTracksBudgetOnlyWhenTheHeadlineShowsOne"), [this]()
		{
			const FModularTestLiveStatus Budgeted = MakeLiveStatus(TEXT("SuiteSetup"), 900.0);
			TEST_ASSERT_TRUE(TEXT("A budgeted suite phase tracks its phase budget"), ModularTestRunnerUICore::IsPhaseBudgetBarMode(Budgeted, 1145.0));

			const FModularTestLiveStatus Unbudgeted = MakeLiveStatus(TEXT("SuiteSetup"), 0.0);
			TEST_ASSERT_FALSE(TEXT("An unbudgeted suite phase has no budget to track, so the bar counts tests"), ModularTestRunnerUICore::IsPhaseBudgetBarMode(Unbudgeted, 1145.0));

			const FModularTestLiveStatus TestPhase = MakeLiveStatus(TEXT("RunTest"), 30.0);
			TEST_ASSERT_FALSE(TEXT("A test phase under the threshold counts tests rather than strobing a budget per test"), ModularTestRunnerUICore::IsPhaseBudgetBarMode(TestPhase, 1002.0));
			TEST_ASSERT_TRUE(TEXT("The same test phase past the threshold takes its budget"), ModularTestRunnerUICore::IsPhaseBudgetBarMode(TestPhase, 1007.0));

			FModularTestLiveStatus UnstampedSuitePhase = MakeLiveStatus(TEXT("SuiteSetup"), 900.0);
			UnstampedSuitePhase.PhaseStartSeconds = 0.0;
			TEST_ASSERT_FALSE(TEXT("An unstamped suite phase has no clock to measure against its budget"), ModularTestRunnerUICore::IsPhaseBudgetBarMode(UnstampedSuitePhase, 1145.0));

			FModularTestLiveStatus PhaseLess = MakeLiveStatus(FString(), 900.0);
			PhaseLess.PhaseStartSeconds = 0.0;
			TEST_ASSERT_FALSE(TEXT("A phase-less run counts tests"), ModularTestRunnerUICore::IsPhaseBudgetBarMode(PhaseLess, 700.0));

			// The headline drops the budget segment here too, so the bar must not outlive it on the stamp alone.
			const FModularTestLiveStatus Lingering = MakeLiveStatus(FString(), 900.0);
			TEST_ASSERT_FALSE(TEXT("A lingering stamp with no phase name cannot fill a budget bar for a phase that ended"), ModularTestRunnerUICore::IsPhaseBudgetBarMode(Lingering, 1145.0));
		});
	});

	Describe(TEXT("BuildLiveStatusHeadline"), [this]()
	{
		It(TEXT("LiveStatus_HeadlineCountsPhaseAndBudget"), [this]()
		{
			const FModularTestLiveStatus Budgeted = MakeLiveStatus(TEXT("SuiteSetup"), 900.0);
			TEST_ASSERT_EQUAL_STRING(TEXT("A budgeted suite phase reads count, phase, elapsed and budget"), ModularTestRunnerUICore::BuildLiveStatusHeadline(Budgeted, 1145.0, false), TEXT("2/12  SuiteSetup 145s/900s"));
			TEST_ASSERT_EQUAL_STRING(TEXT("Crossing the budget appends the hard-stop multiple"), ModularTestRunnerUICore::BuildLiveStatusHeadline(Budgeted, 2000.0, false), TEXT("2/12  SuiteSetup 1000s/900s  over budget - hard stop at 2700s"));

			FModularTestLiveStatus Named = MakeLiveStatus(TEXT("SuiteSetup"), 900.0);
			Named.SuiteDisplayName = TEXT("FixtureSuite");
			TEST_ASSERT_EQUAL_STRING(TEXT("A suite phase names the suite it is setting up"), ModularTestRunnerUICore::BuildLiveStatusHeadline(Named, 1145.0, false), TEXT("2/12  SuiteSetup: FixtureSuite 145s/900s"));

			const FModularTestLiveStatus Unbudgeted = MakeLiveStatus(TEXT("SuiteSetup"), 0.0);
			TEST_ASSERT_EQUAL_STRING(TEXT("An unbudgeted phase prints no slash budget"), ModularTestRunnerUICore::BuildLiveStatusHeadline(Unbudgeted, 1145.0, false), TEXT("2/12  SuiteSetup 145s"));
			TEST_ASSERT_EQUAL_STRING(TEXT("An unbudgeted phase never claims a hard stop"), ModularTestRunnerUICore::BuildLiveStatusHeadline(Unbudgeted, 99000.0, false), TEXT("2/12  SuiteSetup 98000s"));

			FModularTestLiveStatus LastTest = MakeLiveStatus(TEXT("SuiteSetup"), 0.0);
			LastTest.CompletedTests = 12;
			TEST_ASSERT_EQUAL_STRING(TEXT("A finished count reads at the total, matching the run tab's convention"), ModularTestRunnerUICore::BuildLiveStatusHeadline(LastTest, 1145.0, false), TEXT("12/12  SuiteSetup 145s"));

			// Multi-pass snapshots accumulate completions past one pass's total; the headline must never read 13/12.
			FModularTestLiveStatus MultiPass = MakeLiveStatus(TEXT("SuiteSetup"), 0.0);
			MultiPass.CompletedTests = 13;
			TEST_ASSERT_EQUAL_STRING(TEXT("A later pass clamps to the total instead of overflowing it"), ModularTestRunnerUICore::BuildLiveStatusHeadline(MultiPass, 1145.0, false), TEXT("12/12  SuiteSetup 145s"));
		});

		It(TEXT("LiveStatus_HeadlineHidesSubThresholdTestElapsed"), [this]()
		{
			FModularTestLiveStatus TestPhase = MakeLiveStatus(TEXT("RunTest"), 30.0);
			TestPhase.SuiteDisplayName = TEXT("FixtureSuite");

			TEST_ASSERT_EQUAL_STRING(TEXT("A test phase under the honesty threshold shows no clock"), ModularTestRunnerUICore::BuildLiveStatusHeadline(TestPhase, 1002.0, false), TEXT("2/12  RunTest"));
			TEST_ASSERT_EQUAL_STRING(TEXT("A test phase past the threshold shows elapsed and budget"), ModularTestRunnerUICore::BuildLiveStatusHeadline(TestPhase, 1007.0, false), TEXT("2/12  RunTest 7s/30s"));

			const FModularTestLiveStatus SuitePhase = MakeLiveStatus(TEXT("SuiteTeardown"), 900.0);
			TEST_ASSERT_EQUAL_STRING(TEXT("A suite phase shows its clock from the first second"), ModularTestRunnerUICore::BuildLiveStatusHeadline(SuitePhase, 1001.0, false), TEXT("2/12  SuiteTeardown 1s/900s"));
		});

		It(TEXT("LiveStatus_HeadlineFallsBackToRunClockWithoutPhase"), [this]()
		{
			FModularTestLiveStatus Cascade = MakeLiveStatus(FString(), 900.0);
			Cascade.PhaseStartSeconds = 0.0;
			Cascade.CurrentTestPath = TEXT("ModularTest.FixturePlugin.FixtureSuite.FixtureTest");

			const FString CascadeHeadline = ModularTestRunnerUICore::BuildLiveStatusHeadline(Cascade, 700.0, false);
			TEST_ASSERT_EQUAL_STRING(TEXT("A phase-less window names the running test and labels the run clock"), CascadeHeadline, TEXT("2/12  ModularTest.FixturePlugin.FixtureSuite.FixtureTest  run 200s"));
			TEST_ASSERT_FALSE(TEXT("A phase-less window claims no phase budget"), CascadeHeadline.Contains(TEXT("/900s")));

			FModularTestLiveStatus Bare = MakeLiveStatus(FString(), 900.0);
			Bare.PhaseStartSeconds = 0.0;

			const FString BareHeadline = ModularTestRunnerUICore::BuildLiveStatusHeadline(Bare, 700.0, false);
			TEST_ASSERT_EQUAL_STRING(TEXT("A phase-less window with no test path labels both the count and the run clock"), BareHeadline, TEXT("2/12 tests  run 200s"));
			TEST_ASSERT_FALSE(TEXT("An empty activity leaves no wider gap than the segment separator"), BareHeadline.Contains(TEXT("   ")));


			FModularTestLiveStatus Lingering = MakeLiveStatus(FString(), 900.0);
			TEST_ASSERT_EQUAL_STRING(TEXT("A lingering phase stamp with no phase name still reads as the run clock"), ModularTestRunnerUICore::BuildLiveStatusHeadline(Lingering, 700.0, false), TEXT("2/12 tests  run 200s"));

			FModularTestLiveStatus Unstamped = MakeLiveStatus(FString(), 900.0);
			Unstamped.PhaseStartSeconds = 0.0;
			Unstamped.RunStartSeconds = 0.0;
			TEST_ASSERT_EQUAL_STRING(TEXT("With neither clock stamped the headline shows the labelled count alone"), ModularTestRunnerUICore::BuildLiveStatusHeadline(Unstamped, 700.0, false), TEXT("2/12 tests"));

			FModularTestLiveStatus LongPath = MakeLiveStatus(FString(), 900.0);
			LongPath.PhaseStartSeconds = 0.0;
			LongPath.CurrentTestPath = TEXT("ModularTest.FixturePlugin.FixtureSuite.FixtureSpec.DescribeNameThatIsLong.ItNameThatIsAlsoQuiteLong");
			TEST_ASSERT_EQUAL_STRING(TEXT("A path past the activity cap keeps its identifying tail"), ModularTestRunnerUICore::BuildLiveStatusHeadline(LongPath, 700.0, false), TEXT("2/12  ...rTest.FixturePlugin.FixtureSuite.FixtureSpec.DescribeNameThatIsLong.ItNameThatIsAlsoQuiteLong  run 200s"));

			// A path present but no clock stamped keeps the path unlabelled rather than inventing a run segment.
			FModularTestLiveStatus PathNoClock = MakeLiveStatus(FString(), 900.0);
			PathNoClock.PhaseStartSeconds = 0.0;
			PathNoClock.RunStartSeconds = 0.0;
			PathNoClock.CurrentTestPath = TEXT("ModularTest.FixturePlugin.FixtureSuite.FixtureTest");
			TEST_ASSERT_EQUAL_STRING(TEXT("A path with neither clock stamped prints no run segment and no count label"), ModularTestRunnerUICore::BuildLiveStatusHeadline(PathNoClock, 700.0, false), TEXT("2/12  ModularTest.FixturePlugin.FixtureSuite.FixtureTest"));
		});

		It(TEXT("LiveStatus_HeadlineCancelRequestWins"), [this]()
		{
			const FModularTestLiveStatus Budgeted = MakeLiveStatus(TEXT("SuiteSetup"), 900.0);
			TEST_ASSERT_EQUAL_STRING(TEXT("A cancel request replaces the whole headline"), ModularTestRunnerUICore::BuildLiveStatusHeadline(Budgeted, 2000.0, true), TEXT("Cancelling..."));
		});
	});

	Describe(TEXT("LiveRowMarker"), [this]()
	{
		It(TEXT("LiveStatus_RowMarkerFollowsTheRunningTestPath"), [this]()
		{
			const FString LiveTestPath = TEXT("ModularTest.FixturePlugin.FixtureSuite.FixtureTest");

			FModularTestLiveStatus Running = MakeLiveStatus(TEXT("RunTest"), 30.0);
			Running.CurrentTestPath = LiveTestPath;
			Running.SuiteDisplayName = TEXT("FixtureSuite");

			TEST_ASSERT_TRUE(TEXT("The dispatched test path marks its own row"), ModularTestRunnerUICore::IsLiveTestRow(Running, LiveTestPath));
			TEST_ASSERT_FALSE(TEXT("A sibling test row stays unmarked"), ModularTestRunnerUICore::IsLiveTestRow(Running, TEXT("ModularTest.FixturePlugin.FixtureSuite.OtherTest")));
			TEST_ASSERT_FALSE(TEXT("A prefix of the dispatched path is not the dispatched path"), ModularTestRunnerUICore::IsLiveTestRow(Running, TEXT("ModularTest.FixturePlugin.FixtureSuite.FixtureTes")));
			TEST_ASSERT_FALSE(TEXT("A row carrying no registered path of its own never marks"), ModularTestRunnerUICore::IsLiveTestRow(Running, FString()));

			const FModularTestLiveStatus Pathless = MakeLiveStatus(TEXT("RunTest"), 30.0);
			TEST_ASSERT_FALSE(TEXT("A run with nothing dispatched marks no test row"), ModularTestRunnerUICore::IsLiveTestRow(Pathless, LiveTestPath));

			// The run keeps going between dispatches with its test path cleared, and a plugin row carries no path either.
			const FModularTestLiveStatus BetweenTests = MakeLiveStatus(FString(), 0.0);
			TEST_ASSERT_FALSE(TEXT("Two absent paths are not a match, so plugin rows never mark"), ModularTestRunnerUICore::IsLiveTestRow(BetweenTests, FString()));

			FModularTestLiveStatus Idle = Running;
			Idle.bRunning = false;
			TEST_ASSERT_FALSE(TEXT("A finished run leaves the last dispatched row unmarked"), ModularTestRunnerUICore::IsLiveTestRow(Idle, LiveTestPath));
		});

		It(TEXT("LiveStatus_SuitePhaseOwnsTheMarkerNotTheIncomingTest"), [this]()
		{
			const FString LiveTestPath = TEXT("ModularTest.FixturePlugin.FixtureSuite.FixtureTest");

			// A lazy bucket swap tears the outgoing suite down inside the incoming test's dispatch, so the live path here names a test that has not started.
			FModularTestLiveStatus Teardown = MakeLiveStatus(TEXT("SuiteTeardown"), 900.0);
			Teardown.CurrentTestPath = LiveTestPath;
			Teardown.SuiteDisplayName = TEXT("FixtureSuite");

			TEST_ASSERT_FALSE(TEXT("A suite teardown leaves the incoming test row unmarked"), ModularTestRunnerUICore::IsLiveTestRow(Teardown, LiveTestPath));
			TEST_ASSERT_TRUE(TEXT("A suite teardown marks the suite row instead"), ModularTestRunnerUICore::IsLiveSuiteRow(Teardown, TEXT("FixtureSuite")));

			FModularTestLiveStatus Setup = MakeLiveStatus(TEXT("SuiteSetup"), 900.0);
			Setup.CurrentTestPath = LiveTestPath;
			Setup.SuiteDisplayName = TEXT("FixtureSuite");

			TEST_ASSERT_FALSE(TEXT("A suite setup leaves the pending test row unmarked"), ModularTestRunnerUICore::IsLiveTestRow(Setup, LiveTestPath));
			TEST_ASSERT_TRUE(TEXT("A suite setup marks the suite row"), ModularTestRunnerUICore::IsLiveSuiteRow(Setup, TEXT("FixtureSuite")));
			TEST_ASSERT_FALSE(TEXT("A suite row of another name stays unmarked"), ModularTestRunnerUICore::IsLiveSuiteRow(Setup, TEXT("OtherSuite")));

			FModularTestLiveStatus TestPhase = MakeLiveStatus(TEXT("RunTest"), 30.0);
			TestPhase.CurrentTestPath = LiveTestPath;
			TestPhase.SuiteDisplayName = TEXT("FixtureSuite");
			TEST_ASSERT_FALSE(TEXT("A test phase leaves the hot suite row unmarked so one row marks at a time"), ModularTestRunnerUICore::IsLiveSuiteRow(TestPhase, TEXT("FixtureSuite")));

			// A suite collected mid-flow still reports its phases, and those carry no suite name.
			const FModularTestLiveStatus Nameless = MakeLiveStatus(TEXT("SuiteSetup"), 900.0);
			TEST_ASSERT_FALSE(TEXT("A phase whose status lost its suite name marks no suite row"), ModularTestRunnerUICore::IsLiveSuiteRow(Nameless, TEXT("FixtureSuite")));

			TEST_ASSERT_FALSE(TEXT("A row carrying no name of its own never matches a named suite phase"), ModularTestRunnerUICore::IsLiveSuiteRow(Setup, FString()));

			FModularTestLiveStatus Idle = Setup;
			Idle.bRunning = false;
			TEST_ASSERT_FALSE(TEXT("A finished run leaves the last suite row unmarked"), ModularTestRunnerUICore::IsLiveSuiteRow(Idle, TEXT("FixtureSuite")));
		});

		It(TEXT("LiveStatus_RegisteredTestPathMirrorsTheDispatchedPath"), [this]()
		{
			const UModularTestSuite* Suite = GetDefault<UModularTestRunnerUISuite>();
			const UModularTest* LeafTest = GetDefault<UModularTestRunnerUISmokeTest>();

			const TSharedPtr<FTestItemBase> TestRow = MakeShared<FTestCaseItem>(TEXT("FixturePlugin"), Suite, LeafTest);
			const FString ExpectedPath = FString::Printf(TEXT("ModularTest.FixturePlugin.%ls.%ls"), *Suite->GetDisplayName().ToString(), *LeafTest->GetDisplayName().ToString());
			TEST_ASSERT_EQUAL_STRING(TEXT("A test row composes plugin, suite and test into the registered path"), ModularTestRunnerUICore::MakeRegisteredTestPath(TestRow), ExpectedPath);

			const TSharedPtr<FTestItemBase> SuiteRow = MakeShared<FSuiteItem>(TEXT("FixturePlugin"), Suite);
			TEST_ASSERT_TRUE(TEXT("A suite row carries no registered test path"), ModularTestRunnerUICore::MakeRegisteredTestPath(SuiteRow).IsEmpty());

			const TSharedPtr<FTestItemBase> PluginRow = MakeShared<FPluginItem>(TEXT("FixturePlugin"), EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(TEXT("FixturePlugin")), true);
			TEST_ASSERT_TRUE(TEXT("A plugin row carries no registered test path"), ModularTestRunnerUICore::MakeRegisteredTestPath(PluginRow).IsEmpty());
			TEST_ASSERT_TRUE(TEXT("An absent row carries no registered test path"), ModularTestRunnerUICore::MakeRegisteredTestPath(nullptr).IsEmpty());

			// The composed row names this running leaf, so the format is pinned against the executor's own registration.
			const TSharedPtr<FTestItemBase> SelfRow = MakeShared<FTestCaseItem>(TEXT("ModularTestRunnerEditor"), Suite, this, TEXT("LiveRowMarker.LiveStatus_RegisteredTestPathMirrorsTheDispatchedPath"));
			const FString SelfPath = ModularTestRunnerUICore::MakeRegisteredTestPath(SelfRow);
			const FModularTestLiveStatus Status = FModularTestRunner::GetLiveRunStatus();

			TEST_ASSERT_EQUAL_STRING(TEXT("A composed row path equals the path the executor dispatched"), SelfPath, Status.CurrentTestPath);
			TEST_ASSERT_TRUE(TEXT("The running test marks its own row"), ModularTestRunnerUICore::IsLiveTestRow(Status, SelfPath));
		});

		It(TEXT("LiveStatus_RowElapsedNeedsAPhaseStamp"), [this]()
		{
			TEST_ASSERT_TRUE(TEXT("An unstamped phase prints no clock rather than a clock read from zero"), ModularTestRunnerUICore::FormatLiveRowElapsed(TEXT("SuiteSetup"), 0.0, 1450.0).IsEmpty());
			TEST_ASSERT_EQUAL_STRING(TEXT("A stamped phase prints whole seconds"), ModularTestRunnerUICore::FormatLiveRowElapsed(TEXT("SuiteSetup"), 1000.0, 1145.0), TEXT("145s"));
			TEST_ASSERT_EQUAL_STRING(TEXT("A sub-second suite phase prints zero rather than a fraction"), ModularTestRunnerUICore::FormatLiveRowElapsed(TEXT("SuiteSetup"), 1000.0, 1000.4), TEXT("0s"));
			TEST_ASSERT_EQUAL_STRING(TEXT("A clock reading before the phase start never prints negative"), ModularTestRunnerUICore::FormatLiveRowElapsed(TEXT("SuiteSetup"), 1000.0, 900.0), TEXT("0s"));
		});

		It(TEXT("LiveStatus_RowElapsedHoldsBackShortTestPhases"), [this]()
		{
			TEST_ASSERT_TRUE(TEXT("A test phase under the threshold prints no clock, so a fast InProc sweep cannot strobe one"), ModularTestRunnerUICore::FormatLiveRowElapsed(TEXT("RunTest"), 1000.0, 1002.0).IsEmpty());
			TEST_ASSERT_EQUAL_STRING(TEXT("A test phase at the threshold starts printing"), ModularTestRunnerUICore::FormatLiveRowElapsed(TEXT("RunTest"), 1000.0, 1005.0), TEXT("5s"));
			TEST_ASSERT_EQUAL_STRING(TEXT("A test phase past the threshold keeps printing"), ModularTestRunnerUICore::FormatLiveRowElapsed(TEXT("RunTest"), 1000.0, 1042.0), TEXT("42s"));

			TEST_ASSERT_TRUE(TEXT("A suite setup shows from its first second because the wait it names is the long one"), ModularTestRunnerUICore::ShouldShowPhaseElapsed(TEXT("SuiteSetup"), 1000.0, 1000.1));
			TEST_ASSERT_TRUE(TEXT("A suite teardown shows on the same rule as its setup"), ModularTestRunnerUICore::ShouldShowPhaseElapsed(TEXT("SuiteTeardown"), 1000.0, 1000.1));
			TEST_ASSERT_FALSE(TEXT("A short test phase is held back on the bar as well as the clock"), ModularTestRunnerUICore::ShouldShowPhaseElapsed(TEXT("RunTest"), 1000.0, 1002.0));
			TEST_ASSERT_FALSE(TEXT("An unstamped test phase has no elapsed to measure against the threshold"), ModularTestRunnerUICore::ShouldShowPhaseElapsed(TEXT("RunTest"), 0.0, 1450.0));
			TEST_ASSERT_FALSE(TEXT("An unstamped suite phase has no elapsed either, so the bypass does not rescue it"), ModularTestRunnerUICore::ShouldShowPhaseElapsed(TEXT("SuiteSetup"), 0.0, 1450.0));
		});
	});

	Describe(TEXT("HandlePhaseEvent"), [this]()
	{
		It(TEXT("LiveStatus_PhaseEventsForwardWithoutTouchingTreeRows"), [this]()
		{
			const FRoutingFixture Fixture = MakeRoutingFixture();

			int32 RefreshCount = 0;
			const FDelegateHandle RefreshHandle = Fixture.ViewModel->OnDataChanged.AddLambda([&RefreshCount]()
			{
				++RefreshCount;
			});

			int32 ForwardedCount = 0;
			FModularTestPhaseEvent Forwarded;
			const FDelegateHandle ForwardHandle = Fixture.ViewModel->OnRunPhaseEvent.AddLambda([&ForwardedCount, &Forwarded](const FModularTestPhaseEvent& Event)
			{
				++ForwardedCount;
				Forwarded = Event;
			});

			FModularTestPhaseEvent Completed = MakeRoutedEvent(EModularTestPhaseEventType::PhaseCompleted, RoutedPluginName, Fixture.SuiteDisplayName, TEXT("SuiteSetup"));
			Completed.Outcome = EModularTestPhaseOutcome::Failed;
			FModularTestViewModelTestAccessor::HandlePhaseEvent(*Fixture.ViewModel, Completed);

			TEST_REQUIRE_EQUAL_INT(TEXT("The handled event forwards to the run bus"), ForwardedCount, 1);
			TEST_ASSERT_EQUAL_STRING(TEXT("The forwarded event keeps its phase"), Forwarded.PhaseDisplayName, TEXT("SuiteSetup"));
			TEST_ASSERT_TRUE(TEXT("The forwarded event keeps its outcome"), Forwarded.Outcome == EModularTestPhaseOutcome::Failed);

			// Run-scoped content lives on the run tabs; the Tests tab keeps only plugin and suite diagnostics.
			TEST_ASSERT_TRUE(TEXT("The plugin root gains no phase line"), Fixture.RoutedRoot->GetMessageLogs().IsEmpty());
			TEST_ASSERT_TRUE(TEXT("The owning suite row gains no phase line"), Fixture.SuiteRow->GetMessageLogs().IsEmpty());
			TEST_ASSERT_EQUAL_INT(TEXT("No row changed, so the panel never repaints"), RefreshCount, 0);

			Fixture.ViewModel->OnRunPhaseEvent.Remove(ForwardHandle);
			Fixture.ViewModel->OnDataChanged.Remove(RefreshHandle);
		});

		It(TEXT("LiveStatus_TestEndUpdatesStatusWithoutItemLogLines"), [this]()
		{
			const TSharedPtr<FTestItemBase> Root = MakeShared<FPluginItem>(RoutedPluginName, EPluginMountState::Mounted, FModularTestUnresolvedPluginRef(RoutedPluginName), true);
			const TSharedPtr<FSuiteItem> SuiteRow = MakeShared<FSuiteItem>(RoutedPluginName, GetDefault<UModularTestRunnerUISuite>());
			const TSharedPtr<FTestCaseItem> TestRow = MakeShared<FTestCaseItem>(RoutedPluginName, GetDefault<UModularTestRunnerUISuite>(), GetDefault<UModularTestRunnerUISmokeTest>());
			Root->AddChild(SuiteRow);
			SuiteRow->AddChild(TestRow);

			const FString RegisteredKey = ModularTestRunnerUICore::MakeBroadcastKey(ModularTestRunnerUICore::MakeRegisteredTestPath(TestRow));

			TMap<FString, TSharedPtr<FTestItemBase>> ItemsByBroadcastKey;
			ItemsByBroadcastKey.Add(RegisteredKey, TestRow);

			const TSharedRef<FModularTestViewModel> ViewModel = MakeShared<FModularTestViewModel>();
			FModularTestViewModelTestAccessor::SeedTree(*ViewModel, { Root }, MoveTemp(ItemsByBroadcastKey));

			int32 RefreshCount = 0;
			const FDelegateHandle RefreshHandle = ViewModel->OnDataChanged.AddLambda([&RefreshCount]()
			{
				++RefreshCount;
			});

			FMTFAutomationShim Shim(RegisteredKey, EAutomationTestFlags::None);
			Shim.FinalizeForReporting(/*bInSuccessful*/ true, /*InDuration*/ 0.1);
			Shim.ReportWarning(TEXT("shim warning"));

			FModularTestViewModelTestAccessor::OnTestEnd(*ViewModel, &Shim);

			TEST_ASSERT_TRUE(TEXT("The completion still lands the row status"), TestRow->GetStatus() == EAutomationState::Success);
			TEST_ASSERT_EQUAL_INT(TEXT("The status change still repaints the panel"), RefreshCount, 1);
			TEST_ASSERT_TRUE(TEXT("The test row gains no completion or entry lines"), TestRow->GetMessageLogs().IsEmpty());
			TEST_ASSERT_TRUE(TEXT("The plugin root gains no per-test result line"), Root->GetMessageLogs().IsEmpty());

			ViewModel->OnDataChanged.Remove(RefreshHandle);
		});
	});
#endif // WITH_MODULAR_TEST_RUNNER
}
