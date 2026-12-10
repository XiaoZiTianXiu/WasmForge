// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModularTestSuite.h"
#include "MTFAutomationShim.h"
#include "ModularTestLog.h"
#include "Misc/AutomationEvent.h"
#include "Misc/Guid.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ModularTestSuite)

void UModularTestSuite::SetTestConfigOwner(const FString& Owner)
{
	TestConfigOwner = Owner;
}

FString UModularTestSuite::GetTestConfigOwner() const
{
	return TestConfigOwner;
}

void UModularTestSuite::SetupTestSuite_Implementation()
{
}

bool UModularTestSuite::IsSetupTestSuiteComplete_Implementation()
{
	return true;
}

void UModularTestSuite::TeardownTestSuite_Implementation()
{
}

bool UModularTestSuite::IsTeardownTestSuiteComplete_Implementation()
{
	return true;
}

FText UModularTestSuite::GetDisplayName_Implementation() const
{
	return FText::FromString(GetClass()->GetName());
}

UWorld* UModularTestSuite::GetTestWorld_Implementation() const
{
	return GEngine ? GEngine->GetCurrentPlayWorld() : nullptr;
}

float UModularTestSuite::GetPhaseTimeout_Implementation() const
{
	return 30.0f;
}

bool UModularTestSuite::ShouldRunByDefault_Implementation() const
{
	return true;
}

bool UModularTestSuite::ShouldFailOnIgnoreListedErrors_Implementation() const
{
	return true;
}

EMTFTestContext UModularTestSuite::GetSupportedContexts_Implementation() const
{
	return UE::MTF::All;
}

bool UModularTestSuite::ShouldRecycleEnvBetweenTests_Implementation() const
{
	return false;
}

FString UModularTestSuite::GetExtraServerCmdlineArgs_Implementation() const
{
	return FString();
}

FString UModularTestSuite::GetExtraClientCmdlineArgs_Implementation(int32 ClientIndex) const
{
	return FString();
}

FGuid UModularTestSuite::GetWorkerConfigurationGuid_Implementation() const
{
	return FGuid();
}

FString UModularTestSuite::GetLiveStatusText_Implementation() const
{
	return FString();
}

bool UModularTestSuite::AreWorkerCompanionsPending() const
{
	return false;
}

void UModularTestSuite::OnBeforeTest(UModularTest* Test)
{
}

void UModularTestSuite::OnAfterTest(UModularTest* Test)
{
}

void UModularTestSuite::PostInitProperties()
{
	Super::PostInitProperties();
#if WITH_MODULAR_TEST_RUNNER
	const FString AnonName = FString::Printf(TEXT("__MTF_Suite_Anon_%ls"), *FGuid::NewGuid().ToString(EGuidFormats::Short));
	Shim = MakeUnique<FMTFAutomationShim>(AnonName, EAutomationTestFlags::None);
#endif
}

void UModularTestSuite::AddError(const FString& Message)
{
#if WITH_MODULAR_TEST_RUNNER
	Shim->ReportError(Message);
#endif
}

void UModularTestSuite::AddWarning(const FString& Message)
{
#if WITH_MODULAR_TEST_RUNNER
	Shim->ReportWarning(Message);
#endif
}

void UModularTestSuite::AddMessage(const FString& Message)
{
#if WITH_MODULAR_TEST_RUNNER
	Shim->ReportInfo(Message);
#endif
}

bool UModularTestSuite::HasErrors() const
{
#if WITH_MODULAR_TEST_RUNNER
	return Shim->HasAnyErrors();
#else
	return false;
#endif
}

const FAutomationTestExecutionInfo& UModularTestSuite::GetExecutionInfo() const
{
#if WITH_MODULAR_TEST_RUNNER
	return Shim->GetExecutionInfoRef();
#else
	static const FAutomationTestExecutionInfo Empty;
	return Empty;
#endif
}

void UModularTestSuite::ClearDiagnostics()
{
#if WITH_MODULAR_TEST_RUNNER
	Shim->ClearReported();
#endif
}

void UModularTestSuite::SetShouldSkipTests(bool bSkip, const FString& Reason, bool bFromFailure)
{
	bShouldSkip = bSkip;
	bSkipFromFailure = bSkip && bFromFailure;
	SkipReason = Reason;
}

bool UModularTestSuite::ShouldSkipTests() const
{
	return bShouldSkip;
}

bool UModularTestSuite::IsSkipFromFailure() const
{
	return bSkipFromFailure;
}

FString UModularTestSuite::GetSkipReason() const
{
	return SkipReason;
}

UWorld* UTransientWorldTestSuite::GetTestWorld_Implementation() const
{
	return TransientWorld;
}

void UTransientWorldTestSuite::SetupTestSuite_Implementation()
{
	if (!GEngine)
	{
		AddError("GEngine is null");
		return;
	}

	TransientWorld = UWorld::CreateWorld(EWorldType::Game, false, TEXT("ModularTestTransientWorld"));
	if (!TransientWorld)
	{
		AddError("Failed to create transient world");
		return;
	}

	TransientWorld->AddToRoot();

	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(TransientWorld);
	TransientWorld->InitializeActorsForPlay(FURL());
	TransientWorld->BeginPlay();

	UE_LOGF(LogModularTest, Display, "[Suite:%ls] Created transient world", *GetDisplayName().ToString());
}

void UTransientWorldTestSuite::TeardownTestSuite_Implementation()
{
	if (!TransientWorld)
	{
		return;
	}

	if (GEngine)
	{
		GEngine->DestroyWorldContext(TransientWorld);
	}
	TransientWorld->DestroyWorld(false);
	TransientWorld->RemoveFromRoot();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	TransientWorld = nullptr;

	UE_LOGF(LogModularTest, Display, "[Suite:%ls] Destroyed transient world", *GetDisplayName().ToString());
}

EMTFTestContext UEditorTestSuite::GetSupportedContexts_Implementation() const
{
	return EMTFTestContext::Editor;
}
