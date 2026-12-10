// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFTestsUtilities.h"
#include "CQTest.h"
#include "Editor.h"
#include "AnimNextTest.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "UncookedOnlyUtils.h"
#include "IAnimNextUncookedOnlyModule.h"
#include "Component/AnimNextComponent.h"
#include "GameFramework/Actor.h"
#include "Module/AnimNextModuleFactory.h"
#include "Module/UAFSystemAssetData.h"
#include "Module/UAFWeakSystemReference.h"
#include "ObjectTools.h"
#include "RigVMModel/RigVMClient.h"
#include "StructUtils/InstancedStruct.h"
#include "Subsystems/EditorActorSubsystem.h"
#include "Entries/AnimNextVariableEntry.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSharedVariablesFactory.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "Variables/UAFVariableScope.h"

namespace UE::UAF::Tests
{

// Editing a shared-variables asset recompiles every loaded referencer in the same edit. A
// referencer's compiled externals then describe its providers' current variable layout. The
// instance binds externals positionally against the providers' containers; a stale referencer
// would abort its external binding (name/type skew) and run unbound.
TEST_CLASS(FUAFStaleReferencerBindTests, "Animation.UAF.System")
{
	UUAFSharedVariables* Provider = nullptr;
	UUAFSystem* System = nullptr;
	AActor* Actor = nullptr;
	UUAFComponent* Component = nullptr;
	UEditorActorSubsystem* EditorActorSubsystem = nullptr;

	BEFORE_EACH()
	{
		EditorActorSubsystem = GEditor->GetEditorSubsystem<UEditorActorSubsystem>();
		ASSERT_THAT(IsNotNull(EditorActorSubsystem));
	}

	AFTER_EACH()
	{
		if (Component)
		{
			Component->UnregisterComponent();
			Component = nullptr;
		}
		if (Actor)
		{
			EditorActorSubsystem->DestroyActor(Actor);
			Actor = nullptr;
		}
		if (System)
		{
			ObjectTools::DeleteSingleObject(System);
			System = nullptr;
		}
		if (Provider)
		{
			ObjectTools::DeleteSingleObject(Provider);
			Provider = nullptr;
		}
		EditorActorSubsystem = nullptr;
		FUtils::CleanupAfterTests();
	}

	static void RecompileAsset(UUAFRigVMAsset* InAsset)
	{
		IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset));
		check(ClientHost != nullptr);
		ClientHost->RecompileVM();
	}

	TEST_METHOD(SharedVariableEdit_RecompilesReferencerAndBinds)
	{
		TestCommandBuilder
			.Do(TEXT("Author a provider with two Internal variables and a compiled referencing system"), [&]()
			{
				UObject* ProviderObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), TEXT("SV_StaleBindProvider"));
				Provider = CastChecked<UUAFSharedVariables>(ProviderObject);

				// VarFlip is authored first: after it moves to Input, VarKeep occupies its
				// container slot - the positional skew under test.
				for (const TCHAR* Name : { TEXT("VarFlip"), TEXT("VarKeep") })
				{
					UAnimNextVariableEntry* Entry = UAFTestsUtilities::AddVariable(Provider, FAnimNextParamType::GetType<float>(), Name, TEXT("1.0"));
					ASSERT_THAT(IsNotNull(Entry));
					IUAFRigVMVariableInterface* VariableInterface = Entry;
					ASSERT_THAT(IsTrue(VariableInterface->SetVariableScope(EUAFVariableScope::Internal)));
				}
				RecompileAsset(Provider);

				UObject* SystemObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("Sys_StaleBindReferencer"));
				System = CastChecked<UUAFSystem>(SystemObject);
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, Provider)));
				RecompileAsset(System);

				ASSERT_THAT(IsFalse(UE::UAF::UncookedOnly::IAnimNextUncookedOnlyModule::Get().DoesAssetVariablesRequireCompilation(System)));
			})
			.Then(TEXT("Flip a provider variable to Input: the provider and the referencer both recompile"), [&]()
			{
				UUAFRigVMAssetEntry* Entry = UAFTestsUtilities::FindEntryByName(Provider, TEXT("VarFlip"));
				ASSERT_THAT(IsNotNull(Entry));
				IUAFRigVMVariableInterface* VariableInterface = Cast<IUAFRigVMVariableInterface>(Entry);
				ASSERT_THAT(IsNotNull(VariableInterface));
				ASSERT_THAT(IsTrue(VariableInterface->SetVariableScope(EUAFVariableScope::Input)));

				// The edited asset compiles itself: VarFlip leaves the Internal container
				ASSERT_THAT(IsTrue(Provider->GetInputVariableDefaults().FindPropertyDescByName(TEXT("VarFlip")) != nullptr));
				ASSERT_THAT(IsTrue(Provider->GetInternalVariableDefaults().FindPropertyDescByName(TEXT("VarFlip")) == nullptr));

				// The referencer recompiles in the same edit, so it is never left stale
				ASSERT_THAT(IsFalse(UE::UAF::UncookedOnly::IAnimNextUncookedOnlyModule::Get().DoesAssetVariablesRequireCompilation(System)));
			})
			.Then(TEXT("Instantiating the referencer binds without a layout skew"), [&]()
			{
				Actor = EditorActorSubsystem->SpawnActorFromClass(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator);
				ASSERT_THAT(IsNotNull(Actor));

				Component = NewObject<UUAFComponent>(Actor);
				ASSERT_THAT(IsNotNull(Component));

				TInstancedStruct<FUAFSystemFactoryAsset> AssetData = TInstancedStruct<FUAFSystemFactoryAsset_System>::Make(System);
				Component->SetAsset(MoveTemp(AssetData));
				Actor->AddInstanceComponent(Component);
				Component->RegisterComponent();

				ASSERT_THAT(IsTrue(Component->GetSystemReference().IsValid()));

				// The name-checked bind reporting no skew is half the contract; the assert below covers
				// the other half.
				ASSERT_THAT(IsFalse(UE::UAF::UncookedOnly::IAnimNextUncookedOnlyModule::Get().DoesAssetVariablesRequireCompilation(System),
					TEXT("A referencer must be compiled-current at instantiation - its compiled externals must match its providers' containers")));
			});
	}
};

} // namespace UE::UAF::Tests

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
