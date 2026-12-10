// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFTestsUtilities.h"
#include "CQTest.h"
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Graph/AnimNextAnimationGraph.h"
#include "Graph/AnimNextAnimationGraphFactory.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSharedVariablesFactory.h"
#include "Variables/AnimNextUniversalObjectLocatorBindingData.h"
#include "Entries/AnimNextVariableEntry.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "AnimNextStateTree.h"
#include "AnimNextStateTreeFactory.h"
#include "UncookedOnlyUtils.h"

TEST_CLASS(FAssetVariableTests, "Animation.UAF.Functional")
{
	UUAFRigVMAsset* AnimNextAsset = nullptr;
	UUAFSharedVariables* AnimNextSharedVariablesAsset = nullptr;
	UAnimNextVariableEntry* VariableEntry = nullptr;
	UUAFSharedVariablesEntry* SharedVariablesEntry = nullptr;
	UAssetEditorSubsystem* AssetEditorSubsystem = nullptr;
	UUAFRigVMAssetEditorData* EditorData = nullptr;

	// These tests create trait-based content.
	// a.UAF.AnimGraph.HideTraitNodes blocks trait-based content by default.
	TOptional<UE::UAF::UncookedOnly::FScopedHideTraitNodesOverride> AllowTraitNodes;

	BEFORE_EACH()
	{
		AllowTraitNodes.Emplace(false);
		AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		ASSERT_THAT(IsNotNull(AssetEditorSubsystem));
	}
	
	AFTER_EACH()
	{
		AllowTraitNodes.Reset();
	}

	// QMetry Test Case:  UE-TC-21565
	TEST_METHOD(UAFSystem_Add_UAFSharedVariables)
	{
		TestCommandBuilder
			.Do(TEXT("Create UAF Shared Variables Asset"), [&]()
			{
				const TSubclassOf<UUAFSharedVariablesFactory> SharedVariablesFactoryClass = UUAFSharedVariablesFactory::StaticClass();
				UObject* FactoryObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), "NewAnimNextSharedVariables");
				AnimNextSharedVariablesAsset = CastChecked<UUAFSharedVariables>(FactoryObject);
				ASSERT_THAT(IsNotNull(AnimNextSharedVariablesAsset));
				ASSERT_THAT(IsTrue(AssetEditorSubsystem->OpenEditorForAsset(AnimNextSharedVariablesAsset)));		
			})
			.Then(TEXT("Add Variables to UAF Shared Variables Asset"), [&]()
			{
				UUAFRigVMAsset* Asset = CastChecked<UUAFRigVMAsset>(AnimNextSharedVariablesAsset);
				FAnimNextParamType Type = FAnimNextParamType::GetType<bool>();
				VariableEntry = UAFTestsUtilities::AddVariable(Asset, Type, "NewVariable", "false");
				ASSERT_THAT(IsNotNull(VariableEntry));
				
				Type = FAnimNextParamType::GetType<FString>();
				VariableEntry = UAFTestsUtilities::AddVariable(Asset, Type, "NewVariable", "");
				ASSERT_THAT(IsNotNull(VariableEntry));
			})
			.Then(TEXT("Create UAF System Asset"), [&]()
			{
				const TSubclassOf<UUAFSystemFactory> ModuleFactoryClass = UUAFSystemFactory::StaticClass();
				UObject* FactoryObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), "NewUAFSystem");				
				AnimNextAsset = CastChecked<UUAFSystem>(FactoryObject);
				ASSERT_THAT(IsNotNull(AnimNextAsset));
				ASSERT_THAT(IsTrue(AssetEditorSubsystem->OpenEditorForAsset(AnimNextAsset)));
			})		
			.Then(TEXT("Add UAF Shared Variables Asset to UAF System Asset"), [&]()
			{
				SharedVariablesEntry = UAFTestsUtilities::AddSharedVariables(AnimNextAsset, AnimNextSharedVariablesAsset);
				ASSERT_THAT(IsNotNull(SharedVariablesEntry));
			})
			.Then(TEXT("Add Variable to UAF System Asset"), [&]()
			{
				FAnimNextParamType Type = FAnimNextParamType::GetType<bool>();
				VariableEntry = UAFTestsUtilities::AddVariable(AnimNextAsset, Type, "NewVariable_1", "false");
				ASSERT_THAT(IsNotNull(VariableEntry));
			});
	}
	
	// QMetry Test Case:  UE-TC-21572
	TEST_METHOD(UAFSharedVariables_Public_Private_Access)
	{
		TestCommandBuilder
			.Do(TEXT("Create UAF System Asset"), [&]()
			{
				const TSubclassOf<UUAFSystemFactory> ModuleFactoryClass = UUAFSystemFactory::StaticClass();
				UObject* FactoryObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), "NewUAFSystem");				
				AnimNextSharedVariablesAsset = CastChecked<UUAFSystem>(FactoryObject);
				ASSERT_THAT(IsNotNull(AnimNextSharedVariablesAsset));
				ASSERT_THAT(IsTrue(AssetEditorSubsystem->OpenEditorForAsset(AnimNextSharedVariablesAsset)));
			})
			.Then(TEXT("Add Variable to UAF System Asset"), [&]()
			{
				FAnimNextParamType Type = FAnimNextParamType::GetType<bool>();
				VariableEntry = UAFTestsUtilities::AddVariable(AnimNextSharedVariablesAsset, Type, "NewVariable", "false");
				ASSERT_THAT(IsNotNull(VariableEntry));
				ASSERT_THAT(AreEqual(EUAFVariableScope::Internal, VariableEntry->Scope));
				ASSERT_THAT(IsTrue(UE::UAF::IsCrossAssetVisible(VariableEntry->Scope)));
			})
			.Then(TEXT("Create UAF Anim Graph Asset"), [&]()
			{
				const TSubclassOf<UUAFAnimGraphFactory> AnimGraphFactoryClass = UUAFAnimGraphFactory::StaticClass();
				UObject* FactoryObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFAnimGraphFactory>(), UUAFAnimGraph::StaticClass(), "NewUAFAnimGraph");
				AnimNextAsset = CastChecked<UUAFAnimGraph>(FactoryObject);
				ASSERT_THAT(IsNotNull(AnimNextAsset));
				ASSERT_THAT(IsTrue(AssetEditorSubsystem->OpenEditorForAsset(AnimNextAsset)));
			})		
			.Then(TEXT("Add UAF Shared Variables Asset to UAF System Asset"), [&]()
			{
				SharedVariablesEntry = UAFTestsUtilities::AddSharedVariables(AnimNextAsset, AnimNextSharedVariablesAsset);
				ASSERT_THAT(IsNotNull(SharedVariablesEntry));
			})
			.Then(TEXT("Add Variable to UAF System Asset"), [&]()
			{
				ASSERT_THAT(IsTrue(VariableEntry->SetVariableScope(EUAFVariableScope::Local)));
				ASSERT_THAT(AreEqual(EUAFVariableScope::Local, VariableEntry->Scope));
				ASSERT_THAT(IsFalse(UE::UAF::IsCrossAssetVisible(VariableEntry->Scope)));
			});
	}

	// Parameter is only declarable on assets that a node instances (Anim Trees, State Trees, Layer Stacks).
	// The anim node test suite covers Anim Trees, since it can build anim tree editor data.
	TEST_METHOD(UAFVariables_Parameter_Scope_Capability)
	{
		TestCommandBuilder
			.Do(TEXT("Create UAF Shared Variables Asset"), [&]()
			{
				UObject* FactoryObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), "NewAnimNextSharedVariables");
				AnimNextSharedVariablesAsset = CastChecked<UUAFSharedVariables>(FactoryObject);
				ASSERT_THAT(IsNotNull(AnimNextSharedVariablesAsset));
			})
			.Then(TEXT("Parameter scope is rejected on Shared Variables assets"), [&]()
			{
				TestRunner->AddExpectedError(TEXT("is not allowed on asset type"), EAutomationExpectedErrorFlags::Contains, 1);

				FAnimNextParamType Type = FAnimNextParamType::GetType<float>();
				VariableEntry = UAFTestsUtilities::AddVariable(AnimNextSharedVariablesAsset, Type, "SharedVarsParameter", "0.0");
				ASSERT_THAT(IsNotNull(VariableEntry));
				ASSERT_THAT(IsFalse(VariableEntry->SetVariableScope(EUAFVariableScope::Parameter)));
				ASSERT_THAT(AreEqual(EUAFVariableScope::Internal, VariableEntry->Scope));
			})
			.Then(TEXT("Moving a Parameter into Shared Variables lands on Internal"), [&]()
			{
				UUAFRigVMAssetEditorData* SharedVariablesEditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(AnimNextSharedVariablesAsset);
				ASSERT_THAT(IsNotNull(SharedVariablesEditorData));
				ASSERT_THAT(AreEqual(EUAFVariableScope::Internal, SharedVariablesEditorData->GetClosestDeclarableVariableScope(EUAFVariableScope::Parameter)));
			})
			.Then(TEXT("Create UAF System Asset"), [&]()
			{
				UObject* FactoryObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), "NewUAFSystem");
				AnimNextAsset = CastChecked<UUAFSystem>(FactoryObject);
				ASSERT_THAT(IsNotNull(AnimNextAsset));
			})
			.Then(TEXT("Parameter scope is rejected on System assets"), [&]()
			{
				TestRunner->AddExpectedError(TEXT("is not allowed on asset type"), EAutomationExpectedErrorFlags::Contains, 1);

				FAnimNextParamType Type = FAnimNextParamType::GetType<float>();
				VariableEntry = UAFTestsUtilities::AddVariable(AnimNextAsset, Type, "SystemParameter", "0.0");
				ASSERT_THAT(IsNotNull(VariableEntry));
				ASSERT_THAT(IsFalse(VariableEntry->SetVariableScope(EUAFVariableScope::Parameter)));
				ASSERT_THAT(AreEqual(EUAFVariableScope::Internal, VariableEntry->Scope));
			})
			.Then(TEXT("Create UAF State Tree Asset"), [&]()
			{
				UObject* FactoryObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UAnimNextStateTreeFactory>(), UAnimNextStateTree::StaticClass(), "NewAnimNextStateTree");
				AnimNextAsset = CastChecked<UAnimNextStateTree>(FactoryObject);
				ASSERT_THAT(IsNotNull(AnimNextAsset));
			})
			.Then(TEXT("Parameter scope is allowed on State Tree assets"), [&]()
			{
				FAnimNextParamType Type = FAnimNextParamType::GetType<float>();
				VariableEntry = UAFTestsUtilities::AddVariable(AnimNextAsset, Type, "StateTreeParameter", "0.0");
				ASSERT_THAT(IsNotNull(VariableEntry));
				ASSERT_THAT(IsTrue(VariableEntry->SetVariableScope(EUAFVariableScope::Parameter)));
				ASSERT_THAT(AreEqual(EUAFVariableScope::Parameter, VariableEntry->Scope));
				ASSERT_THAT(IsTrue(UE::UAF::IsCrossAssetVisible(VariableEntry->Scope)));
			});
	}

	// A details-panel edit is authored state: an illegal scope or binding combination is reported
	// at compile, never rewritten or cleared.
	TEST_METHOD(UAFVariables_DetailsEdit_PreservesAuthoredState)
	{
		TestCommandBuilder
			.Do(TEXT("Create UAF Shared Variables Asset"), [&]()
			{
				UObject* FactoryObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), "NewAnimNextSharedVariables");
				AnimNextSharedVariablesAsset = CastChecked<UUAFSharedVariables>(FactoryObject);
				ASSERT_THAT(IsNotNull(AnimNextSharedVariablesAsset));
			})
			.Then(TEXT("Bind an Input variable"), [&]()
			{
				FAnimNextParamType Type = FAnimNextParamType::GetType<bool>();
				VariableEntry = UAFTestsUtilities::AddVariable(AnimNextSharedVariablesAsset, Type, "BoundInput", "false");
				ASSERT_THAT(IsNotNull(VariableEntry));
				ASSERT_THAT(IsTrue(VariableEntry->SetVariableScope(EUAFVariableScope::Input)));

				VariableEntry->SetBindingType(FAnimNextUniversalObjectLocatorBindingData::StaticStruct(), false);
				ASSERT_THAT(IsTrue(VariableEntry->GetBinding().IsValid()));
			})
			.Then(TEXT("A details-panel scope edit off Input keeps both the scope and the binding"), [&]()
			{
				VariableEntry->Scope = EUAFVariableScope::Internal;

				FPropertyChangedEvent ScopeChangedEvent(UAnimNextVariableEntry::StaticClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(UAnimNextVariableEntry, Scope)));
				VariableEntry->PostEditChangeProperty(ScopeChangedEvent);

				ASSERT_THAT(AreEqual(EUAFVariableScope::Internal, VariableEntry->Scope, TEXT("BoundInput scope was rewritten by the details-panel edit instead of being left as authored")));
				ASSERT_THAT(IsTrue(VariableEntry->GetBinding().IsValid(), TEXT("BoundInput binding was cleared by the details-panel edit instead of being left as authored")));
			});
	}

};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
