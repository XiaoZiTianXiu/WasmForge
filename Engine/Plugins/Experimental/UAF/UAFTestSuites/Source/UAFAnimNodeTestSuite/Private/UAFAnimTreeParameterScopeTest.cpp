// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "AnimNode/UAFAnimTree_EditorData.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UObject/Package.h"
#include "Variables/UAFVariableScope.h"

namespace UE::UAF::AnimNode::Tests
{
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeParameterScope_DeclarableOnAnimTrees, "Animation.AnimNext.Editor.AnimTree.ParameterScope.DeclarableOnAnimTrees", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeParameterScope_DeclarableOnAnimTrees::RunTest(const FString& InParameters)
	{
		// The CQTest suite covers Shared Variables and System assets.
		const UUAFAnimTree_EditorData* AnimTreeEditorData = NewObject<UUAFAnimTree_EditorData>(GetTransientPackage(), NAME_None, RF_Transient);

		TestTrue(TEXT("Anim Trees can declare Parameter variables"), AnimTreeEditorData->CanDeclareVariableScope(EUAFVariableScope::Parameter));
		TestTrue(TEXT("Anim Trees can still declare Internal variables"), AnimTreeEditorData->CanDeclareVariableScope(EUAFVariableScope::Internal));
		TestTrue(TEXT("Anim Trees can still declare Local variables"), AnimTreeEditorData->CanDeclareVariableScope(EUAFVariableScope::Local));
		TestFalse(TEXT("Anim Trees cannot declare Input variables"), AnimTreeEditorData->CanDeclareVariableScope(EUAFVariableScope::Input));

		return true;
	}

	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimTreeParameterScope_NotDeclarableOnModifierTrees, "Animation.AnimNext.Editor.AnimTree.ParameterScope.NotDeclarableOnModifierTrees", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimTreeParameterScope_NotDeclarableOnModifierTrees::RunTest(const FString& InParameters)
	{
		// The Modifier Tree node plays a modifier tree, and it has no parameter bindings.
		UUAFAnimTree* ModifierTree = NewObject<UUAFAnimTree>(GetTransientPackage(), NAME_None, RF_Transient);
		ModifierTree->InputKind = EUAFAnimTreeInputKind::Modifier;
		const UUAFAnimTree_EditorData* ModifierTreeEditorData = NewObject<UUAFAnimTree_EditorData>(ModifierTree, NAME_None, RF_Transient);

		UUAFAnimTree* StandaloneTree = NewObject<UUAFAnimTree>(GetTransientPackage(), NAME_None, RF_Transient);
		StandaloneTree->InputKind = EUAFAnimTreeInputKind::Standalone;
		const UUAFAnimTree_EditorData* StandaloneTreeEditorData = NewObject<UUAFAnimTree_EditorData>(StandaloneTree, NAME_None, RF_Transient);

		TestFalse(TEXT("Modifier trees cannot declare Parameter variables"), ModifierTreeEditorData->CanDeclareVariableScope(EUAFVariableScope::Parameter));
		TestTrue(TEXT("Modifier trees can still declare Internal variables"), ModifierTreeEditorData->CanDeclareVariableScope(EUAFVariableScope::Internal));
		TestTrue(TEXT("Standalone trees can declare Parameter variables"), StandaloneTreeEditorData->CanDeclareVariableScope(EUAFVariableScope::Parameter));

		return true;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
