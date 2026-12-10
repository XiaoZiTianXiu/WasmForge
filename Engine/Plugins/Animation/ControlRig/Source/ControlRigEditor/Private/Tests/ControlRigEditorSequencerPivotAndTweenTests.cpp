// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigSequencerEditorLibrary.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Channels/BuiltInChannelEditors.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "CurveEditor.h"
#include "CurveEditorSelection.h"
#include "ISequencer.h"
#include "ISequencerChannelInterface.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Misc/SequencerUtils.h"
#include "MovieScene.h"
#include "Tests/ControlRigEditorSequencerTestUtilities.h"

namespace UE::ControlRigEditor::Tests
{
	/** Moves the Sequencer playhead to a display-rate frame of the fixture sequence. */
	void SetPlayheadFrame(const FControlRigSequenceFixture& InFixture, int32 InDisplayFrame)
	{
		const UMovieScene* MovieScene = InFixture.Sequence->GetMovieScene();
		const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
		if (MovieScene && Sequencer)
		{
			Sequencer->SetGlobalTime(FFrameRate::TransformTime(FFrameTime(InDisplayFrame), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()));
		}
	}

	/** Tests that each After transform is Before * Pivot^-1 * Delta * Pivot for that frame's pivot, in location and rotation. */
	void TestMovedAboutPivot(FAutomationTestBase& InTest, const TCHAR* InWhat, const TArray<FFrameNumber>& InFrames, const TArray<FTransform>& InBefore,
		const TArray<FTransform>& InAfter, const TArray<FTransform>& InPivots, const FTransform& InDelta)
	{
		if (!InTest.TestTrue(FString::Printf(TEXT("%s reads every frame"), InWhat), InBefore.Num() == InFrames.Num() && InAfter.Num() == InFrames.Num() && InPivots.Num() == InFrames.Num()))
		{
			return;
		}
		for (int32 Index = 0; Index < InFrames.Num(); ++Index)
		{
			const FTransform Expected = InBefore[Index] * InPivots[Index].Inverse() * InDelta * InPivots[Index];
			if (!InTest.TestTrue(FString::Printf(TEXT("%s at frame %d"), InWhat, InFrames[Index].Value),
				InAfter[Index].GetLocation().Equals(Expected.GetLocation(), 0.1) && InAfter[Index].GetRotation().Equals(Expected.GetRotation(), 0.001)))
			{
				InTest.AddInfo(FString::Printf(TEXT("Pivot %s, before %s, expected %s, after %s"), *InPivots[Index].ToString(), *InBefore[Index].ToString(),
					*Expected.ToString(), *InAfter[Index].ToString()));
			}
		}
	}

	/** Keys the fixture control's location X at frames 0, 5, 20 and 25, then parks the playhead at frame 10, two keys from either side. */
	void KeyBracket(const FControlRigSequenceFixture& InFixture)
	{
		for (const TPair<int32, double>& FrameAndX : { TPair<int32, double>(0, 0.0), TPair<int32, double>(5, 25.0),
			TPair<int32, double>(20, 100.0), TPair<int32, double>(25, 125.0) })
		{
			UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(InFixture.Sequence.Get(), InFixture.ControlRig, InFixture.ControlName,
				FFrameNumber(FrameAndX.Key), FEulerTransform(FVector(FrameAndX.Value, 0.0, 0.0), FRotator::ZeroRotator, FVector::OneVector));
		}
		SetPlayheadFrame(InFixture, 10);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerPivotTest,
	"AI.ControlRigEditorSequencer.Pivot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerPivotTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}

	const TArray<FFrameNumber> Frames = { FFrameNumber(0), FFrameNumber(10) };
	const FTransform Delta(FRotator(0.0, 90.0, 0.0), FVector(0.0, 0.0, 25.0));
	const FTransform WorldPivot(FRotator::ZeroRotator, FVector(50.0, 0.0, 0.0));

	TArray<FName> Controls = { Fixture.ControlName };
	if (Fixture.ParentedControlName != NAME_None)
	{
		Controls.Add(Fixture.ParentedControlName);
	}

	TArray<FTransform> RoundTripTargets;
	TArray<FTransform> RoundTripRead;
	FEulerTransform LocalBeforeWorldSet;
	FEulerTransform LocalAfterWorldSet;
	FTransform WorldAfterLocalSet;
	TArray<FString> Errors = CaptureScriptErrors([&Fixture, &Frames, &RoundTripTargets, &RoundTripRead, &LocalBeforeWorldSet, &LocalAfterWorldSet, &WorldAfterLocalSet]()
	{
		RoundTripTargets = UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, Frames);
		for (FTransform& Target : RoundTripTargets)
		{
			Target.AddToTranslation(FVector(0.0, 0.0, 10.0));
		}
		LocalBeforeWorldSet = UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransform(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, FFrameNumber(10));
		UControlRigSequencerEditorLibrary::SetControlRigWorldTransforms(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, Frames, RoundTripTargets);
		LocalAfterWorldSet = UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransform(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, FFrameNumber(10));
		RoundTripRead = UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, Frames);

		FEulerTransform LocalShifted = LocalAfterWorldSet;
		LocalShifted.SetLocation(LocalShifted.GetLocation() + FVector(0.0, 0.0, 20.0));
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, FFrameNumber(10), LocalShifted);
		WorldAfterLocalSet = UControlRigSequencerEditorLibrary::GetControlRigWorldTransform(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, FFrameNumber(10));
	});
	TestEqual(TEXT("World transform round trip raises nothing"), Errors.Num(), 0);
	bool bRoundTripped = true;
	for (int32 FrameIndex = 0; FrameIndex < RoundTripTargets.Num() && RoundTripRead.IsValidIndex(FrameIndex); ++FrameIndex)
	{
		if (!TestTrue(FString::Printf(TEXT("World transform at frame %d round trips"), Frames[FrameIndex].Value),
			RoundTripRead[FrameIndex].GetLocation().Equals(RoundTripTargets[FrameIndex].GetLocation(), 0.1)))
		{
			bRoundTripped = false;
			AddInfo(FString::Printf(TEXT("Set %s, read back %s"), *RoundTripTargets[FrameIndex].ToString(), *RoundTripRead[FrameIndex].ToString()));
		}
	}
	if (!bRoundTripped)
	{
		AddInfo(FString::Printf(TEXT("Local channel value at frame 10 before the world set %s, after %s; world after keying local +20 Z %s"),
			*LocalBeforeWorldSet.ToFTransform().ToString(), *LocalAfterWorldSet.ToFTransform().ToString(), *WorldAfterLocalSet.ToString()));
	}

	TArray<TArray<FTransform>> Before;
	TArray<TArray<FTransform>> After;
	Errors = CaptureScriptErrors([&Fixture, &Frames, &Controls, &Delta, &WorldPivot, &Before, &After]()
	{
		for (const FName& Control : Controls)
		{
			Before.Add(UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(Fixture.Sequence.Get(), Fixture.ControlRig, Control, Frames));
		}
		UControlRigSequencerEditorLibrary::TransformControlsAboutPivot(Fixture.Sequence.Get(), Fixture.ControlRig, Controls, Frames, Delta,
			FControlRigSnapperSelection(), WorldPivot);
		for (const FName& Control : Controls)
		{
			After.Add(UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(Fixture.Sequence.Get(), Fixture.ControlRig, Control, Frames));
		}
	});
	if (!TestEqual(TEXT("Transforming about a world pivot raises nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	for (int32 ControlIndex = 0; ControlIndex < Controls.Num() && Before.IsValidIndex(ControlIndex) && After.IsValidIndex(ControlIndex); ++ControlIndex)
	{
		for (int32 FrameIndex = 0; FrameIndex < Frames.Num() && Before[ControlIndex].IsValidIndex(FrameIndex) && After[ControlIndex].IsValidIndex(FrameIndex); ++FrameIndex)
		{
			const FTransform Expected = Before[ControlIndex][FrameIndex] * WorldPivot.Inverse() * Delta * WorldPivot;
			if (!TestTrue(FString::Printf(TEXT("%s at frame %d moves about the world pivot"), *Controls[ControlIndex].ToString(), Frames[FrameIndex].Value),
				After[ControlIndex][FrameIndex].GetLocation().Equals(Expected.GetLocation(), 0.1)
				&& After[ControlIndex][FrameIndex].GetRotation().Equals(Expected.GetRotation(), 0.001)))
			{
				AddInfo(FString::Printf(TEXT("Before %s, expected %s, after %s"), *Before[ControlIndex][FrameIndex].ToString(), *Expected.ToString(),
					*After[ControlIndex][FrameIndex].ToString()));
			}
		}
	}

	FControlRigSnapperSelection ActorPivot;
	FActorForWorldTransforms PivotActor;
	PivotActor.Actor = Fixture.Actor;
	ActorPivot.Actors.Add(PivotActor);
	TArray<FTransform> ActorPivotBefore;
	TArray<FTransform> ActorPivotAfter;
	Errors = CaptureScriptErrors([&Fixture, &Frames, &Delta, &ActorPivot, &ActorPivotBefore, &ActorPivotAfter]()
	{
		ActorPivotBefore = UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, Frames);
		UControlRigSequencerEditorLibrary::TransformControlsAboutPivot(Fixture.Sequence.Get(), Fixture.ControlRig, { Fixture.ControlName }, Frames, Delta,
			ActorPivot, FTransform::Identity);
		ActorPivotAfter = UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, Frames);
	});
	if (!TestEqual(TEXT("Transforming about an actor pivot raises nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	const FTransform ActorWorld = Fixture.Actor->GetActorTransform();
	TArray<FTransform> ActorPivots;
	ActorPivots.Init(ActorWorld, Frames.Num());
	TestMovedAboutPivot(*this, TEXT("The control moves about the actor pivot"), Frames, ActorPivotBefore, ActorPivotAfter, ActorPivots, Delta);

	// PivotTransform offsets the pivot in the actor's space.
	const FTransform PivotOffset(FRotator(0.0, 0.0, 30.0), FVector(0.0, 30.0, 0.0));
	TArray<FTransform> OffsetPivotBefore;
	TArray<FTransform> OffsetPivotAfter;
	Errors = CaptureScriptErrors([&Fixture, &Frames, &Delta, &ActorPivot, &PivotOffset, &OffsetPivotBefore, &OffsetPivotAfter]()
	{
		OffsetPivotBefore = UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, Frames);
		UControlRigSequencerEditorLibrary::TransformControlsAboutPivot(Fixture.Sequence.Get(), Fixture.ControlRig, { Fixture.ControlName }, Frames, Delta,
			ActorPivot, PivotOffset);
		OffsetPivotAfter = UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, Frames);
	});
	if (!TestEqual(TEXT("Transforming about an offset actor pivot raises nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	TArray<FTransform> OffsetPivots;
	OffsetPivots.Init(PivotOffset * ActorWorld, Frames.Num());
	TestMovedAboutPivot(*this, TEXT("The control moves about the offset actor pivot"), Frames, OffsetPivotBefore, OffsetPivotAfter, OffsetPivots, Delta);

	// A control on a Control Rig is a pivot sampled at every frame.
	if (Fixture.ParentedControlName != NAME_None && Fixture.ParentedControlName != Fixture.ControlName)
	{
		FControlRigSnapperSelection ControlPivot;
		FControlRigForWorldTransforms ControlPivotRig;
		ControlPivotRig.ControlRig = Fixture.ControlRig;
		ControlPivotRig.ControlNames.Add(Fixture.ControlName);
		ControlPivot.ControlRigs.Add(ControlPivotRig);
		TArray<FTransform> ControlPivots;
		TArray<FTransform> ControlPivotBefore;
		TArray<FTransform> ControlPivotAfter;
		Errors = CaptureScriptErrors([&Fixture, &Frames, &Delta, &ControlPivot, &ControlPivots, &ControlPivotBefore, &ControlPivotAfter]()
		{
			ControlPivots = UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, Frames);
			ControlPivotBefore = UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ParentedControlName, Frames);
			UControlRigSequencerEditorLibrary::TransformControlsAboutPivot(Fixture.Sequence.Get(), Fixture.ControlRig, { Fixture.ParentedControlName }, Frames, Delta,
				ControlPivot, FTransform::Identity);
			ControlPivotAfter = UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ParentedControlName, Frames);
		});
		if (!TestEqual(TEXT("Transforming about a control pivot raises nothing"), Errors.Num(), 0))
		{
			AddInfo(FString::Join(Errors, TEXT(" | ")));
		}
		TestMovedAboutPivot(*this, TEXT("The control moves about the control pivot"), Frames, ControlPivotBefore, ControlPivotAfter, ControlPivots, Delta);
	}
	else
	{
		AddInfo(TEXT("The fixture rig has no second control; the control pivot is not covered"));
	}

	// Frames in tick resolution key the same frames as display rate.
	const UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
	TArray<FFrameNumber> TickFrames;
	for (const FFrameNumber& Frame : Frames)
	{
		TickFrames.Add(FFrameRate::TransformTime(FFrameTime(Frame), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).RoundToFrame());
	}
	TArray<FTransform> TickBefore;
	TArray<FTransform> TickAfter;
	TArray<FTransform> TickAfterInDisplayRate;
	Errors = CaptureScriptErrors([&Fixture, &Frames, &TickFrames, &Delta, &WorldPivot, &TickBefore, &TickAfter, &TickAfterInDisplayRate]()
	{
		TickBefore = UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, TickFrames, EMovieSceneTimeUnit::TickResolution);
		UControlRigSequencerEditorLibrary::TransformControlsAboutPivot(Fixture.Sequence.Get(), Fixture.ControlRig, { Fixture.ControlName }, TickFrames, Delta,
			FControlRigSnapperSelection(), WorldPivot, EMovieSceneTimeUnit::TickResolution);
		TickAfter = UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, TickFrames, EMovieSceneTimeUnit::TickResolution);
		TickAfterInDisplayRate = UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, Frames);
	});
	if (!TestEqual(TEXT("Transforming at tick resolution raises nothing"), Errors.Num(), 0))
	{
		AddInfo(FString::Join(Errors, TEXT(" | ")));
	}
	TArray<FTransform> WorldPivots;
	WorldPivots.Init(WorldPivot, Frames.Num());
	TestMovedAboutPivot(*this, TEXT("The control moves about the world pivot at tick resolution"), TickFrames, TickBefore, TickAfter, WorldPivots, Delta);
	TestMovedAboutPivot(*this, TEXT("Tick resolution frames key the display rate frames"), Frames, TickBefore, TickAfterInDisplayRate, WorldPivots, Delta);

	Errors = CaptureScriptErrors([&Fixture, &Delta]()
	{
		UControlRigSequencerEditorLibrary::TransformControlsAboutPivot(Fixture.Sequence.Get(), Fixture.ControlRig, { Fixture.ControlName }, {}, Delta,
			FControlRigSnapperSelection(), FTransform::Identity);
	});
	TestTrue(TEXT("Empty frames raise"), IsSingleError(Errors, TEXT("ControlNames and Frames must not be empty")));

	Errors = CaptureScriptErrors([&Fixture, &Frames, &Delta]()
	{
		UControlRigSequencerEditorLibrary::TransformControlsAboutPivot(Fixture.Sequence.Get(), Fixture.ControlRig, { TEXT("NoSuchControl") }, Frames, Delta,
			FControlRigSnapperSelection(), FTransform::Identity);
	});
	TestTrue(TEXT("An unknown control raises"), IsSingleError(Errors, TEXT("Controls do not exist on Control Rig")));

	FControlRigSnapperSelection TwoPivots = ActorPivot;
	TwoPivots.Actors.Add(PivotActor);
	Errors = CaptureScriptErrors([&Fixture, &Frames, &Delta, &TwoPivots]()
	{
		UControlRigSequencerEditorLibrary::TransformControlsAboutPivot(Fixture.Sequence.Get(), Fixture.ControlRig, { Fixture.ControlName }, Frames, Delta,
			TwoPivots, FTransform::Identity);
	});
	TestTrue(TEXT("More than one pivot object raises"), IsSingleError(Errors, TEXT("PivotObject must name exactly one")));

	FControlRigSnapperSelection MissingControlPivot;
	FControlRigForWorldTransforms PivotRig;
	PivotRig.ControlRig = Fixture.ControlRig;
	PivotRig.ControlNames.Add(TEXT("NoSuchPivot"));
	MissingControlPivot.ControlRigs.Add(PivotRig);
	Errors = CaptureScriptErrors([&Fixture, &Frames, &Delta, &MissingControlPivot]()
	{
		UControlRigSequencerEditorLibrary::TransformControlsAboutPivot(Fixture.Sequence.Get(), Fixture.ControlRig, { Fixture.ControlName }, Frames, Delta,
			MissingControlPivot, FTransform::Identity);
	});
	TestTrue(TEXT("A pivot control that does not exist raises"), IsSingleError(Errors, TEXT("Pivot control 'NoSuchPivot' does not exist")));

	Errors = CaptureScriptErrors([&Fixture, &Frames, &Delta]()
	{
		UControlRigSequencerEditorLibrary::TransformControlsAboutPivot(Fixture.Sequence.Get(), nullptr, { Fixture.ControlName }, Frames, Delta,
			FControlRigSnapperSelection(), FTransform::Identity);
	});
	TestTrue(TEXT("A null Control Rig raises"), IsSingleError(Errors, TEXT("TransformControlsAboutPivot: The Control Rig is null")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerTweenModesTest,
	"AI.ControlRigEditorSequencer.TweenModes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerTweenModesTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	// Keys are set with linear interpolation, whatever the user's default key type is.
	const FScopedKeyInterpolation LinearInterpolation(EMovieSceneKeyInterpolation::Linear);

	for (const EAnimToolBlendOperation Operation : { EAnimToolBlendOperation::ScaleFromNeighborLeft, EAnimToolBlendOperation::ScaleFromNeighborRight,
		EAnimToolBlendOperation::EasyEase, EAnimToolBlendOperation::BlendToTrajectory })
	{
		const FString OperationName = StaticEnum<EAnimToolBlendOperation>()->GetNameStringByValue(static_cast<int64>(Operation));
		bool bBlended = false;
		const TArray<FString> Errors = CaptureScriptErrors([&Fixture, Operation, &bBlended]()
		{
			KeyBracket(Fixture);
			UControlRigSequencerEditorLibrary::SelectControlRigControls(Fixture.ControlRig, { Fixture.ControlName });
			bBlended = UControlRigSequencerEditorLibrary::BlendValuesOnSelected(Fixture.Sequence.Get(), Operation, 0.5f);
		});
		TestEqual(FString::Printf(TEXT("%s on the selected control raises nothing"), *OperationName), Errors.Num(), 0);
		TestTrue(FString::Printf(TEXT("%s blends the selected control"), *OperationName), bBlended);
	}

	UControlRigSequencerEditorLibrary::ClearSelection();
	for (const EAnimToolBlendOperation Operation : { EAnimToolBlendOperation::TimeOffset, EAnimToolBlendOperation::BlendToNoise, EAnimToolBlendOperation::BlendToWave })
	{
		const FString OperationName = StaticEnum<EAnimToolBlendOperation>()->GetNameStringByValue(static_cast<int64>(Operation));
		const TArray<FString> Errors = CaptureScriptErrors([&Fixture, Operation]()
		{
			UControlRigSequencerEditorLibrary::BlendValuesOnSelected(Fixture.Sequence.Get(), Operation, 0.5f);
		});
		TestTrue(FString::Printf(TEXT("%s without Curve Editor keys raises"), *OperationName),
			IsSingleError(Errors, TEXT("needs keys selected in the Curve Editor")));
	}

	TArray<FString> Errors = CaptureScriptErrors([&Fixture]()
	{
		UControlRigSequencerEditorLibrary::BlendValuesOnSelected(Fixture.Sequence.Get(), EAnimToolBlendOperation::BlendToBuffer, 0.5f);
	});
	TestTrue(TEXT("BlendToBuffer without buffered curves raises"), IsSingleError(Errors, TEXT("No curves are buffered")));

	Errors = CaptureScriptErrors([&Fixture]()
	{
		UControlRigSequencerEditorLibrary::BlendValuesOnSelected(Fixture.Sequence.Get(), EAnimToolBlendOperation::BlendToMirror, 0.5f);
	});
	TestTrue(TEXT("BlendToMirror with nothing selected raises"), IsSingleError(Errors, TEXT("Nothing was blended")));
	return true;
}

namespace UE::ControlRigEditor::Tests::TweenValues
{
	/** A display-rate frame and an X value. */
	struct FFrameValue
	{
		int32 Frame;
		double Value;
	};
	using FFrameValues = TArray<FFrameValue>;

	/** The bracket keys: on the line x = 5 * frame, so modes that act on curvature leave them alone. */
	const FFrameValues LinearKeys = { { 0, 0.0 }, { 5, 25.0 }, { 20, 100.0 }, { 25, 125.0 } };
	/** Keys off any single line, for the modes that act on curvature. */
	const FFrameValues CurvedKeys = { { 0, 0.0 }, { 5, 10.0 }, { 10, 60.0 }, { 15, 80.0 }, { 20, 100.0 } };
	/** Keys with an interior key off the middle of the range 5 to 15, where ease and anti-ease differ. */
	const FFrameValues OffCenterKeys = { { 0, 0.0 }, { 5, 10.0 }, { 8, 40.0 }, { 15, 80.0 }, { 20, 100.0 } };

	/** How many times a case without exact values (random noise) blends before it fails for leaving every key unchanged. */
	constexpr int32 MaxUnboundedAttempts = 10;
	/** The smallest key change a case without exact values counts as a change; above float precision at the bracket values. */
	constexpr double UnboundedChangeTolerance = 1.0e-4;

	/** The fixture control's location X channel and its index in the section's channel proxy, or null. */
	FMovieSceneFloatChannel* GetXChannel(const FControlRigSequenceFixture& InFixture, int32& OutChannelIndex)
	{
		const FChannelMapInfo* ChannelInfo = InFixture.Section->ControlChannelMap.Find(InFixture.ControlName);
		TArrayView<FMovieSceneFloatChannel*> Channels = InFixture.Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
		OutChannelIndex = ChannelInfo ? ChannelInfo->ChannelIndex : INDEX_NONE;
		return Channels.IsValidIndex(OutChannelIndex) ? Channels[OutChannelIndex] : nullptr;
	}

	FFrameNumber ToTick(const FControlRigSequenceFixture& InFixture, int32 InDisplayFrame)
	{
		const UMovieScene* MovieScene = InFixture.Sequence->GetMovieScene();
		return FFrameRate::TransformTime(FFrameTime(InDisplayFrame), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).RoundToFrame();
	}

	/** Removes every key from the fixture control's channels, keys location X at the frames, and parks the playhead at InPlayheadFrame. */
	void KeyX(const FControlRigSequenceFixture& InFixture, const FFrameValues& InKeys, int32 InPlayheadFrame)
	{
		int32 ChannelIndex = INDEX_NONE;
		if (GetXChannel(InFixture, ChannelIndex))
		{
			TArrayView<FMovieSceneFloatChannel*> Channels = InFixture.Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
			for (int32 Index = ChannelIndex; Index < ChannelIndex + 9 && Channels.IsValidIndex(Index); ++Index)
			{
				Channels[Index]->Reset();
			}
		}
		for (const FFrameValue& FrameAndX : InKeys)
		{
			UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(InFixture.Sequence.Get(), InFixture.ControlRig, InFixture.ControlName,
				FFrameNumber(FrameAndX.Frame), FEulerTransform(FVector(FrameAndX.Value, 0.0, 0.0), FRotator::ZeroRotator, FVector::OneVector));
		}
		SetPlayheadFrame(InFixture, InPlayheadFrame);
	}

	/** The X key value at a display-rate frame, or unset when there is no key there. */
	TOptional<double> KeyValueAt(const FControlRigSequenceFixture& InFixture, int32 InDisplayFrame)
	{
		int32 ChannelIndex = INDEX_NONE;
		const FMovieSceneFloatChannel* Channel = GetXChannel(InFixture, ChannelIndex);
		const int32 KeyIndex = Channel ? Channel->GetData().FindKey(ToTick(InFixture, InDisplayFrame)) : INDEX_NONE;
		return KeyIndex != INDEX_NONE ? TOptional<double>(Channel->GetData().GetValues()[KeyIndex].Value) : TOptional<double>();
	}

	/** The X channel's keys as display-rate frame:value pairs. */
	FString DescribeX(const FControlRigSequenceFixture& InFixture)
	{
		int32 ChannelIndex = INDEX_NONE;
		const FMovieSceneFloatChannel* Channel = GetXChannel(InFixture, ChannelIndex);
		if (!Channel)
		{
			return TEXT("no X channel");
		}
		const UMovieScene* MovieScene = InFixture.Sequence->GetMovieScene();
		TArray<FString> Keys;
		const TMovieSceneChannelData<const FMovieSceneFloatValue> Data = Channel->GetData();
		for (int32 Index = 0; Index < Data.GetTimes().Num(); ++Index)
		{
			const FFrameTime DisplayTime = FFrameRate::TransformTime(FFrameTime(Data.GetTimes()[Index]), MovieScene->GetTickResolution(), MovieScene->GetDisplayRate());
			Keys.Add(FString::Printf(TEXT("%.3f:%.3f"), DisplayTime.AsDecimal(), Data.GetValues()[Index].Value));
		}
		return FString::Printf(TEXT("[%s]"), *FString::Join(Keys, TEXT(", ")));
	}

	/** How a case selects what to blend: the control (blends the playhead frame between its neighbors) or curve editor keys at the frames. */
	struct FSelection
	{
		const TCHAR* Name;
		TArray<int32> KeyFrames;
	};

	/** One blend and the X keys it should leave. An empty Expected only requires some selected key to change; BoundedChange limits how far. */
	struct FBlendCase
	{
		EAnimToolBlendOperation Mode;
		float BlendValue;
		FFrameValues Expected;
		double BoundedChange = 0.0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerTweenValuesTest,
	"AI.ControlRigEditorSequencer.TweenValues",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerTweenValuesTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::TweenValues;
	using EOp = EAnimToolBlendOperation;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
	const TSharedPtr<FCurveEditor> CurveEditor = UE::ControlRigEditor::GetCurveEditorFromSequencer(Sequencer);
	if (!TestNotNull(TEXT("Sequencer has a curve editor"), CurveEditor.Get()))
	{
		return false;
	}
	// Keys are set with linear interpolation, whatever the user's default key type is.
	const FScopedKeyInterpolation LinearInterpolation(EMovieSceneKeyInterpolation::Linear);
	KeyX(Fixture, LinearKeys, 10);
	int32 ChannelIndex = INDEX_NONE;
	if (!TestNotNull(TEXT("The control has a location X channel"), GetXChannel(Fixture, ChannelIndex)))
	{
		return false;
	}

	// The X channel as a curve editor curve, so its keys can be selected the way the Curve Editor selects them.
	const TMovieSceneChannelHandle<FMovieSceneFloatChannel> Handle = Fixture.Section->GetChannelProxy().MakeHandle<FMovieSceneFloatChannel>(ChannelIndex);
	const FCurveModelID CurveID = CurveEditor->AddCurve(CreateCurveEditorModel(Handle, UE::Sequencer::FCreateCurveEditorModelParams{ Fixture.Section, Fixture.Section, Sequencer.ToSharedRef() }));
	ON_SCOPE_EXIT
	{
		CurveEditor->GetSelection().Clear();
		CurveEditor->RemoveCurve(CurveID);
	};

	const auto RunCases = [this, &Fixture, &CurveEditor, CurveID](const FFrameValues& InKeys, int32 InPlayheadFrame, const FSelection& InSelection, const TArray<FBlendCase>& InCases)
	{
		for (const FBlendCase& Case : InCases)
		{
			const FString Label = FString::Printf(TEXT("[%s] %s %.1f"), InSelection.Name,
				*StaticEnum<EAnimToolBlendOperation>()->GetNameStringByValue(static_cast<int64>(Case.Mode)), Case.BlendValue);
			// A case without exact values (random noise) re-keys and blends again, up to MaxUnboundedAttempts times, until a key changes.
			const int32 Attempts = Case.Expected.IsEmpty() ? MaxUnboundedAttempts : 1;
			for (int32 Attempt = 0; Attempt < Attempts; ++Attempt)
			{
				const bool bLastAttempt = Attempt == Attempts - 1;
				KeyX(Fixture, InKeys, InPlayheadFrame);
				UControlRigSequencerEditorLibrary::ClearSelection();
				CurveEditor->GetSelection().Clear();
				if (Case.Mode == EAnimToolBlendOperation::BlendToBuffer)
				{
					// Buffers the keys, then moves the key at frame 20 to 200 so the blend has something to restore.
					CurveEditor->AddBufferedCurves({ CurveID });
					UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, FFrameNumber(20),
						FEulerTransform(FVector(200.0, 0.0, 0.0), FRotator::ZeroRotator, FVector::OneVector));
				}
				if (InSelection.KeyFrames.IsEmpty())
				{
					UControlRigSequencerEditorLibrary::SelectControlRigControls(Fixture.ControlRig, { Fixture.ControlName });
				}
				int32 Index = INDEX_NONE;
				FMovieSceneFloatChannel* Channel = GetXChannel(Fixture, Index);
				if (!TestNotNull(*FString::Printf(TEXT("%s has a location X channel"), *Label), Channel))
				{
					break;
				}
				TArray<double> SelectedBefore;
				for (const int32 KeyFrame : InSelection.KeyFrames)
				{
					const int32 KeyIndex = Channel->GetData().FindKey(ToTick(Fixture, KeyFrame));
					if (KeyIndex != INDEX_NONE)
					{
						CurveEditor->GetSelection().Add(CurveID, ECurvePointType::Key, Channel->GetData().GetHandle(KeyIndex));
						SelectedBefore.Add(Channel->GetData().GetValues()[KeyIndex].Value);
					}
				}

				if (InSelection.KeyFrames.IsEmpty())
				{
					float PlayheadValue = 0.0f;
					Channel->Evaluate(FFrameTime(ToTick(Fixture, InPlayheadFrame)), PlayheadValue);
					SelectedBefore.Add(PlayheadValue);
				}

				const FString Before = DescribeX(Fixture);
				const TArray<FString> Errors = CaptureScriptErrors([&Fixture, &Case]()
				{
					UControlRigSequencerEditorLibrary::BlendValuesOnSelected(Fixture.Sequence.Get(), Case.Mode, Case.BlendValue);
				});
				bool bPassed = true;
				if (!Case.Expected.IsEmpty())
				{
					bPassed &= TestEqual(FString::Printf(TEXT("%s raises nothing"), *Label), Errors.Num(), 0);
					for (const FFrameValue& FrameAndValue : Case.Expected)
					{
						const TOptional<double> Value = KeyValueAt(Fixture, FrameAndValue.Frame);
						bPassed &= TestTrue(FString::Printf(TEXT("%s keys %.3f at frame %d"), *Label, FrameAndValue.Value, FrameAndValue.Frame),
							Value.IsSet() && FMath::IsNearlyEqual(Value.GetValue(), FrameAndValue.Value, 0.01));
					}
				}
				else
				{
					// Without exact values, at least one selected key (or the key at the playhead) must change, within BoundedChange when set.
					TArray<double> SelectedAfter;
					for (const int32 KeyFrame : InSelection.KeyFrames.IsEmpty() ? TArray<int32>{ InPlayheadFrame } : InSelection.KeyFrames)
					{
						SelectedAfter.Add(KeyValueAt(Fixture, KeyFrame).Get(TNumericLimits<double>::Max()));
					}
					bool bChanged = false;
					bool bWithinBound = true;
					for (int32 KeyIndex = 0; KeyIndex < SelectedAfter.Num(); ++KeyIndex)
					{
						const double BeforeValue = SelectedBefore.IsValidIndex(KeyIndex) ? SelectedBefore[KeyIndex] : TNumericLimits<double>::Max();
						bChanged |= !FMath::IsNearlyEqual(SelectedAfter[KeyIndex], BeforeValue, UnboundedChangeTolerance);
						bWithinBound &= Case.BoundedChange <= 0.0 || FMath::Abs(SelectedAfter[KeyIndex] - BeforeValue) <= Case.BoundedChange;
					}
					if (!bChanged && Errors.IsEmpty() && !bLastAttempt)
					{
						continue;
					}
					bPassed &= TestEqual(FString::Printf(TEXT("%s raises nothing"), *Label), Errors.Num(), 0);
					bPassed &= TestTrue(FString::Printf(TEXT("%s changes the blended keys"), *Label), bChanged);
					bPassed &= TestTrue(FString::Printf(TEXT("%s stays within %.1f"), *Label, Case.BoundedChange), bWithinBound);
				}
				if (!bPassed)
				{
					AddInfo(FString::Printf(TEXT("%s | before %s | after %s | errors %s"), *Label, *Before, *DescribeX(Fixture), *FString::Join(Errors, TEXT(" / "))));
				}
				break;
			}
		}
	};

	// Linear keys 0:0, 5:25, 20:100, 25:125. Control selected: blends the playhead (frame 10, x 50) between the keys at 5 and 20.
	RunCases(LinearKeys, 10, { TEXT("control"), {} }, {
		{ EOp::Tween, 0.5f, { { 10, 81.25 } } }, { EOp::Tween, -0.5f, { { 10, 43.75 } } },
		{ EOp::BlendToNeighbor, 0.5f, { { 10, 75.0 } } }, { EOp::BlendToNeighbor, -0.5f, { { 10, 37.5 } } },
		{ EOp::PushPull, 0.5f, { { 10, 50.0 } } }, { EOp::PushPull, -0.5f, { { 10, 50.0 } } },
		{ EOp::BlendRelative, 0.5f, { { 10, 75.0 } } }, { EOp::BlendRelative, -0.5f, { { 10, 37.5 } } },
		{ EOp::BlendToEase, 0.5f, { { 10, 73.880 } } }, { EOp::BlendToEase, -0.5f, { { 10, 29.105 } } },
		{ EOp::SmoothRough, 0.5f, { { 10, 46.875 } } }, { EOp::SmoothRough, -0.5f, { { 10, 53.125 } } },
		{ EOp::ScaleFromNeighborLeft, 0.5f, { { 10, 75.0 } } }, { EOp::ScaleFromNeighborLeft, -0.5f, { { 10, 25.0 } } },
		{ EOp::ScaleFromNeighborRight, 0.5f, { { 10, 100.0 } } }, { EOp::ScaleFromNeighborRight, -0.5f, { { 10, 0.0 } } },
		{ EOp::EasyEase, 0.5f, { { 10, 50.0 } } }, { EOp::EasyEase, -0.5f, { { 10, 50.0 } } },
		{ EOp::BlendToTrajectory, 0.5f, { { 10, 50.0 } } }, { EOp::BlendToTrajectory, -0.5f, { { 10, 50.0 } } },
		{ EOp::BlendToMirror, 0.5f, { { 10, 0.0 } } }, { EOp::BlendToMirror, -0.5f, { { 10, 100.0 } } } });

	// Curve editor key at frame 20 selected: blended against the keys at 5 and 25 (the edit mode's models blend each selected key).
	RunCases(LinearKeys, 10, { TEXT("keys 20"), { 20 } }, {
		{ EOp::Tween, 0.5f, { { 20, 100.0 } } }, { EOp::Tween, -0.5f, { { 20, 50.0 } } },
		{ EOp::BlendToNeighbor, 0.5f, { { 20, 112.5 } } }, { EOp::BlendToNeighbor, -0.5f, { { 20, 62.5 } } },
		{ EOp::PushPull, 0.5f, { { 20, 100.0 } } }, { EOp::PushPull, -0.5f, { { 20, 100.0 } } },
		{ EOp::BlendRelative, 0.5f, { { 20, 112.5 } } }, { EOp::BlendRelative, -0.5f, { { 20, 62.5 } } },
		{ EOp::BlendToEase, 0.5f, { { 20, 122.439 } } }, { EOp::BlendToEase, -0.5f, { { 20, 72.594 } } },
		{ EOp::SmoothRough, 0.5f, { { 20, 106.25 } } }, { EOp::SmoothRough, -0.5f, { { 20, 93.75 } } },
		{ EOp::ScaleFromNeighborLeft, 0.5f, { { 20, 175.0 } } }, { EOp::ScaleFromNeighborLeft, -0.5f, { { 20, 25.0 } } },
		{ EOp::ScaleFromNeighborRight, 0.5f, { { 20, 125.0 } } }, { EOp::ScaleFromNeighborRight, -0.5f, { { 20, 75.0 } } },
		{ EOp::EasyEase, 0.5f, { { 20, 100.0 } } }, { EOp::EasyEase, -0.5f, { { 20, 100.0 } } },
		{ EOp::BlendToTrajectory, 0.5f, { { 20, 100.0 } } }, { EOp::BlendToTrajectory, -0.5f, { { 20, 12.5 } } },
		{ EOp::TimeOffset, 0.5f, { { 20, 100.0 } } }, { EOp::TimeOffset, -0.5f, { { 20, 100.0 } } },
		{ EOp::BlendToNoise, 0.5f, {}, 5.0 }, { EOp::BlendToNoise, -0.5f, {}, 5.0 },
		{ EOp::BlendToWave, 0.5f, { { 20, 95.670 } } }, { EOp::BlendToWave, -0.5f, { { 20, 104.330 } } },
		{ EOp::BlendToBuffer, 0.5f, { { 20, 150.0 } } }, { EOp::BlendToBuffer, -0.5f, { { 20, 250.0 } } },
		{ EOp::BlendToMirror, 0.5f, { { 20, 0.0 } } }, { EOp::BlendToMirror, -0.5f, { { 20, 200.0 } } } });

	// Curve editor keys at frames 5 and 20 selected: one range blended against the keys at 0 and 25.
	RunCases(LinearKeys, 10, { TEXT("keys 5+20"), { 5, 20 } }, {
		{ EOp::Tween, 0.5f, { { 5, 93.75 }, { 20, 93.75 } } }, { EOp::Tween, -0.5f, { { 5, 31.25 }, { 20, 31.25 } } },
		{ EOp::BlendToNeighbor, 0.5f, { { 5, 75.0 }, { 20, 112.5 } } }, { EOp::BlendToNeighbor, -0.5f, { { 5, 12.5 }, { 20, 50.0 } } },
		{ EOp::PushPull, 0.5f, { { 5, 25.0 }, { 20, 100.0 } } }, { EOp::PushPull, -0.5f, { { 5, 25.0 }, { 20, 100.0 } } },
		{ EOp::BlendRelative, 0.5f, { { 5, 37.5 }, { 20, 112.5 } } }, { EOp::BlendRelative, -0.5f, { { 5, 12.5 }, { 20, 87.5 } } },
		{ EOp::BlendToEase, 0.5f, { { 5, 54.506 }, { 20, 123.214 } } }, { EOp::BlendToEase, -0.5f, { { 5, 1.786 }, { 20, 70.494 } } },
		{ EOp::SmoothRough, 0.5f, { { 5, 18.75 }, { 20, 106.25 } } }, { EOp::SmoothRough, -0.5f, { { 5, 31.25 }, { 20, 93.75 } } },
		{ EOp::ScaleFromNeighborLeft, 0.5f, { { 5, 50.0 }, { 20, 200.0 } } }, { EOp::ScaleFromNeighborLeft, -0.5f, { { 5, 0.0 }, { 20, 0.0 } } },
		{ EOp::ScaleFromNeighborRight, 0.5f, { { 5, 125.0 }, { 20, 125.0 } } }, { EOp::ScaleFromNeighborRight, -0.5f, { { 5, -75.0 }, { 20, 75.0 } } },
		{ EOp::EasyEase, 0.5f, { { 5, 25.0 }, { 20, 100.0 } } }, { EOp::EasyEase, -0.5f, { { 5, 25.0 }, { 20, 100.0 } } },
		// No second key on either side to give a slope, so the trajectory blend inserts a key at the playhead instead.
		{ EOp::BlendToTrajectory, 0.5f, { { 5, 25.0 }, { 10, 50.0 }, { 20, 100.0 } } }, { EOp::BlendToTrajectory, -0.5f, { { 5, 25.0 }, { 10, 50.0 }, { 20, 100.0 } } },
		{ EOp::TimeOffset, 0.5f, { { 5, 0.0 }, { 20, 62.5 } } }, { EOp::TimeOffset, -0.5f, { { 5, 62.5 }, { 20, 125.0 } } },
		{ EOp::BlendToNoise, 0.5f, {}, 5.0 }, { EOp::BlendToNoise, -0.5f, {}, 5.0 },
		{ EOp::BlendToWave, 0.5f, { { 5, 20.670 }, { 20, 95.670 } } }, { EOp::BlendToWave, -0.5f, { { 5, 29.330 }, { 20, 104.330 } } },
		{ EOp::BlendToBuffer, 0.5f, { { 5, 25.0 }, { 20, 150.0 } } }, { EOp::BlendToBuffer, -0.5f, { { 5, 25.0 }, { 20, 250.0 } } },
		{ EOp::BlendToMirror, 0.5f, { { 5, 0.0 }, { 20, 0.0 } } }, { EOp::BlendToMirror, -0.5f, { { 5, 50.0 }, { 20, 200.0 } } } });

	// Curved keys 0:0, 5:10, 10:60, 15:80, 20:100, for the modes that act on curvature.
	// The playhead on the key at frame 10 blends it between the keys at 5 and 15; the key at 10 has two keys on either side; the range 5+10+15 has an interior key.
	RunCases(CurvedKeys, 10, { TEXT("curved control"), {} }, {
		{ EOp::PushPull, 0.5f, { { 10, 67.5 } } }, { EOp::PushPull, -0.5f, { { 10, 52.5 } } },
		{ EOp::SmoothRough, 0.5f, { { 10, 63.75 } } }, { EOp::SmoothRough, -0.5f, { { 10, 56.25 } } },
		{ EOp::BlendToTrajectory, 0.5f, { { 10, 40.0 } } }, { EOp::BlendToTrajectory, -0.5f, { { 10, 60.0 } } },
		{ EOp::BlendRelative, 0.5f, { { 10, 70.0 } } }, { EOp::BlendRelative, -0.5f, { { 10, 35.0 } } } });
	// Positive blends toward the left trajectory (0:0, 5:10, so 20 at frame 10); negative toward the right one (15:80, 20:100), which is already 60 at frame 10.
	RunCases(CurvedKeys, 12, { TEXT("curved keys 10"), { 10 } }, {
		{ EOp::PushPull, 0.5f, { { 10, 67.5 } } }, { EOp::PushPull, -0.5f, { { 10, 52.5 } } },
		{ EOp::SmoothRough, 0.5f, { { 10, 63.75 } } }, { EOp::SmoothRough, -0.5f, { { 10, 56.25 } } },
		{ EOp::BlendToTrajectory, 0.5f, { { 10, 40.0 } } }, { EOp::BlendToTrajectory, -0.5f, { { 10, 60.0 } } } });
	// EasyEase moves only the interior key; at the range's midpoint the ease and anti-ease curves agree, so both signs give the same value.
	RunCases(CurvedKeys, 12, { TEXT("curved keys 5+10+15"), { 5, 10, 15 } }, {
		{ EOp::EasyEase, 0.5f, { { 5, 10.0 }, { 10, 52.5 }, { 15, 80.0 } } }, { EOp::EasyEase, -0.5f, { { 5, 10.0 }, { 10, 52.5 }, { 15, 80.0 } } },
		{ EOp::PushPull, 0.5f, { { 5, 2.5 }, { 10, 65.0 }, { 15, 82.5 } } }, { EOp::PushPull, -0.5f, { { 5, 17.5 }, { 10, 55.0 }, { 15, 77.5 } } },
		{ EOp::SmoothRough, 0.5f, { { 5, 5.0 }, { 10, 63.75 }, { 15, 80.0 } } }, { EOp::SmoothRough, -0.5f, { { 5, 15.0 }, { 10, 56.25 }, { 15, 80.0 } } },
		{ EOp::BlendRelative, 0.5f, { { 5, 20.0 }, { 10, 70.0 }, { 15, 90.0 } } }, { EOp::BlendRelative, -0.5f, { { 5, 5.0 }, { 10, 55.0 }, { 15, 75.0 } } } });
	// The interior key at frame 8 is 30% through the range 5 to 15, so the ease (positive) and anti-ease (negative) curves give different values.
	RunCases(OffCenterKeys, 12, { TEXT("off-center keys 5+8+15"), { 5, 8, 15 } }, {
		{ EOp::EasyEase, 0.5f, { { 5, 10.0 }, { 8, 30.431 }, { 15, 80.0 } } }, { EOp::EasyEase, -0.5f, { { 5, 10.0 }, { 8, 38.848 }, { 15, 80.0 } } },
		{ EOp::EasyEase, 1.0f, { { 5, 10.0 }, { 8, 20.862 }, { 15, 80.0 } } }, { EOp::EasyEase, -1.0f, { { 5, 10.0 }, { 8, 37.695 }, { 15, 80.0 } } } });

	// A buffered X curve matches neither of the selected Y and Z curves, by name or by count, so the blend raises and changes nothing.
	KeyX(Fixture, LinearKeys, 10);
	UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, FFrameNumber(20),
		FEulerTransform(FVector(100.0, 30.0, 40.0), FRotator::ZeroRotator, FVector::OneVector));
	UControlRigSequencerEditorLibrary::ClearSelection();
	CurveEditor->GetSelection().Clear();
	CurveEditor->AddBufferedCurves({ CurveID });
	TArrayView<FMovieSceneFloatChannel*> Channels = Fixture.Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
	TArray<FCurveModelID> OtherCurves;
	TArray<double> OtherValuesBefore;
	for (const int32 OtherIndex : { ChannelIndex + 1, ChannelIndex + 2 })
	{
		const TMovieSceneChannelHandle<FMovieSceneFloatChannel> OtherHandle = Fixture.Section->GetChannelProxy().MakeHandle<FMovieSceneFloatChannel>(OtherIndex);
		TUniquePtr<FCurveModel> OtherModel = CreateCurveEditorModel(OtherHandle, UE::Sequencer::FCreateCurveEditorModelParams{ Fixture.Section, Fixture.Section, Sequencer.ToSharedRef() });
		// Gives the curve a new id rather than the id cache's match for the same section.
		OtherModel->InitCurveId();
		const FCurveModelID OtherID = CurveEditor->AddCurve(MoveTemp(OtherModel));
		OtherCurves.Add(OtherID);
		const int32 KeyIndex = Channels.IsValidIndex(OtherIndex) ? Channels[OtherIndex]->GetData().FindKey(ToTick(Fixture, 20)) : INDEX_NONE;
		if (KeyIndex != INDEX_NONE)
		{
			CurveEditor->GetSelection().Add(OtherID, ECurvePointType::Key, Channels[OtherIndex]->GetData().GetHandle(KeyIndex));
			OtherValuesBefore.Add(Channels[OtherIndex]->GetData().GetValues()[KeyIndex].Value);
		}
	}
	ON_SCOPE_EXIT
	{
		CurveEditor->GetSelection().Clear();
		for (const FCurveModelID& OtherID : OtherCurves)
		{
			CurveEditor->RemoveCurve(OtherID);
		}
	};
	if (TestEqual(TEXT("The Y and Z keys at frame 20 are selected"), OtherValuesBefore.Num(), 2))
	{
		const TArray<FString> Errors = CaptureScriptErrors([&Fixture]()
		{
			UControlRigSequencerEditorLibrary::BlendValuesOnSelected(Fixture.Sequence.Get(), EAnimToolBlendOperation::BlendToBuffer, 0.5f);
		});
		TestTrue(TEXT("Blending toward a buffer that matches no selected curve raises"), IsSingleError(Errors, TEXT("Nothing was blended")));
		const int32 YKey = Channels[ChannelIndex + 1]->GetData().FindKey(ToTick(Fixture, 20));
		const int32 ZKey = Channels[ChannelIndex + 2]->GetData().FindKey(ToTick(Fixture, 20));
		TestTrue(TEXT("The unmatched blend leaves the Y and Z keys"), YKey != INDEX_NONE && ZKey != INDEX_NONE
			&& FMath::IsNearlyEqual(Channels[ChannelIndex + 1]->GetData().GetValues()[YKey].Value, OtherValuesBefore[0], 1.e-3)
			&& FMath::IsNearlyEqual(Channels[ChannelIndex + 2]->GetData().GetValues()[ZKey].Value, OtherValuesBefore[1], 1.e-3));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
