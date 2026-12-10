// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeTestBase.h"
#include "StateTreeEditingSubsystem.h"
#include "StateTreeEditorData.h"
#include "StateTreeEditorModule.h"
#include "StateTreeTest.h"

#define LOCTEXT_NAMESPACE "AITestSuite_StateTreeValidateSubsystem"

namespace UE::StateTree::Tests
{

struct FStateTreeValidateSubsystemTest_CreateMissingEditorData : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();

		// Verify we have editor data initially
		AITEST_TRUE(TEXT("StateTree should have EditorData"), StateTree.EditorData != nullptr);

		// Null out the editor data
		StateTree.EditorData = nullptr;
		AITEST_TRUE(TEXT("EditorData should be null"), StateTree.EditorData == nullptr);

		GetTestRunner().AddExpectedErrorPlain(TEXT("does not have a schema"), EAutomationExpectedErrorFlags::Contains, 1);

		// Call ValidateStateTree - should create the EditorData
		UStateTreeEditingSubsystem::ValidateStateTree(&StateTree);

		// Verify editor data was created
		AITEST_TRUE(TEXT("ValidateStateTree should create EditorData"), StateTree.EditorData != nullptr);
		AITEST_TRUE(TEXT("EditorData should be of correct type"), StateTree.EditorData->IsA<UStateTreeEditorData>());

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeValidateSubsystemTest_CreateMissingEditorData, "System.StateTree.ValidateSubsystem.CreateMissingEditorData");

struct FStateTreeValidateSubsystemTest_ValidateWithCustomEditorDataType : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		FStateTreeEditorModule& EditorModule = FStateTreeEditorModule::GetModule();

		// Register the custom editor data class with the custom schema
		TSubclassOf<UStateTreeSchema> CustomSchemaClass = UStateTreeTestSchema2::StaticClass();
		TSubclassOf<UStateTreeEditorData> CustomEditorDataClass = UTestCustomEditorData::StaticClass();

		EditorModule.RegisterEditorDataClass(CustomSchemaClass, CustomEditorDataClass);

		// Create a StateTree with the UStateTreeTestSchema2 schema
		UStateTree* StateTree = NewObject<UStateTree>(&GetWorld());
		UStateTreeEditorData* EditorData = NewObject<UStateTreeEditorData>(StateTree);
		StateTree->EditorData = EditorData;
		EditorData->Schema = NewObject<UStateTreeTestSchema2>();

		// Call ValidateStateTree - should create the EditorData with the custom type
		UStateTreeEditingSubsystem::ValidateStateTree(StateTree);

		// Verify editor data was created with the correct custom type
		AITEST_TRUE(TEXT("ValidateStateTree should create EditorData"), StateTree->EditorData != nullptr);
		AITEST_TRUE(TEXT("EditorData should be of custom type"), StateTree->EditorData->IsA<UTestCustomEditorData>());

		// Verify the custom class marker was set
		UTestCustomEditorData* CustomData = Cast<UTestCustomEditorData>(StateTree->EditorData);
		AITEST_TRUE(TEXT("Custom editor data should be marked"), CustomData && CustomData->bCustomClassCreated);

		// Cleanup: Unregister the custom editor data class
		EditorModule.UnregisterEditorDataClass(CustomSchemaClass);

		// Verify unregistration by registering again and checking it returns the default
		TSubclassOf<UStateTreeEditorData> RegisteredClass = EditorModule.GetEditorDataClass(CustomSchemaClass);
		AITEST_TRUE(TEXT("After unregistration, should return default editor data class"), RegisteredClass == UStateTreeEditorData::StaticClass());

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeValidateSubsystemTest_ValidateWithCustomEditorDataType, "System.StateTree.ValidateSubsystem.CustomEditorDataType");

struct FStateTreeValidateSubsystemTest_ValidateUpdatesEditorSchema : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		// Null out the editor schema
		EditorData.EditorSchema = nullptr;
		AITEST_TRUE(TEXT("EditorSchema should be null"), EditorData.EditorSchema == nullptr);

		// Call ValidateStateTree - should recreate the EditorSchema
		UStateTreeEditingSubsystem::ValidateStateTree(&StateTree);

		// Verify editor schema was recreated
		AITEST_TRUE(TEXT("ValidateStateTree should recreate EditorSchema"), EditorData.EditorSchema != nullptr);

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeValidateSubsystemTest_ValidateUpdatesEditorSchema, "System.StateTree.ValidateSubsystem.UpdatesEditorSchema");

} // namespace UE::StateTree::Tests

#undef LOCTEXT_NAMESPACE
