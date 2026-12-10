// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeEditorNodeTest.h"
#include "StateTreeTest.h"
#include "StateTreeTestBase.h"
#include "StateTreeEditorData.h"
#include "StateTreeCompiler.h"
#include "StateTreeCompilerLog.h"
#include "Customizations/StateTreeEditorNodeUtils.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(StateTreeEditorNodeTest)

#define LOCTEXT_NAMESPACE "StateTreeEditorNodeTest"

namespace UE::StateTree::Tests
{

// Helper to get typed instance data from a FStateTreeDataView
template<typename T>
T* GetInstanceDataAs(FStateTreeDataView DataView)
{
	if constexpr (TIsDerivedFrom<T, UObject>::Value)
	{
		if (DataView.GetStruct() && DataView.GetStruct()->IsChildOf(T::StaticClass()))
		{
			return static_cast<T*>(DataView.GetMutableMemory());
		}
	}
	else
	{
		if (DataView.GetStruct() == TBaseStructure<T>::Get())
		{
			return static_cast<T*>(DataView.GetMutableMemory());
		}
	}
	return nullptr;
}

struct FStateTreeTest_ConditionalUpdateNodeInstanceData : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		UStateTree& StateTree = NewStateTree();
		UStateTreeEditorData& EditorData = *Cast<UStateTreeEditorData>(StateTree.EditorData);

		// Create a root state
		UStateTreeState& Root = EditorData.AddSubTree(FName("Root"));
		Root.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::Succeeded);

		// Add GlobalTask with V1 instance data type
		TStateTreeEditorNode<FTestConditionalUpdate_TaskV1>& GlobalTask = EditorData.AddGlobalTask<FTestConditionalUpdate_TaskV1>(FName("TestTask"));

		TStrongObjectPtr<UTestConditionalUpdateObject> TestObject = TStrongObjectPtr<UTestConditionalUpdateObject>(NewObject<UTestConditionalUpdateObject>(&EditorData));
		TestObject->InnerValue = NewObject<UTestConditionalUpdateObject>(TestObject.Get());

		// Set initial values on the V1 instance data
		{
			FTestConditionalUpdate_InstanceDataV1* InstanceDataV1 = GetInstanceDataAs<FTestConditionalUpdate_InstanceDataV1>(GlobalTask.GetInstance());
			AITEST_NOT_NULL(TEXT("Instance data should exist"), InstanceDataV1);

			InstanceDataV1->IntValue = 42;
			InstanceDataV1->FloatValue = 3.14f;
			InstanceDataV1->StringValue = TEXT("TestString");
			InstanceDataV1->ObjectValue = TestObject.Get();

			// Verify initial values
			AITEST_EQUAL(TEXT("IntValue should be 42"), InstanceDataV1->IntValue, 42);
			AITEST_EQUAL(TEXT("FloatValue should be 3.14"), InstanceDataV1->FloatValue, 3.14f);
			AITEST_EQUAL(TEXT("StringValue should be TestString"), InstanceDataV1->StringValue, FString(TEXT("TestString")));
			AITEST_TRUE(TEXT("ObjectValue should be valid"), InstanceDataV1->ObjectValue == TestObject.Get());

			// Call ConditionalUpdateNodeInstanceData with no type change (should be no-op)
			UE::StateTreeEditor::EditorNodeUtils::ConditionalUpdateNodeInstanceData(GlobalTask, EditorData);

			// Verify values are unchanged
			InstanceDataV1 = GetInstanceDataAs<FTestConditionalUpdate_InstanceDataV1>(GlobalTask.GetInstance());
			AITEST_NOT_NULL(TEXT("Instance data should still exist"), InstanceDataV1);
			AITEST_EQUAL(TEXT("IntValue should still be 42 after no-op update"), InstanceDataV1->IntValue, 42);
			AITEST_EQUAL(TEXT("FloatValue should still be 3.14 after no-op update"), InstanceDataV1->FloatValue, 3.14f);
			AITEST_EQUAL(TEXT("StringValue should still be TestString after no-op update"), InstanceDataV1->StringValue, FString(TEXT("TestString")));
			AITEST_TRUE(TEXT("ObjectValue should still be valid after no-op update"), InstanceDataV1->ObjectValue == TestObject.Get());
		}

		// Now change the task node to return V2 instance data
		{
			GlobalTask.GetNode().InstanceDataType = FTestConditionalUpdate_InstanceDataV2::StaticStruct();

			// Call ConditionalUpdateNodeInstanceData with type change
			UE::StateTreeEditor::EditorNodeUtils::ConditionalUpdateNodeInstanceData(GlobalTask, EditorData);
			FTestConditionalUpdate_InstanceDataV2* InstanceDataV2 = GetInstanceDataAs<FTestConditionalUpdate_InstanceDataV2>(GlobalTask.GetInstance());
			AITEST_NOT_NULL(TEXT("Instance data should be V2 type after update"), InstanceDataV2);

			// Verify that compatible properties were retained
			AITEST_EQUAL(TEXT("IntValue should be retained (same name and type)"), InstanceDataV2->IntValue, 42);
			AITEST_EQUAL(TEXT("StringValue should be retained (same name and type)"), InstanceDataV2->StringValue, FString(TEXT("TestString")));
			AITEST_TRUE(TEXT("ObjectValue should be retained (same name and type)"), InstanceDataV2->ObjectValue == TestObject.Get());

			// Verify that incompatible/new properties have default values
			AITEST_EQUAL(TEXT("NewFloatValue should have default value"), InstanceDataV2->FloatValue_2, 0.0f);
			AITEST_EQUAL(TEXT("bBoolValue should have default value"), InstanceDataV2->bBoolValue, false);
		}

		// Now change the task node to return V3 UObject instance data
		{
			GlobalTask.GetNode().InstanceDataType = UTestConditionalUpdate_InstanceDataV3::StaticClass();
			UE::StateTreeEditor::EditorNodeUtils::ConditionalUpdateNodeInstanceData(GlobalTask, EditorData);

			// Verify instance data type has changed to V3
			UTestConditionalUpdate_InstanceDataV3* InstanceDataV3 = GetInstanceDataAs<UTestConditionalUpdate_InstanceDataV3>(GlobalTask.GetInstance());
			AITEST_NOT_NULL(TEXT("Instance data should be V3 type after update"), InstanceDataV3);

			// Verify that compatible properties were retained
			AITEST_EQUAL(TEXT("IntValue should be retained (same name and type)"), InstanceDataV3->IntValue, 42);
			AITEST_EQUAL(TEXT("StringValue should be retained (same name and type)"), InstanceDataV3->StringValue, FString(TEXT("TestString")));
			AITEST_TRUE(TEXT("ObjectValue should be retained (same name and type)"), InstanceDataV3->ObjectValue == TestObject.Get());

			// Verify that incompatible/new properties have default values
			AITEST_EQUAL(TEXT("NewFloatValue should have default value"), InstanceDataV3->FloatValue_3, -1.0f);
		}

		// Test deep copy
		{
			UTestConditionalUpdate_InstanceDataV3* InstanceDataV3 = GetInstanceDataAs<UTestConditionalUpdate_InstanceDataV3>(GlobalTask.GetInstance());
			AITEST_TRUE(TEXT("InstanceDataV3 is valid"), InstanceDataV3 != nullptr);
			CA_ASSUME(InstanceDataV3); // Suppress code analyzer warning C6011
			InstanceDataV3->ObjectValue = NewObject<UTestConditionalUpdateObject>(InstanceDataV3);
			InstanceDataV3->ObjectValue->InnerValue = NewObject<UTestConditionalUpdateObject>(InstanceDataV3->ObjectValue);

			// Verify outer chain
			AITEST_EQUAL(TEXT("IntValue should be retained (same name and type)"), InstanceDataV3->IntValue, 42);
			AITEST_EQUAL(TEXT("ObjectValue outer is correct"), InstanceDataV3->ObjectValue->GetOuter(), InstanceDataV3);
			AITEST_TRUE(TEXT("ObjectValue InnerValue is correct"), InstanceDataV3->ObjectValue->InnerValue != nullptr);
			AITEST_TRUE(TEXT("ObjectValue InnerValue outer is correct"), InstanceDataV3->ObjectValue->InnerValue->GetOuter() == InstanceDataV3->ObjectValue);

			// Now change the task node to return V4 instance data with same properties but different types to force a full copy
			GlobalTask.GetNode().InstanceDataType = UTestConditionalUpdate_InstanceDataV4::StaticClass();
			UE::StateTreeEditor::EditorNodeUtils::ConditionalUpdateNodeInstanceData(GlobalTask, EditorData);

			// Verify instance data type has changed to V4
			UTestConditionalUpdate_InstanceDataV4* InstanceDataV4 = GetInstanceDataAs<UTestConditionalUpdate_InstanceDataV4>(GlobalTask.GetInstance());
			AITEST_NOT_NULL(TEXT("Instance data should be V4 type after update"), InstanceDataV4);

			// Verify that compatible properties were retained
			AITEST_EQUAL(TEXT("IntValue should be retained (same name and type)"), InstanceDataV4->IntValue, 42);
			AITEST_TRUE(TEXT("ObjectValue should be retained (same name and type)"), InstanceDataV4->ObjectValue != nullptr);
			AITEST_EQUAL(TEXT("ObjectValue outer is correct"), InstanceDataV4->ObjectValue->GetOuter(), InstanceDataV3);
			AITEST_TRUE(TEXT("ObjectValue InnerValue is correct"), InstanceDataV4->ObjectValue->InnerValue != nullptr);
			AITEST_TRUE(TEXT("ObjectValue InnerValue outer is correct"), InstanceDataV4->ObjectValue->InnerValue->GetOuter() == InstanceDataV4->ObjectValue);
		}

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_ConditionalUpdateNodeInstanceData, "System.StateTree.ConditionalUpdateNodeInstanceData");

} // namespace UE::StateTree::Tests

#undef LOCTEXT_NAMESPACE
