// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigSequencerEditorLibrary.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "IControlRigObjectBinding.h"
#include "Misc/AutomationTest.h"
#include "Rigs/RigHierarchy.h"
#include "Tests/ControlRigEditorSequencerTestUtilities.h"
#include "Units/Execution/RigUnit_InverseExecution.h"

namespace UE::ControlRigEditor::Tests
{
	/** Returns the fixture control's type, or None when it has no control. */
	static ERigControlType GetFixtureControlType(const FControlRigSequenceFixture& Fixture)
	{
		FRigControlElement* Element = Fixture.ControlRig ? Fixture.ControlRig->FindControl(Fixture.ControlName) : nullptr;
		return Element ? Fixture.ControlRig->GetHierarchy()->GetControlSettingsTopology(Element).ControlType : ERigControlType::Bool;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerTracksTest,
	"AI.ControlRigEditorSequencer.Tracks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerTracksTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}

	TArray<FString> Errors = CaptureScriptErrors([this, &Fixture]()
	{
		UMovieSceneTrack* Found = UControlRigSequencerEditorLibrary::FindOrCreateControlRigTrackFromReference(Fixture.World, Fixture.Sequence.Get(),
			FControlRigAssetStrongReference(TSubclassOf<UControlRig>(UFKControlRig::StaticClass())), Fixture.Binding);
		TestEqual(TEXT("Find returns the existing track"), Found, static_cast<UMovieSceneTrack*>(Fixture.Track));

		const TArray<FControlRigSequencerBindingProxy> Proxies = UControlRigSequencerEditorLibrary::GetControlRigs(Fixture.Sequence.Get());
		TestTrue(TEXT("GetControlRigs lists the fixture rig"), Proxies.ContainsByPredicate([&Fixture](const FControlRigSequencerBindingProxy& Proxy) { return Proxy.ControlRig == Fixture.ControlRig; }));

		UControlRigSequencerEditorLibrary::SetControlRigPriorityOrder(Fixture.Track, 7);
		TestEqual(TEXT("Priority order round trips"), UControlRigSequencerEditorLibrary::GetControlRigPriorityOrder(Fixture.Track), 7);

		UControlRigSequencerEditorLibrary::SetControlsMask(Fixture.Section, { Fixture.ControlName }, false);
		TestFalse(TEXT("Masked control reports masked"), UControlRigSequencerEditorLibrary::GetControlsMask(Fixture.Section, Fixture.ControlName));
		UControlRigSequencerEditorLibrary::ShowAllControls(Fixture.Section);
		TestTrue(TEXT("ShowAllControls unmasks the control"), UControlRigSequencerEditorLibrary::GetControlsMask(Fixture.Section, Fixture.ControlName));

		TestTrue(TEXT("Fixture rig is FK"), UControlRigSequencerEditorLibrary::IsFKControlRig(Fixture.ControlRig));
		TestFalse(TEXT("Fixture rig is not layered"), UControlRigSequencerEditorLibrary::IsLayeredControlRig(Fixture.ControlRig));
	});
	TestEqual(TEXT("Track success paths raise nothing"), Errors.Num(), 0);

	Errors = CaptureScriptErrors([&Fixture]()
	{
		UControlRigSequencerEditorLibrary::SetControlRigPriorityOrder(Fixture.Track, -3);
	});
	TestTrue(TEXT("A negative priority order raises"), IsSingleError(Errors, TEXT("SetControlRigPriorityOrder: PriorityOrder -3 is negative")));
	TestEqual(TEXT("A rejected priority order leaves the priority unchanged"), UControlRigSequencerEditorLibrary::GetControlRigPriorityOrder(Fixture.Track), 7);

	Errors = CaptureScriptErrors([&Fixture]()
	{
		FMovieSceneBindingProxy ForeignBinding = Fixture.Binding;
		ForeignBinding.Sequence = nullptr;
		UControlRigSequencerEditorLibrary::FindOrCreateControlRigTrackFromReference(Fixture.World, Fixture.Sequence.Get(),
			FControlRigAssetStrongReference(TSubclassOf<UControlRig>(UFKControlRig::StaticClass())), ForeignBinding);
	});
	TestTrue(TEXT("A binding from another sequence raises"), IsSingleError(Errors, TEXT("The binding does not belong to level sequence")));

	Errors = CaptureScriptErrors([&Fixture]()
	{
		UControlRigSequencerEditorLibrary::SetControlRigLayeredMode(Fixture.Track, false);
	});
	TestTrue(TEXT("Converting to the current mode raises"), IsSingleError(Errors, TEXT("already in absolute mode")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerValuesTest,
	"AI.ControlRigEditorSequencer.Values",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerValuesTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	if (GetFixtureControlType(Fixture) != ERigControlType::EulerTransform)
	{
		AddWarning(TEXT("The fixture's first control is not an EulerTransform control; value round trip skipped"));
		return true;
	}

	const FFrameNumber Frame(10);
	const FEulerTransform Expected(FVector(10.0, 20.0, 30.0), FRotator(0.0, 45.0, 0.0), FVector::OneVector);
	TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, Frame, &Expected]()
	{
		const auto CountFloatKeys = [&Fixture]()
		{
			int32 NumKeys = 0;
			for (const FMovieSceneFloatChannel* Channel : Fixture.Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>())
			{
				NumKeys += Channel ? Channel->GetNumKeys() : 0;
			}
			return NumKeys;
		};
		// Reads the section's channel proxy only after the first set.
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, Frame, Expected);
		const int32 KeysAfter = CountFloatKeys();
		TestTrue(TEXT("Setting a value on a new track keys the section"), KeysAfter > 0);
		const FEulerTransform Read = UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransform(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, Frame);
		if (!TestTrue(TEXT("Keyed location round trips"), Read.GetLocation().Equals(Expected.GetLocation(), 0.01)))
		{
			AddInfo(FString::Printf(TEXT("Control '%s' read back location %s; section float keys %d"),
				*Fixture.ControlName.ToString(), *Read.GetLocation().ToString(), KeysAfter));
		}

		UControlRigSequencerEditorLibrary::KeyControlsAtFrames(Fixture.Section, { Fixture.ControlName }, { FFrameNumber(20) });
	});
	TestEqual(TEXT("Value success paths raise nothing"), Errors.Num(), 0);

	Errors = CaptureScriptErrors([&Fixture, Frame]()
	{
		UControlRigSequencerEditorLibrary::GetLocalControlRigFloat(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, Frame);
	});
	TestTrue(TEXT("Reading with the wrong type raises"), IsSingleError(Errors, TEXT("has the wrong type for this function")));

	Errors = CaptureScriptErrors([&Fixture, Frame]()
	{
		UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransform(Fixture.Sequence.Get(), Fixture.ControlRig, TEXT("NoSuchControl"), Frame);
	});
	TestTrue(TEXT("Reading an unknown control raises"), IsSingleError(Errors, TEXT("Control 'NoSuchControl' does not exist")));

	ULevelSequence* OtherSequence = NewObject<ULevelSequence>(GetTransientPackage());
	OtherSequence->Initialize();
	Errors = CaptureScriptErrors([&Fixture, Frame, OtherSequence]()
	{
		UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransform(OtherSequence, Fixture.ControlRig, Fixture.ControlName, Frame);
	});
	TestTrue(TEXT("Reading through a sequence that is not focused raises"), IsSingleError(Errors, TEXT("is not the sequence focused in Sequencer")));

	Errors = CaptureScriptErrors([&Fixture]()
	{
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransforms(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, { FFrameNumber(1), FFrameNumber(2) }, { FEulerTransform::Identity });
	});
	TestTrue(TEXT("Mismatched frames and values raise"), IsSingleError(Errors, TEXT("the counts must match")));

	Errors = CaptureScriptErrors([&Fixture]()
	{
		UControlRigSequencerEditorLibrary::KeyControlsAtFrames(Fixture.Section, { TEXT("NoSuchControl") }, { FFrameNumber(1) });
	});
	TestTrue(TEXT("Keying an unknown control raises"), IsSingleError(Errors, TEXT("Controls do not exist on Control Rig")));

	Errors = CaptureScriptErrors([&Fixture]()
	{
		UControlRigSequencerEditorLibrary::GetControlValues(Fixture.Sequence.Get(), Fixture.ControlRig, { Fixture.ControlName }, {});
	});
	TestTrue(TEXT("Batch reads with no frames raise"), IsSingleError(Errors, TEXT("Frames is empty")));
	return true;
}

namespace UE::ControlRigEditor::Tests::ReplaceRig
{
	/** True when any of the control's first three float channels on the fixture section has a key at a display rate frame. */
	bool HasKeyAt(const FControlRigSequenceFixture& InFixture, FName InControl, int32 InDisplayFrame)
	{
		const FChannelMapInfo* ChannelInfo = InFixture.Section->ControlChannelMap.Find(InControl);
		TArrayView<FMovieSceneFloatChannel*> Channels = InFixture.Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
		const UMovieScene* MovieScene = InFixture.Sequence->GetMovieScene();
		const FFrameNumber Tick = FFrameRate::TransformTime(FFrameTime(InDisplayFrame), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).RoundToFrame();
		for (int32 Offset = 0; ChannelInfo && Offset < 3; ++Offset)
		{
			const int32 ChannelIndex = ChannelInfo->ChannelIndex + Offset;
			if (Channels.IsValidIndex(ChannelIndex) && Channels[ChannelIndex]->GetData().FindKey(Tick) != INDEX_NONE)
			{
				return true;
			}
		}
		return false;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerReplaceControlRigTest,
	"AI.ControlRigEditorSequencer.ReplaceControlRig",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerReplaceControlRigTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::ReplaceRig;
	const TPair<USkeletalMesh*, UObject*> MeshAndRig = LoadBasicControlsMeshAndRig();
	if (!MeshAndRig.Key)
	{
		AddWarning(TEXT("The BasicIKChain mesh and BasicControls_CtrlRig do not load; skipping"));
		return true;
	}
	const FControlRigAssetStrongReference RigReference(MeshAndRig.Value);
	FControlRigSequenceFixture Fixture(MeshAndRig.Key, RigReference);
	if (!TestTrue(TEXT("Fixture is open with the BasicControls Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	ULevelSequence* Sequence = Fixture.Sequence.Get();
	const FName Box(TEXT("Box"));
	if (!TestNotNull(TEXT("BasicControls_CtrlRig has a Box control"), Fixture.ControlRig->FindControl(Box)))
	{
		return false;
	}

	const auto IsInAnimationMode = [](const UControlRig* InControlRig)
	{
		const FControlRigEditMode* EditMode = static_cast<FControlRigEditMode*>(GLevelEditorModeTools().GetActiveMode(FControlRigEditMode::ModeName));
		return EditMode && EditMode->GetControlRigsArray(false).Contains(InControlRig);
	};
	TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, &RigReference, Sequence, Box, IsInAnimationMode]()
	{
		UControlRigSequencerEditorLibrary::SetLocalControlRigTransform(Sequence, Fixture.ControlRig, Box, FFrameNumber(10), FTransform(FVector(5.0, 6.0, 7.0)));
		UControlRigSequencerEditorLibrary::SelectControlRigControls(Fixture.ControlRig, { Box });
		UControlRig* NewControlRig = UControlRigSequencerEditorLibrary::ReplaceControlRigFromReference(Fixture.Track, RigReference);
		TestNotNull(TEXT("Replacing from a reference returns a new rig"), NewControlRig);
		if (!NewControlRig || !TestTrue(TEXT("Replacing from a reference puts a new rig on the track"),
			NewControlRig != Fixture.ControlRig && Fixture.Track->GetControlRig() == NewControlRig))
		{
			return;
		}
		TestNotNull(TEXT("The new rig's controls exist at once"), NewControlRig->FindControl(Box));
		TestTrue(TEXT("The old rig's selection moves to the new rig"), NewControlRig->IsControlSelected(Box) && !Fixture.ControlRig->IsControlSelected(Box));
		const FTransform Kept = UControlRigSequencerEditorLibrary::GetLocalControlRigTransform(Sequence, NewControlRig, Box, FFrameNumber(10));
		TestTrue(TEXT("The keyed value is kept"), Kept.GetLocation().Equals(FVector(5.0, 6.0, 7.0), 0.01));
		UControlRigSequencerEditorLibrary::SetLocalControlRigTransform(Sequence, NewControlRig, Box, FFrameNumber(20), FTransform(FVector(8.0, 9.0, 10.0)));
		TestTrue(TEXT("Setting a value on the rig from ReplaceControlRigFromReference keys it"), HasKeyAt(Fixture, Box, 20));

		UControlRig* PassedControlRig = RigReference.CreateInstance(Fixture.Track);
		PassedControlRig->Initialize();
		TestTrue(TEXT("ReplaceControlRig succeeds"), UControlRigSequencerEditorLibrary::ReplaceControlRig(Fixture.Track, PassedControlRig));

		// Undo puts the previous rig back on the track and in Animation Mode; redo puts the passed rig back.
		GEditor->UndoTransaction();
		TestTrue(TEXT("Undo puts the previous rig back on the track"), Fixture.Track->GetControlRig() == NewControlRig);
		TestTrue(TEXT("Undo puts the previous rig back in Animation Mode"), IsInAnimationMode(NewControlRig) && !IsInAnimationMode(PassedControlRig));
		GEditor->RedoTransaction();
		TestTrue(TEXT("Redo puts the passed rig back on the track"), Fixture.Track->GetControlRig() == PassedControlRig);
		TestTrue(TEXT("Redo puts the passed rig back in Animation Mode"), IsInAnimationMode(PassedControlRig) && !IsInAnimationMode(NewControlRig));
		UControlRigSequencerEditorLibrary::SetLocalControlRigTransform(Sequence, PassedControlRig, Box, FFrameNumber(30), FTransform(FVector(1.0, 2.0, 3.0)));
		TestTrue(TEXT("Setting a value on the rig passed to ReplaceControlRig keys it"), HasKeyAt(Fixture, Box, 30));
	});
	if (!TestEqual(TEXT("Replacing the rig raises nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}

	// A rig on another track raises and leaves the track's rig.
	FBoundSkeletalCube Other(Fixture, FTransform(FVector(100.0, 0.0, 0.0)));
	const FControlRigAssetStrongReference FKReference{ TSubclassOf<UControlRig>(UFKControlRig::StaticClass()) };
	const UMovieSceneControlRigParameterTrack* OtherTrack = Other.IsValid() ? Cast<UMovieSceneControlRigParameterTrack>(
		UControlRigSequencerEditorLibrary::FindOrCreateControlRigTrackFromReference(Fixture.World, Sequence, FKReference, Other.Binding)) : nullptr;
	TestNotNull(TEXT("A second actor has a Control Rig track"), OtherTrack);
	if (OtherTrack && TestNotNull(TEXT("The second track has an FK Control Rig"), OtherTrack->GetControlRig()))
	{
		const UControlRig* RigBefore = Fixture.Track->GetControlRig();
		Errors = CaptureScriptErrors([&Fixture, OtherTrack]()
		{
			UControlRigSequencerEditorLibrary::ReplaceControlRig(Fixture.Track, OtherTrack->GetControlRig());
		});
		TestTrue(TEXT("A rig on another track raises"), IsSingleError(Errors, TEXT("is on another track")));
		TestTrue(TEXT("The track keeps its rig"), Fixture.Track->GetControlRig() == RigBefore);
	}

	// A track with no rig gets the new rig in Animation Mode.
	Fixture.Track->ReplaceControlRig(nullptr, true);
	Errors = CaptureScriptErrors([this, &Fixture, &RigReference, IsInAnimationMode]()
	{
		UControlRig* NewControlRig = UControlRigSequencerEditorLibrary::ReplaceControlRigFromReference(Fixture.Track, RigReference);
		TestTrue(TEXT("A track with no rig gets the new rig"), NewControlRig && Fixture.Track->GetControlRig() == NewControlRig);
		TestTrue(TEXT("The rig replacing no rig is in Animation Mode"), IsInAnimationMode(NewControlRig));
	});
	if (!TestEqual(TEXT("Replacing no rig raises nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerReplaceControlRigLayeredTest,
	"AI.ControlRigEditorSequencer.ReplaceControlRigLayered",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerReplaceControlRigLayeredTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	const FControlRigAssetStrongReference FKReference{ TSubclassOf<UControlRig>(UFKControlRig::StaticClass()) };

	TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, &FKReference]()
	{
		UControlRigSequencerEditorLibrary::SetControlRigLayeredMode(Fixture.Track, true);
		UControlRig* NewControlRig = UControlRigSequencerEditorLibrary::ReplaceControlRigFromReference(Fixture.Track, FKReference);
		TestTrue(TEXT("A layered track stays layered after replacing its rig"), NewControlRig && UControlRigSequencerEditorLibrary::IsLayeredControlRig(NewControlRig));
	});
	if (!TestEqual(TEXT("Replacing a layered track's rig raises nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}

	UControlRig* ControlRigBefore = Fixture.Track->GetControlRig();
	Errors = CaptureScriptErrors([&Fixture]()
	{
		UControlRigSequencerEditorLibrary::ReplaceControlRigFromReference(Fixture.Track, FControlRigAssetStrongReference());
	});
	TestTrue(TEXT("An empty reference raises"), IsSingleError(Errors, TEXT("is not a valid Control Rig class or asset")));
	TestEqual(TEXT("A rejected replace leaves the track's rig"), Fixture.Track->GetControlRig(), ControlRigBefore);

	UControlRig* AbsoluteControlRig = FKReference.CreateInstance(Fixture.Track);
	Errors = CaptureScriptErrors([&Fixture, AbsoluteControlRig]()
	{
		UControlRigSequencerEditorLibrary::ReplaceControlRig(Fixture.Track, AbsoluteControlRig);
	});
	TestTrue(TEXT("Putting an absolute rig on a layered track raises"), IsSingleError(Errors, TEXT("is layered but Control Rig")));
	TestEqual(TEXT("The absolute rig is not put on the track"), Fixture.Track->GetControlRig(), ControlRigBefore);

	const TPair<USkeletalMesh*, UObject*> MeshAndRig = LoadBasicControlsMeshAndRig();
	if (MeshAndRig.Value)
	{
		const FControlRigAssetStrongReference BasicReference(MeshAndRig.Value);
		if (!BasicReference.GetSupportedEvents().Contains(FRigUnit_InverseExecution::EventName))
		{
			Errors = CaptureScriptErrors([&Fixture, &BasicReference]()
			{
				UControlRigSequencerEditorLibrary::ReplaceControlRigFromReference(Fixture.Track, BasicReference);
			});
			TestTrue(TEXT("Replacing a layered track's rig with one that has no backwards solve raises"), IsSingleError(Errors, TEXT("has no backwards solve event")));
			TestEqual(TEXT("The rejected rig is not put on the track"), Fixture.Track->GetControlRig(), ControlRigBefore);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerBakeInvertedPoseTest, "AI.ControlRigEditorSequencer.BakeInvertedPose.Refusals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerBakeInvertedPoseTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	ULevelSequence* Sequence = Fixture.Sequence.Get();
	UControlRig* AbsoluteControlRig = Fixture.ControlRig;
	TArray<FString> Errors = CaptureScriptErrors([Sequence, AbsoluteControlRig]()
	{
		UControlRigSequencerEditorLibrary::BakeInvertedPose(Sequence, AbsoluteControlRig);
	});
	TestTrue(TEXT("Baking the inverted pose of an absolute rig raises"), IsSingleError(Errors, TEXT("is not layered")));
	Errors = CaptureScriptErrors([Sequence]()
	{
		UControlRigSequencerEditorLibrary::BakeInvertedPose(Sequence, nullptr);
	});
	TestTrue(TEXT("Baking the inverted pose of a null rig raises"), IsSingleError(Errors, TEXT("The Control Rig is null")));
	UControlRig* UntrackedControlRig = FControlRigAssetStrongReference(TSubclassOf<UControlRig>(UFKControlRig::StaticClass())).CreateInstance(GetTransientPackage());
	Errors = CaptureScriptErrors([Sequence, UntrackedControlRig]()
	{
		UControlRigSequencerEditorLibrary::BakeInvertedPose(Sequence, UntrackedControlRig);
	});
	TestTrue(TEXT("Baking the inverted pose of a rig with no track raises"), IsSingleError(Errors, TEXT("has no track in the level sequence")));
	Sequence->GetMovieScene()->SetReadOnly(true);
	Errors = CaptureScriptErrors([Sequence, AbsoluteControlRig]()
	{
		UControlRigSequencerEditorLibrary::BakeInvertedPose(Sequence, AbsoluteControlRig);
	});
	Sequence->GetMovieScene()->SetReadOnly(false);
	TestTrue(TEXT("Baking the inverted pose into a read-only sequence raises"), IsSingleError(Errors, TEXT("read-only")));

	Errors = CaptureScriptErrors([&Fixture]()
	{
		UControlRigSequencerEditorLibrary::SetControlRigLayeredMode(Fixture.Track, true);
	});
	UControlRig* LayeredFKControlRig = Fixture.Track->GetControlRig();
	if (TestTrue(TEXT("The fixture FK track is layered"), Errors.IsEmpty() && LayeredFKControlRig && UControlRigSequencerEditorLibrary::IsLayeredControlRig(LayeredFKControlRig)))
	{
		Errors = CaptureScriptErrors([Sequence, LayeredFKControlRig]()
		{
			UControlRigSequencerEditorLibrary::BakeInvertedPose(Sequence, LayeredFKControlRig);
		});
		TestTrue(TEXT("Baking the inverted pose of a layered FK rig raises, as the track menu does not offer it"), IsSingleError(Errors, TEXT("is an FK Control Rig")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerBakeInvertedPoseLayeredTest, "AI.ControlRigEditorSequencer.BakeInvertedPose.Layered",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerBakeInvertedPoseLayeredTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	TArray<FString> Errors;
	const TPair<USkeletalMesh*, UObject*> MeshAndRig = LoadMannequinMeshAndRig();
	if (!MeshAndRig.Key)
	{
		AddWarning(TEXT("The Mannequin mesh and Control Rig do not load; skipping the layered bake"));
		return true;
	}
	FControlRigSequenceFixture MannequinFixture(MeshAndRig.Key, FControlRigAssetStrongReference(MeshAndRig.Value));
	if (!TestTrue(TEXT("Mannequin fixture is open with its Control Rig track"), MannequinFixture.IsValid()))
	{
		return false;
	}
	Errors = CaptureScriptErrors([&MannequinFixture]()
	{
		UControlRigSequencerEditorLibrary::SetControlRigLayeredMode(MannequinFixture.Track, true);
	});
	UControlRig* LayeredControlRig = MannequinFixture.Track->GetControlRig();
	TestNotNull(TEXT("The Mannequin track has a Control Rig"), LayeredControlRig);
	if (!LayeredControlRig || !TestTrue(TEXT("The Mannequin track is layered"), Errors.IsEmpty() && UControlRigSequencerEditorLibrary::IsLayeredControlRig(LayeredControlRig)))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
		return false;
	}
	ULevelSequence* MannequinSequence = MannequinFixture.Sequence.Get();
	UMovieSceneSection* LayeredSection = MannequinFixture.Track->GetAllSections().IsEmpty() ? nullptr : MannequinFixture.Track->GetAllSections()[0];
	TestNotNull(TEXT("The layered track has a section"), LayeredSection);
	if (!LayeredSection)
	{
		return false;
	}
	LayeredSection->SetIsLocked(true);
	Errors = CaptureScriptErrors([MannequinSequence, LayeredControlRig]()
	{
		UControlRigSequencerEditorLibrary::BakeInvertedPose(MannequinSequence, LayeredControlRig);
	});
	LayeredSection->SetIsLocked(false);
	TestTrue(TEXT("Baking the inverted pose into a locked section raises"), IsSingleError(Errors, TEXT("locked")));

	auto CountKeys = [&MannequinFixture]()
	{
		int32 NumKeys = 0;
		for (const UMovieSceneSection* Section : MannequinFixture.Track->GetAllSections())
		{
			for (const FMovieSceneFloatChannel* Channel : Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>())
			{
				NumKeys += Channel->GetNumKeys();
			}
		}
		return NumKeys;
	};
	const int32 NumKeysBefore = CountKeys();
	Errors = CaptureScriptErrors([MannequinSequence, LayeredControlRig]()
	{
		UControlRigSequencerEditorLibrary::BakeInvertedPose(MannequinSequence, LayeredControlRig);
	});
	if (!TestTrue(TEXT("Baking the inverted pose of a layered rig raises nothing"), Errors.IsEmpty()))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	TestTrue(TEXT("Baking the inverted pose keys the layered rig"), CountKeys() > NumKeysBefore);

	if (const TSharedPtr<IControlRigObjectBinding> ObjectBinding = LayeredControlRig->GetObjectBinding())
	{
		ObjectBinding->UnbindFromObject();
		Errors = CaptureScriptErrors([MannequinSequence, LayeredControlRig]()
		{
			UControlRigSequencerEditorLibrary::BakeInvertedPose(MannequinSequence, LayeredControlRig);
		});
		TestTrue(TEXT("Baking the inverted pose of an unbound rig raises"), IsSingleError(Errors, TEXT("is not bound to a skeletal mesh component")));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
