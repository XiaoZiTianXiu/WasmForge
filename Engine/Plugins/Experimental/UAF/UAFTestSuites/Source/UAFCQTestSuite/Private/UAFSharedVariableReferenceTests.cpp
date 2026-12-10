// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFTestsUtilities.h"
#include "UAFTestBlueprintLibrary.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "AnimNextStateTree.h"
#include "AnimNextStateTreeFactory.h"
#include "AnimNextTest.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "BindingPropertyUtils.h"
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
#include "UObject/UnrealType.h"
#include "UncookedOnlyUtils.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSharedVariablesFactory.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"

namespace UE::UAF::Tests::SharedVariableReferences
{
	using EAccessor = FAnimNextSchemaAction_Variable::EVariableAccessorChoice;
	using EValidation = UE::UAF::UncookedOnly::EBindingValidationResult;
	using FValidation = UE::UAF::UncookedOnly::BindingPropertyUtils::Validation;

	// The Details panel category dropdown shows this entry for "no category"; selecting it clears the category
	static const FString DefaultCategoryName(TEXT("Default"));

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

	// Places a node through the same schema action the Variables tab drag-drop uses
	static bool PlaceVariableNode(UUAFRigVMAsset* InAsset, const UObject* InSourceObject, FName InVariableName, EAccessor InAccessor, float InY)
	{
		TArray<UEdGraphPin*> FromPins;
		const UEdGraphNode* Node = UAFTestsUtilities::AddVariableNode(GetMainEdGraph(InAsset), InSourceObject, InVariableName.ToString(),
			FAnimNextParamType::GetType<float>(), InAccessor, FromPins, FVector2f(200.0f, InY));
		return Node != nullptr;
	}

	// Stands in for "the variable is listed in the importer's Variables tab": the importer can bind to it
	static bool IsVisibleFrom(const UUAFRigVMAsset* InUsingAsset, FName InVariableName, const UObject* InSourceObject)
	{
		FUAFPropertyBinding Binding;
		Binding.SourceType = EUAFBindingSourceType::Variable;
		Binding.SourceVariable = FAnimNextVariableReference::FromName(InVariableName, InSourceObject);
		return FValidation::ValidatePropertyBinding(Binding, FAnimNextParamType::GetType<float>(), InUsingAsset) == EValidation::Valid;
	}

	static IUAFRigVMVariableInterface* FindVariable(UUAFRigVMAsset* InOwner, FName InVariableName)
	{
		return Cast<IUAFRigVMVariableInterface>(UE::UAF::UncookedOnly::FUtils::GetEditorData(InOwner)->FindEntry(InVariableName));
	}

	static FString GetCategory(UUAFRigVMAsset* InOwner, FName InVariableName)
	{
		const IUAFRigVMVariableInterface* Variable = FindVariable(InOwner, InVariableName);
		return Variable ? FString(Variable->GetVariableCategory()) : FString(TEXT("<missing variable>"));
	}

	// The category list is a private UPROPERTY with no accessor; the outliner reads it the same way to list standalone categories
	static bool HasCategoryItem(UUAFRigVMAsset* InOwner, const FString& InCategory)
	{
		const UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InOwner);
		const FArrayProperty* Property = FindFProperty<FArrayProperty>(UUAFRigVMAssetEditorData::StaticClass(), TEXT("VariableAndFunctionCategories"));
		const TArray<FString>* Categories = (EditorData && Property) ? Property->ContainerPtrToValuePtr<TArray<FString>>(EditorData) : nullptr;
		return Categories && Categories->Contains(InCategory);
	}

	// Replays FVariableCustomization::SetCategory (Details > Category): register a new category on the variable's owning
	// asset, then set it; the Default entry clears the category instead
	static bool SetCategoryFromDetails(UUAFRigVMAsset* InOwner, FName InVariableName, const FString& InCategory)
	{
		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InOwner);
		IUAFRigVMVariableInterface* Variable = FindVariable(InOwner, InVariableName);
		if (EditorData == nullptr || Variable == nullptr)
		{
			return false;
		}

		const FScopedTransaction Transaction(NSLOCTEXT("UAFSharedVariableReferenceTests", "ChangeVariableCategory", "Change Variable Category"));
		const bool bIsDefault = InCategory == DefaultCategoryName;
		if (!bIsDefault && !HasCategoryItem(InOwner, InCategory))
		{
			EditorData->AddCategory(InCategory);
		}
		Variable->SetVariableCategory(bIsDefault ? FString() : InCategory);
		return true;
	}
}

TEST_CLASS(FSharedVariableReferenceTests, "Animation.UAF.Functional")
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
			System->SetFlags(RF_Transactional);
			AssetEditorSubsystem->OpenEditorForAsset(System);
			OpenedAssets.Add(System);
		}
		return System;
	}

	UUAFSharedVariables* CreateSharedVariables(const FString& InName, const TArray<FName>& InFloatVariableNames)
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
		for (const FName VariableName : InFloatVariableNames)
		{
			if (UAFTestsUtilities::AddVariable(SharedVariables, FAnimNextParamType::GetType<float>(), VariableName.ToString(), TEXT("1.0")) == nullptr)
			{
				return nullptr;
			}
		}
		UUAFRigVMAssetLibrary::RecompileVM(SharedVariables);
		return SharedVariables;
	}

	// Stands in for S_SeqBlendSmoothAnimNode from AnimSandbox: a System with its own isMoving that imports SV_BoilerPlate
	UUAFSystem* CreateBoilerPlateSystem(const FString& InName, UUAFSharedVariables*& OutBoilerPlate)
	{
		OutBoilerPlate = CreateSharedVariables(InName + TEXT("_SV_BoilerPlate"), { FName("RefPose"), FName("SkelMeshComp") });
		UUAFSystem* System = OutBoilerPlate ? CreateOpenSystem(InName) : nullptr;
		if (System == nullptr
			|| UAFTestsUtilities::AddSharedVariables(System, OutBoilerPlate) == nullptr
			|| UAFTestsUtilities::AddVariable(System, FAnimNextParamType::GetType<float>(), TEXT("isMoving"), TEXT("0.0")) == nullptr)
		{
			return nullptr;
		}
		UUAFRigVMAssetLibrary::RecompileVM(System);
		return System;
	}

	// QMetry Test Case:  UE-TC-21566
	TEST_METHOD(SharedVariablesReference_Remove_DeletesItsNodesOnly)
	{
		using namespace UE::UAF::Tests::SharedVariableReferences;

		UUAFSharedVariables* BoilerPlate = nullptr;
		UUAFSystem* System = CreateBoilerPlateSystem(TEXT("SYS_RemoveSVRef"), BoilerPlate);
		ASSERT_THAT(IsNotNull(System));
		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(System);

		ASSERT_THAT(IsTrue(PlaceVariableNode(System, BoilerPlate, TEXT("SkelMeshComp"), EAccessor::Get, 0.0f)));
		ASSERT_THAT(IsTrue(PlaceVariableNode(System, BoilerPlate, TEXT("SkelMeshComp"), EAccessor::Set, 150.0f)));
		ASSERT_THAT(IsTrue(PlaceVariableNode(System, BoilerPlate, TEXT("RefPose"), EAccessor::Get, 300.0f)));
		// The System's own variable is the control: removing the shared reference must leave its node alone
		ASSERT_THAT(IsTrue(PlaceVariableNode(System, System, TEXT("isMoving"), EAccessor::Get, 450.0f)));
		ASSERT_THAT(AreEqual(2, CountVariableNodes(System, TEXT("SkelMeshComp"))));
		ASSERT_THAT(AreEqual(1, CountVariableNodes(System, TEXT("RefPose"))));

		ASSERT_THAT(IsTrue(UE::UAF::UncookedOnly::FUtils::RemoveSharedVariablesReference(EditorData, FSoftObjectPath(BoilerPlate))));

		ASSERT_THAT(IsNull(EditorData->FindEntry(BoilerPlate->GetFName()), TEXT("The shared reference is removed")));
		ASSERT_THAT(AreEqual(0, CountVariableNodes(System, TEXT("SkelMeshComp")), TEXT("Get/Set SkelMeshComp nodes are deleted with the reference")));
		ASSERT_THAT(AreEqual(0, CountVariableNodes(System, TEXT("RefPose")), TEXT("Get RefPose node is deleted with the reference")));
		ASSERT_THAT(AreEqual(1, CountVariableNodes(System, TEXT("isMoving")), TEXT("Nodes of the System's own variables stay")));

		UUAFRigVMAssetLibrary::RecompileVM(System);
		ASSERT_THAT(AreNotEqual(EAnimNextRigVMAssetState::CompiledWithErrors, UUAFRigVMAssetLibrary::GetCompilationState(System)));
	}

	// QMetry Test Case:  UE-TC-21568
	// The case adds ActionButtonStyle and ActorLayer; ActionButtonStyle fails to compile (UE-404533) and ActorLayer lives in a
	// plugin EngineTest does not load, so two native test structs stand in for them
	TEST_METHOD(NativeSharedVariables_AddToSharedVariablesAsset_ImportIntoSystem)
	{
		using namespace UE::UAF::Tests::SharedVariableReferences;

		const UScriptStruct* InternalStruct = FUAFTestNativeInternalSharedVariables::StaticStruct();
		const UScriptStruct* InputStruct = FUAFTestNativeInputSharedVariables::StaticStruct();
		const FName InternalName = GET_MEMBER_NAME_CHECKED(FUAFTestNativeInternalSharedVariables, NativeInternal);
		const FName InputName = GET_MEMBER_NAME_CHECKED(FUAFTestNativeInputSharedVariables, NativeInput);

		UUAFSharedVariables* SharedVariables = CreateSharedVariables(TEXT("SV_NativeHolder"), {});
		ASSERT_THAT(IsNotNull(SharedVariables));
		UUAFRigVMAssetEditorData* SharedEditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(SharedVariables);
		ASSERT_THAT(IsNotNull(SharedEditorData->AddSharedVariablesStruct(InternalStruct)));
		ASSERT_THAT(IsNotNull(SharedEditorData->AddSharedVariablesStruct(InputStruct)));
		ASSERT_THAT(IsNotNull(SharedEditorData->FindEntry(InternalStruct->GetFName()), TEXT("First native shared reference is listed")));
		ASSERT_THAT(IsNotNull(SharedEditorData->FindEntry(InputStruct->GetFName()), TEXT("Second native shared reference is listed")));
		UUAFRigVMAssetLibrary::RecompileVM(SharedVariables);
		ASSERT_THAT(AreNotEqual(EAnimNextRigVMAssetState::CompiledWithErrors, UUAFRigVMAssetLibrary::GetCompilationState(SharedVariables)));

		UUAFSystem* System = CreateOpenSystem(TEXT("SYS_ImportNativeHolder"));
		ASSERT_THAT(IsNotNull(System));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(System, SharedVariables)));
		UUAFRigVMAssetLibrary::RecompileVM(System);
		ASSERT_THAT(AreNotEqual(EAnimNextRigVMAssetState::CompiledWithErrors, UUAFRigVMAssetLibrary::GetCompilationState(System)));

		ASSERT_THAT(IsTrue(IsVisibleFrom(System, InternalName, InternalStruct), TEXT("The System sees the first native variable through the asset")));
		ASSERT_THAT(IsTrue(IsVisibleFrom(System, InputName, InputStruct), TEXT("The System sees the second native variable through the asset")));
	}

	// QMetry Test Case:  UE-TC-21573
	// The case leaves the outer System's new variable named NewVariable, which then shares a name with the inner System's
	// NewVariable; a distinct name keeps the node counts unambiguous
	TEST_METHOD(NestedSystemReferences_PlaceGetSetAtEachLevel)
	{
		using namespace UE::UAF::Tests::SharedVariableReferences;

		UUAFSharedVariables* BoilerPlate = nullptr;
		UUAFSystem* InnerSystem = CreateBoilerPlateSystem(TEXT("SYS_NestedInner"), BoilerPlate);
		ASSERT_THAT(IsNotNull(InnerSystem));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(InnerSystem, FAnimNextParamType::GetType<float>(), TEXT("NewVariable"), TEXT("0.0"))));
		UUAFRigVMAssetLibrary::RecompileVM(InnerSystem);

		UUAFSystem* OuterSystem = CreateOpenSystem(TEXT("SYS_NestedOuter"));
		ASSERT_THAT(IsNotNull(OuterSystem));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(OuterSystem, InnerSystem), TEXT("A System can reference another System")));
		UUAFRigVMAssetLibrary::RecompileVM(OuterSystem);
		ASSERT_THAT(IsTrue(IsVisibleFrom(OuterSystem, TEXT("RefPose"), BoilerPlate), TEXT("The inner System's shared variables are visible two levels up")));
		ASSERT_THAT(IsTrue(IsVisibleFrom(OuterSystem, TEXT("NewVariable"), InnerSystem), TEXT("The inner System's own variables are visible")));

		ASSERT_THAT(IsTrue(PlaceVariableNode(OuterSystem, BoilerPlate, TEXT("RefPose"), EAccessor::Get, 0.0f)));
		ASSERT_THAT(IsTrue(PlaceVariableNode(OuterSystem, BoilerPlate, TEXT("RefPose"), EAccessor::Set, 150.0f)));
		ASSERT_THAT(AreEqual(2, CountVariableNodes(OuterSystem, TEXT("RefPose")), TEXT("Nested shared variables can be placed as Get/Set nodes")));

		ASSERT_THAT(IsTrue(PlaceVariableNode(OuterSystem, InnerSystem, TEXT("NewVariable"), EAccessor::Get, 300.0f)));
		ASSERT_THAT(IsTrue(PlaceVariableNode(OuterSystem, InnerSystem, TEXT("NewVariable"), EAccessor::Set, 450.0f)));
		ASSERT_THAT(AreEqual(2, CountVariableNodes(OuterSystem, TEXT("NewVariable")), TEXT("A referenced System's variables can be placed as Get/Set nodes")));

		const FName LocalName("LocalVariable");
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(OuterSystem, FAnimNextParamType::GetType<float>(), LocalName.ToString(), TEXT("0.0"))));
		ASSERT_THAT(IsTrue(PlaceVariableNode(OuterSystem, OuterSystem, LocalName, EAccessor::Get, 600.0f)));
		ASSERT_THAT(IsTrue(PlaceVariableNode(OuterSystem, OuterSystem, LocalName, EAccessor::Set, 750.0f)));
		ASSERT_THAT(AreEqual(2, CountVariableNodes(OuterSystem, LocalName), TEXT("The asset's own variables can be placed next to nested ones")));

		UUAFRigVMAssetLibrary::RecompileVM(OuterSystem);
		ASSERT_THAT(AreNotEqual(EAnimNextRigVMAssetState::CompiledWithErrors, UUAFRigVMAssetLibrary::GetCompilationState(OuterSystem)));
	}

	// QMetry Test Case:  UE-TC-21574
	// Step 7 (drag a variable onto a category in the Variables tab) is a Slate gesture; the drop sets the category, which is
	// what this test replays and asserts
	TEST_METHOD(VariableCategory_SetClearAndReassign_LocalAndShared)
	{
		using namespace UE::UAF::Tests::SharedVariableReferences;

		UUAFSharedVariables* BoilerPlate = nullptr;
		UUAFSystem* System = CreateBoilerPlateSystem(TEXT("SYS_Category"), BoilerPlate);
		ASSERT_THAT(IsNotNull(System));
		const FName LocalName("NewVariable");
		const FName SharedName("SkelMeshComp");
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(System, FAnimNextParamType::GetType<float>(), LocalName.ToString(), TEXT("0.0"))));

		ASSERT_THAT(IsTrue(SetCategoryFromDetails(System, LocalName, TEXT("Foo"))));
		ASSERT_THAT(IsTrue(HasCategoryItem(System, TEXT("Foo")), TEXT("Foo is saved as a category item on the System")));
		ASSERT_THAT(AreEqual(FString(TEXT("Foo")), GetCategory(System, LocalName)));

		ASSERT_THAT(IsTrue(SetCategoryFromDetails(BoilerPlate, SharedName, TEXT("Bar"))));
		ASSERT_THAT(IsTrue(HasCategoryItem(BoilerPlate, TEXT("Bar")), TEXT("Bar is saved on the shared variables asset that owns the variable")));
		ASSERT_THAT(AreEqual(FString(TEXT("Bar")), GetCategory(BoilerPlate, SharedName)));

		ASSERT_THAT(IsTrue(SetCategoryFromDetails(System, LocalName, DefaultCategoryName)));
		ASSERT_THAT(IsTrue(GetCategory(System, LocalName).IsEmpty(), TEXT("NewVariable moves back to the Default category")));
		ASSERT_THAT(IsTrue(HasCategoryItem(System, TEXT("Foo")), TEXT("Foo stays as a standalone category")));

		ASSERT_THAT(IsTrue(SetCategoryFromDetails(BoilerPlate, SharedName, DefaultCategoryName)));
		ASSERT_THAT(IsTrue(GetCategory(BoilerPlate, SharedName).IsEmpty(), TEXT("SkelMeshComp moves back to the Default category")));
		ASSERT_THAT(IsTrue(HasCategoryItem(BoilerPlate, TEXT("Bar")), TEXT("Bar stays as a standalone category")));

		ASSERT_THAT(IsTrue(SetCategoryFromDetails(System, LocalName, TEXT("Foo"))));
		ASSERT_THAT(AreEqual(FString(TEXT("Foo")), GetCategory(System, LocalName), TEXT("NewVariable can be put back into the existing Foo category")));

		UUAFRigVMAssetLibrary::RecompileVM(BoilerPlate);
		UUAFRigVMAssetLibrary::RecompileVM(System);
		ASSERT_THAT(AreNotEqual(EAnimNextRigVMAssetState::CompiledWithErrors, UUAFRigVMAssetLibrary::GetCompilationState(System)));
	}

	// QMetry Test Case:  UE-TC-21578
	// Adding a variable to the shared System "from the State Tree's Variables tab" writes it into the System, so both add
	// paths are the same AddVariable call on the System; what differs, and what this asserts, is that the importer sees it
	TEST_METHOD(SharedSystem_AddAndDeleteVariable_UpdatesStateTreeImporter)
	{
		using namespace UE::UAF::Tests::SharedVariableReferences;

		UUAFSharedVariables* BoilerPlate = nullptr;
		UUAFSystem* System = CreateBoilerPlateSystem(TEXT("SYS_SharedWithStateTree"), BoilerPlate);
		ASSERT_THAT(IsNotNull(System));

		UObject* Created = UAFTestsUtilities::CreateFactoryObject(NewObject<UAnimNextStateTreeFactory>(), UAnimNextStateTree::StaticClass(),
			TEXT("ST_ImportsSystem"));
		UAnimNextStateTree* StateTree = Cast<UAnimNextStateTree>(Created);
		ASSERT_THAT(IsNotNull(StateTree));
		CreatedAssets.Add(StateTree);
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(StateTree, System), TEXT("A UAF State Tree can reference a UAF System")));
		UUAFRigVMAssetLibrary::RecompileVM(StateTree);
		ASSERT_THAT(IsTrue(IsVisibleFrom(StateTree, TEXT("isMoving"), System)));
		ASSERT_THAT(IsTrue(IsVisibleFrom(StateTree, TEXT("RefPose"), BoilerPlate), TEXT("The System's own shared reference is visible to the State Tree")));

		const UUAFRigVMAssetEditorData* SystemEditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(System);
		const FName FirstName("NewVariable");
		const FName SecondName("NewVariable_0");
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(System, FAnimNextParamType::GetType<float>(), FirstName.ToString(), TEXT("0.0"))));
		ASSERT_THAT(IsTrue(IsVisibleFrom(StateTree, FirstName, System), TEXT("A variable added to the shared System shows in the State Tree")));

		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(System, FAnimNextParamType::GetType<float>(), SecondName.ToString(), TEXT("0.0"))));
		ASSERT_THAT(IsNotNull(SystemEditorData->FindEntry(SecondName), TEXT("The second variable lands in the shared System")));
		ASSERT_THAT(IsTrue(IsVisibleFrom(StateTree, SecondName, System), TEXT("The second variable shows in the State Tree too")));

		ASSERT_THAT(IsTrue(UAFTestsUtilities::RemoveEntryByName(System, SecondName)));
		ASSERT_THAT(IsNull(SystemEditorData->FindEntry(SecondName), TEXT("The variable is deleted from the shared System")));
		ASSERT_THAT(IsFalse(IsVisibleFrom(StateTree, SecondName, System), TEXT("Deleting it removes it from the State Tree")));
		ASSERT_THAT(IsTrue(IsVisibleFrom(StateTree, FirstName, System), TEXT("The other added variable stays visible")));

		UUAFRigVMAssetLibrary::RecompileVM(StateTree);
		ASSERT_THAT(AreNotEqual(EAnimNextRigVMAssetState::CompiledWithErrors, UUAFRigVMAssetLibrary::GetCompilationState(StateTree)));
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
