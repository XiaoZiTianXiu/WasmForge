// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "RigMapperDefinition.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraph.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraphNode.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Covers URigMapperDefinitionEditorGraph::SyncGraphFromDefinition, which runs when the asset editor
 * opens (or a delegate fires) and the definition was changed outside the graph (bake, JSON import)
 * since the graph was last built or applied.
 *
 * The properties that matter:
 *  - a definition entry that was removed loses its node,
 *  - an entry that was added gains a node, wired to its feature,
 *  - changed features come back with their new parameters and connections,
 *  - the sync is a full rebuild of the graph (the definition is the ground truth),
 *  - and a call with no content change is a true no-op (content-hash gated, no pin churn).
 */

namespace UE::RigMapper::EditorGraph::Tests::GraphSync
{
	static URigMapperDefinition* MakeSyncDefinition()
	{
		URigMapperDefinition* Definition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		Definition->Inputs.Add(TEXT("SourceA"));
		Definition->Inputs.Add(TEXT("SourceB"));

		FRigMapperWsFeature Blend(TEXT("Blend"));
		Blend.Inputs.Add(TEXT("SourceA"), 0.5);
		Blend.Inputs.Add(TEXT("SourceB"), 0.25);
		Definition->Features.WeightedSums.Add(Blend);

		Definition->Outputs.Add(TEXT("TargetBlend"), TEXT("Blend"));

		return Definition;
	}

	static TArray<FString> GetLinkedInputNodeNames(const URigMapperDefinitionEditorGraphNode* InNode)
	{
		TArray<FString> OutNames;
		for (const UEdGraphPin* Pin : InNode->GetInputPins())
		{
			if (Pin->LinkedTo.Num() > 0)
			{
				if (const URigMapperDefinitionEditorGraphNode* LinkedNode = Cast<URigMapperDefinitionEditorGraphNode>(Pin->LinkedTo[0]->GetOwningNode()))
				{
					OutNames.Add(LinkedNode->NodeName);
				}
			}
		}
		return OutNames;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperDefinitionGraphSyncTest,
	"RigMapper.EditorGraph.SyncGraphFromDefinition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperDefinitionGraphSyncTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::GraphSync;

	URigMapperDefinition* Definition = MakeSyncDefinition();

	URigMapperDefinitionEditorGraph* Graph = NewObject<URigMapperDefinitionEditorGraph>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	Graph->Initialize(Definition);
	Graph->RebuildGraph();

	URigMapperDefinitionEditorGraphNode* BlendNode = Graph->FindFeatureNodeByName(TEXT("Blend"));
	if (!TestNotNull(TEXT("The blend node exists after the initial build"), BlendNode))
	{
		return false;
	}
	UEdGraphPin* FirstInputPin = BlendNode->GetInputPins()[0];

	// A sync with unchanged content must be gated by the content hash and do nothing at all -
	// observable as pin object identity, since a rebuild recreates the pins.
	Graph->SyncGraphFromDefinition();
	TestTrue(TEXT("A no-change sync keeps the existing pins"), BlendNode->GetInputPins()[0] == FirstInputPin);

	// The JSON content omits a disabled bound and exported text keeps six fractional digits, so only a value
	// comparison sees this change.
	Definition->Features.WeightedSums[0].Range.LowerBound = 1.0000001;
	Graph->SyncGraphFromDefinition();
	const double ChangedBound = 1.0000004;
	Definition->Features.WeightedSums[0].Range.LowerBound = ChangedBound;
	Graph->SyncGraphFromDefinition();
	URigMapperDefinitionEditorGraphNode_WeightedSum* ResyncedBlend =
		Cast<URigMapperDefinitionEditorGraphNode_WeightedSum>(Graph->FindFeatureNodeByName(TEXT("Blend")));
	if (!TestNotNull(TEXT("The blend node exists after a disabled bound change"), ResyncedBlend))
	{
		return false;
	}
	// Exact, as TestEqual's tolerance would hide the difference.
	TestTrue(TEXT("A small disabled bound change reaches the graph"), ResyncedBlend->Range.LowerBound == ChangedBound);
	BlendNode = ResyncedBlend;

	// A graph saved before the state hash existed adopts the definition it is opened with as that baseline.
	if (FUInt32Property* StateHash = FindFProperty<FUInt32Property>(Graph->GetClass(), TEXT("SyncedDefinitionStateHash"));
		TestNotNull(TEXT("The graph records a state hash"), StateHash))
	{
		StateHash->SetPropertyValue_InContainer(Graph, 0);
		Graph->Initialize(Definition);
		const double LegacyChangedBound = 1.0000007;
		Definition->Features.WeightedSums[0].Range.LowerBound = LegacyChangedBound;
		Graph->SyncGraphFromDefinition();
		const URigMapperDefinitionEditorGraphNode_WeightedSum* LegacyBlend =
			Cast<URigMapperDefinitionEditorGraphNode_WeightedSum>(Graph->FindFeatureNodeByName(TEXT("Blend")));
		TestTrue(TEXT("A legacy graph sees a later disabled bound change"), LegacyBlend && LegacyBlend->Range.LowerBound == LegacyChangedBound);
		BlendNode = Graph->FindFeatureNodeByName(TEXT("Blend"));
	}

	// Mutate the definition the way a bake would: reroute the weighted sum to a new input, drop the
	// old input entirely, drop the old output, and add a new SDK feature with its own output.
	Definition->Features.WeightedSums[0].Inputs.Reset();
	Definition->Features.WeightedSums[0].Inputs.Add(TEXT("SourceA"), 0.75);
	Definition->Features.WeightedSums[0].Inputs.Add(TEXT("SourceC"), 0.5);
	Definition->Inputs.Remove(TEXT("SourceB"));
	Definition->Inputs.Add(TEXT("SourceC"));
	Definition->Outputs.Remove(TEXT("TargetBlend"));

	FRigMapperSdkFeature Remap(TEXT("Remap"));
	Remap.Input = TEXT("SourceC");
	Remap.Keys.Add(FRigMapperSdkKey());
	Remap.Keys.Add(FRigMapperSdkKey());
	Remap.Keys[0].In = 0.0; Remap.Keys[0].Out = 0.0;
	Remap.Keys[1].In = 1.0; Remap.Keys[1].Out = 1.0;
	Definition->Features.SDKs.Add(Remap);
	Definition->Outputs.Add(TEXT("TargetRemap"), TEXT("Remap"));

	Graph->SyncGraphFromDefinition();

	// The sync is a full rebuild: the pre-sync node objects are gone, not patched.
	URigMapperDefinitionEditorGraphNode* BlendAfter = Graph->FindFeatureNodeByName(TEXT("Blend"));
	if (!TestNotNull(TEXT("The blend node exists after the resync"), BlendAfter))
	{
		return false;
	}
	TestTrue(TEXT("A resync rebuilds the graph from scratch"), BlendAfter != BlendNode);

	// Removed entries lose their nodes.
	TestNull(TEXT("The dropped input loses its node"), Graph->FindFeatureNodeByName(TEXT("SourceB")));
	TestNull(TEXT("The dropped output loses its node"), Graph->FindOutputNodeByName(TEXT("TargetBlend")));

	// Added entries gain nodes.
	TestNotNull(TEXT("The new input gains a node"), Graph->FindFeatureNodeByName(TEXT("SourceC")));
	TestNotNull(TEXT("The new output gains a node"), Graph->FindOutputNodeByName(TEXT("TargetRemap")));
	TestNotNull(TEXT("The new SDK feature gains a node"), Graph->FindFeatureNodeByName(TEXT("Remap")));

	// Changed features come back with their new parameters and connections.
	const URigMapperDefinitionEditorGraphNode_WeightedSum* WsNode = Cast<URigMapperDefinitionEditorGraphNode_WeightedSum>(BlendAfter);
	if (!TestNotNull(TEXT("The rebuilt node is still a weighted sum node"), WsNode))
	{
		return false;
	}
	TestEqual(TEXT("The rebuilt node has the new weights"), WsNode->WeightedInputs.Num(), 2);

	const TArray<FString> BlendLinkedInputs = GetLinkedInputNodeNames(BlendAfter);
	TestEqual(TEXT("The rebuilt node has two linked inputs"), BlendLinkedInputs.Num(), 2);
	TestTrue(TEXT("The rebuilt node is linked to the kept input"), BlendLinkedInputs.Contains(TEXT("SourceA")));
	TestTrue(TEXT("The rebuilt node is linked to the new input"), BlendLinkedInputs.Contains(TEXT("SourceC")));
	TestFalse(TEXT("The rebuilt node is no longer linked to the dropped input"), BlendLinkedInputs.Contains(TEXT("SourceB")));

	// The new output is wired to the new feature.
	URigMapperDefinitionEditorGraphNode* TargetRemapNode = Graph->FindOutputNodeByName(TEXT("TargetRemap"));
	if (!TestNotNull(TEXT("The new output node exists"), TargetRemapNode))
	{
		return false;
	}
	const TArray<FString> OutputLinkedInputs = GetLinkedInputNodeNames(TargetRemapNode);
	TestTrue(TEXT("The new output is linked to the new feature"), OutputLinkedInputs.Contains(TEXT("Remap")));

	// A second sync after the resync must again be a no-op.
	FirstInputPin = BlendAfter->GetInputPins()[0];
	Graph->SyncGraphFromDefinition();
	TestTrue(TEXT("A second sync keeps the resynced pins"), BlendAfter->GetInputPins()[0] == FirstInputPin);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperDefinitionGraphAppliedDroppedPinStateTest,
	"RigMapper.EditorGraph.AppliedDroppedPinState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperDefinitionGraphAppliedDroppedPinStateTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::GraphSync;

	URigMapperDefinition* Definition = MakeSyncDefinition();
	URigMapperDefinitionEditorGraph* Graph = NewObject<URigMapperDefinitionEditorGraph>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	Graph->Initialize(Definition);
	Graph->RebuildGraph();
	URigMapperDefinitionEditorGraphNode_WeightedSum* BlendNode =
		Cast<URigMapperDefinitionEditorGraphNode_WeightedSum>(Graph->FindFeatureNodeByName(TEXT("Blend")));
	if (!TestNotNull(TEXT("The blend node exists"), BlendNode))
	{
		return false;
	}

	// An unnamed input compiles to nothing, so only the graph holds it.
	BlendNode->WeightedInputs.Add(FRigMapperWsInput(FString(), 1.0));
	Graph->MarkDefinitionOutOfSync();
	Graph->RecomputeDefinitionOutOfSync();
	TestTrue(TEXT("A new unnamed input is unapplied work"), Graph->IsDefinitionOutOfSync());

	Graph->ApplyToDefinition();
	TestFalse(TEXT("Applying the graph syncs it"), Graph->IsDefinitionOutOfSync());
	// An edit and its reversal, as undo leaves them: the graph is back at what was applied.
	Graph->MarkDefinitionOutOfSync();
	Graph->RecomputeDefinitionOutOfSync();
	TestFalse(TEXT("An applied unnamed input is not unapplied work"), Graph->IsDefinitionOutOfSync());

	// As undo restores it: the pin state changes while the nontransactional flag stays clear.
	BlendNode->WeightedInputs.Last().Weight = 3.0;
	Graph->RecomputeDefinitionOutOfSync();
	TestTrue(TEXT("A restored unnamed input weight is unapplied work"), Graph->IsDefinitionOutOfSync());
	BlendNode->WeightedInputs.Last().Weight = 1.0;
	Graph->RecomputeDefinitionOutOfSync();
	TestFalse(TEXT("The applied weight restored is not unapplied work"), Graph->IsDefinitionOutOfSync());

	// Removing the applied unnamed input, then restoring it as undo would, must not lose the applied baseline.
	const FRigMapperWsInput Unnamed = BlendNode->WeightedInputs.Pop();
	Graph->RecomputeDefinitionOutOfSync();
	TestTrue(TEXT("Removing an applied unnamed input is unapplied work"), Graph->IsDefinitionOutOfSync());
	BlendNode->WeightedInputs.Add(Unnamed);
	Graph->RecomputeDefinitionOutOfSync();
	TestFalse(TEXT("Restoring the removed unnamed input is not unapplied work"), Graph->IsDefinitionOutOfSync());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperDefinitionGraphMatchingDroppedPinEditsTest,
	"RigMapper.EditorGraph.MatchingDroppedPinEdits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperDefinitionGraphMatchingDroppedPinEditsTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::EditorGraph::Tests::GraphSync;

	URigMapperDefinition* Definition = MakeSyncDefinition();
	FRigMapperWsFeature SecondBlend(TEXT("SecondBlend"));
	SecondBlend.Inputs.Add(TEXT("SourceA"), 0.5);
	Definition->Features.WeightedSums.Add(SecondBlend);
	Definition->Outputs.Add(TEXT("TargetSecondBlend"), TEXT("SecondBlend"));
	URigMapperDefinitionEditorGraph* Graph = NewObject<URigMapperDefinitionEditorGraph>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	Graph->Initialize(Definition);
	Graph->RebuildGraph();
	TArray<URigMapperDefinitionEditorGraphNode_WeightedSum*> BlendNodes;
	for (const TCHAR* Name : { TEXT("Blend"), TEXT("SecondBlend") })
	{
		URigMapperDefinitionEditorGraphNode_WeightedSum* BlendNode =
			Cast<URigMapperDefinitionEditorGraphNode_WeightedSum>(Graph->FindFeatureNodeByName(Name));
		if (!TestNotNull(TEXT("The blend node exists"), BlendNode))
		{
			return false;
		}
		BlendNode->WeightedInputs.Add(FRigMapperWsInput(FString(), 1.0));
		BlendNodes.Add(BlendNode);
	}
	Graph->ApplyToDefinition();
	TestFalse(TEXT("Applying the graph syncs it"), Graph->IsDefinitionOutOfSync());

	// The same edit on both nodes, as undo would restore it: the flag stays clear, so only the baseline can tell.
	for (URigMapperDefinitionEditorGraphNode_WeightedSum* BlendNode : BlendNodes)
	{
		BlendNode->WeightedInputs.Last().Weight = 2.0;
	}
	Graph->RecomputeDefinitionOutOfSync();
	TestTrue(TEXT("Matching edits to two nodes' unnamed inputs are unapplied work"), Graph->IsDefinitionOutOfSync());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
