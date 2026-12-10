// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestRunnerUICore.h"

#if WITH_MODULAR_TEST_RUNNER
#include "ModularTestLiveEvents.h"
#include "ModularTestLiveStatus.h"
#include "ModularTestRunner.h"
#include "ModularTestRunnerStyle.h"
#include "TestItems.h"

#include "Containers/VersePath.h"
#include "E2E/MTFEnv.h"
#include "IAutomationControllerManager.h"
#include "IAutomationControllerModule.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "MTFTestContext.h"

#define LOCTEXT_NAMESPACE "ModularTestRunnerWindow"

namespace ModularTestRunnerUICore::Private
{
	struct FPreserveStateVisitor : ITestItemVisitor
	{
		TMap<FName, FPreservedTestState> States;
		TMap<FName, TArray<TSharedRef<FTestLogMessage>>> PluginLogs;
		TMap<FName, FPreservedTestState> SuiteStates;

		virtual void Visit(TSharedRef<FPluginItem> Item) override
		{
			if (Item->GetMountState() == EPluginMountState::Mounted && !Item->GetMessageLogs().IsEmpty())
			{
				PluginLogs.Add(Item->GetPathKey(), Item->GetMessageLogs());
			}
		}

		virtual void Visit(TSharedRef<FSuiteItem> Item) override
		{
			FPreservedTestState State;
			State.Status = Item->GetLifecycleStatus();
			State.LogMessages = Item->GetMessageLogs();
			SuiteStates.Add(Item->GetPathKey(), MoveTemp(State));
		}

		virtual void Visit(TSharedRef<FTestCaseItem> Item) override
		{
			FPreservedTestState State;
			State.bChecked = Item->IsChecked();
			State.Status = Item->GetStatus();
			State.LogMessages = Item->GetMessageLogs();
			States.Add(Item->GetPathKey(), MoveTemp(State));
		}
	};

	// A test re-stamps its phase clock at every phase boundary, so a sub-threshold reading is churn rather than a wait worth showing.
	constexpr double HeadlineElapsedMinSeconds = 5.0;

	constexpr int32 HeadlineActivityMaxChars = 96;

	constexpr int32 RunScopeLabelMaxChars = 40;

	constexpr double PhaseBudgetHardStopMultiplier = 3.0;

	// Casing carries the severity: a bad outcome should read loud in a scanned log, a benign one quiet.
	const TCHAR* OutcomeDisplayText(EModularTestPhaseOutcome Outcome)
	{
		switch (Outcome)
		{
		case EModularTestPhaseOutcome::Completed:
			return TEXT("complete");
		case EModularTestPhaseOutcome::Failed:
			return TEXT("FAILED");
		case EModularTestPhaseOutcome::TimedOut:
			return TEXT("TIMED OUT");
		case EModularTestPhaseOutcome::Cancelled:
			return TEXT("cancelled");
		case EModularTestPhaseOutcome::Skipped:
			return TEXT("skipped");
		}

		return TEXT("");
	}

	// A suite collected mid-flow no longer resolves at the emit, so its phase completion carries no name and the bracket has to be optional.
	FString MakeSuiteBracket(const FString& SuiteDisplayName)
	{
		return SuiteDisplayName.IsEmpty() ? FString() : FString::Printf(TEXT("[%ls] "), *SuiteDisplayName);
	}

	bool IsSuitePhase(const FString& PhaseDisplayName)
	{
		return PhaseDisplayName == TEXT("SuiteSetup") || PhaseDisplayName == TEXT("SuiteTeardown");
	}

	void FoldAllItemsCheckState(const TArray<TSharedPtr<FTestItemBase>>& Items, const TFunction<bool(const TSharedPtr<FTestItemBase>&)>& PassesFilter, TOptional<ECheckBoxState>& Folded)
	{
		for (const TSharedPtr<FTestItemBase>& Item : Items)
		{
			if (!Item.IsValid())
			{
				continue;
			}

			if (Item->IsCheckableLeaf() && (!PassesFilter || PassesFilter(Item)))
			{
				const ECheckBoxState ItemState = Item->IsChecked() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;

				if (!Folded.IsSet())
				{
					Folded = ItemState;
				}
				else if (Folded.GetValue() != ItemState)
				{
					Folded = ECheckBoxState::Undetermined;
					return;
				}
			}

			FoldAllItemsCheckState(Item->GetChildren(), PassesFilter, Folded);

			if (Folded.IsSet() && Folded.GetValue() == ECheckBoxState::Undetermined)
			{
				return;
			}
		}
	}

	void CollectCheckedTestKeys(const TArray<TSharedPtr<FTestItemBase>>& Items, TSet<FName>& CheckedKeys)
	{
		for (const TSharedPtr<FTestItemBase>& Item : Items)
		{
			if (!Item.IsValid())
			{
				continue;
			}

			if (Item->GetType() == FTestItemBase::EItemType::Test && Item->IsChecked())
			{
				CheckedKeys.Add(Item->GetPathKey());
			}

			CollectCheckedTestKeys(Item->GetChildren(), CheckedKeys);
		}
	}

	void ApplyCheckedTestKeysRecursive(const TArray<TSharedPtr<FTestItemBase>>& Items, const TSet<FName>& CheckedKeys)
	{
		for (const TSharedPtr<FTestItemBase>& Item : Items)
		{
			if (!Item.IsValid())
			{
				continue;
			}

			if (Item->GetType() == FTestItemBase::EItemType::Test)
			{
				// A row the new tree reports invalid cannot dispatch, so it must not come back checked.
				Item->SetChecked(Item->IsValid() && CheckedKeys.Contains(Item->GetPathKey()));
			}

			ApplyCheckedTestKeysRecursive(Item->GetChildren(), CheckedKeys);
		}
	}
}

namespace ModularTestRunnerUICore
{
	// The shim's automation name replaces spaces with underscores; lookup keys must match its broadcasts.
	FString MakeBroadcastKey(const FString& RegisteredPath)
	{
		return RegisteredPath.Replace(TEXT(" "), TEXT("_"));
	}

	// Skips report bSuccessful=true; the marker is the entry text, and a skip cascaded from a failed phase types it Warning.
	bool HasSkipEntry(const FAutomationTestExecutionInfo& Info)
	{
		for (const FAutomationExecutionEntry& Entry : Info.GetEntries())
		{
			const bool bMarkerType = Entry.Event.Type == EAutomationEventType::Info || Entry.Event.Type == EAutomationEventType::Warning;

			if (bMarkerType && (Entry.Event.Message == TEXT("Skipped") || Entry.Event.Message.StartsWith(TEXT("Skipped: "))))
			{
				return true;
			}
		}

		return false;
	}

	// XFAIL tests report bSuccessful=true; the executor downgrades their errors to Info entries prefixed "XFAIL: ".
	bool HasXFailEntry(const FAutomationTestExecutionInfo& Info)
	{
		for (const FAutomationExecutionEntry& Entry : Info.GetEntries())
		{
			if (Entry.Event.Type == EAutomationEventType::Info && Entry.Event.Message.StartsWith(TEXT("XFAIL: ")))
			{
				return true;
			}
		}

		return false;
	}

	bool HasWarningEntry(const FAutomationTestExecutionInfo& Info)
	{
		for (const FAutomationExecutionEntry& Entry : Info.GetEntries())
		{
			if (Entry.Event.Type == EAutomationEventType::Warning)
			{
				return true;
			}
		}

		return false;
	}

	// Specs map every inner path to one item; keep the strongest result (Fail beats Success beats Skipped).
	EAutomationState MergeTestStatus(EAutomationState CurrentStatus, EAutomationState NewStatus)
	{
		const bool bKeepCurrent = CurrentStatus == EAutomationState::Fail || (CurrentStatus == EAutomationState::Success && NewStatus == EAutomationState::Skipped);

		return bKeepCurrent ? CurrentStatus : NewStatus;
	}

	const FSlateBrush* GetTestStatusBrush(EAutomationState Status)
	{
		switch (Status)
		{
		case EAutomationState::Success: return FModularTestRunnerStyle::Get().GetBrush("ModularTestRunner.Success");
		case EAutomationState::Fail: return FModularTestRunnerStyle::Get().GetBrush("ModularTestRunner.Fail");
		case EAutomationState::InProcess: return FModularTestRunnerStyle::Get().GetBrush("ModularTestRunner.InProcess");
		case EAutomationState::Skipped: return FModularTestRunnerStyle::Get().GetBrush("ModularTestRunner.Skipped");
		default: return FModularTestRunnerStyle::Get().GetBrush("ModularTestRunner.NotRun");
		}
	}

	FString DescribeRunOutcome(EModularTestPhaseOutcome Outcome)
	{
		return FString::Printf(TEXT("Run %ls"), Private::OutcomeDisplayText(Outcome));
	}

	TSharedPtr<FTestItemBase> LookupByBroadcastKey(const TMap<FString, TSharedPtr<FTestItemBase>>& TestItemsByBroadcastKey, const FString& FullName)
	{
		if (const TSharedPtr<FTestItemBase> Test = TestItemsByBroadcastKey.FindRef(FullName))
		{
			return Test;
		}
		return nullptr;
	}

	bool TryAddBroadcastKey(TMap<FString, TSharedPtr<FTestItemBase>>& TestItemsByBroadcastKey, const FString& RegisteredPath, const TSharedPtr<FTestItemBase>& Item)
	{
		const FString Key = MakeBroadcastKey(RegisteredPath);

		// Space-to-underscore normalization can collide distinct authored paths; the first insert must keep its routing.
		if (TestItemsByBroadcastKey.Contains(Key))
		{
			return false;
		}

		TestItemsByBroadcastKey.Add(Key, Item);
		return true;
	}

	TArray<FTestLogMessage> TranslateExecutionEntries(const FAutomationTestExecutionInfo& Info)
	{
		TArray<FTestLogMessage> Messages;

		for (const FAutomationExecutionEntry& Entry : Info.GetEntries())
		{
			Messages.Add(FTestLogMessage{ Entry.Event.Message, Entry.Event.Type });
		}

		return Messages;
	}

	TMap<UE::Core::FVersePath, FString> BuildVersePathToPluginNameMap()
	{
		TMap<UE::Core::FVersePath, FString> VersePathToName;

		for (const TSharedRef<IPlugin>& DiscoveredPlugin : IPluginManager::Get().GetDiscoveredPlugins())
		{
			const FString& PluginVersePath = DiscoveredPlugin->GetDescriptor().VersePath;
			if (PluginVersePath.IsEmpty())
			{
				continue;
			}

			if (UE::Core::FVersePath ParsedPath; UE::Core::FVersePath::TryMake(ParsedPath, PluginVersePath) && !VersePathToName.Contains(ParsedPath))
			{
				VersePathToName.Add(MoveTemp(ParsedPath), DiscoveredPlugin->GetName());
			}
		}

		return VersePathToName;
	}

	// A parseable Verse path that matches no local plugin must not fall back to raw-name lookup.
	FString ResolveRefToLocalPluginName(const FModularTestUnresolvedPluginRef& Ref, const TMap<UE::Core::FVersePath, FString>& VersePathToName)
	{
		if (UE::Core::FVersePath ParsedPath; UE::Core::FVersePath::TryMake(ParsedPath, FStringView(Ref.ToString())))
		{
			if (const FString* FoundName = VersePathToName.Find(ParsedPath))
			{
				return *FoundName;
			}

			return FString();
		}

		return Ref.ToString();
	}

	bool IsRefLocallyResolvable(const FModularTestUnresolvedPluginRef& Ref, const TMap<UE::Core::FVersePath, FString>& VersePathToName, const TFunction<bool(const FString&)>& IsPluginValid)
	{
		const FString ResolvedName = ResolveRefToLocalPluginName(Ref, VersePathToName);
		return !ResolvedName.IsEmpty() && IsPluginValid(ResolvedName);
	}

	bool AreAllEntryRefsLocal(const FModularTestConfig& Config, const TMap<UE::Core::FVersePath, FString>& VersePathToName, const TFunction<bool(const FString&)>& IsPluginValid)
	{
		for (const FModularTestConfigEntry& Entry : Config.Entries)
		{
			if (!IsRefLocallyResolvable(Entry.TestPlugin, VersePathToName, IsPluginValid))
			{
				return false;
			}
		}
		return true;
	}

	TMap<FString, EPluginMountState> ClassifyParentMountStates(const TArray<FString>& RegisteredParents, const TMap<FString, FModularTestConfig>& ConfigsByParent, const TSet<FModularTestUnresolvedPluginRef>& MountedRefSet, const TFunction<bool(const FModularTestConfig&)>& HasMountedCompanion, const TFunction<bool(const FModularTestConfig&)>& HasFailedCompanion, const TFunction<FModularTestUnresolvedPluginRef(const FString&)>& ResolveParentRef)
	{
		TSet<FString> RegisteredParentSet;
		for (const FString& RegisteredParent : RegisteredParents)
		{
			RegisteredParentSet.Add(RegisteredParent);
		}

		TMap<FString, EPluginMountState> States;

		for (const FString& RegisteredParent : RegisteredParents)
		{
			States.Add(RegisteredParent, EPluginMountState::Mounted);
		}

		for (const TPair<FString, FModularTestConfig>& Pair : ConfigsByParent)
		{
			if (RegisteredParentSet.Contains(Pair.Key))
			{
				continue;
			}

			// MountedRefSet holds the refs the rows were mounted under, which are Verse paths for plugins that have one, not bare names.
			const FModularTestUnresolvedPluginRef ParentRef = ResolveParentRef ? ResolveParentRef(Pair.Key) : FModularTestUnresolvedPluginRef(Pair.Key);

			EPluginMountState State = EPluginMountState::Unmounted;
			if (HasFailedCompanion(Pair.Value))
			{
				State = EPluginMountState::MountFailed;
			}
			else if (MountedRefSet.Contains(ParentRef))
			{
				// The runner reports the whole union empty when zero tests exist anywhere, so list-absence
				// alone cannot distinguish "mounted, no tests" from a real failure; the companions say which.
				State = HasMountedCompanion(Pair.Value) ? EPluginMountState::Mounted : EPluginMountState::MountFailed;
			}

			States.Add(Pair.Key, State);
		}

		return States;
	}

	TArray<TSharedPtr<FTestItemBase>> ExpandGroupRoots(const TArray<TSharedPtr<FTestItemBase>>& RootItems)
	{
		TArray<TSharedPtr<FTestItemBase>> PluginRoots;

		for (const TSharedPtr<FTestItemBase>& Root : RootItems)
		{
			if (!Root.IsValid())
			{
				continue;
			}

			if (Root->GetType() == FTestItemBase::Group)
			{
				PluginRoots.Append(Root->GetChildren());
			}
			else
			{
				PluginRoots.Add(Root);
			}
		}

		return PluginRoots;
	}

	EPluginOrigin ClassifyPluginOrigin(const FString& PluginName)
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(PluginName);
		if (!Plugin.IsValid())
		{
			// A plugin the manager cannot place (its folder is under neither plugins dir) is neither engine nor project.
			return EPluginOrigin::SelfTest;
		}

		const FString BaseDir = Plugin->GetBaseDir();

		if (FPaths::IsUnderDirectory(BaseDir, FPaths::EnginePluginsDir()))
		{
			return EPluginOrigin::Engine;
		}

		if (FPaths::IsUnderDirectory(BaseDir, FPaths::ProjectPluginsDir()))
		{
			return EPluginOrigin::Project;
		}

		return EPluginOrigin::SelfTest;
	}

	TArray<TSharedPtr<FTestItemBase>> BuildOriginGroups(const TArray<TSharedPtr<FTestItemBase>>& PluginRoots, TFunctionRef<EPluginOrigin(const FString&)> ClassifyOrigin)
	{
		TArray<TSharedPtr<FTestItemBase>> EngineChildren;
		TArray<TSharedPtr<FTestItemBase>> ProjectChildren;
		TArray<TSharedPtr<FTestItemBase>> SelfTestChildren;

		for (const TSharedPtr<FTestItemBase>& Root : PluginRoots)
		{
			if (!Root.IsValid())
			{
				continue;
			}

			switch (ClassifyOrigin(Root->GetPluginName()))
			{
			case EPluginOrigin::Engine:
				EngineChildren.Add(Root);
				break;
			case EPluginOrigin::Project:
				ProjectChildren.Add(Root);
				break;
			default:
				SelfTestChildren.Add(Root);
				break;
			}
		}

		TArray<TSharedPtr<FTestItemBase>> Groups;

		const auto AppendGroup = [&Groups](const FString& Label, const TArray<TSharedPtr<FTestItemBase>>& Children)
		{
			if (Children.IsEmpty())
			{
				return;
			}

			const TSharedRef<FGroupItem> Group = MakeShared<FGroupItem>(Label);
			for (const TSharedPtr<FTestItemBase>& Child : Children)
			{
				Group->AddChild(Child);
			}

			Groups.Add(Group);
		};

		AppendGroup(TEXT("Engine"), EngineChildren);
		AppendGroup(FApp::GetProjectName(), ProjectChildren);
		AppendGroup(TEXT("Self Tests"), SelfTestChildren);

		return Groups;
	}

	TArray<TSharedPtr<FTestItemBase>> BuildOriginGroups(const TArray<TSharedPtr<FTestItemBase>>& PluginRoots)
	{
		return BuildOriginGroups(PluginRoots, [](const FString& PluginName) { return ClassifyPluginOrigin(PluginName); });
	}

	void BuildParentLogMessages(const TArray<TSharedPtr<FTestItemBase>>& RootItems, const TSet<FModularTestUnresolvedPluginRef>& MountedRefSet, const TMap<FString, FModularTestConfig>& ConfigsByParent, const TMap<FString, FString>& CompanionSkipReasons, const TMap<FString, FString>& CompanionFailureReasons)
	{
		for (const TSharedPtr<FTestItemBase>& Root : ExpandGroupRoots(RootItems))
		{
			if (!Root.IsValid() || Root->GetType() != FTestItemBase::Plugin)
			{
				continue;
			}

			FPluginItem& Plugin = static_cast<FPluginItem&>(*Root);

			const bool bIncludeSkipReasons = MountedRefSet.Contains(Plugin.GetRef()) || Plugin.GetMountState() == EPluginMountState::MountFailed;

			if (const FModularTestConfig* Config = ConfigsByParent.Find(Plugin.GetPluginName()))
			{
				TSet<FString> LoggedCompanions;

				for (const FModularTestConfigEntry& Entry : Config->Entries)
				{
					const FString CompanionRef = Entry.TestPlugin.ToString();

					// Sibling slices name one companion repeatedly and all share its one reason, so state it once.
					if (LoggedCompanions.Contains(CompanionRef))
					{
						continue;
					}

					// A real failure outranks a skip note: a companion that was later found to have genuinely
					// failed is more actionable than an earlier, now-superseded "intentionally skipped" record.
					if (const FString* FailureReason = CompanionFailureReasons.Find(CompanionRef))
					{
						Plugin.AddMessageLog(FTestLogMessage{ FString::Printf(TEXT("Companion '%s' failed: %s"), *CompanionRef, **FailureReason), EAutomationEventType::Error });
						LoggedCompanions.Add(CompanionRef);
					}
					else if (const FString* Reason = bIncludeSkipReasons ? CompanionSkipReasons.Find(CompanionRef) : nullptr)
					{
						Plugin.AddMessageLog(FTestLogMessage{ FString::Printf(TEXT("Companion '%s' skipped: %s."), *CompanionRef, **Reason), EAutomationEventType::Warning });
						LoggedCompanions.Add(CompanionRef);
					}
				}
			}

			if (Plugin.GetMountState() == EPluginMountState::MountFailed && Plugin.GetMessageLogs().IsEmpty())
			{
				Plugin.AddMessageLog(FTestLogMessage{ TEXT("No resolver could load this plugin's test companions."), EAutomationEventType::Error });
			}
		}
	}

	bool ShouldAutoExpandLogPanel(const TArray<TSharedRef<FTestLogMessage>>& Logs)
	{
		return Logs.ContainsByPredicate([](const TSharedRef<FTestLogMessage>& Log)
		{
			return Log->Type == EAutomationEventType::Error || Log->Type == EAutomationEventType::Warning;
		});
	}

	FRunConfigCounts ComputeRunConfigCounts(const TArray<TSharedPtr<FTestItemBase>>& RootItems, EMTFBackend SelectedBackend, const TFunction<bool(const FTestCaseItem&)>& IsApplicable, const TFunction<bool(const TSharedPtr<FTestItemBase>&)>& IsVisible, TArray<FRunConfigSuiteRow>* OutSuiteRows)
	{
		FRunConfigCounts Counts;

		// Reset keeps the rows meaning "this walk's breakdown", never an accumulation across calls.
		if (OutSuiteRows != nullptr)
		{
			OutSuiteRows->Reset();
		}

		for (const TSharedPtr<FTestItemBase>& PluginItem : ExpandGroupRoots(RootItems))
		{
			if (!PluginItem.IsValid())
			{
				continue;
			}

			// Production trees only ever hold FSuiteItem at this level; the gate makes the downcast below safe against any other shape.
			for (const TSharedPtr<FTestItemBase>& SuiteItem : PluginItem->GetChildren())
			{
				if (!SuiteItem.IsValid() || SuiteItem->GetType() != FTestItemBase::Suite)
				{
					continue;
				}

				int32 SuiteCheckedTests = 0;

				for (const TSharedPtr<FTestItemBase>& TestItem : SuiteItem->GetChildren())
				{
					if (!TestItem.IsValid() || TestItem->GetType() != FTestItemBase::Test || !TestItem->IsChecked())
					{
						continue;
					}

					// A context-excluded or filter-hidden leaf reaches no run, so it is not part of this one.
					if (!IsApplicable(static_cast<const FTestCaseItem&>(*TestItem)) || (IsVisible && !IsVisible(TestItem)))
					{
						continue;
					}

					++SuiteCheckedTests;
				}

				if (SuiteCheckedTests == 0)
				{
					continue;
				}

				const UE::MTF::E2E::FMTFBackendRequirement& Requirement = static_cast<const FSuiteItem&>(*SuiteItem).GetSuiteBackendRequirement();

				EMTFBackend RequiredBackend = SelectedBackend;
				const bool bSuiteSkips = Requirement.RequiresBackend(RequiredBackend) && RequiredBackend != SelectedBackend;

				Counts.Checked += SuiteCheckedTests;
				Counts.bAnyBackendConcept |= Requirement.Applicability != UE::MTF::E2E::EMTFBackendApplicability::NoConcept;

				if (OutSuiteRows != nullptr)
				{
					FRunConfigSuiteRow& SuiteRow = OutSuiteRows->AddDefaulted_GetRef();
					SuiteRow.SuiteDisplayName = SuiteItem->GetDisplayName();
					SuiteRow.CheckedTests = SuiteCheckedTests;
					SuiteRow.bWillSkip = bSuiteSkips;

					if (bSuiteSkips)
					{
						SuiteRow.RequiredBackend = RequiredBackend;
					}
				}

				if (!bSuiteSkips)
				{
					Counts.WillRun += SuiteCheckedTests;
					continue;
				}

				Counts.SkippedTests += SuiteCheckedTests;
				++Counts.SkippedSuites;
			}
		}

		return Counts;
	}

	TSet<FString> BuildCheckedRunPaths(const TMap<FString, TSharedPtr<FTestItemBase>>& TestItemsByBroadcastKey, const TFunction<bool(const FTestCaseItem&)>& IsApplicable, const TFunction<bool(const TSharedPtr<FTestItemBase>&)>& IsVisible)
	{
		TSet<FString> CheckedRunPaths;
		for (const TPair<FString, TSharedPtr<FTestItemBase>>& PathPair : TestItemsByBroadcastKey)
		{
			if (PathPair.Value.IsValid() && PathPair.Value->GetType() == FTestItemBase::Test && PathPair.Value->IsChecked())
			{
				// Scope to context-applicable leaves, and to visible leaves when a display filter is bound.
				if (IsApplicable(static_cast<const FTestCaseItem&>(*PathPair.Value)) && (!IsVisible || IsVisible(PathPair.Value)))
				{
					CheckedRunPaths.Add(PathPair.Key);
				}
			}
		}

		return CheckedRunPaths;
	}

	FRunManifest BuildRunManifest(const TMap<FString, TSharedPtr<FTestItemBase>>& TestItemsByBroadcastKey, const TSet<FString>& CheckedRunPaths, const TArray<TSharedPtr<FTestItemBase>>& VisibleCheckedTests, const TFunction<bool(const FTestCaseItem&)>& IsApplicable)
	{
		FRunManifest Manifest;

		TSet<const FTestItemBase*> RoutedItems;
		TSet<FString> LifecycleRawSetupPaths;
		TSet<FString> LifecycleSetupKeys;

		for (const FString& CheckedRunPath : CheckedRunPaths)
		{
			const TSharedPtr<FTestItemBase> Item = TestItemsByBroadcastKey.FindRef(CheckedRunPath);
			if (!Item.IsValid() || Item->GetType() != FTestItemBase::Test)
			{
				continue;
			}

			RoutedItems.Add(Item.Get());

			const FTestCaseDetails Details = static_cast<const FTestCaseItem&>(*Item).GetDetails();

			FRunManifestRow Row;
			Row.BroadcastKey = CheckedRunPath;
			Row.RegisteredPath = MakeRegisteredTestPath(Item);
			Row.DisplayName = Item->GetDisplayName();
			Row.SuiteDisplayName = Details.SuiteName;
			Row.PluginName = Details.PluginName;
			Manifest.Rows.Add(MoveTemp(Row));

			// Lifecycle results arrive on executor-synthesized keys, one pair per suite bucket with a dispatched test.
			// The executor collides lifecycle registration on raw paths, so one pair lands per raw bucket, not per normalized key.
			const FString RawSetupPath = FString::Printf(TEXT("ModularTest.%ls.%ls.SuiteSetup"), *Details.PluginName, *Details.SuiteName);
			if (!LifecycleRawSetupPaths.Contains(RawSetupPath))
			{
				LifecycleRawSetupPaths.Add(RawSetupPath);

				// A normalization twin's pair still dispatches, but its results land on the first owner's keys and cannot route here.
				const FString SetupKey = MakeBroadcastKey(RawSetupPath);
				const bool bKeyCollision = LifecycleSetupKeys.Contains(SetupKey);
				if (!bKeyCollision)
				{
					LifecycleSetupKeys.Add(SetupKey);
				}

				const FString RawTeardownPath = FString::Printf(TEXT("ModularTest.%ls.%ls.SuiteTeardown"), *Details.PluginName, *Details.SuiteName);
				const FString TeardownKey = MakeBroadcastKey(RawTeardownPath);

				// An ambiguous broadcast key cannot route, so the pair is carried unkeyed; the executor's own refusal
				// is raw-path over the tag-filtered set, so a twin or filtered collider may still run its pair.
				const bool bTestCollision = CheckedRunPaths.Contains(SetupKey) || CheckedRunPaths.Contains(TeardownKey);
				const bool bExcluded = bKeyCollision || bTestCollision;

				FRunManifestRow SetupRow;
				SetupRow.BroadcastKey = bExcluded ? FString() : SetupKey;
				SetupRow.RegisteredPath = RawSetupPath;
				SetupRow.DisplayName = TEXT("SuiteSetup");
				SetupRow.SuiteDisplayName = Details.SuiteName;
				SetupRow.PluginName = Details.PluginName;
				SetupRow.Kind = ERunManifestRowKind::SuiteSetup;
				SetupRow.Dispatch = bExcluded ? ERunManifestDispatch::CollisionExcluded : ERunManifestDispatch::Dispatched;
				Manifest.Rows.Add(MoveTemp(SetupRow));

				FRunManifestRow TeardownRow;
				TeardownRow.BroadcastKey = bExcluded ? FString() : TeardownKey;
				TeardownRow.RegisteredPath = RawTeardownPath;
				TeardownRow.DisplayName = TEXT("SuiteTeardown");
				TeardownRow.SuiteDisplayName = Details.SuiteName;
				TeardownRow.PluginName = Details.PluginName;
				TeardownRow.Kind = ERunManifestRowKind::SuiteTeardown;
				TeardownRow.Dispatch = bExcluded ? ERunManifestDispatch::CollisionExcluded : ERunManifestDispatch::Dispatched;
				Manifest.Rows.Add(MoveTemp(TeardownRow));
			}
		}

		// A checked visible leaf that no dispatched key routes to was refused its key by normalization, unless context excluded it first.
		for (const TSharedPtr<FTestItemBase>& CheckedTest : VisibleCheckedTests)
		{
			if (!CheckedTest.IsValid() || CheckedTest->GetType() != FTestItemBase::Test || RoutedItems.Contains(CheckedTest.Get()))
			{
				continue;
			}

			const FTestCaseItem& Leaf = static_cast<const FTestCaseItem&>(*CheckedTest);
			const FTestCaseDetails Details = Leaf.GetDetails();

			// A collision casualty normalizes onto the winner's key, so a not-dispatched row carries no key at all.
			FRunManifestRow Row;
			Row.RegisteredPath = MakeRegisteredTestPath(CheckedTest);
			Row.DisplayName = CheckedTest->GetDisplayName();
			Row.SuiteDisplayName = Details.SuiteName;
			Row.PluginName = Details.PluginName;
			Row.Dispatch = IsApplicable(Leaf) ? ERunManifestDispatch::CollisionExcluded : ERunManifestDispatch::ContextExcluded;
			Manifest.Rows.Add(MoveTemp(Row));
		}

		return Manifest;
	}

	FString FormatRunTabProgress(int32 CompletedTests, int32 TotalTests, int32 RunCount, int32 CompletedPasses)
	{
		if (TotalTests <= 0)
		{
			return FString();
		}

		if (RunCount <= 1)
		{
			return FString::Printf(TEXT("%d / %d tests"), CompletedTests, TotalTests);
		}

		// A pass whose tests mostly skip reports fewer outcomes than its total, so inferring the pass by division
		// names the wrong one; the run reports the boundary it actually crossed.
		const int32 PassIndex = FMath::Clamp(CompletedPasses + 1, 1, RunCount);

		return FString::Printf(TEXT("pass %d/%d - %d / %d tests"), PassIndex, RunCount, CompletedTests, TotalTests);
	}

	FString ComputeRunScopeLabel(const FRunManifest& Manifest)
	{
		const FRunManifestRow* SoleRow = nullptr;
		int32 DispatchedTestCount = 0;
		int32 DispatchedRowCount = 0;
		bool bSingleSuite = true;
		FString SuiteScopeKey;
		FString SuiteScopeLabel;

		for (const FRunManifestRow& Row : Manifest.Rows)
		{
			if (Row.Dispatch != ERunManifestDispatch::Dispatched)
			{
				continue;
			}

			// Suite setups and teardowns are tests in every count, but the tab is named after the authored ones.
			++DispatchedRowCount;

			if (Row.Kind != ERunManifestRowKind::Test)
			{
				continue;
			}

			++DispatchedTestCount;
			SoleRow = &Row;

			const FString RowSuiteKey = Row.PluginName + TEXT("/") + Row.SuiteDisplayName;
			if (SuiteScopeKey.IsEmpty())
			{
				SuiteScopeKey = RowSuiteKey;
				SuiteScopeLabel = Row.SuiteDisplayName;
			}
			else if (SuiteScopeKey != RowSuiteKey)
			{
				bSingleSuite = false;
			}
		}

		if (DispatchedTestCount == 0)
		{
			return FString();
		}

		if (DispatchedTestCount == 1)
		{
			FString Label = SoleRow->DisplayName;

			// Spec inner paths are sentence-length; a tab label has to stay a tab label.
			if (Label.Len() > Private::RunScopeLabelMaxChars)
			{
				Label = Label.Left(Private::RunScopeLabelMaxChars - 3) + TEXT("...");
			}

			return Label;
		}

		if (bSingleSuite)
		{
			return SuiteScopeLabel;
		}

		return FString::Printf(TEXT("%d tests"), DispatchedRowCount);
	}

	FString DescribeManifestRowExclusion(ERunManifestDispatch Dispatch)
	{
		switch (Dispatch)
		{
		case ERunManifestDispatch::Dispatched:
			return FString();
		case ERunManifestDispatch::ContextExcluded:
			return TEXT("not dispatched: context");
		case ERunManifestDispatch::CollisionExcluded:
			return TEXT("not dispatched: name collision");
		}

		return FString();
	}

	FString MakeFirstErrorExcerpt(const TArray<FTestLogMessage>& Entries, int32 MaxChars)
	{
		for (const FTestLogMessage& Entry : Entries)
		{
			if (Entry.Type != EAutomationEventType::Error)
			{
				continue;
			}

			FString Excerpt = Entry.Text;
			Excerpt.ReplaceInline(TEXT("\r"), TEXT(""));
			Excerpt.ReplaceInline(TEXT("\n"), TEXT(" "));

			if (Excerpt.Len() > MaxChars)
			{
				Excerpt = Excerpt.Left(FMath::Max(MaxChars - 3, 0)) + TEXT("...");
			}

			return Excerpt;
		}

		return FString();
	}

	void AccumulateTestEnd(FRunTally& Tally, EAutomationState NewStatus, const FString& PluginName, bool bIsExpectedFailure)
	{
		++Tally.Total;
		if (NewStatus == EAutomationState::Fail)
		{
			++Tally.Failed;
		}
		else if (NewStatus == EAutomationState::Skipped)
		{
			++Tally.Skipped;
		}
		else if (bIsExpectedFailure)
		{
			// An expected failure passes the executor but must not read as a plain pass.
			++Tally.XFail;
		}
		else
		{
			++Tally.Passed;
		}

		Tally.PluginNames.Add(PluginName);
	}

	bool EmitAndResetSummary(FRunTally& Tally, const TArray<TSharedPtr<FTestItemBase>>& RootItems)
	{
		// Emit when tests ran or context excluded some; a foreign session sets neither counter, so it still no-ops here.
		if (Tally.Total == 0 && Tally.Excluded == 0)
		{
			return false;
		}

		FString RunSummary = FString::Printf(TEXT("Run complete: %d total, %d passed, %d failed, %d skipped, %d xfail"), Tally.Total, Tally.Passed, Tally.Failed, Tally.Skipped, Tally.XFail);
		if (Tally.Excluded > 0)
		{
			// Context-excluded checked tests never dispatch, so the run total alone would understate what the user armed.
			RunSummary += FString::Printf(TEXT(", %d excluded (context)"), Tally.Excluded);
		}
		RunSummary += TEXT(".");

		for (const TSharedPtr<FTestItemBase>& Root : ExpandGroupRoots(RootItems))
		{
			if (Root.IsValid() && Tally.PluginNames.Contains(Root->GetPluginName()))
			{
				Root->AddMessageLog(FTestLogMessage{ RunSummary, Tally.Failed > 0 ? EAutomationEventType::Error : EAutomationEventType::Info });
			}
		}

		// The framework broadcasts this for every automation session, not just ours; spent counters must not re-append.
		Tally = FRunTally{};

		return true;
	}

	void ResetForRun(FRunTally& Tally, const TArray<TSharedPtr<FTestItemBase>>& RootItems, const TArray<TSharedPtr<FTestItemBase>>& CheckedTests, const TSet<FString>& CheckedPluginNames)
	{
		TSet<const FTestItemBase*> RunTests;
		for (const TSharedPtr<FTestItemBase>& TestItem : CheckedTests)
		{
			RunTests.Add(TestItem.Get());

			TestItem->SetStatus(EAutomationState::NotRun);
			TestItem->ClearMessageLog();
		}

		for (const TSharedPtr<FTestItemBase>& Root : ExpandGroupRoots(RootItems))
		{
			if (!Root.IsValid() || !CheckedPluginNames.Contains(Root->GetPluginName()))
			{
				continue;
			}

			Root->ClearMessageLog();

			// Lifecycle failure state is fail-sticky; suites about to re-run must start clean or the new result is refused.
			// Membership in the dispatched set decides, not checked state - a rerun's set can diverge from the checkboxes.
			for (const TSharedPtr<FTestItemBase>& SuiteItem : Root->GetChildren())
			{
				if (!SuiteItem.IsValid() || SuiteItem->GetType() != FTestItemBase::Suite)
				{
					continue;
				}

				bool bHasRunChild = false;
				for (const TSharedPtr<FTestItemBase>& TestItem : SuiteItem->GetChildren())
				{
					if (TestItem.IsValid() && RunTests.Contains(TestItem.Get()))
					{
						bHasRunChild = true;
						break;
					}
				}

				if (bHasRunChild)
				{
					static_cast<FSuiteItem&>(*SuiteItem).ResetLifecycleStatus();
					SuiteItem->ClearMessageLog();
				}
			}
		}

		Tally = FRunTally{};
	}

	TArray<FPluginItem*> SelectMountablePlugins(const TArray<TSharedPtr<FTestItemBase>>& PluginItems)
	{
		TArray<FPluginItem*> MountablePlugins;
		for (const TSharedPtr<FTestItemBase>& PluginItem : ExpandGroupRoots(PluginItems))
		{
			if (!PluginItem.IsValid() || PluginItem->GetType() != FTestItemBase::Plugin)
			{
				continue;
			}

			FPluginItem& Plugin = static_cast<FPluginItem&>(*PluginItem);
			if (Plugin.CanMount())
			{
				MountablePlugins.Add(&Plugin);
			}
		}

		return MountablePlugins;
	}

	FRunButtonMode ComputeRunButtonMode(const TArray<TSharedPtr<FTestItemBase>>& SelectedItems)
	{
		FRunButtonMode Mode;

		// One definition of "mountable in selection": a second CanMount loop could drift if mount states change.
		Mode.SelectedMountableCount = SelectMountablePlugins(SelectedItems).Num();
		Mode.bMountMode = Mode.SelectedMountableCount > 0;

		return Mode;
	}

	TArray<FPluginItem*> SelectUnmountablePlugins(const TArray<TSharedPtr<FTestItemBase>>& PluginItems)
	{
		TArray<FPluginItem*> UnmountablePlugins;
		for (const TSharedPtr<FTestItemBase>& PluginItem : ExpandGroupRoots(PluginItems))
		{
			if (!PluginItem.IsValid() || PluginItem->GetType() != FTestItemBase::Plugin)
			{
				continue;
			}

			FPluginItem& Plugin = static_cast<FPluginItem&>(*PluginItem);
			if (Plugin.CanUnmount())
			{
				UnmountablePlugins.Add(&Plugin);
			}
		}

		return UnmountablePlugins;
	}

	bool MarkMountingAndAccumulate(const TArray<FPluginItem*>& MountablePlugins, TArray<FModularTestUnresolvedPluginRef>& MountedRefs, EPluginMountState PendingState)
	{
		bool bAllEntryRefsLocal = true;
		for (FPluginItem* Plugin : MountablePlugins)
		{
			Plugin->SetMountState(PendingState);
			MountedRefs.AddUnique(Plugin->GetRef());
			bAllEntryRefsLocal &= Plugin->AreAllEntryRefsLocal();
		}

		return bAllEntryRefsLocal;
	}

	void PromoteQueuedMountsToMounting(const TArray<TSharedPtr<FTestItemBase>>& RootItems)
	{
		for (const TSharedPtr<FTestItemBase>& Root : ExpandGroupRoots(RootItems))
		{
			if (!Root.IsValid() || Root->GetType() != FTestItemBase::Plugin)
			{
				continue;
			}

			FPluginItem& Plugin = static_cast<FPluginItem&>(*Root);
			if (Plugin.GetMountState() == EPluginMountState::MountQueued)
			{
				Plugin.SetMountState(EPluginMountState::Mounting);
			}
		}
	}

	FPreservedTreeState CapturePreservedState(const TArray<TSharedPtr<FTestItemBase>>& RootItems)
	{
		Private::FPreserveStateVisitor Visitor;
		Visitor.VisitRecursive(RootItems);

		FPreservedTreeState Preserved;
		Preserved.States = MoveTemp(Visitor.States);
		Preserved.PluginLogs = MoveTemp(Visitor.PluginLogs);
		Preserved.SuiteStates = MoveTemp(Visitor.SuiteStates);

		return Preserved;
	}

	void ApplyPreservedState(const TArray<TSharedPtr<FTestItemBase>>& FreshRoots, const FPreservedTreeState& Preserved, const TSet<FModularTestUnresolvedPluginRef>& MountedRefSet, bool bResetCheckDefaults)
	{
		for (const TSharedPtr<FTestItemBase>& Root : ExpandGroupRoots(FreshRoots))
		{
			if (!Root.IsValid() || Root->GetType() != FTestItemBase::Plugin)
			{
				continue;
			}

			FPluginItem& Plugin = static_cast<FPluginItem&>(*Root);

			if (MountedRefSet.Contains(Plugin.GetRef()) && Plugin.GetMountState() == EPluginMountState::Mounted)
			{
				if (const TArray<TSharedRef<FTestLogMessage>>* PriorLogs = Preserved.PluginLogs.Find(Plugin.GetPathKey()))
				{
					for (const TSharedRef<FTestLogMessage>& Message : *PriorLogs)
					{
						Plugin.AddMessageLog(*Message);
					}
				}
			}

			for (const TSharedPtr<FTestItemBase>& SuiteItem : Root->GetChildren())
			{
				if (!SuiteItem.IsValid() || SuiteItem->GetType() != FTestItemBase::Suite)
				{
					continue;
				}

				if (const FPreservedTestState* PriorSuite = Preserved.SuiteStates.Find(SuiteItem->GetPathKey()))
				{
					SuiteItem->SetStatus(PriorSuite->Status);
					for (const TSharedRef<FTestLogMessage>& Message : PriorSuite->LogMessages)
					{
						SuiteItem->AddMessageLog(*Message);
					}
				}

				for (const TSharedPtr<FTestItemBase>& TestItem : SuiteItem->GetChildren())
				{
					if (!TestItem.IsValid() || TestItem->GetType() != FTestItemBase::Test)
					{
						continue;
					}

					if (const FPreservedTestState* Prior = Preserved.States.Find(TestItem->GetPathKey()))
					{
						// A backend flip rebuilds so ShouldRunByDefault re-decides the check; restoring the prior check would clobber that.
						if (!bResetCheckDefaults)
						{
							TestItem->SetChecked(Prior->bChecked);
						}

						TestItem->SetStatus(Prior->Status);
						for (const TSharedRef<FTestLogMessage>& Message : Prior->LogMessages)
						{
							TestItem->AddMessageLog(*Message);
						}
					}
				}
			}
		}
	}

	bool IsAutomationDispatchBusyForUI()
	{
		if (FModularTestRunner::IsRunning() || FModularTestRunner::IsDiscovering())
		{
			return true;
		}

		if (FAutomationTestFramework::Get().GetCurrentTest() != nullptr)
		{
			return true;
		}

		IAutomationControllerModule* ControllerModule = FModuleManager::GetModulePtr<IAutomationControllerModule>("AutomationController");
		if (ControllerModule == nullptr)
		{
			return false;
		}

		IAutomationControllerManagerPtr Controller = ControllerModule->GetAutomationController();
		return Controller.IsValid() && Controller->GetTestState() == EAutomationControllerModuleState::Running;
	}

	TArray<FString> ParseBracketTags(const FString& TagString)
	{
		TArray<FString> Tokens;

		int32 Cursor = 0;
		while (Cursor < TagString.Len())
		{
			const int32 Open = TagString.Find(TEXT("["), ESearchCase::CaseSensitive, ESearchDir::FromStart, Cursor);
			if (Open == INDEX_NONE)
			{
				break;
			}

			const int32 Close = TagString.Find(TEXT("]"), ESearchCase::CaseSensitive, ESearchDir::FromStart, Open);
			if (Close == INDEX_NONE)
			{
				break;
			}

			const FString Token = TagString.Mid(Open, Close - Open + 1);
			if (Token.Len() > 2)
			{
				Tokens.Add(Token);
			}

			Cursor = Close + 1;
		}

		return Tokens;
	}

	TArray<FString> CollectDistinctTags(const TArray<FTestItemPtr>& Roots)
	{
		TSet<FString> Distinct;

		TArray<FTestItemPtr> Stack = Roots;
		while (Stack.Num() > 0)
		{
			const FTestItemPtr Item = Stack.Pop();
			if (!Item.IsValid())
			{
				continue;
			}

			if (Item->GetType() == FTestItemBase::Test)
			{
				for (const FString& Token : Item->GetTagTokens())
				{
					Distinct.Add(Token);
				}
			}

			Stack.Append(Item->GetChildren());
		}

		TArray<FString> Result = Distinct.Array();
		Result.Sort();

		return Result;
	}

	// Only an active search counts: with an empty text filter every plugin would "match", and the child-driven visibility rule must stay in charge.
	static bool DoesPluginMatchSearchedName(const FFilteredItemsBuilder& Builder, const FTestItemPtr& Item)
	{
		return Item->GetType() == FTestItemBase::Plugin
			&& Builder.TextFilter.IsValid()
			&& !Builder.TextFilter->GetRawFilterText().IsEmpty()
			&& Builder.TextFilter->PassesFilter(Item);
	}

	FFilteredItemsBuilder::FFilteredItemsBuilder(const TSharedPtr<TFilterCollection<FTestItemPtr>>& CustomFilters, const TSharedPtr<TTextFilter<FTestItemPtr>>& TextFilter, const TSharedPtr<TTextFilter<FTestItemPtr>>& TagsTextFilter)
		: CustomFilters(CustomFilters), TextFilter(TextFilter), TagsTextFilter(TagsTextFilter)
	{
	}

	bool FFilteredItemsBuilder::DoesItemPassesFilter(const FTestItemPtr& Item, bool bAncestorMatchedText) const
	{
		// Childless plugin rows (unmounted, failed, no-tests) have no visible children to show through.
		if (Item->GetType() == FTestItemBase::Plugin && Item->GetChildren().IsEmpty())
		{
			return !TextFilter.IsValid() || TextFilter->PassesFilter(Item);
		}

		// A plugin the user searched for by name stays put when its mount fills in tests that do not repeat that name.
		if (Item->GetType() == FTestItemBase::Plugin)
		{
			return DoesPluginMatchSearchedName(*this, Item);
		}

		if (Item->GetType() != FTestItemBase::Test)
		{
			return false;
		}

		if (TextFilter && !bAncestorMatchedText && !TextFilter->PassesFilter(Item))
		{
			return false;
		}

		if (TagsTextFilter && !TagsTextFilter->PassesFilter(Item))
		{
			return false;
		}

		if (!CustomFilters || CustomFilters->Num() <= 0)
		{
			return true;
		}

		for (const TSharedPtr<IFilter<FTestItemPtr>>& Filter : *CustomFilters)
		{
			if (Filter && Filter->PassesFilter(Item))
			{
				return true;
			}
		}

		return false;
	}

	void FFilteredItemsBuilder::Build(const TArray<FTestItemPtr>& Items, bool bAncestorMatchedText)
	{
		for (const FTestItemPtr& Item : Items)
		{
			if (!FilteredItems.Contains(Item))
			{
				Build(Item->GetChildren(), bAncestorMatchedText || DoesPluginMatchSearchedName(*this, Item));

				bool IsVisible = false;
				if (DoesItemPassesFilter(Item, bAncestorMatchedText))
				{
					IsVisible = true;
				}
				else if (Item->GetChildren().Num() > 0)
				{
					for (const FTestItemPtr& Child : Item->GetChildren())
					{
						if (FilteredItems[Child])
						{
							IsVisible = true;
							break;
						}
					}
				}
				FilteredItems.Add(Item, IsVisible);
			}
		}
	}

	bool HasRunByDefaultDescendant(const FTestItemPtr& Item)
	{
		if (!Item)
		{
			return false;
		}

		if (Item->GetType() == FTestItemBase::Test)
		{
			return Item->IsRunByDefault();
		}

		for (const FTestItemPtr& Child : Item->GetChildren())
		{
			if (HasRunByDefaultDescendant(Child))
			{
				return true;
			}
		}

		return false;
	}

	void ApplyCheckCascadeStep(const FTestItemPtr& Item, bool bChecked, bool bIsCascade, bool bRespectFilters, bool bForceOptOut, const TFunction<bool(const FTestItemPtr&)>& PassesFilter)
	{
		if (!Item)
		{
			return;
		}

		// Mirrors the runner's bare-sweep rule: a cascaded parent toggle leaves opt-out tests unchecked, unless
		// the whole subtree opted out and forcing them is the only way the root's checkbox selects anything.
		const bool bDeclinesCascadedCheck = bIsCascade && bChecked && !Item->IsRunByDefault() && !bForceOptOut;

		if (!bDeclinesCascadedCheck && (!bRespectFilters || PassesFilter(Item)))
		{
			Item->SetChecked(bChecked);
		}

		for (const FTestItemPtr& Child : Item->GetChildren())
		{
			ApplyCheckCascadeStep(Child, bChecked, /*bIsCascade=*/true, bRespectFilters, bForceOptOut, PassesFilter);
		}
	}

	void ApplyCheckCascade(const FTestItemPtr& Item, bool bChecked, bool bIsCascade, bool bRespectFilters, const TFunction<bool(const FTestItemPtr&)>& PassesFilter)
	{
		const bool bForceOptOut = bChecked && !HasRunByDefaultDescendant(Item);

		ApplyCheckCascadeStep(Item, bChecked, bIsCascade, bRespectFilters, bForceOptOut, PassesFilter);
	}

	FTestItemPtr FindItemByPathKey(const TArray<FTestItemPtr>& Items, const FName PathKey)
	{
		for (const FTestItemPtr& Item : Items)
		{
			if (!Item.IsValid())
			{
				continue;
			}

			if (Item->GetPathKey() == PathKey)
			{
				return Item;
			}

			if (FTestItemPtr Found = FindItemByPathKey(Item->GetChildren(), PathKey))
			{
				return Found;
			}
		}

		return nullptr;
	}

	bool HasRunnableContent(const FTestItemPtr& Item)
	{
		if (!Item.IsValid())
		{
			return false;
		}

		if (Item->GetType() != FTestItemBase::EItemType::Plugin)
		{
			return true;
		}

		const FPluginItem& Plugin = static_cast<const FPluginItem&>(*Item);
		return Plugin.GetMountState() == EPluginMountState::Mounted && !Plugin.GetChildren().IsEmpty();
	}

	FText GetItemAvailabilityToolTip(const FTestItemPtr& Item)
	{
		if (!Item.IsValid())
		{
			return FText::GetEmpty();
		}

		if (Item->GetType() == FTestItemBase::EItemType::Plugin)
		{
			const FPluginItem& Plugin = static_cast<const FPluginItem&>(*Item);

			if (Plugin.GetMountState() == EPluginMountState::Mounted)
			{
				if (Plugin.GetChildren().IsEmpty())
				{
					return LOCTEXT("ItemToolTipNoTests", "No tests were discovered in this plugin.");
				}

				return FText::GetEmpty();
			}

			// In-flight and failed mount states: the row's status suffix and message log already narrate them.
			if (Plugin.GetMountState() != EPluginMountState::Unmounted)
			{
				return FText::GetEmpty();
			}

			if (Plugin.GetLoadability() != EPluginLoadability::MountNow)
			{
				const FString& Reason = Plugin.GetLoadabilityReason();

				if (!Reason.IsEmpty())
				{
					return FText::Format(LOCTEXT("ItemToolTipNotMountable", "This plugin cannot be mounted in this session: {0}"), FText::FromString(Reason));
				}

				return LOCTEXT("ItemToolTipNotMountableNoReason", "This plugin cannot be mounted in this session.");
			}

			return LOCTEXT("ItemToolTipNotMounted", "This plugin is not mounted; mount it to discover and run its tests.");
		}

		if (!Item->IsValid())
		{
			const EMTFTestContext ProcessContexts = UE::MTF::GetCurrentProcessContexts();

			if (Item->GetType() == FTestItemBase::EItemType::Test)
			{
				const FTestCaseItem& Test = static_cast<const FTestCaseItem&>(*Item);
				const EMTFTestContext EffectiveContexts = Test.GetSuiteContext() & ProcessContexts;

				if (EffectiveContexts == EMTFTestContext::None)
				{
					if (Test.GetSuiteContext() == EMTFTestContext::None)
					{
						return LOCTEXT("ItemToolTipSuiteNoContexts", "The owning suite declares no supported contexts, so nothing in it can run.");
					}

					return FText::Format(LOCTEXT("ItemToolTipSuiteMismatch", "The owning suite runs in the {0} context; this process provides {1}, so it cannot run here."),
						FText::FromString(UE::MTF::ToString(Test.GetSuiteContext())), FText::FromString(UE::MTF::ToString(ProcessContexts)));
				}

				return FText::Format(LOCTEXT("ItemToolTipTestMismatch", "Runs in the {0} context; this suite and process provide {1}, so it cannot run here."),
					FText::FromString(UE::MTF::ToString(Item->GetContext())), FText::FromString(UE::MTF::ToString(EffectiveContexts)));
			}

			return FText::Format(LOCTEXT("ItemToolTipContextMismatch", "Runs in the {0} context; this process provides {1}, so it cannot run here."),
				FText::FromString(UE::MTF::ToString(Item->GetContext())), FText::FromString(UE::MTF::ToString(ProcessContexts)));
		}

		if (!Item->IsRunByDefault())
		{
			return LOCTEXT("ItemToolTipOptOut", "Opts out of default runs.");
		}

		return FText::GetEmpty();
	}

	TOptional<ECheckBoxState> ComputeAllItemsCheckState(const TArray<TSharedPtr<FTestItemBase>>& RootItems, const TFunction<bool(const TSharedPtr<FTestItemBase>&)>& PassesFilter)
	{
		TOptional<ECheckBoxState> Folded;
		Private::FoldAllItemsCheckState(RootItems, PassesFilter, Folded);

		return Folded;
	}

	TSet<FName> CaptureCheckedTestKeys(const TArray<TSharedPtr<FTestItemBase>>& RootItems)
	{
		TSet<FName> CheckedKeys;
		Private::CollectCheckedTestKeys(RootItems, CheckedKeys);

		return CheckedKeys;
	}

	void ApplyCheckedTestKeys(const TArray<TSharedPtr<FTestItemBase>>& RootItems, const TSet<FName>& CheckedKeys)
	{
		Private::ApplyCheckedTestKeysRecursive(RootItems, CheckedKeys);
	}

	FText GetPluginStatusSuffix(const FTestItemPtr& Item)
	{
		if (!Item.IsValid() || Item->GetType() != FTestItemBase::EItemType::Plugin)
		{
			return FText::GetEmpty();
		}

		const FPluginItem& Plugin = static_cast<const FPluginItem&>(*Item);
		switch (Plugin.GetMountState())
		{
		case EPluginMountState::Unmounted:
			switch (Plugin.GetLoadability())
			{
			case EPluginLoadability::RelaunchWithChunk: return LOCTEXT("PluginNeedsRelaunch", "(needs relaunch)");
			case EPluginLoadability::NeedsProjectBoot: return LOCTEXT("PluginNeedsProjectBoot", "(needs project boot)");
			case EPluginLoadability::Unavailable: return LOCTEXT("PluginUnavailable", "(unavailable)");
			default: return LOCTEXT("PluginNotMounted", "(not mounted)");
			}
		case EPluginMountState::MountQueued:
			return LOCTEXT("PluginMountQueued", "(mount queued)");
		case EPluginMountState::Mounting:
			return Plugin.AreAllEntryRefsLocal() ? LOCTEXT("PluginMounting", "Mounting...") : LOCTEXT("PluginResolving", "Resolving (may download)...");
		case EPluginMountState::MountFailed:
			return LOCTEXT("PluginMountFailed", "(mount failed)");
		case EPluginMountState::Mounted:
			return Plugin.GetChildren().IsEmpty() ? LOCTEXT("PluginNoTests", "(no tests)") : FText::GetEmpty();
		case EPluginMountState::Unmounting:
			return LOCTEXT("PluginUnmounting", "Unmounting...");
		case EPluginMountState::UnmountFailed:
			return LOCTEXT("PluginUnmountFailed", "(unmount failed)");
		}
		return FText::GetEmpty();
	}

	FString FormatPhaseEventBody(const FModularTestPhaseEvent& Event)
	{
		const FString SuiteBracket = Private::MakeSuiteBracket(Event.SuiteDisplayName);

		switch (Event.Type)
		{
		case EModularTestPhaseEventType::RunStarted:
			return TEXT("Run started");
		case EModularTestPhaseEventType::PhaseStarted:
			return FString::Printf(TEXT("%ls%ls started"), *SuiteBracket, *Event.PhaseDisplayName);
		case EModularTestPhaseEventType::Milestone:
			return FString::Printf(TEXT("%ls%ls (%.1fs)"), *SuiteBracket, *Event.MilestoneText, Event.DurationSeconds);
		case EModularTestPhaseEventType::PhaseCompleted:
			return FString::Printf(TEXT("%ls%ls %ls (%.1fs)"), *SuiteBracket, *Event.PhaseDisplayName, Private::OutcomeDisplayText(Event.Outcome), Event.DurationSeconds);
		case EModularTestPhaseEventType::RunCompleted:
			return FString::Printf(TEXT("Run %ls (%.1fs)"), Private::OutcomeDisplayText(Event.Outcome), Event.DurationSeconds);
		}

		return FString();
	}

	TOptional<float> ComputeBudgetFraction(double PhaseStartSeconds, double PhaseBudgetSeconds, double NowSeconds)
	{
		if (PhaseBudgetSeconds <= 0.0 || PhaseStartSeconds <= 0.0)
		{
			return TOptional<float>();
		}

		return static_cast<float>(FMath::Clamp((NowSeconds - PhaseStartSeconds) / PhaseBudgetSeconds, 0.0, 1.0));
	}

	bool IsOverBudget(double PhaseStartSeconds, double PhaseBudgetSeconds, double NowSeconds)
	{
		return PhaseBudgetSeconds > 0.0 && PhaseStartSeconds > 0.0 && NowSeconds - PhaseStartSeconds > PhaseBudgetSeconds;
	}

	TOptional<float> ComputeRunFraction(int32 CompletedTests, int32 TotalTests)
	{
		if (TotalTests <= 0)
		{
			return TOptional<float>();
		}

		return static_cast<float>(FMath::Clamp(static_cast<double>(CompletedTests) / static_cast<double>(TotalTests), 0.0, 1.0));
	}

	bool IsPhaseBudgetBarMode(const FModularTestLiveStatus& Status, double NowSeconds)
	{
		// Matches the condition that prints the headline's budget segment; a cancel replaces the headline text wholesale and leaves the mode alone.
		const bool bHasLivePhase = !Status.PhaseDisplayName.IsEmpty() && Status.PhaseStartSeconds > 0.0;

		return bHasLivePhase && Status.PhaseBudgetSeconds > 0.0 && ShouldShowPhaseElapsed(Status.PhaseDisplayName, Status.PhaseStartSeconds, NowSeconds);
	}

	FString BuildLiveStatusHeadline(const FModularTestLiveStatus& Status, double NowSeconds, bool bCancelRequested)
	{
		if (bCancelRequested)
		{
			return TEXT("Cancelling...");
		}

		const bool bSuitePhase = Private::IsSuitePhase(Status.PhaseDisplayName);
		const bool bHasLivePhase = !Status.PhaseDisplayName.IsEmpty() && Status.PhaseStartSeconds > 0.0;

		FString Activity = Status.PhaseDisplayName;
		if (bSuitePhase && !Status.SuiteDisplayName.IsEmpty())
		{
			Activity += TEXT(": ") + Status.SuiteDisplayName;
		}

		// A skipped test stamps no phase, so the test path is the only name left to show during a cascade.
		if (Activity.IsEmpty())
		{
			Activity = Status.CurrentTestPath;
		}

		// Spec inner paths are sentence-length; the tail segments are the identifying ones.
		if (Activity.Len() > Private::HeadlineActivityMaxChars)
		{
			Activity = FString(TEXT("...")) + Activity.Right(Private::HeadlineActivityMaxChars - 3);
		}

		// With no phase name and no path the count is the only text left, so it says what it counts.
		const TCHAR* CountLabel = !bHasLivePhase && Activity.IsEmpty() ? TEXT(" tests") : TEXT("");

		// Completed-of-total, matching the run tab's convention; the headline has no room for a pass segment,
		// so a completion racing the pass boundary clamps rather than reading 13/12.
		FString Headline = FString::Printf(TEXT("%d/%d%ls"), FMath::Min(Status.CompletedTests, Status.TotalTests), Status.TotalTests, CountLabel);
		if (!Activity.IsEmpty())
		{
			Headline += FString::Printf(TEXT("  %ls"), *Activity);
		}

		// A phase-less window would read frozen at zero on the phase clock, so the run clock carries it.
		const double AnchorSeconds = bHasLivePhase ? Status.PhaseStartSeconds : Status.RunStartSeconds;
		const double ElapsedSeconds = AnchorSeconds > 0.0 ? NowSeconds - AnchorSeconds : 0.0;

		if (!bSuitePhase && ElapsedSeconds < Private::HeadlineElapsedMinSeconds)
		{
			return Headline;
		}

		// A run clock and a phase clock read alike, so the phase-less one names which one it is.
		Headline += bHasLivePhase ? FString::Printf(TEXT(" %.0fs"), ElapsedSeconds) : FString::Printf(TEXT("  run %.0fs"), ElapsedSeconds);

		if (bHasLivePhase && Status.PhaseBudgetSeconds > 0.0)
		{
			Headline += FString::Printf(TEXT("/%.0fs"), Status.PhaseBudgetSeconds);

			if (IsOverBudget(Status.PhaseStartSeconds, Status.PhaseBudgetSeconds, NowSeconds))
			{
				// The 1x cross is the soft error; PollUntilComplete force-continues at 3x.
				Headline += FString::Printf(TEXT("  over budget - hard stop at %.0fs"), Status.PhaseBudgetSeconds * Private::PhaseBudgetHardStopMultiplier);
			}
		}

		return Headline;
	}

	FString MakeRegisteredTestPath(const FTestItemPtr& Item)
	{
		if (!Item.IsValid() || Item->GetType() != FTestItemBase::EItemType::Test)
		{
			return FString();
		}

		const FTestCaseDetails Details = static_cast<const FTestCaseItem&>(*Item).GetDetails();

		return FString::Printf(TEXT("ModularTest.%ls.%ls.%ls"), *Details.PluginName, *Details.SuiteName, *Details.TestName);
	}

	bool IsLiveTestRow(const FModularTestLiveStatus& Status, const FString& ItemRegisteredPath)
	{
		// A lazy bucket swap tears the outgoing suite down inside the incoming test's dispatch, so during a suite phase the live path names a test that has not started.
		return Status.bRunning && !Private::IsSuitePhase(Status.PhaseDisplayName) && !ItemRegisteredPath.IsEmpty() && Status.CurrentTestPath == ItemRegisteredPath;
	}

	bool IsLiveSuiteRow(const FModularTestLiveStatus& Status, const FString& SuiteDisplayName)
	{
		// The live status carries no plugin name, so two plugins holding a same-named suite both match here.
		return Status.bRunning && Private::IsSuitePhase(Status.PhaseDisplayName) && !SuiteDisplayName.IsEmpty() && Status.SuiteDisplayName == SuiteDisplayName;
	}

	bool ShouldShowPhaseElapsed(const FString& PhaseDisplayName, double PhaseStartSeconds, double NowSeconds)
	{
		if (PhaseStartSeconds <= 0.0)
		{
			return false;
		}

		return Private::IsSuitePhase(PhaseDisplayName) || NowSeconds - PhaseStartSeconds >= Private::HeadlineElapsedMinSeconds;
	}

	FString FormatLiveRowElapsed(const FString& PhaseDisplayName, double PhaseStartSeconds, double NowSeconds)
	{
		if (PhaseStartSeconds <= 0.0 || !ShouldShowPhaseElapsed(PhaseDisplayName, PhaseStartSeconds, NowSeconds))
		{
			return FString();
		}

		return FString::Printf(TEXT("%.0fs"), FMath::Max(NowSeconds - PhaseStartSeconds, 0.0));
	}
}

#undef LOCTEXT_NAMESPACE

#endif // WITH_MODULAR_TEST_RUNNER
