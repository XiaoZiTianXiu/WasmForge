// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AutomationState.h"
#include "E2E/MTFBackendRequirement.h"
#include "Misc/AutomationEvent.h"
#include "ModularTestConfig.h"
#include "TestItemDetails.h"
#include "Styling/SlateTypes.h"

#if WITH_MODULAR_TEST_RUNNER

class UModularTestSuite;
class UModularTest;
struct ITestItemVisitor;

enum class EPluginMountState : uint8
{
	Unmounted,
	MountQueued,
	Mounting,
	Mounted,
	MountFailed,
	Unmounting,
	UnmountFailed
};

struct FTestLogMessage
{
	FString Text;
	EAutomationEventType Type = EAutomationEventType::Info;
};

class FTestItemBase : public TSharedFromThis<FTestItemBase>
{
public:

	enum EItemType : int
	{
		Plugin,
		Suite,
		Test,
		Group
	};

	virtual ~FTestItemBase() = default;

	virtual EItemType GetType() = 0;
	virtual FName GetPathKey() const = 0;
	virtual void Accept(ITestItemVisitor& Visitor) = 0;

	FString GetDisplayName() const { return DisplayName; }
	FString GetPluginName() const { return PluginName; }
	const TArray<TSharedPtr<FTestItemBase>>& GetChildren() const { return Children; }
	MODULARTESTRUNNERUI_API TArray<TSharedRef<FTestLogMessage>> GetMessageLogs() const;
	EMTFTestContext GetContext() const { return Context; }
	MODULARTESTRUNNERUI_API virtual bool IsValid() const;
	bool IsChecked() const { return bChecked; }
	MODULARTESTRUNNERUI_API void SetChecked(bool bNewChecked);

	// Bumped by every SetChecked; a counts cache keyed on it can never serve a stale check state.
	MODULARTESTRUNNERUI_API static uint64 GetCheckStateRevision();

	virtual bool IsRunByDefault() const { return true; }
	virtual bool IsCheckableLeaf() const { return false; }

	MODULARTESTRUNNERUI_API virtual const TArray<FString>& GetTagTokens() const;

	MODULARTESTRUNNERUI_API void AddChild(const TSharedPtr<FTestItemBase>& Child);
	MODULARTESTRUNNERUI_API void AddMessageLog(const FTestLogMessage& Message);
	MODULARTESTRUNNERUI_API void ClearMessageLog();

	MODULARTESTRUNNERUI_API virtual EAutomationState GetStatus() const;
	virtual void SetStatus(EAutomationState NewStatus) {}
	MODULARTESTRUNNERUI_API virtual void ClearResults();
	MODULARTESTRUNNERUI_API virtual ECheckBoxState GetCheckState();

protected:
	FString DisplayName;
	FString PluginName;
	bool bChecked = true;
	EMTFTestContext Context = EMTFTestContext::None;
	TArray<TSharedPtr<FTestItemBase>> Children;
	TArray<TSharedRef<FTestLogMessage>> LogMessages;

	MODULARTESTRUNNERUI_API virtual void CountCheckedRecursive(int32& OutChecked, int32& OutUnchecked) const;

private:
	static uint64 CheckStateRevision;
};

namespace ModularTestItems
{
	// Test seam: formats one TestConfig entry the same way the plugin details panel does, without requiring a discovered plugin or the registry.
	MODULARTESTRUNNERUI_API FString DescribeTestConfigEntryForTest(const FModularTestConfigEntry& Entry);
}

// What a mount could achieve for this plugin, computed before any attempt; orthogonal to EPluginMountState.
enum class EPluginLoadability : uint8
{
	MountNow,
	RelaunchWithChunk,
	NeedsProjectBoot,
	Unavailable,
};

// Which plugin root a discovered test plugin's folder lives under, used to nest the tree under origin group rows.
enum class EPluginOrigin : uint8
{
	Engine,
	Project,
	SelfTest
};

class FPluginItem : public FTestItemBase
{
public:
	MODULARTESTRUNNERUI_API FPluginItem(const FString& InPluginName, EPluginMountState InMountState, const FModularTestUnresolvedPluginRef& InRef, bool bInAllEntryRefsLocal, const FModularTestConfig* InConfig = nullptr);

	virtual EItemType GetType() override { return Plugin; }
	MODULARTESTRUNNERUI_API virtual FName GetPathKey() const override;
	MODULARTESTRUNNERUI_API virtual void Accept(ITestItemVisitor& Visitor) override;
	FPluginDetails GetDetails() const { return Details; }

	EPluginMountState GetMountState() const { return MountState; }
	MODULARTESTRUNNERUI_API void SetMountState(EPluginMountState NewMountState);
	MODULARTESTRUNNERUI_API void ResetMountStateToPrior();
	const FModularTestUnresolvedPluginRef& GetRef() const { return Ref; }
	bool AreAllEntryRefsLocal() const { return bAllEntryRefsLocal; }
	bool CanMount() const { return MountState == EPluginMountState::Unmounted || MountState == EPluginMountState::MountFailed || MountState == EPluginMountState::UnmountFailed; }
	bool CanUnmount() const { return MountState == EPluginMountState::Mounted; }
	MODULARTESTRUNNERUI_API void SetCompanionEntries(TArray<FString> InEntries);

	EPluginLoadability GetLoadability() const { return Loadability; }
	const FString& GetLoadabilityReason() const { return LoadabilityReason; }
	MODULARTESTRUNNERUI_API void SetLoadability(EPluginLoadability InLoadability, const FString& InReason);

private:
	FPluginDetails Details;
	FModularTestUnresolvedPluginRef Ref;
	EPluginMountState MountState = EPluginMountState::Mounted;
	EPluginMountState PriorMountState = EPluginMountState::Unmounted;
	bool bAllEntryRefsLocal = true;
	EPluginLoadability Loadability = EPluginLoadability::MountNow;
	FString LoadabilityReason;
};

class FSuiteItem : public FTestItemBase
{
public:
	MODULARTESTRUNNERUI_API FSuiteItem(const FString& InPluginName, const UModularTestSuite* InSuite);

	virtual EItemType GetType() override { return Suite; }
	MODULARTESTRUNNERUI_API virtual FName GetPathKey() const override;
	MODULARTESTRUNNERUI_API virtual EAutomationState GetStatus() const override;
	MODULARTESTRUNNERUI_API virtual void SetStatus(EAutomationState NewStatus) override;
	MODULARTESTRUNNERUI_API virtual void ClearResults() override;
	MODULARTESTRUNNERUI_API virtual void Accept(ITestItemVisitor& Visitor) override;
	void ResetLifecycleStatus() { LifecycleStatus = EAutomationState::NotRun; }
	EAutomationState GetLifecycleStatus() const { return LifecycleStatus; }
	FSuiteDetails GetDetails() const { return Details; }
	UClass* GetClass() const { return Class.Get(); }
	const UE::MTF::E2E::FMTFBackendRequirement& GetSuiteBackendRequirement() const { return SuiteBackendRequirement; }

private:
	FSuiteDetails Details;
	TWeakObjectPtr<UClass> Class;
	EAutomationState LifecycleStatus = EAutomationState::NotRun;

	// Declared backend requirement, captured at build so UI surfaces reading it per frame never re-walk DeclareTopology.
	UE::MTF::E2E::FMTFBackendRequirement SuiteBackendRequirement;
};

class FTestCaseItem : public FTestItemBase
{
public:
	MODULARTESTRUNNERUI_API FTestCaseItem(const FString& InPluginName, const UModularTestSuite*, const UModularTest* InTest);
	MODULARTESTRUNNERUI_API FTestCaseItem(const FString& InPluginName, const UModularTestSuite* InSuite, const UModularTest* InTest, const FString& InInnerSpecPath);

	virtual EItemType GetType() override { return Test; }
	MODULARTESTRUNNERUI_API virtual FName GetPathKey() const override;
	MODULARTESTRUNNERUI_API virtual EAutomationState GetStatus() const override;
	MODULARTESTRUNNERUI_API virtual void SetStatus(EAutomationState NewStatus) override;
	MODULARTESTRUNNERUI_API virtual ECheckBoxState GetCheckState() override;
	virtual bool IsRunByDefault() const override { return bRunByDefault; }
	MODULARTESTRUNNERUI_API virtual bool IsCheckableLeaf() const override;
	MODULARTESTRUNNERUI_API virtual bool IsValid() const override;
	MODULARTESTRUNNERUI_API virtual void ClearResults() override;
	MODULARTESTRUNNERUI_API virtual void Accept(ITestItemVisitor& Visitor) override;
	MODULARTESTRUNNERUI_API virtual const TArray<FString>& GetTagTokens() const override;
	FTestCaseDetails GetDetails() const { return Details; }
	UClass* GetClass() const { return Class.Get(); }
	EMTFTestContext GetSuiteContext() const { return SuiteContext; }

protected:
	MODULARTESTRUNNERUI_API virtual void CountCheckedRecursive(int32& OutChecked, int32& OutUnchecked) const override;

private:
	FTestCaseDetails Details;
	TArray<FString> TagTokens;
	FString SuiteName;
	EAutomationState Status = EAutomationState::NotRun;
	TWeakObjectPtr<UClass> Class;
	bool bRunByDefault = true;

	// Owning suite's supported contexts, captured at build so IsValid() reproduces the executor's suite-aware decision.
	EMTFTestContext SuiteContext = EMTFTestContext::None;
};

// Presentational container that nests plugin rows under their origin group; carries no mount identity - check/status/counts derive from the plugins beneath it.
class FGroupItem : public FTestItemBase
{
public:
	MODULARTESTRUNNERUI_API explicit FGroupItem(const FString& InDisplayName);

	virtual EItemType GetType() override { return Group; }
	MODULARTESTRUNNERUI_API virtual FName GetPathKey() const override;
	MODULARTESTRUNNERUI_API virtual void Accept(ITestItemVisitor& Visitor) override;
};

struct ITestItemVisitor
{
	virtual ~ITestItemVisitor() = default;
	virtual void Visit(TSharedRef<FPluginItem> Item) {}
	virtual void Visit(TSharedRef<FSuiteItem> Item) {}
	virtual void Visit(TSharedRef<FTestCaseItem> Item) {}
	virtual void Visit(TSharedRef<FGroupItem> Item) {}

	MODULARTESTRUNNERUI_API void VisitAll(const TArray<TSharedPtr<FTestItemBase>>& Items);
	MODULARTESTRUNNERUI_API void VisitRecursive(const TSharedPtr<FTestItemBase>& Item);
	MODULARTESTRUNNERUI_API void VisitRecursive(const TArray<TSharedPtr<FTestItemBase>>& Items);
};

#endif // WITH_MODULAR_TEST_RUNNER
