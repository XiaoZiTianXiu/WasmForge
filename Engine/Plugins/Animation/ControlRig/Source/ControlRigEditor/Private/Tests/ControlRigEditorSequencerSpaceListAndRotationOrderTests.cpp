// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigSequencerEditorLibrary.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Algo/Reverse.h"
#include "ISequencer.h"
#include "Misc/AutomationTest.h"
#include "Rigs/RigHierarchy.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Tests/ControlRigEditorSequencerTestUtilities.h"

namespace UE::ControlRigEditor::Tests::SpaceListAndRotationOrder
{
	bool IsNearlyEqual(const FTransform& InA, const FTransform& InB)
	{
		return InA.GetLocation().Equals(InB.GetLocation(), 0.1) && InA.GetRotation().Equals(InB.GetRotation(), 1.e-3) && InA.GetScale3D().Equals(InB.GetScale3D(), 1.e-3);
	}

	FString Describe(const TArray<FRigElementKey>& InSpaces)
	{
		return FString::JoinBy(InSpaces, TEXT(", "), [](const FRigElementKey& InSpace) { return InSpace.ToString(); });
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerAvailableSpacesTest,
	"AI.ControlRigEditorSequencer.AvailableSpaces",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerAvailableSpacesTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::SpaceListAndRotationOrder;
	const TPair<USkeletalMesh*, UObject*> MeshAndRig = LoadMannequinMeshAndRig();
	if (!MeshAndRig.Key)
	{
		AddWarning(TEXT("No Mannequin mesh and Control Rig pair loads; skipping"));
		return true;
	}
	FControlRigSequenceFixture Fixture(MeshAndRig.Key, FControlRigAssetStrongReference(MeshAndRig.Value));
	if (!TestTrue(TEXT("Fixture is open with the Mannequin Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	UControlRig* ControlRig = Fixture.ControlRig;
	const FName Control(TEXT("hand_l_fk_ctrl"));
	const FRigElementKey Head(TEXT("head_ctrl"), ERigElementType::Control);
	const FRigElementKey Neck(TEXT("neck_01_ctrl"), ERigElementType::Control);
	if (!ControlRig->FindControl(Control) || !ControlRig->FindControl(Head.Name) || !ControlRig->FindControl(Neck.Name))
	{
		AddWarning(FString::Printf(TEXT("%s has no %s, %s or %s; skipping"), *GetNameSafe(MeshAndRig.Value), *Control.ToString(), *Head.Name.ToString(), *Neck.Name.ToString()));
		return true;
	}

	TArray<FString> Errors = CaptureScriptErrors([this, ControlRig, Control, &Head, &Neck]()
	{
		const TArray<FRigElementKey> Initial = UControlRigSequencerEditorLibrary::GetControlRigAvailableSpaces(ControlRig, Control);
		for (const FRigElementKey& Space : { Head, Neck })
		{
			if (Initial.Contains(Space))
			{
				UControlRigSequencerEditorLibrary::RemoveControlRigAvailableSpace(ControlRig, Control, Space);
			}
		}
		const TArray<FRigElementKey> Start = UControlRigSequencerEditorLibrary::GetControlRigAvailableSpaces(ControlRig, Control);

		// Add appends to the list, once.
		TestTrue(TEXT("Adding the head space succeeds"), UControlRigSequencerEditorLibrary::AddControlRigAvailableSpace(ControlRig, Control, Head));
		TestFalse(TEXT("Adding the head space again adds nothing"), UControlRigSequencerEditorLibrary::AddControlRigAvailableSpace(ControlRig, Control, Head));
		TestTrue(TEXT("Adding the neck space succeeds"), UControlRigSequencerEditorLibrary::AddControlRigAvailableSpace(ControlRig, Control, Neck));
		TArray<FRigElementKey> Expected = Start;
		Expected.Add(Head);
		Expected.Add(Neck);
		TArray<FRigElementKey> Listed = UControlRigSequencerEditorLibrary::GetControlRigAvailableSpaces(ControlRig, Control);
		if (!TestTrue(TEXT("Added spaces are listed last, in the order added"), Listed == Expected))
		{
			AddInfo(FString::Printf(TEXT("Expected [%s], listed [%s]"), *Describe(Expected), *Describe(Listed)));
		}

		// Reordering sets the list order.
		Algo::Reverse(Expected);
		UControlRigSequencerEditorLibrary::SetControlRigAvailableSpacesOrder(ControlRig, Control, Expected);
		Listed = UControlRigSequencerEditorLibrary::GetControlRigAvailableSpaces(ControlRig, Control);
		if (!TestTrue(TEXT("Reordering sets the listed order"), Listed == Expected))
		{
			AddInfo(FString::Printf(TEXT("Expected [%s], listed [%s]"), *Describe(Expected), *Describe(Listed)));
		}

		// Remove takes a space off the list, once.
		TestTrue(TEXT("Removing the head space succeeds"), UControlRigSequencerEditorLibrary::RemoveControlRigAvailableSpace(ControlRig, Control, Head));
		TestFalse(TEXT("Removing the head space again removes nothing"), UControlRigSequencerEditorLibrary::RemoveControlRigAvailableSpace(ControlRig, Control, Head));
		TestFalse(TEXT("The removed space is not listed"), UControlRigSequencerEditorLibrary::GetControlRigAvailableSpaces(ControlRig, Control).Contains(Head));

		// A space the rig asset lists can be removed for this instance and added back.
		if (!Start.IsEmpty())
		{
			const FRigElementKey AssetSpace = Start[0];
			TestTrue(TEXT("Removing a space the rig lists succeeds"), UControlRigSequencerEditorLibrary::RemoveControlRigAvailableSpace(ControlRig, Control, AssetSpace));
			TestFalse(TEXT("The removed rig space is not listed"), UControlRigSequencerEditorLibrary::GetControlRigAvailableSpaces(ControlRig, Control).Contains(AssetSpace));
			TestTrue(TEXT("Adding the rig space back succeeds"), UControlRigSequencerEditorLibrary::AddControlRigAvailableSpace(ControlRig, Control, AssetSpace));
			TestTrue(TEXT("The rig space is listed again"), UControlRigSequencerEditorLibrary::GetControlRigAvailableSpaces(ControlRig, Control).Contains(AssetSpace));
		}
	});
	if (!TestEqual(TEXT("Available space edits raise nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}

	const FRigElementKey DefaultParent = ControlRig->GetHierarchy()->GetDefaultParent(FRigElementKey(Control, ERigElementType::Control));
	for (const FRigElementKey& Space : { URigHierarchy::GetDefaultParentKey(), URigHierarchy::GetWorldSpaceReferenceKey(), DefaultParent })
	{
		Errors = CaptureScriptErrors([ControlRig, Control, &Space]() { UControlRigSequencerEditorLibrary::AddControlRigAvailableSpace(ControlRig, Control, Space); });
		TestTrue(FString::Printf(TEXT("Adding %s raises"), *Space.ToString()), IsSingleError(Errors, TEXT("is always listed")));
	}
	Errors = CaptureScriptErrors([ControlRig, Control]()
	{
		UControlRigSequencerEditorLibrary::AddControlRigAvailableSpace(ControlRig, Control, FRigElementKey(TEXT("no_such_ctrl"), ERigElementType::Control));
	});
	TestTrue(TEXT("Adding a space that does not exist raises"), IsSingleError(Errors, TEXT("does not exist in Control Rig")));
	Errors = CaptureScriptErrors([ControlRig, Control]()
	{
		TArray<FRigElementKey> Partial = UControlRigSequencerEditorLibrary::GetControlRigAvailableSpaces(ControlRig, Control);
		if (!Partial.IsEmpty())
		{
			Partial.Pop();
		}
		Partial.Add(FRigElementKey(TEXT("no_such_ctrl"), ERigElementType::Control));
		UControlRigSequencerEditorLibrary::SetControlRigAvailableSpacesOrder(ControlRig, Control, Partial);
	});
	TestTrue(TEXT("Reordering to other spaces raises"), IsSingleError(Errors, TEXT("must be the control's listed spaces")));
	Errors = CaptureScriptErrors([Control]() { UControlRigSequencerEditorLibrary::GetControlRigAvailableSpaces(nullptr, Control); });
	TestTrue(TEXT("A null Control Rig raises"), IsSingleError(Errors, TEXT("GetControlRigAvailableSpaces: The Control Rig is null")));

	// A control without rotation has no rotation order.
	FName NoRotationControl = NAME_None;
	for (FRigControlElement* Element : ControlRig->GetAvailableControls())
	{
		const ERigControlType ControlType = ControlRig->GetHierarchy()->GetControlSettingsTopology(Element).ControlType;
		if (ControlType != ERigControlType::Rotator && ControlType != ERigControlType::EulerTransform && ControlType != ERigControlType::Transform
			&& ControlType != ERigControlType::TransformNoScale)
		{
			NoRotationControl = Element->GetFName();
			break;
		}
	}
	if (NoRotationControl != NAME_None)
	{
		Errors = CaptureScriptErrors([&Fixture, ControlRig, NoRotationControl]() { UControlRigSequencerEditorLibrary::GetControlRigRotationOrder(Fixture.Sequence.Get(), ControlRig, NoRotationControl); });
		TestTrue(TEXT("The rotation order of a control without rotation raises"),
			IsSingleError(Errors, *FString::Printf(TEXT("Control '%s' has no rotation"), *NoRotationControl.ToString())));
	}
	else
	{
		AddInfo(FString::Printf(TEXT("%s has no control without rotation; that rotation order raise is not covered"), *GetNameSafe(MeshAndRig.Value)));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerRotationOrderTest,
	"AI.ControlRigEditorSequencer.RotationOrder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerRotationOrderTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::SpaceListAndRotationOrder;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	ULevelSequence* Sequence = Fixture.Sequence.Get();
	UControlRig* ControlRig = Fixture.ControlRig;
	const UMovieSceneControlRigParameterTrack* Track = Fixture.Track;
	const FName Control = Fixture.ControlName;
	const TArray<FFrameNumber> Frames = { FFrameNumber(0), FFrameNumber(10) };

	TArray<FString> Errors = CaptureScriptErrors([this, Sequence, ControlRig, Track, Control, &Frames]()
	{
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Sequence, ControlRig, Control, Frames[0],
			FEulerTransform(FVector(5.0, -3.0, 2.0), FRotator(30.0, 50.0, 10.0), FVector::OneVector));
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Sequence, ControlRig, Control, Frames[1],
			FEulerTransform(FVector(-4.0, 6.0, 1.0), FRotator(60.0, 80.0, -20.0), FVector::OneVector));
		const TArray<FTransform> WorldBefore = UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(Sequence, ControlRig, Control, Frames);
		const auto ExpectRotationsHold = [this, Sequence, ControlRig, Control, &Frames, &WorldBefore](const TCHAR* InStep)
		{
			const TArray<FTransform> World = UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(Sequence, ControlRig, Control, Frames);
			for (int32 Index = 0; Index < Frames.Num() && World.IsValidIndex(Index) && WorldBefore.IsValidIndex(Index); ++Index)
			{
				if (!TestTrue(FString::Printf(TEXT("%s keeps the world transform at frame %d"), InStep, Frames[Index].Value), IsNearlyEqual(World[Index], WorldBefore[Index])))
				{
					AddInfo(FString::Printf(TEXT("%s expected %s, got %s"), InStep, *WorldBefore[Index].ToString(), *World[Index].ToString()));
				}
			}
		};

		FControlRigRotationOrder RotationOrder = UControlRigSequencerEditorLibrary::GetControlRigRotationOrder(Sequence, ControlRig, Control);
		TestFalse(TEXT("The control starts without an override"), RotationOrder.bHasOverride);
		const TOptional<EEulerRotationOrder> Authored = Track->GetControlRotationOrderAssetDefault(Control);
		const auto HasAuthoredOrder = [&Authored](const FControlRigRotationOrder& InRotationOrder)
		{
			return InRotationOrder.bHasAuthoredOrder == Authored.IsSet() && (!Authored.IsSet() || InRotationOrder.AuthoredOrder == Authored.GetValue());
		};
		TestTrue(TEXT("The authored order is the rig's"), HasAuthoredOrder(RotationOrder));

		UControlRigSequencerEditorLibrary::SetControlRigRotationOrderOverride(Sequence, ControlRig, Control, EEulerRotationOrder::ZYX);
		RotationOrder = UControlRigSequencerEditorLibrary::GetControlRigRotationOrder(Sequence, ControlRig, Control);
		TestTrue(TEXT("The override reads back"), RotationOrder.bHasOverride && RotationOrder.Override == EEulerRotationOrder::ZYX);
		TestTrue(TEXT("Overriding keeps the authored order"), HasAuthoredOrder(RotationOrder));
		ExpectRotationsHold(TEXT("Overriding the rotation order"));

		UControlRigSequencerEditorLibrary::SetControlRigRotationOrderOverride(Sequence, ControlRig, Control, EEulerRotationOrder::YXZ);
		RotationOrder = UControlRigSequencerEditorLibrary::GetControlRigRotationOrder(Sequence, ControlRig, Control);
		TestTrue(TEXT("A second override reads back"), RotationOrder.bHasOverride && RotationOrder.Override == EEulerRotationOrder::YXZ);
		ExpectRotationsHold(TEXT("Changing the override"));

		UControlRigSequencerEditorLibrary::ClearControlRigRotationOrderOverride(Sequence, ControlRig, Control);
		TestFalse(TEXT("Clearing removes the override"), UControlRigSequencerEditorLibrary::GetControlRigRotationOrder(Sequence, ControlRig, Control).bHasOverride);
		ExpectRotationsHold(TEXT("Clearing the override"));
	});
	if (!TestEqual(TEXT("Rotation order edits raise nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}

	Errors = CaptureScriptErrors([Sequence, ControlRig]()
	{
		UControlRigSequencerEditorLibrary::SetControlRigRotationOrderOverride(Sequence, ControlRig, TEXT("NoSuchControl"), EEulerRotationOrder::ZYX);
	});
	TestTrue(TEXT("Overriding an unknown control raises"), IsSingleError(Errors, TEXT("Control 'NoSuchControl' does not exist")));
	Errors = CaptureScriptErrors([Sequence, Control]() { UControlRigSequencerEditorLibrary::GetControlRigRotationOrder(Sequence, nullptr, Control); });
	TestTrue(TEXT("A null Control Rig raises"), IsSingleError(Errors, TEXT("GetControlRigRotationOrder: The Control Rig is null")));

	// A layered Control Rig does not take overrides.
	FBoundSkeletalCube LayeredCube(Fixture, FTransform(FVector(-60.0, 30.0, 0.0)));
	UMovieSceneControlRigParameterTrack* LayeredTrack = LayeredCube.IsValid() ? Cast<UMovieSceneControlRigParameterTrack>(UControlRigSequencerEditorLibrary::FindOrCreateControlRigTrackFromReference(
		Fixture.World, Sequence, FControlRigAssetStrongReference(TSubclassOf<UControlRig>(UFKControlRig::StaticClass())), LayeredCube.Binding, true)) : nullptr;
	UControlRig* LayeredRig = LayeredTrack ? LayeredTrack->GetControlRig() : nullptr;
	if (TestTrue(TEXT("A layered FK Control Rig track is added"), LayeredRig && LayeredRig->IsAdditive() && LayeredRig->FindControl(Control)))
	{
		Errors = CaptureScriptErrors([Sequence, LayeredRig, Control]()
		{
			UControlRigSequencerEditorLibrary::SetControlRigRotationOrderOverride(Sequence, LayeredRig, Control, EEulerRotationOrder::ZYX);
		});
		TestTrue(TEXT("Overriding on a layered Control Rig raises"), IsSingleError(Errors, TEXT("does not support rotation order overrides")));

		// A Control Rig whose track was removed has no rotation order.
		Sequence->GetMovieScene()->RemoveTrack(*LayeredTrack);
		if (const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer())
		{
			Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemRemoved);
		}
		Errors = CaptureScriptErrors([Sequence, LayeredRig, Control]() { UControlRigSequencerEditorLibrary::GetControlRigRotationOrder(Sequence, LayeredRig, Control); });
		TestTrue(TEXT("A Control Rig without a track raises"), IsSingleError(Errors, TEXT("has no track in the level sequence")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerSpaceKeysTest,
	"AI.ControlRigEditorSequencer.SpaceKeys",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerSpaceKeysTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	ULevelSequence* Sequence = Fixture.Sequence.Get();
	UControlRig* ControlRig = Fixture.ControlRig;
	const FName Control = Fixture.ParentedControlName != NAME_None ? Fixture.ParentedControlName : Fixture.ControlName;
	const UMovieScene* MovieScene = Sequence->GetMovieScene();

	TArray<FControlRigSpaceKey> DisplayKeys;
	TArray<FControlRigSpaceKey> TickKeys;
	TArray<FString> Errors = CaptureScriptErrors([this, Sequence, ControlRig, Control, &DisplayKeys, &TickKeys]()
	{
		TestEqual(TEXT("A control without a space channel has no space keys"), UControlRigSequencerEditorLibrary::GetControlRigSpaceKeys(Sequence, ControlRig, Control).Num(), 0);
		TestTrue(TEXT("Switching to world space succeeds"), UControlRigSequencerEditorLibrary::SetControlRigSpace(Sequence, ControlRig, Control,
			URigHierarchy::GetWorldSpaceReferenceKey(), FFrameNumber(10)));
		DisplayKeys = UControlRigSequencerEditorLibrary::GetControlRigSpaceKeys(Sequence, ControlRig, Control);
		TickKeys = UControlRigSequencerEditorLibrary::GetControlRigSpaceKeys(Sequence, ControlRig, Control, EMovieSceneTimeUnit::TickResolution);
	});
	if (!TestEqual(TEXT("Reading space keys raises nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	TestTrue(TEXT("The world space key is listed at frame 10"), DisplayKeys.ContainsByPredicate([](const FControlRigSpaceKey& InKey)
	{
		return InKey.Frame == FFrameNumber(10) && InKey.Space == URigHierarchy::GetWorldSpaceReferenceKey();
	}));
	if (TestEqual(TEXT("Both units list the same keys"), TickKeys.Num(), DisplayKeys.Num()))
	{
		for (int32 Index = 0; Index < TickKeys.Num(); ++Index)
		{
			const FFrameNumber TickAsDisplay = FFrameRate::TransformTime(FFrameTime(TickKeys[Index].Frame), MovieScene->GetTickResolution(), MovieScene->GetDisplayRate()).RoundToFrame();
			TestTrue(FString::Printf(TEXT("Space key %d reads in tick resolution"), Index), TickAsDisplay == DisplayKeys[Index].Frame && TickKeys[Index].Space == DisplayKeys[Index].Space);
		}
	}

	Errors = CaptureScriptErrors([Sequence, ControlRig]() { UControlRigSequencerEditorLibrary::GetControlRigSpaceKeys(Sequence, ControlRig, TEXT("NoSuchControl")); });
	TestTrue(TEXT("An unknown control raises"), IsSingleError(Errors, TEXT("Control 'NoSuchControl' does not exist")));
	Errors = CaptureScriptErrors([Sequence, Control]() { UControlRigSequencerEditorLibrary::GetControlRigSpaceKeys(Sequence, nullptr, Control); });
	TestTrue(TEXT("A null Control Rig raises"), IsSingleError(Errors, TEXT("GetControlRigSpaceKeys: The Control Rig is null")));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
