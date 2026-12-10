// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TestItems.h"

#include "ModularTest.h"
#include "ModularTestSuite.h"
#include "ModularTestRunnerUICore.h"

#if WITH_MODULAR_TEST_RUNNER

void ITestItemVisitor::VisitAll(const TArray<TSharedPtr<FTestItemBase>>& Items)
{
	for (const TSharedPtr<FTestItemBase>& Item : Items)
	{
		if (Item)
		{
			Item->Accept(*this);
		}
	}
}

void ITestItemVisitor::VisitRecursive(const TSharedPtr<FTestItemBase>& Item)
{
	if (Item)
	{
		Item->Accept(*this);
		VisitRecursive(Item->GetChildren());
	}
}

void ITestItemVisitor::VisitRecursive(const TArray<TSharedPtr<FTestItemBase>>& Items)
{
	for (const TSharedPtr<FTestItemBase>& Item : Items)
	{
		VisitRecursive(Item);
	}
}

void FTestItemBase::AddMessageLog(const FTestLogMessage& Message)
{
	LogMessages.Add(MakeShared<FTestLogMessage>(Message));
}

void FTestItemBase::ClearMessageLog()
{
	LogMessages.Reset();
}
TArray<TSharedRef<FTestLogMessage>> FTestItemBase::GetMessageLogs() const
{
	return LogMessages;
}

void FTestItemBase::ClearResults()
{
	for (const TSharedPtr<FTestItemBase>& Child : Children)
	{
		if (Child)
		{
			Child->ClearResults();
		}
	}
}

bool FTestItemBase::IsValid() const
{
	if (Context == EMTFTestContext::None)
	{
		return true;
	}

	// Suite/plugin rows have no per-test required context, so they apply only when their supported set overlaps this process.
	return EnumHasAnyFlags(Context, UE::MTF::GetCurrentProcessContexts());
}

const TArray<FString>& FTestItemBase::GetTagTokens() const
{
	static const TArray<FString> Empty;
	return Empty;
}

void FTestItemBase::AddChild(const TSharedPtr<FTestItemBase>& Child)
{
	Children.Add(Child);
}

void FTestItemBase::CountCheckedRecursive(int32& OutChecked, int32& OutUnchecked) const
{
	for (const TSharedPtr<FTestItemBase>& Child : Children)
	{
		if (Child)
		{
			Child->CountCheckedRecursive(OutChecked, OutUnchecked);
		}
	}
}

ECheckBoxState FTestItemBase::GetCheckState()
{
	int32 NumChecked = 0, NumUnchecked = 0;
	CountCheckedRecursive(NumChecked, NumUnchecked);
	if (NumChecked == 0) { return ECheckBoxState::Unchecked; }
	if (NumUnchecked == 0) { return ECheckBoxState::Checked; }
	return ECheckBoxState::Undetermined;
}

EAutomationState FTestItemBase::GetStatus() const
{
	bool bAnyInProcess = false;
	bool bAnyFail = false;
	bool bAnySuccess = false;
	bool bAnySkipped = false;

	for (const TSharedPtr<FTestItemBase>& Child : Children)
	{
		if (Child)
		{
			switch (Child->GetStatus())
			{
			case EAutomationState::InProcess:
				bAnyInProcess = true;
				break;
			case EAutomationState::Fail:
				bAnyFail = true;
				break;
			case EAutomationState::Success:
				bAnySuccess = true;
				break;
			case EAutomationState::Skipped:
				bAnySkipped = true;
				break;
			default:
				break;
			}
		}
	}

	// Fail > InProcess > Success > Skipped > NotRun
	if (bAnyFail) { return EAutomationState::Fail; }
	if (bAnyInProcess) { return EAutomationState::InProcess; }
	if (bAnySuccess) { return EAutomationState::Success; }
	if (bAnySkipped) { return EAutomationState::Skipped; }

	return EAutomationState::NotRun;
}

uint64 FTestItemBase::CheckStateRevision = 0;

uint64 FTestItemBase::GetCheckStateRevision()
{
	return CheckStateRevision;
}

void FTestItemBase::SetChecked(bool bNewChecked)
{
	bChecked = bNewChecked && IsValid();

	++CheckStateRevision;
}

namespace ModularTestItems::Private
{
	FString MountStateToDisplayString(EPluginMountState MountState)
	{
		switch (MountState)
		{
		case EPluginMountState::Unmounted: return TEXT("Unmounted");
		case EPluginMountState::MountQueued: return TEXT("MountQueued");
		case EPluginMountState::Mounting: return TEXT("Mounting");
		case EPluginMountState::Mounted: return TEXT("Mounted");
		case EPluginMountState::MountFailed: return TEXT("MountFailed");
		case EPluginMountState::Unmounting: return TEXT("Unmounting");
		case EPluginMountState::UnmountFailed: return TEXT("UnmountFailed");
		}
		return TEXT("Unknown");
	}

	FString LoadabilityToDisplayString(EPluginLoadability Loadability)
	{
		switch (Loadability)
		{
		case EPluginLoadability::MountNow: return TEXT("MountNow");
		case EPluginLoadability::RelaunchWithChunk: return TEXT("RelaunchWithChunk");
		case EPluginLoadability::NeedsProjectBoot: return TEXT("NeedsProjectBoot");
		case EPluginLoadability::Unavailable: return TEXT("Unavailable");
		}
		return TEXT("Unknown");
	}

	FString DescribeTestConfigEntry(const FModularTestConfigEntry& Entry)
	{
		FString Description = Entry.TestPlugin.ToString();

		if (!Entry.Suites.IsEmpty())
		{
			Description += FString::Printf(TEXT(" (suites: %ls)"), *FString::Join(Entry.Suites, TEXT(", ")));
		}

		if (!Entry.TagFilter.IsEmpty())
		{
			Description += FString::Printf(TEXT(" [tags: %ls]"), *Entry.TagFilter);
		}

		if (!Entry.DependsOnCompanion.IsEmpty())
		{
			Description += FString::Printf(TEXT(" (after %ls)"), *Entry.DependsOnCompanion.ToString());
		}

		return Description;
	}

	TArray<FString> BuildTestConfigEntries(const FModularTestConfig* Config)
	{
		TArray<FString> Entries;

		if (Config == nullptr)
		{
			return Entries;
		}

		for (const FModularTestConfigEntry& Entry : Config->Entries)
		{
			Entries.Add(DescribeTestConfigEntry(Entry));
		}

		return Entries;
	}
}

namespace ModularTestItems
{
	FString DescribeTestConfigEntryForTest(const FModularTestConfigEntry& Entry)
	{
		return Private::DescribeTestConfigEntry(Entry);
	}
}

FPluginItem::FPluginItem(const FString& InPluginName, EPluginMountState InMountState, const FModularTestUnresolvedPluginRef& InRef, bool bInAllEntryRefsLocal, const FModularTestConfig* InConfig)
{
	PluginName = InPluginName;
	DisplayName = InPluginName;
	Ref = InRef;
	MountState = InMountState;
	PriorMountState = InMountState;
	bAllEntryRefsLocal = bInAllEntryRefsLocal;
	Details = FPluginDetails { .PluginName = InPluginName, .MountRef = InRef.ToString(), .MountState = ModularTestItems::Private::MountStateToDisplayString(InMountState) };
	Details.TestConfigEntries = ModularTestItems::Private::BuildTestConfigEntries(InConfig);
	bChecked = true;
}

void FPluginItem::SetMountState(EPluginMountState NewMountState)
{
	// A queued mount promotes to Mounting at the run boundary, which must not recapture the queued state as the target.
	if (NewMountState == EPluginMountState::MountQueued || (NewMountState == EPluginMountState::Mounting && MountState != EPluginMountState::MountQueued))
	{
		PriorMountState = MountState;
	}

	MountState = NewMountState;
	Details.MountState = ModularTestItems::Private::MountStateToDisplayString(NewMountState);
}

void FPluginItem::ResetMountStateToPrior()
{
	MountState = PriorMountState;
	Details.MountState = ModularTestItems::Private::MountStateToDisplayString(PriorMountState);
}

void FPluginItem::SetCompanionEntries(TArray<FString> InEntries)
{
	Details.CompanionEntries = MoveTemp(InEntries);
}

void FPluginItem::SetLoadability(EPluginLoadability InLoadability, const FString& InReason)
{
	Loadability = InLoadability;
	LoadabilityReason = InReason;
	Details.Loadability = ModularTestItems::Private::LoadabilityToDisplayString(InLoadability);
	Details.LoadabilityReason = InReason;
}

void FPluginItem::Accept(ITestItemVisitor& Visitor)
{
	Visitor.Visit(SharedThis(this));
}

FName FPluginItem::GetPathKey() const
{
	return FName(PluginName);
}

FSuiteItem::FSuiteItem(const FString& InPluginName, const UModularTestSuite* InSuite)
{
	PluginName = InPluginName;
	if (InSuite)
	{
		const FString SuiteName = InSuite->GetDisplayName().ToString();
		DisplayName = SuiteName;
		Details = FSuiteDetails { .PluginName = InPluginName, .SuiteName = SuiteName };
		Context = InSuite->GetSupportedContexts();
		Class = InSuite->GetClass();
		SuiteBackendRequirement = UE::MTF::E2E::ComputeBackendRequirement(InSuite);
	}
	bChecked = true;
}

void FSuiteItem::Accept(ITestItemVisitor& Visitor)
{
	Visitor.Visit(SharedThis(this));
}

FName FSuiteItem::GetPathKey() const
{
	return FName(PluginName + "/" + DisplayName);
}

EAutomationState FSuiteItem::GetStatus() const
{
	if (LifecycleStatus == EAutomationState::Fail)
	{
		return EAutomationState::Fail;
	}

	return FTestItemBase::GetStatus();
}

void FSuiteItem::SetStatus(EAutomationState NewStatus)
{
	if (LifecycleStatus != EAutomationState::Fail)
	{
		LifecycleStatus = NewStatus;
	}
}

void FSuiteItem::ClearResults()
{
	LifecycleStatus = EAutomationState::NotRun;

	FTestItemBase::ClearResults();
}

EAutomationState FTestCaseItem::GetStatus() const
{
	return Status;
}

const TArray<FString>& FTestCaseItem::GetTagTokens() const
{
	return TagTokens;
}

FTestCaseItem::FTestCaseItem(const FString& InPluginName, const UModularTestSuite* InSuite, const UModularTest* InTest)
{
	PluginName = InPluginName;
	
	if (InTest)
	{
		const FString TestName = InTest->GetDisplayName().ToString();
		DisplayName = TestName;
		Class = InTest->GetClass();
		SuiteName = InSuite->GetDisplayName().ToString();
		Context = InTest->GetRequiredContext();
		SuiteContext = InSuite->GetSupportedContexts();
		Details = FTestCaseDetails 
		{ 
			.PluginName = InPluginName, 
			.SuiteName = InSuite->GetDisplayName().ToString(), 
			.TestName = TestName, 
			.Context = InSuite->GetSupportedContexts() & InTest->GetRequiredContext(),
			.Tags = InTest->GetTags()
		};

		TagTokens = ModularTestRunnerUICore::ParseBracketTags(Details.Tags);

		bRunByDefault = InSuite->ShouldRunByDefault() && InTest->ShouldRunByDefault();
		bChecked = bRunByDefault;
	}
}

FTestCaseItem::FTestCaseItem(const FString& InPluginName, const UModularTestSuite* InSuite, const UModularTest* InTest, const FString& InInnerSpecPath)
	: FTestCaseItem(InPluginName, InSuite, InTest)
{
	if (InTest)
	{
		// The registered path uses the class name, not the display name; the row must match what dispatch and results print.
		DisplayName = InTest->GetClass()->GetName() + TEXT(".") + InInnerSpecPath;
		Details.TestName = DisplayName;
	}
}

bool FTestCaseItem::IsValid() const
{
	return UE::MTF::IsTestApplicable(Context, SuiteContext, UE::MTF::GetCurrentProcessContexts());
}

bool FTestCaseItem::IsCheckableLeaf() const
{
	// An unarmed opt-out or inapplicable leaf is invisible to the check cascade, so it must not hold an ancestor row at partial.
	return IsValid() && (bRunByDefault || bChecked);
}

ECheckBoxState FTestCaseItem::GetCheckState()
{
	return bChecked ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

void FTestCaseItem::SetStatus(EAutomationState NewStatus)
{
	Status = NewStatus;
}

void FTestCaseItem::ClearResults()
{
	Status = EAutomationState::NotRun;
}

void FTestCaseItem::Accept(ITestItemVisitor& Visitor)
{
	Visitor.Visit(SharedThis(this));
}

FName FTestCaseItem::GetPathKey() const
{
	return FName(PluginName + "/" + SuiteName + "/" + DisplayName);
}

void FTestCaseItem::CountCheckedRecursive(int32& OutChecked, int32& OutUnchecked) const
{
	if (!IsCheckableLeaf())
	{
		return;
	}

	if (bChecked)
	{
		++OutChecked;
	}
	else
	{
		++OutUnchecked;
	}
}

FGroupItem::FGroupItem(const FString& InDisplayName)
{
	DisplayName = InDisplayName;
}

void FGroupItem::Accept(ITestItemVisitor& Visitor)
{
	Visitor.Visit(SharedThis(this));
}

FName FGroupItem::GetPathKey() const
{
	return FName(TEXT("__origin__/") + DisplayName);
}

#endif // WITH_MODULAR_TEST_RUNNER
