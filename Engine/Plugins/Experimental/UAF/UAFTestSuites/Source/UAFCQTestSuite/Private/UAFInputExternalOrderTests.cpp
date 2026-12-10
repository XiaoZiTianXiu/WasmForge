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
#include "UAFTestBlueprintLibrary.h"

namespace UE::UAF::Tests
{

// The Input-scope externals a compile produces must not depend on the compile state of
// referenced assets. They must keep the tail order the runtime binding walks. Both are
// layout contracts: a shift rebinds every operand.
TEST_CLASS(FUAFInputExternalOrderTests, "Animation.UAF.System")
{
	UUAFSharedVariables* ProviderOne = nullptr;
	UUAFSharedVariables* ProviderTwo = nullptr;
	UUAFSystem* System = nullptr;

	AFTER_EACH()
	{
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

	static void AddScopedVariable(UUAFRigVMAsset* InAsset, const FString& InName, EUAFVariableScope InScope)
	{
		UAnimNextVariableEntry* Entry = UAFTestsUtilities::AddVariable(InAsset, FAnimNextParamType::GetType<float>(), InName, TEXT("1.0"));
		check(Entry != nullptr);
		IUAFRigVMVariableInterface* VariableInterface = Entry;
		VariableInterface->SetVariableScope(InScope);
	}

	static void RecompileAsset(UUAFRigVMAsset* InAsset)
	{
		IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset));
		check(ClientHost != nullptr);
		ClientHost->RecompileVM();
	}

	static int32 IndexOfExternal(const TArray<FRigVMExternalVariable>& InExternals, FName InName)
	{
		return InExternals.IndexOfByPredicate([InName](const FRigVMExternalVariable& InVariable){ return InVariable.GetName() == InName; });
	}

	// A referencing asset's compile must resolve a provider's Input variables from the
	// provider's live authoring data, not its compiled bag. Authoring inside a recompile
	// bracket leaves the provider's compiled InputVariableDefaults stale - the state a
	// referencer sees when it compiles before its dependency - and the referencer must still
	// see the variable.
	TEST_METHOD(InputExternals_ResolveFromStaleProvider)
	{
		TestCommandBuilder
			.Do(TEXT("Author a provider whose compiled Input partition is left stale"), [&]()
			{
				ProviderOne = CreateProvider(TEXT("SV_StaleProvider"));
				ASSERT_THAT(IsNotNull(ProviderOne));

				IRigVMClientHost* ProviderClientHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(ProviderOne));
				ASSERT_THAT(IsNotNull(ProviderClientHost));

				// Suppress the provider's compile so its authoring data and compiled bag diverge
				ProviderClientHost->IncrementVMRecompileBracket();
				AddScopedVariable(ProviderOne, TEXT("ProviderInput"), EUAFVariableScope::Input);

				ASSERT_THAT(IsTrue(ProviderOne->GetInputVariableDefaults().FindPropertyDescByName(TEXT("ProviderInput")) == nullptr,
					TEXT("Setup failed: the provider's compiled Input partition already contains ProviderInput, so this test would not exercise a stale provider")));
			})
			.Then(TEXT("Compile a referencing system and expect the provider's Input external"), [&]()
			{
				UObject* SystemObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("Sys_StaleProviderRef"));
				System = Cast<UUAFSystem>(SystemObject);
				ASSERT_THAT(IsNotNull(System));

				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, ProviderOne)));
				RecompileAsset(System);

				const TArray<FRigVMExternalVariable> Externals = System->GetExternalVariables();
				ASSERT_THAT(IsTrue(IndexOfExternal(Externals, TEXT("ProviderInput")) != INDEX_NONE,
					TEXT("ProviderInput is missing from the referencing asset's externals - the compile resolved the provider's Input variables from its stale compiled bag instead of its live authoring data")));
			});
	}

	// Input externals are appended after the Internal/Local set, own asset first, then each
	// provider in referenced order. The runtime binds by that index, so the order is a contract.
	TEST_METHOD(InputExternals_KeepOwnThenProviderTailOrder)
	{
		TestCommandBuilder
			.Do(TEXT("Author two providers, each with an Input and an Internal variable"), [&]()
			{
				ProviderOne = CreateProvider(TEXT("SV_OrderProviderOne"));
				ProviderTwo = CreateProvider(TEXT("SV_OrderProviderTwo"));
				ASSERT_THAT(IsNotNull(ProviderOne));
				ASSERT_THAT(IsNotNull(ProviderTwo));

				AddScopedVariable(ProviderOne, TEXT("ProviderOneInput"), EUAFVariableScope::Input);
				AddScopedVariable(ProviderOne, TEXT("ProviderOneInternal"), EUAFVariableScope::Internal);
				AddScopedVariable(ProviderTwo, TEXT("ProviderTwoInput"), EUAFVariableScope::Input);
				AddScopedVariable(ProviderTwo, TEXT("ProviderTwoInternal"), EUAFVariableScope::Internal);
			})
			.Then(TEXT("Compile a system declaring its own Input and referencing both providers"), [&]()
			{
				UObject* SystemObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("Sys_InputOrder"));
				System = Cast<UUAFSystem>(SystemObject);
				ASSERT_THAT(IsNotNull(System));

				AddScopedVariable(System, TEXT("OwnInput"), EUAFVariableScope::Input);
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, ProviderOne)));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, ProviderTwo)));
				RecompileAsset(System);
			})
			.Then(TEXT("Every Input external sits after every Internal one, own asset first"), [&]()
			{
				const TArray<FRigVMExternalVariable> Externals = System->GetExternalVariables();

				const int32 OwnInputIndex = IndexOfExternal(Externals, TEXT("OwnInput"));
				const int32 ProviderOneInputIndex = IndexOfExternal(Externals, TEXT("ProviderOneInput"));
				const int32 ProviderTwoInputIndex = IndexOfExternal(Externals, TEXT("ProviderTwoInput"));
				const int32 ProviderOneInternalIndex = IndexOfExternal(Externals, TEXT("ProviderOneInternal"));

				ASSERT_THAT(IsTrue(OwnInputIndex != INDEX_NONE && ProviderOneInputIndex != INDEX_NONE && ProviderTwoInputIndex != INDEX_NONE,
					TEXT("An Input external is missing from the compiled external set")));
				ASSERT_THAT(IsTrue(ProviderOneInternalIndex != INDEX_NONE,
					TEXT("ProviderOneInternal is missing from the compiled external set")));

				ASSERT_THAT(IsTrue(OwnInputIndex > ProviderOneInternalIndex,
					TEXT("OwnInput must sit after the Internal/Local set - Input externals are appended at the tail")));
				ASSERT_THAT(IsTrue(ProviderOneInputIndex > OwnInputIndex,
					TEXT("ProviderOneInput must sit after OwnInput - the owning asset's Input variables are appended first")));
				ASSERT_THAT(IsTrue(ProviderTwoInputIndex > ProviderOneInputIndex,
					TEXT("ProviderTwoInput must sit after ProviderOneInput - providers are appended in referenced order")));
			});
	}

	// A name declared Internal by the referencing asset and Input by a provider is an authoring error:
	// a read could otherwise resolve to either storage. The dedupe still keeps one external.
	TEST_METHOD(InputExternals_InternalInputNameCollisionErrors)
	{
		TestCommandBuilder
			.Do(TEXT("Author a provider declaring an Input variable"), [&]()
			{
				ProviderOne = CreateProvider(TEXT("SV_CollisionProvider"));
				ASSERT_THAT(IsNotNull(ProviderOne));
				AddScopedVariable(ProviderOne, TEXT("SharedName"), EUAFVariableScope::Input);
			})
			.Then(TEXT("Compile a system declaring the same name as Internal"), [&]()
			{
				UObject* SystemObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("Sys_NameCollision"));
				System = Cast<UUAFSystem>(SystemObject);
				ASSERT_THAT(IsNotNull(System));

				TestRunner->AddExpectedError(TEXT("has an overlapping name"), EAutomationExpectedErrorFlags::Contains, 0, /*IsRegex*/ false);

				AddScopedVariable(System, TEXT("SharedName"), EUAFVariableScope::Internal);
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, ProviderOne)));
				RecompileAsset(System);
				ASSERT_THAT(AreEqual(EAnimNextRigVMAssetState::CompiledWithErrors, UUAFRigVMAssetLibrary::GetCompilationState(System)));
			})
			.Then(TEXT("The name appears once in the compiled externals"), [&]()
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

				ASSERT_THAT(AreEqual(1, MatchCount, TEXT("SharedName must appear exactly once - RigVM external names must be unique")));
			});
	}

	// Two providers declaring the same Input name is an authoring error, matching the
	// Internal-scope overlap contract. The first declaration still wins so the compiled set
	// stays usable.
	TEST_METHOD(InputExternals_ProviderInputNameCollisionErrors)
	{
		TestCommandBuilder
			.Do(TEXT("Author two providers declaring the same Input name"), [&]()
			{
				ProviderOne = CreateProvider(TEXT("SV_InputCollisionOne"));
				ProviderTwo = CreateProvider(TEXT("SV_InputCollisionTwo"));
				ASSERT_THAT(IsNotNull(ProviderOne));
				ASSERT_THAT(IsNotNull(ProviderTwo));

				AddScopedVariable(ProviderOne, TEXT("CollidingInput"), EUAFVariableScope::Input);
				AddScopedVariable(ProviderTwo, TEXT("CollidingInput"), EUAFVariableScope::Input);
			})
			.Then(TEXT("Compiling a system referencing both reports the overlap and keeps one declaration"), [&]()
			{
				UObject* SystemObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("Sys_InputCollision"));
				System = Cast<UUAFSystem>(SystemObject);
				ASSERT_THAT(IsNotNull(System));

				TestRunner->AddExpectedError(TEXT("Input variable(s) with overlapping Name"), EAutomationExpectedErrorFlags::Contains, 0, /*IsRegex*/ false);

				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, ProviderOne)));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, ProviderTwo)));
				RecompileAsset(System);

				const TArray<FRigVMExternalVariable> Externals = System->GetExternalVariables();
				int32 MatchCount = 0;
				for (const FRigVMExternalVariable& Variable : Externals)
				{
					if (Variable.GetName() == TEXT("CollidingInput"))
					{
						++MatchCount;
					}
				}
				ASSERT_THAT(AreEqual(1, MatchCount, TEXT("CollidingInput must appear exactly once - the first declaration wins and RigVM external names must be unique")));
			});
	}
};

} // namespace UE::UAF::Tests

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
