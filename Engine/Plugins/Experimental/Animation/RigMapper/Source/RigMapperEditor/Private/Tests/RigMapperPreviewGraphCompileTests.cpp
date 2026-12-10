// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "RigMapperDefinition.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraph.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Covers URigMapperDefinitionEditorGraph::ApplyToDefinition(TargetDefinition), added for the cross-rig
 * live preview (Chunk 3b) so it can compile the current, possibly-unsaved graph state into a transient
 * scratch definition without ever touching the definition the asset editor has open.
 *
 * The property this exists to guarantee - and the one the preview's correctness depends on - is that
 * the SAVED asset is never mutated by a call that targets a different object. Everything else about
 * this overload (feature-by-feature serialization) is already covered by whatever exercises the no-arg
 * ApplyToDefinition(); this test does not repeat that.
 */

namespace UE::RigMapper::CrossRig::Tests::GraphCompile
{
	static URigMapperDefinition* MakeWeightedSumDefinition()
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
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperPreviewGraphCompileTest,
	"RigMapper.CrossRig.PreviewGraphCompile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperPreviewGraphCompileTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::CrossRig::Tests::GraphCompile;

	URigMapperDefinition* Asset = MakeWeightedSumDefinition();

	URigMapperDefinitionEditorGraph* Graph = NewObject<URigMapperDefinitionEditorGraph>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	Graph->Initialize(Asset);
	Graph->RebuildGraph();

	// Take a snapshot of the asset's serialized state before touching anything, so a mutation can be
	// detected even if some later step happens to also produce feature-for-feature identical content.
	const FString AssetInputsBefore = FString::Join(Asset->Inputs, TEXT(","));
	const int32 AssetOutputsBefore = Asset->Outputs.Num();
	Asset->Outputs.Add(TEXT("Canary"), TEXT("SourceA"));
	const FString AssetOutputsSnapshot = Asset->Outputs.FindRef(TEXT("Canary"));

	URigMapperDefinition* Scratch = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);

	Graph->ApplyToDefinition(Scratch);

	// The asset must be byte-for-byte as this test left it - the whole point of the overload is that a
	// live preview compiling every few keystrokes must never be the thing that dirties the saved asset.
	TestEqual(TEXT("The asset's Inputs are untouched"), FString::Join(Asset->Inputs, TEXT(",")), AssetInputsBefore);
	TestEqual(TEXT("The asset's Outputs count is untouched"), Asset->Outputs.Num(), AssetOutputsBefore + 1);
	TestEqual(TEXT("The canary written directly onto the asset survives"), Asset->Outputs.FindRef(TEXT("Canary")), AssetOutputsSnapshot);

	// The scratch definition must actually have received the graph's content - this overload is not
	// merely "safe", it has to also be the same compile the no-arg version would have produced.
	TestEqual(TEXT("The scratch definition receives the graph's inputs"), Scratch->Inputs.Num(), 2);
	TestTrue(TEXT("The scratch definition has the first input"), Scratch->Inputs.Contains(TEXT("SourceA")));
	TestTrue(TEXT("The scratch definition has the second input"), Scratch->Inputs.Contains(TEXT("SourceB")));
	TestEqual(TEXT("The scratch definition receives the weighted sum feature"), Scratch->Features.WeightedSums.Num(), 1);
	TestTrue(TEXT("The scratch definition receives the output"), Scratch->Outputs.Contains(TEXT("TargetBlend")));

	// The canary must not have leaked into the scratch definition either: ApplyToDefinition(Target)
	// clears Target before writing, it does not merge with whatever the asset happens to also contain.
	TestFalse(TEXT("The scratch definition does not see the asset's separately-added canary"), Scratch->Outputs.Contains(TEXT("Canary")));

	// A second, independent scratch object must compile identically - this is the "no hidden state
	// carried on the graph between calls" guarantee RefreshFromGraph's reuse of one scratch object relies on.
	URigMapperDefinition* SecondScratch = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
	Graph->ApplyToDefinition(SecondScratch);
	TestEqual(TEXT("A second scratch compile matches the first"), SecondScratch->Inputs.Num(), Scratch->Inputs.Num());
	TestTrue(TEXT("A second scratch compile matches the first output"), SecondScratch->Outputs.Contains(TEXT("TargetBlend")));

	// A null target must be a no-op, not a crash - reachable in practice whenever RefreshFromGraph races
	// a definition being unloaded.
	Graph->ApplyToDefinition(nullptr);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
