// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigSequencerEditorLibrary.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Rigs/RigHierarchy.h"
#include "Tests/ControlRigEditorSequencerTestUtilities.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerSpacesTest,
	"AI.ControlRigEditorSequencer.Spaces",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerSpacesTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}

	// Uses a parented control for the space keys.
	const FName SpaceControl = Fixture.ParentedControlName;
	if (SpaceControl == NAME_None)
	{
		AddWarning(TEXT("The fixture rig has no parented EulerTransform control; space key tests skipped"));
		return true;
	}

	TArray<FString> Errors = CaptureScriptErrors([&Fixture, SpaceControl]()
	{
		UControlRigSequencerEditorLibrary::BakeControlRigSpace(Fixture.Sequence.Get(), Fixture.ControlRig, { SpaceControl }, FRigSpacePickerBakeSettings());
	});
	TestTrue(TEXT("Baking a control without a space channel raises"), IsSingleError(Errors, TEXT("Controls have no space channel")));

	Errors = CaptureScriptErrors([this, &Fixture, SpaceControl]()
	{
		TestTrue(TEXT("Keying world space succeeds"), UControlRigSequencerEditorLibrary::SetControlRigSpace(Fixture.Sequence.Get(), Fixture.ControlRig,
			SpaceControl, UControlRigSequencerEditorLibrary::GetWorldSpaceReferenceKey(), FFrameNumber(10)));
		TestNotNull(TEXT("The control now has a space channel"), UControlRigSequencerEditorLibrary::GetSpaceChannel(Fixture.Sequence.Get(),
			Fixture.ControlRig, SpaceControl, false));
		TestTrue(TEXT("Moving the space key succeeds"), UControlRigSequencerEditorLibrary::MoveControlRigSpace(Fixture.Sequence.Get(), Fixture.ControlRig,
			SpaceControl, FFrameNumber(10), FFrameNumber(12)));
		TestTrue(TEXT("Deleting the moved space key succeeds"), UControlRigSequencerEditorLibrary::DeleteControlRigSpace(Fixture.Sequence.Get(), Fixture.ControlRig,
			SpaceControl, FFrameNumber(12)));
	});
	TestEqual(TEXT("Space success paths raise nothing"), Errors.Num(), 0);

	Errors = CaptureScriptErrors([&Fixture, SpaceControl]()
	{
		UControlRigSequencerEditorLibrary::DeleteControlRigSpace(Fixture.Sequence.Get(), Fixture.ControlRig, SpaceControl, FFrameNumber(40));
	});
	TestTrue(TEXT("Deleting where there is no space key raises"), IsSingleError(Errors, TEXT("No space key exists at that time")));

	Errors = CaptureScriptErrors([&Fixture]()
	{
		UControlRigSequencerEditorLibrary::SetControlRigSpace(Fixture.Sequence.Get(), Fixture.ControlRig, TEXT("NoSuchControl"),
			UControlRigSequencerEditorLibrary::GetWorldSpaceReferenceKey(), FFrameNumber(10));
	});
	TestTrue(TEXT("Keying a space on an unknown control raises"), IsSingleError(Errors, TEXT("Control 'NoSuchControl' does not exist")));

	Errors = CaptureScriptErrors([&Fixture]()
	{
		UControlRigSequencerEditorLibrary::SpaceCompensate(nullptr, FFrameNumber(0));
	});
	TestTrue(TEXT("Compensating a null rig raises"), IsSingleError(Errors, TEXT("SpaceCompensate: The Control Rig is null")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerWorldTransformsTest,
	"AI.ControlRigEditorSequencer.WorldTransforms",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerWorldTransformsTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}

	TArray<FString> Errors = CaptureScriptErrors([this, &Fixture]()
	{
		const TArray<FTransform> Transforms = UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(Fixture.Sequence.Get(), Fixture.ControlRig,
			Fixture.ControlName, { FFrameNumber(0), FFrameNumber(5) });
		TestEqual(TEXT("One world transform per frame"), Transforms.Num(), 2);
		const FTransform ActorTransform = UControlRigSequencerEditorLibrary::GetActorWorldTransform(Fixture.Sequence.Get(), Fixture.Actor.Get(), FFrameNumber(0));
		TestTrue(TEXT("Actor world transform matches the spawned actor"), ActorTransform.GetLocation().Equals(Fixture.Actor->GetActorLocation(), 0.01));
	});
	TestEqual(TEXT("World transform success paths raise nothing"), Errors.Num(), 0);

	Errors = CaptureScriptErrors([&Fixture]()
	{
		UControlRigSequencerEditorLibrary::SetControlRigWorldTransforms(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName,
			{ FFrameNumber(1) }, { FTransform::Identity, FTransform::Identity });
	});
	TestTrue(TEXT("Mismatched frames and world transforms raise"), IsSingleError(Errors, TEXT("the counts must match")));

	Errors = CaptureScriptErrors([&Fixture]()
	{
		UControlRigSequencerEditorLibrary::GetActorWorldTransform(Fixture.Sequence.Get(), nullptr, FFrameNumber(0));
	});
	TestTrue(TEXT("A null actor raises"), IsSingleError(Errors, TEXT("GetActorWorldTransforms: The actor is null")));

	Errors = CaptureScriptErrors([&Fixture]()
	{
		UControlRigSequencerEditorLibrary::GetControlRigWorldTransform(nullptr, Fixture.ControlRig, Fixture.ControlName, FFrameNumber(0));
	});
	TestTrue(TEXT("A null sequence raises"), IsSingleError(Errors, TEXT("GetControlRigWorldTransforms: The level sequence is null")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
