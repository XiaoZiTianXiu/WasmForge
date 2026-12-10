// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigSequencerEditorLibrary.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/AllOf.h"
#include "Misc/AutomationTest.h"
#include "Tests/ControlRigEditorSequencerTestUtilities.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerTweenTest,
	"AI.ControlRigEditorSequencer.Tween",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerTweenTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;

	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}

	// The fixture's track starts with no keys. Key the control at frame 0 (where the fixture's local time starts,
	// so this key resolves as the "previous" key) and two seconds later (the "next" key), giving every
	// control-selection blend below a previous and a next key to interpolate between.
	const FFrameRate TickResolution = Fixture.Sequence->GetMovieScene()->GetTickResolution();
	UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName,
		FFrameNumber(0), FEulerTransform::Identity, EMovieSceneTimeUnit::TickResolution, true);
	UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName,
		TickResolution.AsFrameNumber(2.0), FEulerTransform::Identity, EMovieSceneTimeUnit::TickResolution, true);

	// Operations covered by the generic TControlRigTweenModel object-selection path, same as TweenControlRig: a selected Control Rig control is enough, no curve editor key selection needed
	const EAnimToolBlendOperation ControlSelectionOperations[] = {
		EAnimToolBlendOperation::ScaleFromNeighborLeft, EAnimToolBlendOperation::ScaleFromNeighborRight,
		EAnimToolBlendOperation::EasyEase, EAnimToolBlendOperation::BlendToTrajectory
	};
	// Operations that only blend a curve editor key selection, where selecting a Control Rig control is not enough
	const EAnimToolBlendOperation KeySelectionOnlyOperations[] = {
		EAnimToolBlendOperation::TimeOffset, EAnimToolBlendOperation::BlendToNoise, EAnimToolBlendOperation::BlendToWave
	};

	UControlRigSequencerEditorLibrary::SelectControlRigControls(Fixture.ControlRig, { Fixture.ControlName });
	TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, &ControlSelectionOperations]()
	{
		for (const EAnimToolBlendOperation Operation : ControlSelectionOperations)
		{
			const bool bBlended = UControlRigSequencerEditorLibrary::BlendValuesOnSelected(Fixture.Sequence.Get(), Operation, 0.5f);
			TestTrue(FString::Printf(TEXT("Operation %d blends the selected control"), static_cast<int32>(Operation)), bBlended);
		}
	});
	TestEqual(TEXT("Blending a selected control raises nothing for the control-selection operations"), Errors.Num(), 0);

	// A Control Rig control selection is the wrong kind of selection for the key-only operations, so it still raises
	Errors = CaptureScriptErrors([&Fixture, &KeySelectionOnlyOperations]()
	{
		for (const EAnimToolBlendOperation Operation : KeySelectionOnlyOperations)
		{
			UControlRigSequencerEditorLibrary::BlendValuesOnSelected(Fixture.Sequence.Get(), Operation, 0.5f);
		}
	});
	TestEqual(TEXT("Only a control selected still raises once per key-only operation"), Errors.Num(), static_cast<int32>(UE_ARRAY_COUNT(KeySelectionOnlyOperations)));
	TestTrue(TEXT("The key-only raise names why nothing was blended"), HasError(Errors, TEXT("Nothing was blended")));

	UControlRigSequencerEditorLibrary::SelectControlRigControls(Fixture.ControlRig, { Fixture.ControlName }, false, false);
	Errors = CaptureScriptErrors([&Fixture, &ControlSelectionOperations, &KeySelectionOnlyOperations]()
	{
		for (const EAnimToolBlendOperation Operation : ControlSelectionOperations)
		{
			UControlRigSequencerEditorLibrary::BlendValuesOnSelected(Fixture.Sequence.Get(), Operation, 0.5f);
		}
		for (const EAnimToolBlendOperation Operation : KeySelectionOnlyOperations)
		{
			UControlRigSequencerEditorLibrary::BlendValuesOnSelected(Fixture.Sequence.Get(), Operation, 0.5f);
		}
		UControlRigSequencerEditorLibrary::BlendValuesOnSelected(Fixture.Sequence.Get(), EAnimToolBlendOperation::BlendToMirror, 0.5f);
	});
	TestEqual(TEXT("Nothing selected raises once per new operation"), Errors.Num(), static_cast<int32>(UE_ARRAY_COUNT(ControlSelectionOperations) + UE_ARRAY_COUNT(KeySelectionOnlyOperations) + 1));
	TestTrue(TEXT("Every raise with nothing selected names why nothing was blended"),
		Algo::AllOf(Errors, [](const FString& Error) { return Error.Contains(TEXT("Nothing was blended")); }));

	// Not asserted: BlendToBuffer's own fallback blends every curve currently drawn in the curve editor when none is
	// selected, so whether it raises here depends on curve-editor visibility state this fixture doesn't control.
	// Still wrapped in CaptureScriptErrors so a raise is claimed instead of failing the test via an unclaimed error log.
	CaptureScriptErrors([&Fixture]()
	{
		UControlRigSequencerEditorLibrary::BlendValuesOnSelected(Fixture.Sequence.Get(), EAnimToolBlendOperation::BlendToBuffer, 0.5f);
	});

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
