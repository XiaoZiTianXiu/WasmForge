// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "CQTest.h"
#include "UAFTestsUtilities.h"
#include "UAFTestBlueprintLibrary.h"

#include "AnimNode/RigUnit_RunAnimNode_v2.h"
#include "Graph/RigUnit_UAFWriteSystemOutput.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "Module/AnimNextModule_EditorData.h"
#include "Module/RigUnit_AnimNextModuleEvents.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMController.h"
#include "Script/UAFRigVMComponent.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodes/UAFModifyCurveNode.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UncookedOnlyUtils.h"

namespace UE::UAF::Tests::SystemIntrospection
{
	// Which event a test system runs its anim node in, and whether that event writes the result out
	struct FTestSystemLayout
	{
		UScriptStruct* EventStruct = nullptr;
		bool bWritesOutput = true;
	};

	// A tree of a curve modifier over a sequence player, which is two descriptors deep
	static TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> MakeTestTree()
	{
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Player;
		Player.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();

		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Modifier;
		Modifier.InitializeAs<UE::UAF::FUAFModifyCurveNodeDesc>();
		Modifier.GetMutable<UE::UAF::FUAFModifyCurveNodeDesc>().Input = Player;
		return Modifier;
	}

	// Builds and compiles a transient system that runs InTree through Run Anim Node in the layout's event, and
	// optionally writes the result to the system output. Returns an error description on failure, empty on success.
	static FString BuildTestSystem(const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InTree, const FTestSystemLayout& InLayout, UUAFSystem*& OutSystem)
	{
		UUAFSystem* System = Cast<UUAFSystem>(
			UAFTestsUtilities::CreateFactoryObject(
				NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass()));
		if (System == nullptr)
		{
			return TEXT("UUAFSystem creation failed");
		}

		UUAFSystem_EditorData* SystemEditorData = Cast<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System));
		IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(SystemEditorData);
		if (ClientHost == nullptr)
		{
			return TEXT("System editor data has no RigVM client host");
		}
		URigVMGraph* RigVMGraph = ClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
		UEdGraph* ParentGraph = Cast<UEdGraph>(ClientHost->GetEditorObjectForRigVMGraph(RigVMGraph));
		URigVMController* Controller = ClientHost->GetController(RigVMGraph);

		// The factory's graph already holds a PrePhysics event
		FString EventNodeName = TEXT("RigUnit_AnimNextPrePhysicsEvent");
		if (InLayout.EventStruct != FRigUnit_AnimNextPrePhysicsEvent::StaticStruct())
		{
			TArray<UEdGraphPin*> EventFromPins;
			UEdGraphNode* EventNode = UAFTestsUtilities::AddUnitNode(ParentGraph, InLayout.EventStruct->GetPathName(), EventFromPins, FVector2f(0.0f, 300.0f));
			if (EventNode == nullptr)
			{
				return TEXT("Event node creation failed");
			}
			EventNodeName = EventNode->GetFName().ToString();
		}

		TArray<UEdGraphPin*> FromPins;
		UEdGraphNode* RunAnimNode = UAFTestsUtilities::AddUnitNode(ParentGraph,
			FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, FVector2f(200.0f, 0.0f));
		if (RunAnimNode == nullptr)
		{
			return TEXT("Run Anim Node creation failed");
		}
		const FString RunAnimNodeName = RunAnimNode->GetFName().ToString();

		UE::UAF::FUAFAnimNodeDescEx AnimNodeDescEx;
		AnimNodeDescEx.SetBase(InTree);
		FString DefaultValue;
		UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &AnimNodeDescEx, nullptr, nullptr, PPF_None, nullptr);
		if (Controller == nullptr || !Controller->SetPinDefaultValue(RunAnimNodeName + TEXT(".AnimNode"), DefaultValue, true, true, false, false))
		{
			return TEXT("Setting the AnimNode pin default failed");
		}

		if (!UAFTestsUtilities::AddLink(System, EventNodeName + TEXT(".ExecuteContext"), RunAnimNodeName + TEXT(".ExecuteContext")))
		{
			return TEXT("Linking the event to Run Anim Node failed");
		}

		if (InLayout.bWritesOutput)
		{
			TArray<UEdGraphPin*> WriteFromPins;
			UEdGraphNode* WriteNode = UAFTestsUtilities::AddUnitNode(ParentGraph,
				FRigUnit_UAFWriteSystemOutput::StaticStruct()->GetPathName(), WriteFromPins, FVector2f(600.0f, 0.0f));
			if (WriteNode == nullptr)
			{
				return TEXT("Write System Output node creation failed");
			}
			const FString WriteNodeName = WriteNode->GetFName().ToString();

			if (!UAFTestsUtilities::AddLink(System, RunAnimNodeName + TEXT(".ExecuteContext"), WriteNodeName + TEXT(".ExecuteContext"))
				|| !UAFTestsUtilities::AddLink(System, RunAnimNodeName + TEXT(".Result"), WriteNodeName + TEXT(".Value")))
			{
				return TEXT("Linking Write System Output failed");
			}
		}

		UUAFRigVMAssetLibrary::RecompileVM(System);

		OutSystem = System;
		return FString();
	}
}

// Reading what a compiled system does without running it: the tick groups it writes its output in
TEST_CLASS(FUAFSystemIntrospectionCQTests, "Animation.UAF.SystemIntrospection")
{
	TEST_METHOD(GetSystemOutputTickGroups_ReportsTheEventThatWritesOutput)
	{
		using namespace UE::UAF::Tests::SystemIntrospection;

		UUAFSystem* PrePhysicsSystem = nullptr;
		FString Error = BuildTestSystem(MakeTestTree(), { FRigUnit_AnimNextPrePhysicsEvent::StaticStruct(), true }, PrePhysicsSystem);
		ASSERT_THAT(AreEqual(FString(), Error));

		const TArray<ETickingGroup> PrePhysicsGroups = FUAFRigVMComponent::GetSystemOutputTickGroups(*PrePhysicsSystem);
		ASSERT_THAT(AreEqual(1, PrePhysicsGroups.Num()));
		ASSERT_THAT(IsTrue(PrePhysicsGroups[0] == TG_PrePhysics));

		// The tick group comes from the event the write is reached from, not from a default
		UUAFSystem* PostPhysicsSystem = nullptr;
		Error = BuildTestSystem(MakeTestTree(), { FRigUnit_AnimNextPostPhysicsEvent::StaticStruct(), true }, PostPhysicsSystem);
		ASSERT_THAT(AreEqual(FString(), Error));

		const TArray<ETickingGroup> PostPhysicsGroups = FUAFRigVMComponent::GetSystemOutputTickGroups(*PostPhysicsSystem);
		ASSERT_THAT(AreEqual(1, PostPhysicsGroups.Num()));
		ASSERT_THAT(IsTrue(PostPhysicsGroups[0] == TG_PostPhysics));
	}

	TEST_METHOD(GetSystemOutputTickGroups_ReportsNothingForASystemThatNeverWrites)
	{
		using namespace UE::UAF::Tests::SystemIntrospection;

		UUAFSystem* System = nullptr;
		const FString Error = BuildTestSystem(MakeTestTree(), { FRigUnit_AnimNextPrePhysicsEvent::StaticStruct(), false }, System);
		ASSERT_THAT(AreEqual(FString(), Error));

		ASSERT_THAT(AreEqual(0, FUAFRigVMComponent::GetSystemOutputTickGroups(*System).Num()));
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
