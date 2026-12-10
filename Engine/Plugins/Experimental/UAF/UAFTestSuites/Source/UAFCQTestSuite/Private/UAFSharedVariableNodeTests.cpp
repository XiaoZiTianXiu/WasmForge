// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFTestsUtilities.h"
#include "UAFTestBlueprintLibrary.h"
#include "AnimNextTest.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "CQTest.h"
#include "Editor.h"
#include "Entries/AnimNextSharedVariablesEntry.h"
#include "Entries/AnimNextVariableEntry.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "NativeInputVariableTestTypes.h"
#include "ObjectTools.h"
#include "RigVMModel/Nodes/RigVMVariableNode.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/RigVMGraph.h"
#include "ScopedTransaction.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UncookedOnlyUtils.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSharedVariablesFactory.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"

namespace UE::UAF::Tests::SharedVariableNodes
{
	using EAccessor = FAnimNextSchemaAction_Variable::EVariableAccessorChoice;

	static URigVMGraph* GetMainRigVMGraph(UUAFRigVMAsset* InAsset)
	{
		IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset));
		URigVMController* Controller = ClientHost ? ClientHost->GetControllerByName(TEXT("RigVMGraph")) : nullptr;
		return Controller ? Controller->GetGraph() : nullptr;
	}

	static UEdGraph* GetMainEdGraph(UUAFRigVMAsset* InAsset)
	{
		IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(UE::UAF::UncookedOnly::FUtils::GetEditorData(InAsset));
		URigVMGraph* Graph = GetMainRigVMGraph(InAsset);
		return (ClientHost && Graph) ? Cast<UEdGraph>(ClientHost->GetEditorObjectForRigVMGraph(Graph)) : nullptr;
	}

	static int32 CountVariableNodes(UUAFRigVMAsset* InAsset, FName InVariableName)
	{
		const URigVMGraph* Graph = GetMainRigVMGraph(InAsset);
		if (Graph == nullptr)
		{
			return INDEX_NONE;
		}

		int32 Count = 0;
		for (const URigVMNode* Node : Graph->GetNodes())
		{
			const URigVMVariableNode* VariableNode = Cast<URigVMVariableNode>(Node);
			if (VariableNode && VariableNode->GetVariableName() == InVariableName)
			{
				++Count;
			}
		}
		return Count;
	}

	// Places a node through the same schema action the Variables tab drag-drop uses, so it opens its own transaction
	static bool PlaceVariableNode(UUAFRigVMAsset* InAsset, const UObject* InSourceObject, FName InVariableName, EAccessor InAccessor, float InY)
	{
		TArray<UEdGraphPin*> FromPins;
		const UEdGraphNode* Node = UAFTestsUtilities::AddVariableNode(GetMainEdGraph(InAsset), InSourceObject, InVariableName.ToString(),
			FAnimNextParamType::GetType<float>(), InAccessor, FromPins, FVector2f(200.0f, InY));
		return Node != nullptr;
	}
}

TEST_CLASS(FSharedVariableNodeTests, "Animation.UAF.Functional")
{
	TArray<UObject*> OpenedAssets;

	// The factories create standalone assets, so garbage collection alone never frees them
	TArray<UObject*> CreatedAssets;

	UAssetEditorSubsystem* AssetEditorSubsystem = nullptr;

	BEFORE_EACH()
	{
		AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		ASSERT_THAT(IsNotNull(AssetEditorSubsystem));
	}

	AFTER_EACH()
	{
		for (UObject* Asset : OpenedAssets)
		{
			AssetEditorSubsystem->CloseAllEditorsForAsset(Asset);
		}
		OpenedAssets.Reset();

		// Reverse creation order deletes importers before the assets they import
		for (int32 Index = CreatedAssets.Num() - 1; Index >= 0; --Index)
		{
			ObjectTools::DeleteSingleObject(CreatedAssets[Index]);
		}
		CreatedAssets.Reset();

		UE::UAF::Tests::FUtils::CleanupAfterTests();
	}

	UUAFSystem* CreateOpenSystem(const FString& InName)
	{
		UObject* Created = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), InName);
		UUAFSystem* System = Cast<UUAFSystem>(Created);
		if (System != nullptr)
		{
			CreatedAssets.Add(System);

			// Undo only restores objects flagged transactional; set it rather than rely on the factory
			System->SetFlags(RF_Transactional);
			AssetEditorSubsystem->OpenEditorForAsset(System);
			OpenedAssets.Add(System);
		}
		return System;
	}

	UUAFSharedVariables* CreateSharedVariablesWithFloat(const FString& InName, FName InVariableName)
	{
		UObject* Created = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(),
			UUAFSharedVariables::StaticClass(), InName);
		UUAFSharedVariables* SharedVariables = Cast<UUAFSharedVariables>(Created);
		if (SharedVariables == nullptr)
		{
			return nullptr;
		}

		// Tracked before anything can fail, so an early return still cleans it up
		CreatedAssets.Add(SharedVariables);

		SharedVariables->SetFlags(RF_Transactional);
		if (UAFTestsUtilities::AddVariable(SharedVariables, FAnimNextParamType::GetType<float>(), InVariableName.ToString(), TEXT("1.0")) == nullptr)
		{
			return nullptr;
		}
		UUAFRigVMAssetLibrary::RecompileVM(SharedVariables);
		return SharedVariables;
	}

	// QMetry Test Case:  UE-TC-21567
	TEST_METHOD(SharedVariableNodes_PlaceGetSet_UndoRedo)
	{
		using namespace UE::UAF::Tests::SharedVariableNodes;

		const FName VariableName("SkelMeshComp");
		UUAFSharedVariables* SharedVariables = CreateSharedVariablesWithFloat(TEXT("SV_UndoNodes"), VariableName);
		ASSERT_THAT(IsNotNull(SharedVariables));
		UUAFSystem* System = CreateOpenSystem(TEXT("SYS_UndoNodes"));
		ASSERT_THAT(IsNotNull(System));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SharedVariables)));
		UUAFRigVMAssetLibrary::RecompileVM(System);

		ASSERT_THAT(IsTrue(PlaceVariableNode(System, SharedVariables, VariableName, EAccessor::Get, 0.0f)));
		ASSERT_THAT(AreEqual(1, CountVariableNodes(System, VariableName)));
		ASSERT_THAT(IsTrue(PlaceVariableNode(System, SharedVariables, VariableName, EAccessor::Set, 150.0f)));
		ASSERT_THAT(AreEqual(2, CountVariableNodes(System, VariableName)));

		ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
		ASSERT_THAT(AreEqual(1, CountVariableNodes(System, VariableName), TEXT("First undo removes the Set node")));
		ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
		ASSERT_THAT(AreEqual(0, CountVariableNodes(System, VariableName), TEXT("Second undo removes the Get node")));
		const UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(System);
		ASSERT_THAT(IsNotNull(EditorData->FindEntry(SharedVariables->GetFName()), TEXT("Undoing node placement must not drop the shared reference")));

		ASSERT_THAT(IsTrue(GEditor->RedoTransaction()));
		ASSERT_THAT(AreEqual(1, CountVariableNodes(System, VariableName)));
		ASSERT_THAT(IsTrue(GEditor->RedoTransaction()));
		ASSERT_THAT(AreEqual(2, CountVariableNodes(System, VariableName)));

		UUAFRigVMAssetLibrary::RecompileVM(System);
		ASSERT_THAT(AreNotEqual(EAnimNextRigVMAssetState::CompiledWithErrors, UUAFRigVMAssetLibrary::GetCompilationState(System)));
	}

	// QMetry Test Case:  UE-TC-21569
	TEST_METHOD(NativeSharedVariables_RemoveReference_DeletesItsNodesOnly)
	{
		using namespace UE::UAF::Tests::SharedVariableNodes;

		const UScriptStruct* NativeStruct = FUAFTestNativeInternalSharedVariables::StaticStruct();
		const FName NativeVariableName = GET_MEMBER_NAME_CHECKED(FUAFTestNativeInternalSharedVariables, NativeInternal);
		const FName AssetVariableName("SkelMeshComp");

		UUAFSharedVariables* SharedVariables = CreateSharedVariablesWithFloat(TEXT("SV_KeepOnNativeRemove"), AssetVariableName);
		ASSERT_THAT(IsNotNull(SharedVariables));
		UUAFSystem* System = CreateOpenSystem(TEXT("SYS_NativeRemove"));
		ASSERT_THAT(IsNotNull(System));
		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(System);
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SharedVariables)));
		ASSERT_THAT(IsNotNull(EditorData->AddSharedVariablesStruct(NativeStruct)));
		UUAFRigVMAssetLibrary::RecompileVM(System);

		// The asset-sourced node is the control: removing the native reference must leave it alone
		ASSERT_THAT(IsTrue(PlaceVariableNode(System, SharedVariables, AssetVariableName, EAccessor::Get, 0.0f)));
		ASSERT_THAT(IsTrue(PlaceVariableNode(System, NativeStruct, NativeVariableName, EAccessor::Get, 150.0f)));
		ASSERT_THAT(IsTrue(PlaceVariableNode(System, NativeStruct, NativeVariableName, EAccessor::Set, 300.0f)));
		ASSERT_THAT(AreEqual(2, CountVariableNodes(System, NativeVariableName)));

		ASSERT_THAT(IsTrue(UE::UAF::UncookedOnly::FUtils::RemoveSharedVariablesReference(EditorData, FSoftObjectPath(NativeStruct))));

		ASSERT_THAT(IsNull(EditorData->FindEntry(NativeStruct->GetFName()), TEXT("Native shared reference is removed")));
		ASSERT_THAT(AreEqual(0, CountVariableNodes(System, NativeVariableName), TEXT("Get/Set nodes of the removed native reference are deleted")));
		ASSERT_THAT(IsNotNull(EditorData->FindEntry(SharedVariables->GetFName()), TEXT("The other shared reference stays")));
		ASSERT_THAT(AreEqual(1, CountVariableNodes(System, AssetVariableName), TEXT("Nodes of the other shared reference stay")));

		UUAFRigVMAssetLibrary::RecompileVM(System);
		ASSERT_THAT(AreNotEqual(EAnimNextRigVMAssetState::CompiledWithErrors, UUAFRigVMAssetLibrary::GetCompilationState(System)));
	}

	// QMetry Test Case:  UE-TC-21570
	TEST_METHOD(NativeSharedVariables_AddReferenceAndNodes_UndoRedo)
	{
		using namespace UE::UAF::Tests::SharedVariableNodes;

		const UScriptStruct* NativeStruct = FUAFTestNativeInternalSharedVariables::StaticStruct();
		const FName NativeVariableName = GET_MEMBER_NAME_CHECKED(FUAFTestNativeInternalSharedVariables, NativeInternal);

		UUAFSystem* System = CreateOpenSystem(TEXT("SYS_NativeUndo"));
		ASSERT_THAT(IsNotNull(System));
		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(System);

		{
			// AddSharedVariablesStruct opens no transaction of its own; the Variables tab struct picker wraps it in this one
			FScopedTransaction Transaction(NSLOCTEXT("UAFSharedVariableNodeTests", "AddNativeSharedVariable", "Add Native Shared Variables"));
			ASSERT_THAT(IsNotNull(EditorData->AddSharedVariablesStruct(NativeStruct)));
		}
		ASSERT_THAT(IsTrue(PlaceVariableNode(System, NativeStruct, NativeVariableName, EAccessor::Get, 0.0f)));
		ASSERT_THAT(IsTrue(PlaceVariableNode(System, NativeStruct, NativeVariableName, EAccessor::Set, 150.0f)));
		ASSERT_THAT(AreEqual(2, CountVariableNodes(System, NativeVariableName)));

		ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
		ASSERT_THAT(AreEqual(1, CountVariableNodes(System, NativeVariableName), TEXT("Undo 1 removes the Set node")));
		ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
		ASSERT_THAT(AreEqual(0, CountVariableNodes(System, NativeVariableName), TEXT("Undo 2 removes the Get node")));
		ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
		ASSERT_THAT(IsNull(EditorData->FindEntry(NativeStruct->GetFName()), TEXT("Undo 3 removes the native shared reference")));

		ASSERT_THAT(IsTrue(GEditor->RedoTransaction()));
		ASSERT_THAT(IsNotNull(EditorData->FindEntry(NativeStruct->GetFName()), TEXT("Redo 1 restores the native shared reference")));
		ASSERT_THAT(IsTrue(GEditor->RedoTransaction()));
		ASSERT_THAT(AreEqual(1, CountVariableNodes(System, NativeVariableName), TEXT("Redo 2 restores the Get node")));
		ASSERT_THAT(IsTrue(GEditor->RedoTransaction()));
		ASSERT_THAT(AreEqual(2, CountVariableNodes(System, NativeVariableName), TEXT("Redo 3 restores the Set node")));

		UUAFRigVMAssetLibrary::RecompileVM(System);
		ASSERT_THAT(AreNotEqual(EAnimNextRigVMAssetState::CompiledWithErrors, UUAFRigVMAssetLibrary::GetCompilationState(System)));
	}

	// QMetry Test Case:  UE-TC-21577
	// The Duplicate command lives on the Slate outliner (FVariablesOutlinerMode::Duplicate) with no public entry point, so this
	// replays its body: unique name, then AddVariable with type, default, category and scope copied, in one transaction
	TEST_METHOD(Variables_DuplicateOnSystemAndSharedVariables_UndoRedo)
	{
		const FName LocalName("NewVariable");
		const FName SharedName("SkelMeshComp");
		const FName LocalDuplicateName("NewVariable_0");
		const FName SharedDuplicateName("SkelMeshComp_0");

		UUAFSharedVariables* SharedVariables = CreateSharedVariablesWithFloat(TEXT("SV_Duplicate"), SharedName);
		ASSERT_THAT(IsNotNull(SharedVariables));
		UUAFSystem* System = CreateOpenSystem(TEXT("SYS_Duplicate"));
		ASSERT_THAT(IsNotNull(System));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SharedVariables)));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(System, FAnimNextParamType::GetType<float>(), LocalName.ToString(), TEXT("2.0"))));

		// The entry's accessors are private overrides of IUAFRigVMVariableInterface, so every call goes through the interface
		auto DuplicateVariable = [](UUAFRigVMAsset* InOwner, FName InSourceName) -> IUAFRigVMVariableInterface*
		{
			UUAFRigVMAssetEditorData* OwnerEditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InOwner);
			const IUAFRigVMVariableInterface* Source = Cast<IUAFRigVMVariableInterface>(OwnerEditorData->FindEntry(InSourceName));
			if (Source == nullptr)
			{
				return nullptr;
			}

			FScopedTransaction Transaction(NSLOCTEXT("UAFSharedVariableNodeTests", "DuplicateVariable", "Duplicate variable"));
			FString DefaultValue;
			Source->GetDefaultValueString(DefaultValue);
			const FName NewName = UE::UAF::UncookedOnly::FUtils::GetValidVariableName(OwnerEditorData, Source->GetVariableName());
			IUAFRigVMVariableInterface* Duplicate = OwnerEditorData->AddVariable(NewName, Source->GetType(), DefaultValue);
			if (Duplicate != nullptr)
			{
				if (!Source->GetVariableCategory().IsEmpty())
				{
					Duplicate->SetVariableCategory(Source->GetVariableCategory());
				}
				Duplicate->SetVariableScope(Source->GetVariableScope());
			}
			return Duplicate;
		};

		const IUAFRigVMVariableInterface* LocalDuplicate = DuplicateVariable(System, LocalName);
		ASSERT_THAT(IsNotNull(LocalDuplicate));
		ASSERT_THAT(AreEqual(LocalDuplicateName, LocalDuplicate->GetVariableName()));
		ASSERT_THAT(IsTrue(LocalDuplicate->GetType() == FAnimNextParamType::GetType<float>()));

		const IUAFRigVMVariableInterface* SharedDuplicate = DuplicateVariable(SharedVariables, SharedName);
		ASSERT_THAT(IsNotNull(SharedDuplicate));
		ASSERT_THAT(AreEqual(SharedDuplicateName, SharedDuplicate->GetVariableName()));

		const UUAFRigVMAssetEditorData* SystemEditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(System);
		const UUAFRigVMAssetEditorData* SharedEditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(SharedVariables);
		ASSERT_THAT(IsNotNull(SharedEditorData->FindEntry(SharedDuplicateName), TEXT("The duplicate lives in the shared asset")));

		ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
		ASSERT_THAT(IsNull(SharedEditorData->FindEntry(SharedDuplicateName), TEXT("Undo 1 removes the shared duplicate")));
		ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
		ASSERT_THAT(IsNull(SystemEditorData->FindEntry(LocalDuplicateName), TEXT("Undo 2 removes the local duplicate")));

		ASSERT_THAT(IsTrue(GEditor->RedoTransaction()));
		ASSERT_THAT(IsNotNull(SystemEditorData->FindEntry(LocalDuplicateName), TEXT("Redo 1 restores the local duplicate")));
		ASSERT_THAT(IsTrue(GEditor->RedoTransaction()));
		ASSERT_THAT(IsNotNull(SharedEditorData->FindEntry(SharedDuplicateName), TEXT("Redo 2 restores the shared duplicate")));
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
