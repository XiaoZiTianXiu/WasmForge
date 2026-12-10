// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFTestsUtilities.h"
#include "CQTest.h"
#include "AnimNextTest.h"
#include "AnimNextRigVMAsset.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "UncookedOnlyUtils.h"
#include "Entries/AnimNextVariableEntry.h"
#include "ObjectTools.h"
#include "RigVMCore/RigVMExternalVariable.h"
#include "RigVMHost.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSharedVariablesFactory.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"

namespace UE::UAF::Tests
{

// The Output-scope externals a compile produces must not depend on the compile state of
// referenced assets. They must keep the tail order the runtime binding walks. Both are
// layout contracts: a shift rebinds every operand.
TEST_CLASS(FUAFOutputExternalOrderTests, "Animation.UAF.System")
{
	UUAFSharedVariables* ProviderOne = nullptr;
	UUAFSharedVariables* ProviderTwo = nullptr;
	UUAFSystem* System = nullptr;
	// Set while a test holds ProviderOne's compile suspended, so a failed assert still resumes it.
	bool bProviderOneCompileSuspended = false;

	AFTER_EACH()
	{
		if (bProviderOneCompileSuspended && ProviderOne)
		{
			CastChecked<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(ProviderOne))->DecrementVMRecompileBracket();
		}
		bProviderOneCompileSuspended = false;
		if (System)
		{
			ObjectTools::DeleteSingleObject(System);
			System = nullptr;
		}
		if (ProviderTwo)
		{
			ObjectTools::DeleteSingleObject(ProviderTwo);
			ProviderTwo = nullptr;
		}
		if (ProviderOne)
		{
			ObjectTools::DeleteSingleObject(ProviderOne);
			ProviderOne = nullptr;
		}
		FUtils::CleanupAfterTests();
	}

	static UUAFSharedVariables* CreateProvider(const FString& InAssetName)
	{
		UObject* Object = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), InAssetName);
		return Cast<UUAFSharedVariables>(Object);
	}

	void AddScopedVariable(UUAFRigVMAsset* InAsset, const FString& InName, EUAFVariableScope InScope)
	{
		UAnimNextVariableEntry* Entry = UAFTestsUtilities::AddVariable(InAsset, FAnimNextParamType::GetType<float>(), InName, TEXT("1.0"));
		ASSERT_THAT(IsNotNull(Entry));
		IUAFRigVMVariableInterface* VariableInterface = Entry;
		ASSERT_THAT(IsTrue(VariableInterface->SetVariableScope(InScope)));
	}

	void RecompileAsset(UUAFRigVMAsset* InAsset)
	{
		IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset));
		ASSERT_THAT(IsNotNull(ClientHost));
		ClientHost->RecompileVM();
	}

	static int32 IndexOfExternal(const TArray<FRigVMExternalVariable>& InExternals, FName InName)
	{
		return InExternals.IndexOfByPredicate([InName](const FRigVMExternalVariable& InVariable)
		{
			return InVariable.GetName() == InName;
		});
	}

	// A referencer compiled before its provider still sees the provider's new Output variables.
	TEST_METHOD(OutputExternals_ResolveFromStaleProvider)
	{
		TestCommandBuilder
			.Do(TEXT("Author a provider whose compiled Output partition is left stale"), [this]()
			{
				ProviderOne = CreateProvider(TEXT("SV_StaleProvider"));
				ASSERT_THAT(IsNotNull(ProviderOne));

				IRigVMClientHost* ProviderClientHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(ProviderOne));
				ASSERT_THAT(IsNotNull(ProviderClientHost));

				// Suppress the provider's compile so its authoring data and compiled bag diverge
				ProviderClientHost->IncrementVMRecompileBracket();
				bProviderOneCompileSuspended = true;
				AddScopedVariable(ProviderOne, TEXT("ProviderOutput"), EUAFVariableScope::Output);

				ASSERT_THAT(IsNull(ProviderOne->GetOutputVariableDefaults().FindPropertyDescByName(TEXT("ProviderOutput"))));
			})
			.Then(TEXT("Compile a referencing system and expect the provider's Output external"), [this]()
			{
				UObject* SystemObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("Sys_StaleProviderRef"));
				System = Cast<UUAFSystem>(SystemObject);
				ASSERT_THAT(IsNotNull(System));

				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, ProviderOne)));
				RecompileAsset(System);

				const TArray<FRigVMExternalVariable> Externals = System->GetExternalVariables();
				CastChecked<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(ProviderOne))->DecrementVMRecompileBracket();
				bProviderOneCompileSuspended = false;
				ASSERT_THAT(IsTrue(IndexOfExternal(Externals, TEXT("ProviderOutput")) != INDEX_NONE));
			});
	}

	// Output externals are appended after the Internal/Local set, own asset first, then each
	// provider in referenced order. The runtime binds by that index, so the order is a contract.
	TEST_METHOD(OutputExternals_KeepOwnThenProviderTailOrder)
	{
		TestCommandBuilder
			.Do(TEXT("Author two providers, each with an Output and an Internal variable"), [this]()
			{
				ProviderOne = CreateProvider(TEXT("SV_OrderProviderOne"));
				ProviderTwo = CreateProvider(TEXT("SV_OrderProviderTwo"));
				ASSERT_THAT(IsNotNull(ProviderOne));
				ASSERT_THAT(IsNotNull(ProviderTwo));

				AddScopedVariable(ProviderOne, TEXT("ProviderOneOutput"), EUAFVariableScope::Output);
				AddScopedVariable(ProviderOne, TEXT("ProviderOneInternal"), EUAFVariableScope::Internal);
				AddScopedVariable(ProviderTwo, TEXT("ProviderTwoOutput"), EUAFVariableScope::Output);
				AddScopedVariable(ProviderTwo, TEXT("ProviderTwoInternal"), EUAFVariableScope::Internal);
			})
			.Then(TEXT("Compile a system declaring its own Output and referencing both providers"), [this]()
			{
				UObject* SystemObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("Sys_OutputOrder"));
				System = Cast<UUAFSystem>(SystemObject);
				ASSERT_THAT(IsNotNull(System));

				AddScopedVariable(System, TEXT("OwnOutput"), EUAFVariableScope::Output);
				AddScopedVariable(System, TEXT("PrecedingInput"), EUAFVariableScope::Input);
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, ProviderOne)));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, ProviderTwo)));
				RecompileAsset(System);
			})
			.Then(TEXT("Every Output external sits after every non-Output one, own asset first"), [this]()
			{
				const TArray<FRigVMExternalVariable> Externals = System->GetExternalVariables();
				const int32 PrecedingInput = IndexOfExternal(Externals, TEXT("PrecedingInput"));
				const int32 ProviderOneInternal = IndexOfExternal(Externals, TEXT("ProviderOneInternal"));
				const int32 ProviderTwoInternal = IndexOfExternal(Externals, TEXT("ProviderTwoInternal"));
				const int32 OwnOutput = IndexOfExternal(Externals, TEXT("OwnOutput"));
				const int32 ProviderOneOutput = IndexOfExternal(Externals, TEXT("ProviderOneOutput"));
				const int32 ProviderTwoOutput = IndexOfExternal(Externals, TEXT("ProviderTwoOutput"));
				for (const int32 Index : { PrecedingInput, ProviderOneInternal, ProviderTwoInternal, OwnOutput, ProviderOneOutput, ProviderTwoOutput })
				{
					ASSERT_THAT(IsTrue(Index != INDEX_NONE));
				}

				const int32 LastNonOutput = FMath::Max3(PrecedingInput, ProviderOneInternal, ProviderTwoInternal);
				ASSERT_THAT(IsTrue(OwnOutput > LastNonOutput));
				ASSERT_THAT(IsTrue(ProviderOneOutput > OwnOutput));
				ASSERT_THAT(IsTrue(ProviderTwoOutput > ProviderOneOutput));
				ASSERT_THAT(AreEqual(Externals.Num() - 1, ProviderTwoOutput));
			});
	}

	// An own Internal name that a provider declares as Output is a compile error. The own
	// Internal declaration keeps the name.
	TEST_METHOD(OutputExternals_OwnInternalCollisionErrors)
	{
		TestCommandBuilder
			.Do(TEXT("Author a provider declaring an Output variable"), [this]()
			{
				ProviderOne = CreateProvider(TEXT("SV_CollisionProvider"));
				ASSERT_THAT(IsNotNull(ProviderOne));
				AddScopedVariable(ProviderOne, TEXT("SharedName"), EUAFVariableScope::Output);
			})
			.Then(TEXT("Compile a system declaring the same name as Internal"), [this]()
			{
				UObject* SystemObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("Sys_NameCollision"));
				System = Cast<UUAFSystem>(SystemObject);
				ASSERT_THAT(IsNotNull(System));

				AddScopedVariable(System, TEXT("SharedName"), EUAFVariableScope::Internal);
				TestRunner->AddExpectedError(TEXT("Output variable(s) with overlapping Name"), EAutomationExpectedErrorFlags::Contains, 0, false);
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, ProviderOne)));
				RecompileAsset(System);
			})
			.Then(TEXT("The name appears once and resolves to the referencing asset's own storage"), [this]()
			{
				const TArray<FRigVMExternalVariable> Externals = System->GetExternalVariables();

				int32 MatchCount = 0;
				for (const FRigVMExternalVariable& Variable : Externals)
				{
					if (Variable.GetName() == TEXT("SharedName"))
					{
						++MatchCount;
					}
				}

				ASSERT_THAT(AreEqual(1, MatchCount));
				ASSERT_THAT(IsNotNull(System->GetInternalVariableDefaults().FindPropertyDescByName(TEXT("SharedName"))));
			});
	}

	// Two providers declaring the same Output name is an authoring error, matching the
	// Internal-scope overlap contract. The first declaration still wins so the compiled set
	// stays usable.
	TEST_METHOD(OutputExternals_ProviderOutputNameCollisionErrors)
	{
		TestCommandBuilder
			.Do(TEXT("Author two providers declaring the same Output name"), [this]()
			{
				ProviderOne = CreateProvider(TEXT("SV_OutputCollisionOne"));
				ProviderTwo = CreateProvider(TEXT("SV_OutputCollisionTwo"));
				ASSERT_THAT(IsNotNull(ProviderOne));
				ASSERT_THAT(IsNotNull(ProviderTwo));

				AddScopedVariable(ProviderOne, TEXT("CollidingOutput"), EUAFVariableScope::Output);
				AddScopedVariable(ProviderTwo, TEXT("CollidingOutput"), EUAFVariableScope::Output);
			})
			.Then(TEXT("Compiling a system referencing both reports the overlap and keeps one declaration"), [this]()
			{
				UObject* SystemObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("Sys_OutputCollision"));
				System = Cast<UUAFSystem>(SystemObject);
				ASSERT_THAT(IsNotNull(System));

				TestRunner->AddExpectedError(TEXT("Output variable(s) with overlapping Name"), EAutomationExpectedErrorFlags::Contains, 0, /*IsRegex*/ false);

				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, ProviderOne)));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, ProviderTwo)));
				RecompileAsset(System);

				const TArray<FRigVMExternalVariable> Externals = System->GetExternalVariables();
				int32 MatchCount = 0;
				for (const FRigVMExternalVariable& Variable : Externals)
				{
					if (Variable.GetName() == TEXT("CollidingOutput"))
					{
						++MatchCount;
					}
				}
				ASSERT_THAT(AreEqual(1, MatchCount));
			});
	}
};

} // namespace UE::UAF::Tests

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
