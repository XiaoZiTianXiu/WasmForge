// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "ControlRig.h"
#include "CrossRig/RigMapperPosePairViewModel.h"
#include "RigMapperDefinition.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraph.h"
#include "RigMapperGraph/RigMapperDefinitionEditorGraphNode.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Covers the pose-pair view model's capture dispatch, dual-buffer isolation, mapped evaluation
 * through a live graph, mapped-stale flag, and live-rig discovery filter. Component / ControlRig
 * capture of real Face Boards needs live FortniteGame assets and belongs in the asset-backed editor
 * checklist, not this projectless suite.
 */

namespace UE::RigMapper::CrossRig::Tests::PosePair
{
	static URigMapperDefinition* MakeWeightedSumDefinition()
	{
		URigMapperDefinition* Definition = NewObject<URigMapperDefinition>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		Definition->Inputs.Add(TEXT("CTRL_C_brow"));

		FRigMapperWsFeature Sum(TEXT("BrowSum"));
		Sum.Inputs.Add(TEXT("CTRL_C_brow"), 2.0);
		Definition->Features.WeightedSums.Add(Sum);

		Definition->Outputs.Add(TEXT("CTRL_L_browRaise"), TEXT("BrowSum"));
		return Definition;
	}

	static URigMapperDefinitionEditorGraph* MakeGraph(URigMapperDefinition* InDefinition)
	{
		URigMapperDefinitionEditorGraph* Graph = NewObject<URigMapperDefinitionEditorGraph>((UObject*)GetTransientPackage(), NAME_None, RF_Transient);
		Graph->Initialize(InDefinition);
		Graph->RebuildGraph();
		return Graph;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperPosePairCaptureDispatchTest,
	"RigMapper.CrossRig.PosePairCaptureDispatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperPosePairCaptureDispatchTest::RunTest(const FString& Parameters)
{
	FRigMapperPosePairViewModel ViewModel;
	FString Error;

	// Failed capture leaves the corresponding buffer unchanged. The buffer must be non-empty for
	// that to be observable, so seed a value first: if any failure path accidentally Reset()s the
	// buffer, the seeded value vanishes and the test fails.
	ViewModel.SetSourceValueForTest(TEXT("CTRL_seeded"), 0.25);
	TestFalse(TEXT("A null component cannot fill the source buffer"),
		ViewModel.CaptureSourceFromComponent(nullptr, Error));
	TestTrue(TEXT("The null-component failure named a reason"), !Error.IsEmpty());
	TestNotNull(TEXT("A failed source capture left the seeded source value untouched"),
		ViewModel.GetLibrary().SourceBuffer.FindValue(TEXT("CTRL_seeded")));
	TestEqual(TEXT("The failed source capture added nothing"), ViewModel.GetLibrary().SourceBuffer.Values.Num(), 1);

	TestFalse(TEXT("A null sequence cannot fill the source buffer"),
		ViewModel.CaptureSourceFromAnimSequence(nullptr, 0.0f, Error));
	TestFalse(TEXT("A null ControlRig cannot fill the source buffer"),
		ViewModel.CaptureSourceFromControlRig(nullptr, Error));
	TestEqual(TEXT("The source buffer still holds only the seeded value"),
		ViewModel.GetLibrary().SourceBuffer.Values.Num(), 1);

	TestFalse(TEXT("A null component cannot fill the reference buffer"),
		ViewModel.CaptureReferenceFromComponent(nullptr, Error));
	TestTrue(TEXT("A failed reference capture left the reference buffer empty"),
		ViewModel.GetLibrary().TargetReferenceBuffer.IsEmpty());
	TestFalse(TEXT("A null sequence cannot fill the reference buffer"),
		ViewModel.CaptureReferenceFromAnimSequence(nullptr, 0.0f, Error));
	TestFalse(TEXT("A null ControlRig cannot fill the reference buffer"),
		ViewModel.CaptureReferenceFromControlRig(nullptr, Error));

	TestTrue(TEXT("The mapped buffer was never written by any of the capture paths"),
		ViewModel.GetLibrary().TargetMappedBuffer.IsEmpty());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperPosePairMappedIsolationTest,
	"RigMapper.CrossRig.PosePairMappedIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperPosePairMappedIsolationTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::CrossRig::Tests::PosePair;

	URigMapperDefinition* Definition = MakeWeightedSumDefinition();
	URigMapperDefinitionEditorGraph* Graph = MakeGraph(Definition);

	TSharedRef<FRigMapperPosePairViewModel> ViewModel = MakeShared<FRigMapperPosePairViewModel>();
	ViewModel->SetGraph(Graph);

	FString Error;
	TestFalse(TEXT("Evaluating mapped with an empty source buffer is rejected"),
		ViewModel->EvaluateMapped(Error));
	TestTrue(TEXT("The empty-source evaluation named a reason"), !Error.IsEmpty());
	TestTrue(TEXT("A rejected evaluation left the mapped buffer empty"),
		ViewModel->GetLibrary().TargetMappedBuffer.IsEmpty());

	ViewModel->SetSourceValueForTest(TEXT("CTRL_C_brow"), 0.4);

	TestTrue(TEXT("Evaluating mapped through the live graph succeeds"), ViewModel->EvaluateMapped(Error));
	TestFalse(TEXT("A successful evaluation is no longer stale"), ViewModel->IsMappedStale());

	const FRigMapperPoseValue* MappedBrow = ViewModel->GetLibrary().TargetMappedBuffer.FindValue(TEXT("CTRL_L_browRaise"));
	TestNotNull(TEXT("The mapped buffer holds the definition's output"), MappedBrow);
	if (MappedBrow)
	{
		TestEqual(TEXT("The weighted-sum doubled the captured source"), MappedBrow->Value, 0.8);
	}

	TestTrue(TEXT("Evaluating mapped never filled the reference buffer"),
		ViewModel->GetLibrary().TargetReferenceBuffer.IsEmpty());

	FString CommitError;
	TestFalse(TEXT("A mapped pose cannot satisfy the reference requirement of a commit"),
		ViewModel->CommitCurrentPair(TEXT("raise"), CommitError));
	TestEqual(TEXT("No pair was added from a mapped-only session"), ViewModel->GetLibrary().Pairs.Num(), 0);

	TSharedRef<FRigMapperPosePairViewModel> CaseJoin = MakeShared<FRigMapperPosePairViewModel>();
	CaseJoin->SetGraph(Graph);
	CaseJoin->SetSourceValueForTest(TEXT("ctrl_c_brow"), 0.4);
	TestTrue(TEXT("Coverage counts a case-only name difference as joined"),
		CaseJoin->GetCoverageSummary().Contains(TEXT("1/1 source names are definition inputs")));
	TestTrue(TEXT("A case-only source name still evaluates"), CaseJoin->EvaluateMapped(Error));
	CaseJoin->SetReferenceValueForTest(TEXT("ctrl_l_browraise"), 0.8);
	const TArray<TSharedPtr<FRigMapperPosePairViewModel::FDiffRow>> CaseRows = CaseJoin->BuildDiffRows();
	TestEqual(TEXT("A case-only reference/mapped pair is one diff row"), CaseRows.Num(), 1);
	if (CaseRows.Num() == 1 && CaseRows[0].IsValid())
	{
		TestTrue(TEXT("The joined row has a reference value"), CaseRows[0]->bHasReference);
		TestTrue(TEXT("The joined row has a mapped value"), CaseRows[0]->bHasMapped);
	}

	ViewModel->SetSourceValueForTest(TEXT("ctrl_c_brow"), 0.9);
	TestFalse(TEXT("Case-colliding source values with different measurements are rejected"),
		ViewModel->EvaluateMapped(Error));
	TestTrue(TEXT("The collision names a reason"), Error.Contains(TEXT("case")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperPosePairUnsetInputTest,
	"RigMapper.CrossRig.PosePairUnsetInput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperPosePairUnsetInputTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::CrossRig::Tests::PosePair;

	URigMapperDefinition* Definition = MakeWeightedSumDefinition();
	Definition->Inputs.Add(TEXT("CTRL_C_jaw"));
	FRigMapperWsFeature JawSum(TEXT("JawSum"));
	JawSum.Inputs.Add(TEXT("CTRL_C_jaw"), 1.0);
	Definition->Features.WeightedSums.Add(JawSum);
	Definition->Outputs.Add(TEXT("CTRL_C_jawOpen"), TEXT("JawSum"));

	URigMapperDefinitionEditorGraph* Graph = MakeGraph(Definition);
	TSharedRef<FRigMapperPosePairViewModel> ViewModel = MakeShared<FRigMapperPosePairViewModel>();
	ViewModel->SetGraph(Graph);

	ViewModel->SetSourceValueForTest(TEXT("CTRL_C_brow"), 0.5);

	FString Error;
	TestTrue(TEXT("Evaluating with one of two inputs missing still succeeds"), ViewModel->EvaluateMapped(Error));

	// Runtime WeightedSum: unset inputs contribute zero, the sum succeeds if ANY input evaluates.
	// The output that depends on the measured source is present; it is not 0 because of the missing jaw.
	const FRigMapperPoseValue* MappedBrow = ViewModel->GetLibrary().TargetMappedBuffer.FindValue(TEXT("CTRL_L_browRaise"));
	TestNotNull(TEXT("The measured source still produces its output"), MappedBrow);
	if (MappedBrow)
	{
		TestEqual(TEXT("The measured source is not zeroed by an unset sibling input"), MappedBrow->Value, 1.0);
	}

	// SourceBuffer proves the test never seeded the jaw. JawSum has no evaluated inputs, so the
	// runtime contract is that the feature fails and CTRL_C_jawOpen is absent - not present as 0.
	TestNull(TEXT("An unmeasured source name is not present as a 0 in the source buffer"),
		ViewModel->GetLibrary().SourceBuffer.FindValue(TEXT("CTRL_C_jaw")));
	TestNull(TEXT("A fully unmeasured weighted-sum produces no mapped output, not a 0"),
		ViewModel->GetLibrary().TargetMappedBuffer.FindValue(TEXT("CTRL_C_jawOpen")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperPosePairStaleFlagTest,
	"RigMapper.CrossRig.PosePairStaleFlag",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperPosePairStaleFlagTest::RunTest(const FString& Parameters)
{
	using namespace UE::RigMapper::CrossRig::Tests::PosePair;

	URigMapperDefinition* Definition = MakeWeightedSumDefinition();
	URigMapperDefinitionEditorGraph* Graph = MakeGraph(Definition);
	TSharedRef<FRigMapperPosePairViewModel> ViewModel = MakeShared<FRigMapperPosePairViewModel>();
	ViewModel->SetGraph(Graph);

	TestTrue(TEXT("A freshly graph-bound session starts stale"), ViewModel->IsMappedStale());

	ViewModel->SetSourceValueForTest(TEXT("CTRL_C_brow"), 0.4);
	FString Error;
	TestTrue(TEXT("A successful evaluation clears the stale flag"), ViewModel->EvaluateMapped(Error));
	TestFalse(TEXT("The stale flag is off after a successful evaluation"), ViewModel->IsMappedStale());

	ViewModel->NotifyGraphEdited();
	TestTrue(TEXT("A graph edit flips the stale flag without rewriting the mapped buffer"), ViewModel->IsMappedStale());
	TestNotNull(TEXT("The previous mapped pose survives the stale-flag flip"),
		ViewModel->GetLibrary().TargetMappedBuffer.FindValue(TEXT("CTRL_L_browRaise")));

	TestTrue(TEXT("Coverage joins the captured source to the definition input"),
		ViewModel->GetCoverageSummary().Contains(TEXT("1/1 source names are definition inputs")));
	URigMapperDefinitionEditorGraphNode* Input = Graph->FindFeatureNodeByName(TEXT("CTRL_C_brow"));
	if (TestNotNull(TEXT("The input node exists"), Input))
	{
		// No NotifyGraphEdited: the cached summary must still follow the live graph.
		Input->SetupNode(TEXT("CTRL_C_other"), ERigMapperFeatureType::Input);
		TestTrue(TEXT("Coverage follows a graph edit the host never reported"),
			ViewModel->GetCoverageSummary().Contains(TEXT("0/1 source names are definition inputs")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FRigMapperPosePairLiveRigFilterTest,
	"RigMapper.CrossRig.PosePairLiveRigFilter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRigMapperPosePairLiveRigFilterTest::RunTest(const FString& Parameters)
{
	TArray<TSharedPtr<FRigMapperPosePairViewModel::FLiveRigEntry>> Entries;
	FRigMapperPosePairViewModel::GetLiveControlRigs(Entries);

	for (const TSharedPtr<FRigMapperPosePairViewModel::FLiveRigEntry>& Entry : Entries)
	{
		TestTrue(TEXT("Every discovered entry is non-null"), Entry.IsValid());
		if (!Entry.IsValid())
		{
			continue;
		}
		const UControlRig* Rig = Entry->Rig.Get();
		TestNotNull(TEXT("Every discovered entry points at a live ControlRig"), Rig);
		if (Rig)
		{
			TestFalse(TEXT("A CDO is never offered as a capture target"),
				Rig->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject));
			TestNotNull(TEXT("A discovered ControlRig has a hierarchy to capture from"), Rig->GetHierarchy());
			TestTrue(TEXT("A discovered ControlRig has a human-readable label"), !Entry->Label.IsEmpty());
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
