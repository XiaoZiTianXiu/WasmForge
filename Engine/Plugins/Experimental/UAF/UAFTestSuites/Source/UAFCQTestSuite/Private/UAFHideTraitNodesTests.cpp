// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFTestsUtilities.h"
#include "CQTest.h"
#include "UAFTestBlueprintLibrary.h"
#include "Graph/AnimNextAnimationGraph.h"
#include "Graph/AnimNextAnimationGraphFactory.h"
#include "Graph/RigUnit_AnimNextRunAnimationGraph_v1.h"
#include "Graph/RigUnit_AnimNextRunAnimationGraph_v2.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "ObjectTools.h"
#include "RigVMModel/RigVMController.h"
#include "UncookedOnlyUtils.h"

// Verifies that a.UAF.AnimGraph.HideTraitNodes blocks creating trait-based content.
TEST_CLASS(FHideTraitNodesTests, "Animation.UAF.Functional.HideTraitNodes")
{
	TOptional<UE::UAF::UncookedOnly::FScopedHideTraitNodesOverride> HideTraitNodes;

	// Assets the tests create, deleted in AFTER_EACH because the factories create them standalone.
	TArray<UObject*> CreatedAssets;

	BEFORE_EACH()
	{
		HideTraitNodes.Emplace(true);
	}

	AFTER_EACH()
	{
		for (UObject* Asset : CreatedAssets)
		{
			ObjectTools::DeleteSingleObject(Asset);
		}
		CreatedAssets.Reset();
		HideTraitNodes.Reset();
	}

	UUAFSystem* CreateSystem(const TCHAR* InName)
	{
		UUAFSystem* System = Cast<UUAFSystem>(
			UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), InName));
		if (System != nullptr)
		{
			CreatedAssets.Add(System);
		}
		return System;
	}

	UUAFAnimGraph* CreateAnimGraphWhileAllowed(const TCHAR* InName)
	{
		const UE::UAF::UncookedOnly::FScopedHideTraitNodesOverride AllowTraitNodes(false);
		UUAFAnimGraph* AnimGraph = Cast<UUAFAnimGraph>(
			UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFAnimGraphFactory>(), UUAFAnimGraph::StaticClass(), InName));
		if (AnimGraph != nullptr)
		{
			CreatedAssets.Add(AnimGraph);
		}
		return AnimGraph;
	}

	static URigVMController* GetDefaultController(UUAFRigVMAsset* InAsset)
	{
		return UUAFRigVMAssetLibrary::GetOrCreateController(InAsset, UUAFRigVMAssetLibrary::GetDefaultModel(InAsset));
	}

	static URigVMUnitNode* AddUnitNode(URigVMController* InController, UScriptStruct* InStruct)
	{
		return InController->AddUnitNode(InStruct, FRigVMStruct::ExecuteName, FVector2D::ZeroVector, FString(), false);
	}

	TEST_METHOD(AnimGraph_Factory_Does_Not_Create_Asset)
	{
		TestRunner->AddExpectedMessagePlain(TEXT("Creating UAF Animation Graphs is disabled"), ELogVerbosity::Warning,
			EAutomationExpectedMessageFlags::Contains, 1);

		UObject* AnimGraph =
			UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFAnimGraphFactory>(), UUAFAnimGraph::StaticClass(), TEXT("BlockedAnimGraph"));
		ASSERT_THAT(IsNull(AnimGraph));
	}

	TEST_METHOD(AnimGraph_Factory_Is_Hidden_From_New_Menu)
	{
		// The override is public only on UFactory.
		const UFactory* Factory = GetDefault<UUAFAnimGraphFactory>();
		ASSERT_THAT(IsFalse(Factory->ShouldShowInNewMenu()));

		const UE::UAF::UncookedOnly::FScopedHideTraitNodesOverride AllowTraitNodes(false);
		ASSERT_THAT(IsTrue(Factory->ShouldShowInNewMenu()));
	}

	// AssetTools refuses every creation path, including an overwrite, when the factory reports no supported workflow.
	TEST_METHOD(AnimGraph_Factory_Refuses_AssetTools_Workflow)
	{
		TestRunner->AddExpectedMessagePlain(TEXT("Creating UAF Animation Graphs is disabled"), ELogVerbosity::Warning,
			EAutomationExpectedMessageFlags::Contains, 1);

		const UFactory* Factory = GetDefault<UUAFAnimGraphFactory>();
		ASSERT_THAT(IsFalse(EnumHasAnyFlags(Factory->GetSupportedWorkflows(), EFactoryCreateWorkflow::Default)));

		const UE::UAF::UncookedOnly::FScopedHideTraitNodesOverride AllowTraitNodes(false);
		ASSERT_THAT(IsTrue(EnumHasAnyFlags(Factory->GetSupportedWorkflows(), EFactoryCreateWorkflow::Default)));
	}

	TEST_METHOD(RunGraph_Node_Is_Not_Created_In_System)
	{
		UUAFSystem* System = CreateSystem(TEXT("BlockedRunGraphSystem"));
		ASSERT_THAT(IsNotNull(System));
		URigVMController* Controller = GetDefaultController(System);
		ASSERT_THAT(IsNotNull(Controller));

		ASSERT_THAT(IsNull(AddUnitNode(Controller, FRigUnit_AnimNextRunAnimationGraph_v2::StaticStruct())));
		ASSERT_THAT(IsNull(AddUnitNode(Controller, FRigUnit_AnimNextRunAnimationGraph_v1::StaticStruct())));

		// A successful add with the CVar off proves the CVar caused the rejections above.
		const UE::UAF::UncookedOnly::FScopedHideTraitNodesOverride AllowTraitNodes(false);
		ASSERT_THAT(IsNotNull(AddUnitNode(Controller, FRigUnit_AnimNextRunAnimationGraph_v2::StaticStruct())));
		ASSERT_THAT(IsNotNull(AddUnitNode(Controller, FRigUnit_AnimNextRunAnimationGraph_v1::StaticStruct())));
	}

	TEST_METHOD(RunGraph_Node_Is_Not_Created_In_AnimGraph)
	{
		UUAFAnimGraph* AnimGraph = CreateAnimGraphWhileAllowed(TEXT("BlockedRunGraphAnimGraph"));
		ASSERT_THAT(IsNotNull(AnimGraph));
		URigVMController* Controller = GetDefaultController(AnimGraph);
		ASSERT_THAT(IsNotNull(Controller));

		ASSERT_THAT(IsNull(AddUnitNode(Controller, FRigUnit_AnimNextRunAnimationGraph_v2::StaticStruct())));

		// A successful add with the CVar off proves the CVar caused the rejection above.
		const UE::UAF::UncookedOnly::FScopedHideTraitNodesOverride AllowTraitNodes(false);
		ASSERT_THAT(IsNotNull(AddUnitNode(Controller, FRigUnit_AnimNextRunAnimationGraph_v2::StaticStruct())));
	}

	// Existing content must compile the same way whether or not the CVar blocks creating new content.
	TEST_METHOD(Existing_RunGraph_System_Compiles_With_Trait_Nodes_Hidden)
	{
		UUAFSystem* System = CreateSystem(TEXT("ExistingRunGraphSystem"));
		ASSERT_THAT(IsNotNull(System));
		URigVMController* Controller = GetDefaultController(System);
		ASSERT_THAT(IsNotNull(Controller));

		FName RunGraphNodeName;
		EAnimNextRigVMAssetState StateWhileAllowed = EAnimNextRigVMAssetState::Invalid;
		{
			const UE::UAF::UncookedOnly::FScopedHideTraitNodesOverride AllowTraitNodes(false);
			const URigVMUnitNode* RunGraphNode = AddUnitNode(Controller, FRigUnit_AnimNextRunAnimationGraph_v2::StaticStruct());
			ASSERT_THAT(IsNotNull(RunGraphNode));
			RunGraphNodeName = RunGraphNode->GetFName();

			UUAFRigVMAssetLibrary::RecompileVM(System);
			StateWhileAllowed = UUAFRigVMAssetLibrary::GetCompilationState(System);
		}

		UUAFRigVMAssetLibrary::RecompileVM(System);
		ASSERT_THAT(AreEqual(int32(StateWhileAllowed), int32(UUAFRigVMAssetLibrary::GetCompilationState(System))));
		ASSERT_THAT(IsNotNull(Controller->GetGraph()->FindNodeByName(RunGraphNodeName)));
	}

	TEST_METHOD(Scoped_Override_Restores_Previous_Value_And_Priority)
	{
		using namespace UE::UAF::UncookedOnly;

		const bool bPreviousValue = CVarHideTraitNodes.GetValueOnGameThread();
		const EConsoleVariableFlags PreviousPriority = EConsoleVariableFlags(CVarHideTraitNodes->GetFlags() & ECVF_SetByMask);

		{
			const FScopedHideTraitNodesOverride OuterOverride(!bPreviousValue);
			ASSERT_THAT(AreEqual(!bPreviousValue, CVarHideTraitNodes.GetValueOnGameThread()));
			{
				const FScopedHideTraitNodesOverride InnerOverride(bPreviousValue);
				ASSERT_THAT(AreEqual(bPreviousValue, CVarHideTraitNodes.GetValueOnGameThread()));
			}
			ASSERT_THAT(AreEqual(!bPreviousValue, CVarHideTraitNodes.GetValueOnGameThread()));
		}

		ASSERT_THAT(AreEqual(bPreviousValue, CVarHideTraitNodes.GetValueOnGameThread()));
		ASSERT_THAT(AreEqual(int32(PreviousPriority), int32(CVarHideTraitNodes->GetFlags() & ECVF_SetByMask)));
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
