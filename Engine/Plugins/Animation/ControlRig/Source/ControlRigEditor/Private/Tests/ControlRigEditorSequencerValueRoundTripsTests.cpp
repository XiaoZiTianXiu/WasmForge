// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigSequencerEditorLibrary.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Channels/MovieSceneChannel.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "ConstraintsScripting.h"
#include "ISequencer.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "RigSpacePickerBakeSettings.h"
#include "Rigs/RigHierarchy.h"
#include "Tests/ControlRigEditorSequencerTestUtilities.h"
#include "Transform/TransformConstraint.h"
#include "Transform/TransformableHandle.h"

namespace UE::ControlRigEditor::Tests::ValueRoundTrips
{
	/** The display-rate frames the round trip scenarios key and compare at. */
	const TArray<FFrameNumber> KeyedFrames = { FFrameNumber(0), FFrameNumber(10), FFrameNumber(20) };

	/** Converts a display-rate frame of the fixture sequence to tick resolution. */
	FFrameNumber ToTick(const FControlRigSequenceFixture& InFixture, int32 InDisplayFrame)
	{
		const UMovieScene* MovieScene = InFixture.Sequence->GetMovieScene();
		return FFrameRate::TransformTime(FFrameTime(InDisplayFrame), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).RoundToFrame();
	}

	/** Moves the Sequencer playhead to a display-rate frame of the fixture sequence. */
	void MovePlayhead(const FControlRigSequenceFixture& InFixture, int32 InDisplayFrame)
	{
		if (const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer())
		{
			Sequencer->SetGlobalTime(FFrameTime(ToTick(InFixture, InDisplayFrame)));
		}
	}

	/** True when any float channel of the fixture section has a key at the display-rate frame. */
	bool HasKeyAt(const FControlRigSequenceFixture& InFixture, int32 InDisplayFrame)
	{
		const FFrameNumber Tick = ToTick(InFixture, InDisplayFrame);
		for (const FMovieSceneFloatChannel* Channel : InFixture.Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>())
		{
			if (Channel && Channel->GetData().FindKey(Tick) != INDEX_NONE)
			{
				return true;
			}
		}
		return false;
	}

	/** The number of keys across every float channel of the fixture section. */
	int32 CountKeys(const FControlRigSequenceFixture& InFixture)
	{
		int32 NumKeys = 0;
		for (const FMovieSceneFloatChannel* Channel : InFixture.Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>())
		{
			NumKeys += Channel ? Channel->GetNumKeys() : 0;
		}
		return NumKeys;
	}

	bool IsNearlyEqual(const FTransform& A, const FTransform& B)
	{
		return A.GetLocation().Equals(B.GetLocation(), 0.1) && A.GetRotation().Equals(B.GetRotation(), 0.001) && A.GetScale3D().Equals(B.GetScale3D(), 0.001);
	}

	bool IsNearlyEqual(const FEulerTransform& A, const FEulerTransform& B)
	{
		return A.GetLocation().Equals(B.GetLocation(), 0.1) && A.Rotation.Equals(B.Rotation, 0.1);
	}

	/** Keys the root control and the parented control at KeyedFrames with distinct translations and rotations, so the parent moves under the child. */
	void KeyAnimation(const FControlRigSequenceFixture& InFixture)
	{
		for (int32 Index = 0; Index < KeyedFrames.Num(); ++Index)
		{
			const double Step = static_cast<double>(Index);
			UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(InFixture.Sequence.Get(), InFixture.ControlRig, InFixture.ControlName, KeyedFrames[Index],
				FEulerTransform(FVector(20.0 * Step, 5.0 * Step, 0.0), FRotator(0.0, 15.0 * Step, 0.0), FVector::OneVector));
			UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(InFixture.Sequence.Get(), InFixture.ControlRig, InFixture.ParentedControlName, KeyedFrames[Index],
				FEulerTransform(FVector(10.0, 10.0 * Step, 5.0 + 5.0 * Step), FRotator(10.0 * Step, 0.0, 20.0 * Step), FVector::OneVector));
		}
	}

	/** The parented control's world transforms and local values at the frames. */
	struct FPose
	{
		TArray<FTransform> World;
		TArray<FEulerTransform> Local;
	};

	FPose CapturePose(const FControlRigSequenceFixture& InFixture, const TArray<FFrameNumber>& InFrames)
	{
		FPose Pose;
		Pose.World = UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(InFixture.Sequence.Get(), InFixture.ControlRig, InFixture.ParentedControlName, InFrames);
		Pose.Local = UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransforms(InFixture.Sequence.Get(), InFixture.ControlRig, InFixture.ParentedControlName, InFrames);
		return Pose;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerValueRoundTripsTest,
	"AI.ControlRigEditorSequencer.ValueRoundTrips",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerValueRoundTripsTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::ValueRoundTrips;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	if (Fixture.ParentedControlName == NAME_None)
	{
		AddWarning(TEXT("The fixture rig has no parented EulerTransform control; value round trips skipped"));
		return true;
	}
	ULevelSequence* Sequence = Fixture.Sequence.Get();
	UControlRig* ControlRig = Fixture.ControlRig;
	const FName Child = Fixture.ParentedControlName;

	const TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, Sequence, ControlRig, Child]()
	{
		// Local, singular.
		KeyAnimation(Fixture);
		for (const FFrameNumber& Frame : KeyedFrames)
		{
			TestTrue(FString::Printf(TEXT("Setting a local value keys frame %d"), Frame.Value), HasKeyAt(Fixture, Frame.Value));
		}
		const FEulerTransform At10 = UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransform(Sequence, ControlRig, Child, FFrameNumber(10));
		TestTrue(TEXT("The local value at a key round trips"), IsNearlyEqual(At10, FEulerTransform(FVector(10.0, 10.0, 10.0), FRotator(10.0, 0.0, 20.0), FVector::OneVector)));

		// Between keys, the value is interpolated between its neighbors.
		const FEulerTransform At5 = UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransform(Sequence, ControlRig, Child, FFrameNumber(5));
		TestTrue(TEXT("A value between keys lies between its neighbors"), At5.GetLocation().Y > 0.0 && At5.GetLocation().Y < 10.0);

		// Local, plural.
		const TArray<FFrameNumber> PluralFrames = { FFrameNumber(30), FFrameNumber(40) };
		const TArray<FEulerTransform> PluralValues = {
			FEulerTransform(FVector(1.0, 2.0, 3.0), FRotator(0.0, 45.0, 0.0), FVector::OneVector),
			FEulerTransform(FVector(4.0, 5.0, 6.0), FRotator(0.0, -45.0, 0.0), FVector::OneVector) };
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransforms(Sequence, ControlRig, Child, PluralFrames, PluralValues);
		const TArray<FEulerTransform> PluralRead = UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransforms(Sequence, ControlRig, Child, PluralFrames);
		if (TestEqual(TEXT("The plural getter returns one value per frame"), PluralRead.Num(), PluralValues.Num()))
		{
			for (int32 Index = 0; Index < PluralValues.Num(); ++Index)
			{
				TestTrue(FString::Printf(TEXT("The plural local value at frame %d round trips"), PluralFrames[Index].Value), IsNearlyEqual(PluralRead[Index], PluralValues[Index]));
			}
		}

		// The batch reader agrees with the typed getter.
		const TArray<FArrayOfRigControlValues> Batch = UControlRigSequencerEditorLibrary::GetControlValues(Sequence, ControlRig, { Child }, PluralFrames);
		if (TestEqual(TEXT("GetControlValues returns the control"), Batch.Num(), 1) && TestEqual(TEXT("GetControlValues returns one value per frame"), Batch[0].Values.Num(), PluralFrames.Num()))
		{
			for (int32 Index = 0; Index < PluralValues.Num(); ++Index)
			{
				const FEulerTransform BatchValue = Batch[0].Values[Index].Get<FRigControlValue::FEulerTransform_Float>().ToTransform();
				TestTrue(FString::Printf(TEXT("GetControlValues at frame %d matches the typed getter"), PluralFrames[Index].Value), IsNearlyEqual(BatchValue, PluralValues[Index]));
			}
		}

		// Tick resolution frames address the same time as display-rate frames.
		const FEulerTransform TickValue(FVector(7.0, 8.0, 9.0), FRotator(0.0, 30.0, 0.0), FVector::OneVector);
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Sequence, ControlRig, Child, ToTick(Fixture, 50), TickValue, EMovieSceneTimeUnit::TickResolution);
		TestTrue(TEXT("A value set in tick resolution reads back in display rate"),
			IsNearlyEqual(UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransform(Sequence, ControlRig, Child, FFrameNumber(50)), TickValue));

		// Without bSetKey the value is keyed only when Sequencer's auto-key is on.
		if (const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer())
		{
			const EAutoChangeMode PreviousAutoChangeMode = Sequencer->GetAutoChangeMode();
			ON_SCOPE_EXIT
			{
				Sequencer->SetAutoChangeMode(PreviousAutoChangeMode);
			};
			const FEulerTransform UnkeyedValue(FVector(99.0, 0.0, 0.0), FRotator::ZeroRotator, FVector::OneVector);

			Sequencer->SetAutoChangeMode(EAutoChangeMode::None);
			const int32 KeysWithAutoKeyOff = CountKeys(Fixture);
			UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Sequence, ControlRig, Child, FFrameNumber(65), UnkeyedValue, EMovieSceneTimeUnit::DisplayRate, false);
			TestEqual(TEXT("Setting a value with bSetKey false and auto-key off adds no key"), CountKeys(Fixture), KeysWithAutoKeyOff);

			Sequencer->SetAutoChangeMode(EAutoChangeMode::AutoKey);
			const int32 KeysWithAutoKeyOn = CountKeys(Fixture);
			UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Sequence, ControlRig, Child, FFrameNumber(66), UnkeyedValue, EMovieSceneTimeUnit::DisplayRate, false);
			TestTrue(TEXT("Setting a value with bSetKey false and auto-key on keys it"), CountKeys(Fixture) > KeysWithAutoKeyOn);
		}

		// World, singular: the target reads back and the local value changes to reach it.
		const FTransform WorldTarget(FRotator(0.0, 60.0, 0.0), FVector(30.0, -20.0, 40.0));
		UControlRigSequencerEditorLibrary::SetControlRigWorldTransform(Sequence, ControlRig, Child, FFrameNumber(15), WorldTarget);
		TestTrue(TEXT("Setting a world transform keys the frame"), HasKeyAt(Fixture, 15));
		const FTransform World15 = UControlRigSequencerEditorLibrary::GetControlRigWorldTransform(Sequence, ControlRig, Child, FFrameNumber(15));
		if (!TestTrue(TEXT("A world transform round trips"), IsNearlyEqual(World15, WorldTarget)))
		{
			AddInfo(FString::Printf(TEXT("Set %s, read back %s"), *WorldTarget.ToString(), *World15.ToString()));
		}

		// World, plural.
		const TArray<FFrameNumber> WorldFrames = { FFrameNumber(70), FFrameNumber(80) };
		const TArray<FTransform> WorldTargets = { FTransform(FRotator(0.0, 10.0, 0.0), FVector(5.0, 5.0, 5.0)), FTransform(FRotator(20.0, 0.0, 0.0), FVector(-5.0, 15.0, 25.0)) };
		UControlRigSequencerEditorLibrary::SetControlRigWorldTransforms(Sequence, ControlRig, Child, WorldFrames, WorldTargets);
		const TArray<FTransform> WorldRead = UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(Sequence, ControlRig, Child, WorldFrames);
		for (int32 Index = 0; Index < WorldTargets.Num() && WorldRead.IsValidIndex(Index); ++Index)
		{
			TestTrue(FString::Printf(TEXT("The plural world transform at frame %d round trips"), WorldFrames[Index].Value), IsNearlyEqual(WorldRead[Index], WorldTargets[Index]));
		}

		// A local key moves the world transform.
		const FTransform WorldBeforeLocal = UControlRigSequencerEditorLibrary::GetControlRigWorldTransform(Sequence, ControlRig, Child, FFrameNumber(20));
		FEulerTransform Local20 = UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransform(Sequence, ControlRig, Child, FFrameNumber(20));
		Local20.SetLocation(Local20.GetLocation() + FVector(0.0, 0.0, 25.0));
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Sequence, ControlRig, Child, FFrameNumber(20), Local20);
		const FTransform WorldAfterLocal = UControlRigSequencerEditorLibrary::GetControlRigWorldTransform(Sequence, ControlRig, Child, FFrameNumber(20));
		TestFalse(TEXT("Keying a local value moves the world transform"), WorldAfterLocal.GetLocation().Equals(WorldBeforeLocal.GetLocation(), 0.1));
		TestTrue(TEXT("Keying a local value moves the world transform by the local offset's length"),
			FMath::IsNearlyEqual((WorldAfterLocal.GetLocation() - WorldBeforeLocal.GetLocation()).Size(), 25.0, 0.1));

		// Moving the parent carries the child in world space and leaves its local value alone.
		const FTransform ChildWorldBefore = UControlRigSequencerEditorLibrary::GetControlRigWorldTransform(Sequence, ControlRig, Child, FFrameNumber(10));
		const FEulerTransform ChildLocalBefore = UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransform(Sequence, ControlRig, Child, FFrameNumber(10));
		FEulerTransform Parent10 = UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransform(Sequence, ControlRig, Fixture.ControlName, FFrameNumber(10));
		Parent10.SetLocation(Parent10.GetLocation() + FVector(30.0, 0.0, 0.0));
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Sequence, ControlRig, Fixture.ControlName, FFrameNumber(10), Parent10);
		TestFalse(TEXT("Moving the parent moves the child's world transform"),
			UControlRigSequencerEditorLibrary::GetControlRigWorldTransform(Sequence, ControlRig, Child, FFrameNumber(10)).GetLocation().Equals(ChildWorldBefore.GetLocation(), 0.1));
		TestTrue(TEXT("Moving the parent leaves the child's local value"),
			IsNearlyEqual(UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransform(Sequence, ControlRig, Child, FFrameNumber(10)), ChildLocalBefore));
	});
	TestEqual(TEXT("Value round trips raise nothing"), Errors.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerSpaceSwitchRoundTripsTest,
	"AI.ControlRigEditorSequencer.SpaceSwitchRoundTrips",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerSpaceSwitchRoundTripsTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::ValueRoundTrips;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	if (Fixture.ParentedControlName == NAME_None)
	{
		AddWarning(TEXT("The fixture rig has no parented EulerTransform control; space switch round trips skipped"));
		return true;
	}
	ULevelSequence* Sequence = Fixture.Sequence.Get();
	UControlRig* ControlRig = Fixture.ControlRig;
	const FName Child = Fixture.ParentedControlName;

	const TArray<FString> Errors = CaptureScriptErrors([this, &Fixture, Sequence, ControlRig, Child]()
	{
		KeyAnimation(Fixture);
		const FPose Before = CapturePose(Fixture, KeyedFrames);
		const auto ExpectWorldHolds = [this, &Fixture, &Before](const TCHAR* InStep)
		{
			const FPose After = CapturePose(Fixture, KeyedFrames);
			for (int32 Index = 0; Index < KeyedFrames.Num() && After.World.IsValidIndex(Index) && Before.World.IsValidIndex(Index); ++Index)
			{
				if (!TestTrue(FString::Printf(TEXT("%s keeps the world transform at frame %d"), InStep, KeyedFrames[Index].Value), IsNearlyEqual(After.World[Index], Before.World[Index])))
				{
					AddInfo(FString::Printf(TEXT("Before %s, after %s"), *Before.World[Index].ToString(), *After.World[Index].ToString()));
				}
			}
			return After;
		};

		// Switching to world space at frame 10 keeps the world pose and changes the local values from frame 10 on.
		TestTrue(TEXT("Keying world space succeeds"), UControlRigSequencerEditorLibrary::SetControlRigSpace(Sequence, ControlRig, Child,
			UControlRigSequencerEditorLibrary::GetWorldSpaceReferenceKey(), FFrameNumber(10)));
		const FPose InWorld = ExpectWorldHolds(TEXT("Switching to world space"));
		if (InWorld.Local.Num() == KeyedFrames.Num() && Before.Local.Num() == KeyedFrames.Num())
		{
			TestTrue(TEXT("The local value before the switch is unchanged"), IsNearlyEqual(InWorld.Local[0], Before.Local[0]));
			TestFalse(TEXT("The local value at the switch changes"), IsNearlyEqual(InWorld.Local[1], Before.Local[1]));
			TestFalse(TEXT("The local value after the switch changes"), IsNearlyEqual(InWorld.Local[2], Before.Local[2]));
		}

		// A world transform set while in world space reads back.
		const FTransform WorldTarget(FRotator(0.0, 45.0, 0.0), FVector(40.0, 30.0, 20.0));
		UControlRigSequencerEditorLibrary::SetControlRigWorldTransform(Sequence, ControlRig, Child, FFrameNumber(15), WorldTarget);
		TestTrue(TEXT("A world transform set in world space round trips"),
			IsNearlyEqual(UControlRigSequencerEditorLibrary::GetControlRigWorldTransform(Sequence, ControlRig, Child, FFrameNumber(15)), WorldTarget));

		// Switching back to the default parent at frame 20 keeps the world pose and restores the original local value there.
		TestTrue(TEXT("Keying the default parent succeeds"), UControlRigSequencerEditorLibrary::SetControlRigSpace(Sequence, ControlRig, Child,
			URigHierarchy::GetDefaultParentKey(), FFrameNumber(20)));
		const FPose BackInParent = ExpectWorldHolds(TEXT("Switching back to the default parent"));
		if (BackInParent.Local.Num() == KeyedFrames.Num() && Before.Local.Num() == KeyedFrames.Num())
		{
			TestTrue(TEXT("The local value back in the default parent matches the original"), IsNearlyEqual(BackInParent.Local[2], Before.Local[2]));
		}

		// Baking into the default parent keeps the world pose.
		FRigSpacePickerBakeSettings BakeSettings;
		BakeSettings.TargetSpace = URigHierarchy::GetDefaultParentKey();
		BakeSettings.Settings.StartFrame = FFrameNumber(0);
		BakeSettings.Settings.EndFrame = FFrameNumber(20);
		BakeSettings.Settings.BakingKeySettings = EBakingKeySettings::AllFrames;
		TestTrue(TEXT("Baking the space succeeds"), UControlRigSequencerEditorLibrary::BakeControlRigSpace(Sequence, ControlRig, { Child }, BakeSettings));
		ExpectWorldHolds(TEXT("Baking the space"));
		TestTrue(TEXT("The world transform set in world space survives the bake"),
			IsNearlyEqual(UControlRigSequencerEditorLibrary::GetControlRigWorldTransform(Sequence, ControlRig, Child, FFrameNumber(15)), WorldTarget));
	});
	TestEqual(TEXT("Space switch round trips raise nothing"), Errors.Num(), 0);
	return true;
}

namespace UE::ControlRigEditor::Tests::ValueRoundTrips
{
	/**
	 * Parent-constrains the fixture's parented control to InParentObject at frame 10 with AddConstraintBetween, then checks that the world pose holds while local values change,
	 * that the control follows its parent, that a world set under the constraint round trips, and that baking keeps the world pose.
	 * InKeyParentAtFrame20 keys the parent at frame 20 offset from its keyed transform by a world-space vector.
	 */
	void RunConstraintScenario(FAutomationTestBase& InTest, const TCHAR* InLabel, const FControlRigSequenceFixture& InFixture,
		UObject* InParentObject, const FName InParentAttachment, TFunctionRef<void(const FVector&)> InKeyParentAtFrame20)
	{
		ULevelSequence* Sequence = InFixture.Sequence.Get();
		UControlRig* ControlRig = InFixture.ControlRig;
		UWorld* World = InFixture.World;
		const FName Child = InFixture.ParentedControlName;
		UTickableConstraint* Constraint = nullptr;
		ON_SCOPE_EXIT
		{
			if (Constraint)
			{
				UConstraintsScriptingLibrary::RemoveThisConstraint(World, Constraint);
			}
		};

		const TArray<FString> Errors = CaptureScriptErrors([&InTest, InLabel, &InFixture, Sequence, ControlRig, World, Child, InParentObject, InParentAttachment, &InKeyParentAtFrame20, &Constraint]()
		{
			KeyAnimation(InFixture);
			const FPose Before = CapturePose(InFixture, KeyedFrames);
			const auto ExpectWorldHolds = [&InTest, InLabel, &InFixture, &Before](const TCHAR* InStep)
			{
				const FPose After = CapturePose(InFixture, KeyedFrames);
				for (int32 Index = 0; Index < KeyedFrames.Num() && After.World.IsValidIndex(Index) && Before.World.IsValidIndex(Index); ++Index)
				{
					if (!InTest.TestTrue(FString::Printf(TEXT("%s: %s keeps the world transform at frame %d"), InLabel, InStep, KeyedFrames[Index].Value),
						IsNearlyEqual(After.World[Index], Before.World[Index])))
					{
						InTest.AddInfo(FString::Printf(TEXT("Before %s, after %s"), *Before.World[Index].ToString(), *After.World[Index].ToString()));
					}
				}
				return After;
			};

			// Constraining at frame 10 keeps the world pose and changes the local values from frame 10 on.
			MovePlayhead(InFixture, 10);
			Constraint = UControlRigSequencerEditorLibrary::AddConstraintBetween(World, ETransformConstraintType::Parent, ControlRig, Child, InParentObject, InParentAttachment, true);
			if (!InTest.TestNotNull(FString::Printf(TEXT("%s: the constraint is added"), InLabel), Constraint))
			{
				return;
			}
			InTest.TestTrue(FString::Printf(TEXT("%s: the constraint is found for its child object"), InLabel),
				UControlRigSequencerEditorLibrary::GetConstraintsForObject(World, ControlRig, Child).Contains(Constraint));
			InTest.TestTrue(FString::Printf(TEXT("%s: the constraint is found for a new handle to its child"), InLabel),
				UControlRigSequencerEditorLibrary::GetConstraintsForHandle(World, UConstraintsScriptingLibrary::CreateTransformableHandle(World, ControlRig, Child)).Contains(Constraint));
			TArray<bool> Actives;
			TArray<FFrameNumber> KeyFrames;
			UControlRigSequencerEditorLibrary::GetConstraintKeys(Constraint, InFixture.Section, Actives, KeyFrames);
			const int32 KeyIndex = KeyFrames.IndexOfByKey(FFrameNumber(10));
			InTest.TestTrue(FString::Printf(TEXT("%s: the constraint is keyed active at frame 10"), InLabel), KeyIndex != INDEX_NONE && Actives[KeyIndex]);

			const FPose Constrained = ExpectWorldHolds(TEXT("adding the constraint"));
			if (Constrained.Local.Num() == KeyedFrames.Num() && Before.Local.Num() == KeyedFrames.Num())
			{
				InTest.TestTrue(FString::Printf(TEXT("%s: the local value before the constraint is unchanged"), InLabel), IsNearlyEqual(Constrained.Local[0], Before.Local[0]));
				InTest.TestFalse(FString::Printf(TEXT("%s: the local value under the constraint changes"), InLabel), IsNearlyEqual(Constrained.Local[2], Before.Local[2]));
			}

			// The constrained control follows its keyed parent, and returns when the parent's key is restored.
			const FVector ParentOffset(0.0, 0.0, 50.0);
			InKeyParentAtFrame20(ParentOffset);
			const FTransform Followed = UControlRigSequencerEditorLibrary::GetControlRigWorldTransform(Sequence, ControlRig, Child, FFrameNumber(20));
			if (!InTest.TestTrue(FString::Printf(TEXT("%s: the constrained control follows its parent"), InLabel),
				Constrained.World.IsValidIndex(2) && Followed.GetLocation().Equals(Constrained.World[2].GetLocation() + ParentOffset, 0.1)))
			{
				InTest.AddInfo(FString::Printf(TEXT("Child before %s, after keying the parent +50 Z %s"),
					Constrained.World.IsValidIndex(2) ? *Constrained.World[2].GetLocation().ToString() : TEXT("none"), *Followed.GetLocation().ToString()));
			}
			InKeyParentAtFrame20(FVector::ZeroVector);
			ExpectWorldHolds(TEXT("restoring the parent key"));

			// A world transform set while constrained reads back.
			const FTransform WorldTarget(FRotator(0.0, -30.0, 0.0), FVector(60.0, 10.0, 35.0));
			UControlRigSequencerEditorLibrary::SetControlRigWorldTransform(Sequence, ControlRig, Child, FFrameNumber(15), WorldTarget);
			InTest.TestTrue(FString::Printf(TEXT("%s: a world transform set under the constraint round trips"), InLabel),
				IsNearlyEqual(UControlRigSequencerEditorLibrary::GetControlRigWorldTransform(Sequence, ControlRig, Child, FFrameNumber(15)), WorldTarget));

			// Baking the constraint keeps the world pose.
			InTest.TestTrue(FString::Printf(TEXT("%s: baking the constraint succeeds"), InLabel), UControlRigSequencerEditorLibrary::BakeConstraint(World, Constraint, {}));
			ExpectWorldHolds(TEXT("baking the constraint"));
			InTest.TestTrue(FString::Printf(TEXT("%s: the world transform set under the constraint survives the bake"), InLabel),
				IsNearlyEqual(UControlRigSequencerEditorLibrary::GetControlRigWorldTransform(Sequence, ControlRig, Child, FFrameNumber(15)), WorldTarget));
		});
		InTest.TestEqual(FString::Printf(TEXT("%s: constraint round trips raise nothing"), InLabel), Errors.Num(), 0);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerConstraintRoundTripsTest,
	"AI.ControlRigEditorSequencer.ConstraintRoundTrips",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerConstraintRoundTripsTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::ValueRoundTrips;

	// Parent: a scene component on an actor bound in the sequence with a keyed Transform track.
	{
		FControlRigSequenceFixture Fixture;
		if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
		{
			return false;
		}
		if (Fixture.ParentedControlName == NAME_None)
		{
			AddWarning(TEXT("The fixture rig has no parented EulerTransform control; constraint round trips skipped"));
			return true;
		}
		const FTransform ParentTransform(FRotator(0.0, 30.0, 0.0), FVector(100.0, 50.0, 25.0));
		FBoundSkeletalCube ParentCube(Fixture, ParentTransform);
		UMovieScene3DTransformSection* ParentSection = ParentCube.IsValid() ? AddTransformSection(Fixture, ParentCube.Binding.BindingID) : nullptr;
		if (!TestNotNull(TEXT("The parent actor is bound with a Transform section"), ParentSection))
		{
			return false;
		}
		for (const FFrameNumber& Frame : KeyedFrames)
		{
			KeyTransform(Fixture, ParentSection, Frame.Value, ParentTransform);
		}

		TArray<FString> InputErrors = CaptureScriptErrors([&Fixture, &ParentCube]()
		{
			UControlRigSequencerEditorLibrary::AddConstraintBetween(Fixture.World, ETransformConstraintType::Parent, Fixture.ControlRig, TEXT("NoSuchControl"), ParentCube.Actor.Get(), NAME_None, true);
		});
		TestTrue(TEXT("Constraining an unknown control raises"), IsSingleError(InputErrors, TEXT("Control 'NoSuchControl' does not exist")));
		InputErrors = CaptureScriptErrors([&Fixture, &ParentCube]()
		{
			UControlRigSequencerEditorLibrary::AddConstraintBetween(Fixture.World, ETransformConstraintType::Parent, Fixture.ControlRig, Fixture.ParentedControlName, ParentCube.Actor.Get(), TEXT("NoSuchSocket"), true);
		});
		TestTrue(TEXT("Constraining to an unknown socket raises"), IsSingleError(InputErrors, TEXT("Socket 'NoSuchSocket' does not exist")));
		InputErrors = CaptureScriptErrors([&Fixture]()
		{
			UControlRigSequencerEditorLibrary::AddConstraintBetween(Fixture.World, ETransformConstraintType::Parent, Fixture.ControlRig, Fixture.ParentedControlName, nullptr, NAME_None, true);
		});
		TestTrue(TEXT("Constraining to a null parent raises"), IsSingleError(InputErrors, TEXT("AddConstraintBetween: The parent object is null")));
		InputErrors = CaptureScriptErrors([&Fixture]()
		{
			UControlRigSequencerEditorLibrary::AddConstraintBetween(Fixture.World, ETransformConstraintType::Parent, Fixture.ControlRig, Fixture.ParentedControlName, Fixture.Sequence.Get(), NAME_None, true);
		});
		TestTrue(TEXT("Constraining to an object that is not transformable raises"), IsSingleError(InputErrors, TEXT("is not a Control Rig, a scene component or an actor")));

		// RemoveConstraint removes a constraint once, and raises for a null world or constraint, or one already removed.
		UTickableConstraint* ToRemove = nullptr;
		InputErrors = CaptureScriptErrors([&Fixture, &ParentCube, &ToRemove]()
		{
			ToRemove = UControlRigSequencerEditorLibrary::AddConstraintBetween(Fixture.World, ETransformConstraintType::Parent, Fixture.ControlRig, Fixture.ParentedControlName, ParentCube.Actor.Get(), NAME_None, true);
		});
		TestTrue(TEXT("Adding a constraint to remove succeeds"), InputErrors.IsEmpty() && ToRemove != nullptr);
		bool bRemoved = false;
		InputErrors = CaptureScriptErrors([&Fixture, ToRemove, &bRemoved]() { bRemoved = UControlRigSequencerEditorLibrary::RemoveConstraint(Fixture.World, ToRemove, false); });
		TestTrue(TEXT("Removing the constraint succeeds"), bRemoved && InputErrors.IsEmpty());
		TestFalse(TEXT("The removed constraint is no longer found for its child"),
			UControlRigSequencerEditorLibrary::GetConstraintsForObject(Fixture.World, Fixture.ControlRig, Fixture.ParentedControlName).Contains(ToRemove));
		InputErrors = CaptureScriptErrors([&Fixture, ToRemove]() { UControlRigSequencerEditorLibrary::RemoveConstraint(Fixture.World, ToRemove); });
		TestTrue(TEXT("Removing a removed constraint raises"), IsSingleError(InputErrors, TEXT("is not in the world")));
		InputErrors = CaptureScriptErrors([&Fixture]() { UControlRigSequencerEditorLibrary::RemoveConstraint(Fixture.World, nullptr); });
		TestTrue(TEXT("Removing a null constraint raises"), IsSingleError(InputErrors, TEXT("RemoveConstraint: The constraint is null")));
		InputErrors = CaptureScriptErrors([ToRemove]() { UControlRigSequencerEditorLibrary::RemoveConstraint(nullptr, ToRemove); });
		TestTrue(TEXT("Removing from a null world raises"), IsSingleError(InputErrors, TEXT("RemoveConstraint: The world is null")));

		RunConstraintScenario(*this, TEXT("Actor parent"), Fixture, ParentCube.Actor.Get(), NAME_None, [&Fixture, ParentSection, &ParentTransform](const FVector& InOffset)
		{
			KeyTransform(Fixture, ParentSection, 20, FTransform(ParentTransform.GetRotation(), ParentTransform.GetLocation() + InOffset));
		});
	}

	// Parent: a control on a second Control Rig track in the sequence.
	{
		FControlRigSequenceFixture Fixture;
		if (!TestTrue(TEXT("Second fixture is open with an FK Control Rig track"), Fixture.IsValid()))
		{
			return false;
		}
		FBoundSkeletalCube ParentCube(Fixture, FTransform(FRotator(0.0, -20.0, 0.0), FVector(-80.0, 40.0, 10.0)));
		UControlRig* ParentRig = ParentCube.IsValid() ? AddFKControlRigTrack(Fixture, ParentCube.Binding) : nullptr;
		if (!TestNotNull(TEXT("The parent actor is bound with an FK Control Rig track"), ParentRig) || !ParentRig || !ParentRig->FindControl(Fixture.ControlName))
		{
			return false;
		}
		const FName ParentControl = Fixture.ControlName;

		FTransform ParentWorldAt20;
		const TArray<FString> SetupErrors = CaptureScriptErrors([&Fixture, ParentRig, ParentControl, &ParentWorldAt20]()
		{
			for (const FFrameNumber& Frame : KeyedFrames)
			{
				UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Fixture.Sequence.Get(), ParentRig, ParentControl, Frame,
					FEulerTransform(FVector(5.0, 0.0, 0.0), FRotator(0.0, 10.0, 0.0), FVector::OneVector));
			}
			ParentWorldAt20 = UControlRigSequencerEditorLibrary::GetControlRigWorldTransform(Fixture.Sequence.Get(), ParentRig, ParentControl, FFrameNumber(20));
		});
		TestEqual(TEXT("Keying the parent rig raises nothing"), SetupErrors.Num(), 0);

		RunConstraintScenario(*this, TEXT("Control parent"), Fixture, ParentRig, ParentControl, [&Fixture, ParentRig, ParentControl, &ParentWorldAt20](const FVector& InOffset)
		{
			UControlRigSequencerEditorLibrary::SetControlRigWorldTransform(Fixture.Sequence.Get(), ParentRig, ParentControl, FFrameNumber(20),
				FTransform(ParentWorldAt20.GetRotation(), ParentWorldAt20.GetLocation() + InOffset));
		});
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerRigDrivenControlsTest,
	"AI.ControlRigEditorSequencer.RigDrivenControls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerRigDrivenControlsTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::ValueRoundTrips;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	ULevelSequence* Sequence = Fixture.Sequence.Get();
	UControlRig* ControlRig = Fixture.ControlRig;
	const FName Control = Fixture.ControlName;

	TArray<FString> Errors = CaptureScriptErrors([Sequence, ControlRig, Control]()
	{
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Sequence, ControlRig, Control, FFrameNumber(10),
			FEulerTransform(FVector(10.0, 0.0, 0.0), FRotator::ZeroRotator, FVector::OneVector));
	});
	TestEqual(TEXT("Setting an undriven control raises nothing"), Errors.Num(), 0);

	// Simulates rig logic that writes the control after every execution, as FK/IK matching does.
	FName DrivenControl = Control;
	const FRigControlValue DrivenValue = FRigControlValue::Make<FRigControlValue::FEulerTransform_Float>(
		FEulerTransform(FVector(-40.0, 20.0, 5.0), FRotator(0.0, 25.0, 0.0), FVector::OneVector));
	const FDelegateHandle DrivenHandle = ControlRig->OnExecuted_AnyThread().AddLambda([ControlRig, &DrivenControl, DrivenValue](URigVMHost*, const FName&)
	{
		if (FRigControlElement* Element = ControlRig->FindControl(DrivenControl))
		{
			ControlRig->GetHierarchy()->SetControlValue(Element, DrivenValue, ERigControlValueType::Current);
		}
	});
	bool bDriven = true;
	ON_SCOPE_EXIT
	{
		if (bDriven)
		{
			ControlRig->OnExecuted_AnyThread().Remove(DrivenHandle);
		}
	};

	const int32 KeysBefore = CountKeys(Fixture);
	// The local setters check the rig only at the current time.
	MovePlayhead(Fixture, 20);
	Errors = CaptureScriptErrors([Sequence, ControlRig, Control]()
	{
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Sequence, ControlRig, Control, FFrameNumber(20),
			FEulerTransform(FVector(30.0, 0.0, 0.0), FRotator::ZeroRotator, FVector::OneVector));
	});
	TestTrue(TEXT("Keying a driven control raises"), IsSingleError(Errors, TEXT("is driven by the rig")));
	TestEqual(TEXT("Keying a driven control adds no key"), CountKeys(Fixture), KeysBefore);

	Errors = CaptureScriptErrors([Sequence, ControlRig, Control]()
	{
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Sequence, ControlRig, Control, FFrameNumber(20),
			FEulerTransform(FVector(30.0, 0.0, 0.0), FRotator::ZeroRotator, FVector::OneVector), EMovieSceneTimeUnit::DisplayRate, false);
	});
	TestTrue(TEXT("Setting a driven control without a key raises"), IsSingleError(Errors, TEXT("is driven by the rig")));

	MovePlayhead(Fixture, 30);
	Errors = CaptureScriptErrors([Sequence, ControlRig, Control]()
	{
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransforms(Sequence, ControlRig, Control, { FFrameNumber(30), FFrameNumber(40) },
			{ FEulerTransform(FVector(1.0, 0.0, 0.0), FRotator::ZeroRotator, FVector::OneVector), FEulerTransform(FVector(2.0, 0.0, 0.0), FRotator::ZeroRotator, FVector::OneVector) });
	});
	TestTrue(TEXT("Keying a driven control at several frames raises"), IsSingleError(Errors, TEXT("is driven by the rig")));
	TestEqual(TEXT("Keying a driven control at several frames adds no key"), CountKeys(Fixture), KeysBefore);

	Errors = CaptureScriptErrors([Sequence, ControlRig, Control]()
	{
		UControlRigSequencerEditorLibrary::SetControlRigWorldTransform(Sequence, ControlRig, Control, FFrameNumber(25), FTransform(FVector(15.0, 15.0, 15.0)));
	});
	TestTrue(TEXT("Setting a driven control's world transform raises"), IsSingleError(Errors, TEXT("is driven by the rig")));
	TestEqual(TEXT("Setting a driven control's world transform adds no key"), CountKeys(Fixture), KeysBefore);

	// An undriven parent and a driven child: the pivot raises before keying either.
	if (Fixture.ParentedControlName != NAME_None)
	{
		DrivenControl = Fixture.ParentedControlName;
		Errors = CaptureScriptErrors([&Fixture, Sequence, ControlRig, Control]()
		{
			UControlRigSequencerEditorLibrary::TransformControlsAboutPivot(Sequence, ControlRig, { Control, Fixture.ParentedControlName }, { FFrameNumber(30), FFrameNumber(40) },
				FTransform(FVector(0.0, 0.0, 10.0)), FControlRigSnapperSelection(), FTransform::Identity);
		});
		if (!TestTrue(TEXT("Transforming a driven child about a pivot raises for the child alone"),
			IsSingleError(Errors, *FString::Printf(TEXT("Control '%s' is driven by the rig"), *Fixture.ParentedControlName.ToString()))))
		{
			AddInfo(FString::Join(Errors, TEXT(" | ")));
		}
		TestEqual(TEXT("Transforming a driven child about a pivot keys neither control"), CountKeys(Fixture), KeysBefore);
	}

	// Keying a frame other than the current time skips the rig check.
	MovePlayhead(Fixture, 0);
	const int32 KeysBeforeOtherFrame = CountKeys(Fixture);
	Errors = CaptureScriptErrors([Sequence, ControlRig, Control]()
	{
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Sequence, ControlRig, Control, FFrameNumber(50),
			FEulerTransform(FVector(40.0, 0.0, 0.0), FRotator::ZeroRotator, FVector::OneVector));
	});
	TestEqual(TEXT("Keying a frame other than the current time skips the rig check"), Errors.Num(), 0);
	TestTrue(TEXT("Keying a frame other than the current time adds a key"), CountKeys(Fixture) > KeysBeforeOtherFrame);

	ControlRig->OnExecuted_AnyThread().Remove(DrivenHandle);
	bDriven = false;
	Errors = CaptureScriptErrors([Sequence, ControlRig, Control]()
	{
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Sequence, ControlRig, Control, FFrameNumber(20),
			FEulerTransform(FVector(30.0, 0.0, 0.0), FRotator::ZeroRotator, FVector::OneVector));
	});
	TestEqual(TEXT("Keying the control once the rig stops driving it raises nothing"), Errors.Num(), 0);
	TestTrue(TEXT("Keying the control once the rig stops driving it adds a key"), CountKeys(Fixture) > KeysBefore);

	// Keying after a construction request runs the construction first, then checks the rig.
	MovePlayhead(Fixture, 60);
	const int32 KeysBeforeConstruction = CountKeys(Fixture);
	ControlRig->RequestConstruction();
	Errors = CaptureScriptErrors([Sequence, ControlRig, Control]()
	{
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Sequence, ControlRig, Control, FFrameNumber(60),
			FEulerTransform(FVector(50.0, 0.0, 0.0), FRotator::ZeroRotator, FVector::OneVector));
	});
	TestEqual(TEXT("Keying an undriven control after a construction request raises nothing"), Errors.Num(), 0);
	TestTrue(TEXT("Keying an undriven control after a construction request adds a key"), CountKeys(Fixture) > KeysBeforeConstruction);

	DrivenControl = Control;
	const FDelegateHandle DrivenAfterConstructionHandle = ControlRig->OnExecuted_AnyThread().AddLambda([ControlRig, &DrivenControl, DrivenValue](URigVMHost*, const FName&)
	{
		if (FRigControlElement* Element = ControlRig->FindControl(DrivenControl))
		{
			ControlRig->GetHierarchy()->SetControlValue(Element, DrivenValue, ERigControlValueType::Current);
		}
	});
	ON_SCOPE_EXIT
	{
		ControlRig->OnExecuted_AnyThread().Remove(DrivenAfterConstructionHandle);
	};
	MovePlayhead(Fixture, 70);
	const int32 KeysBeforeDrivenConstruction = CountKeys(Fixture);
	ControlRig->RequestConstruction();
	Errors = CaptureScriptErrors([Sequence, ControlRig, Control]()
	{
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Sequence, ControlRig, Control, FFrameNumber(70),
			FEulerTransform(FVector(60.0, 0.0, 0.0), FRotator::ZeroRotator, FVector::OneVector));
	});
	TestTrue(TEXT("Keying a driven control after a construction request raises"), IsSingleError(Errors, TEXT("is driven by the rig")));
	ControlRig->RequestConstruction();
	Errors = CaptureScriptErrors([Sequence, ControlRig, Control]()
	{
		UControlRigSequencerEditorLibrary::SetControlRigWorldTransform(Sequence, ControlRig, Control, FFrameNumber(70), FTransform(FVector(15.0, 15.0, 15.0)));
	});
	TestTrue(TEXT("Setting a driven control's world transform after a construction request raises"), IsSingleError(Errors, TEXT("is driven by the rig")));
	TestEqual(TEXT("Driven controls set after a construction request add no key"), CountKeys(Fixture), KeysBeforeDrivenConstruction);
	return true;
}

namespace UE::ControlRigEditor::Tests::ValueRoundTrips
{
	/** The number of keys across every channel of the fixture section. */
	int32 CountAllKeys(const FControlRigSequenceFixture& InFixture)
	{
		int32 NumKeys = 0;
		for (const FMovieSceneChannelEntry& Entry : InFixture.Section->GetChannelProxy().GetAllEntries())
		{
			for (const FMovieSceneChannel* Channel : Entry.GetChannels())
			{
				NumKeys += Channel ? Channel->GetNumKeys() : 0;
			}
		}
		return NumKeys;
	}

	/** The first animatable control of InType on the rig, or NAME_None. */
	FName FindControlOfType(UControlRig* InControlRig, ERigControlType InType)
	{
		const URigHierarchy* Hierarchy = InControlRig->GetHierarchy();
		for (FRigControlElement* Control : InControlRig->GetAvailableControls())
		{
			if (Control && Hierarchy->IsAnimatable(Control) && Hierarchy->GetControlSettingsTopology(Control).ControlType == InType)
			{
				return Control->GetFName();
			}
		}
		return NAME_None;
	}

	/** A typed local setter: Prepare reads the control's value at a frame and returns a call that sets it, at that frame or at it and ten frames later. */
	struct FTypedLocalSetter
	{
		ERigControlType Type;
		const TCHAR* Name;
		TFunction<TFunction<void()>(ULevelSequence*, UControlRig*, FName, FFrameNumber, bool)> Prepare;
	};

	template<typename T>
	FTypedLocalSetter MakeTypedLocalSetter(ERigControlType InType, const TCHAR* InName,
		T (*InGet)(ULevelSequence*, UControlRig*, FName, FFrameNumber, EMovieSceneTimeUnit),
		void (*InSet)(ULevelSequence*, UControlRig*, FName, FFrameNumber, T, EMovieSceneTimeUnit, bool),
		void (*InSetPlural)(ULevelSequence*, UControlRig*, FName, const TArray<FFrameNumber>&, const TArray<T>, EMovieSceneTimeUnit))
	{
		return { InType, InName, [InGet, InSet, InSetPlural](ULevelSequence* InSequence, UControlRig* InControlRig, FName InControl, FFrameNumber InFrame, bool bInPlural)
		{
			const T Value = InGet(InSequence, InControlRig, InControl, InFrame, EMovieSceneTimeUnit::DisplayRate);
			return TFunction<void()>([InSet, InSetPlural, InSequence, InControlRig, InControl, InFrame, bInPlural, Value]()
			{
				if (bInPlural)
				{
					InSetPlural(InSequence, InControlRig, InControl, { InFrame, FFrameNumber(InFrame.Value + 10) }, { Value, Value }, EMovieSceneTimeUnit::DisplayRate);
				}
				else
				{
					InSet(InSequence, InControlRig, InControl, InFrame, Value, EMovieSceneTimeUnit::DisplayRate, true);
				}
			});
		} };
	}

	/** Every typed local setter, singular and plural. */
	TArray<FTypedLocalSetter> GetTypedLocalSetters()
	{
		using FLibrary = UControlRigSequencerEditorLibrary;
		return {
			MakeTypedLocalSetter<float>(ERigControlType::Float, TEXT("Float"), &FLibrary::GetLocalControlRigFloat, &FLibrary::SetLocalControlRigFloat, &FLibrary::SetLocalControlRigFloats),
			MakeTypedLocalSetter<bool>(ERigControlType::Bool, TEXT("Bool"), &FLibrary::GetLocalControlRigBool, &FLibrary::SetLocalControlRigBool, &FLibrary::SetLocalControlRigBools),
			MakeTypedLocalSetter<int32>(ERigControlType::Integer, TEXT("Int"), &FLibrary::GetLocalControlRigInt, &FLibrary::SetLocalControlRigInt, &FLibrary::SetLocalControlRigInts),
			MakeTypedLocalSetter<FVector2D>(ERigControlType::Vector2D, TEXT("Vector2D"),
				&FLibrary::GetLocalControlRigVector2D, &FLibrary::SetLocalControlRigVector2D, &FLibrary::SetLocalControlRigVector2Ds),
			MakeTypedLocalSetter<FVector>(ERigControlType::Position, TEXT("Position"),
				&FLibrary::GetLocalControlRigPosition, &FLibrary::SetLocalControlRigPosition, &FLibrary::SetLocalControlRigPositions),
			MakeTypedLocalSetter<FRotator>(ERigControlType::Rotator, TEXT("Rotator"),
				&FLibrary::GetLocalControlRigRotator, &FLibrary::SetLocalControlRigRotator, &FLibrary::SetLocalControlRigRotators),
			MakeTypedLocalSetter<FVector>(ERigControlType::Scale, TEXT("Scale"), &FLibrary::GetLocalControlRigScale, &FLibrary::SetLocalControlRigScale, &FLibrary::SetLocalControlRigScales),
			MakeTypedLocalSetter<FEulerTransform>(ERigControlType::EulerTransform, TEXT("EulerTransform"),
				&FLibrary::GetLocalControlRigEulerTransform, &FLibrary::SetLocalControlRigEulerTransform, &FLibrary::SetLocalControlRigEulerTransforms),
			MakeTypedLocalSetter<FTransformNoScale>(ERigControlType::TransformNoScale, TEXT("TransformNoScale"),
				&FLibrary::GetLocalControlRigTransformNoScale, &FLibrary::SetLocalControlRigTransformNoScale, &FLibrary::SetLocalControlRigTransformNoScales),
			MakeTypedLocalSetter<FTransform>(ERigControlType::Transform, TEXT("Transform"),
				&FLibrary::GetLocalControlRigTransform, &FLibrary::SetLocalControlRigTransform, &FLibrary::SetLocalControlRigTransforms),
		};
	}

	/** InValue moved on every translation axis, rotated and scaled, so it differs for every control type. */
	FRigControlValue OffsetControlValue(const FRigControlValue& InValue, const FControlSettingsTopology& InSettings)
	{
		FTransform Transform = InValue.GetAsTransform(InSettings.ControlType, InSettings.PrimaryAxis);
		const FVector Location = Transform.GetLocation();
		Transform.SetLocation(FVector(Location.X > 0.5 ? Location.X - 1.0 : Location.X + 1.0, Location.Y > 0.5 ? Location.Y - 1.0 : Location.Y + 1.0,
			Location.Z > 0.5 ? Location.Z - 1.0 : Location.Z + 1.0));
		Transform.SetRotation(Transform.GetRotation() * FQuat(FRotator(10.0, 20.0, 30.0)));
		Transform.SetScale3D(Transform.GetScale3D() * 1.25);
		FRigControlValue Value = InValue;
		Value.SetFromTransform(Transform, InSettings.ControlType, InSettings.PrimaryAxis);
		return Value;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerRigDrivenControlTypesTest,
	"AI.ControlRigEditorSequencer.RigDrivenControlTypes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerRigDrivenControlTypesTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::ValueRoundTrips;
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
	ULevelSequence* Sequence = Fixture.Sequence.Get();
	UControlRig* ControlRig = Fixture.ControlRig;
	URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
	const FFrameNumber Frame(20);
	MovePlayhead(Fixture, Frame.Value);

	for (const FTypedLocalSetter& Setter : GetTypedLocalSetters())
	{
		const FName Control = FindControlOfType(ControlRig, Setter.Type);
		FRigControlElement* Element = Control != NAME_None ? ControlRig->FindControl(Control) : nullptr;
		if (!Element)
		{
			AddInfo(FString::Printf(TEXT("%s has no animatable %s control; its setters are not checked"), *GetNameSafe(MeshAndRig.Value), Setter.Name));
			continue;
		}

		// Writes a value other than the one set after every execution, as FK/IK matching does.
		const FControlSettingsTopology& Settings = Hierarchy->GetControlSettingsTopology(Element);
		const FRigControlValue Original = ControlRig->GetControlValue(Element, ERigControlValueType::Current);
		const FRigControlValue DrivenValue = OffsetControlValue(Original, Settings);
		Hierarchy->SetControlValue(Element, DrivenValue, ERigControlValueType::Current);
		const bool bDrivenValueDiffers = !ControlRig->GetControlValue(Element, ERigControlValueType::Current).GetAsTransform(Settings.ControlType, Settings.PrimaryAxis)
			.Equals(Original.GetAsTransform(Settings.ControlType, Settings.PrimaryAxis), 1.e-3);
		Hierarchy->SetControlValue(Element, Original, ERigControlValueType::Current);
		if (!bDrivenValueDiffers)
		{
			AddInfo(FString::Printf(TEXT("%s control '%s' is limited to its value; its setters are not checked"), Setter.Name, *Control.ToString()));
			continue;
		}

		for (const bool bPlural : { false, true })
		{
			const FString Label = FString::Printf(TEXT("SetLocalControlRig%s%s"), Setter.Name, bPlural ? TEXT("s") : TEXT(""));
			TFunction<void()> Set;
			TArray<FString> Errors = CaptureScriptErrors([&Setter, &Set, Sequence, ControlRig, Control, Frame, bPlural]()
			{
				Set = Setter.Prepare(Sequence, ControlRig, Control, Frame, bPlural);
			});
			if (!TestEqual(FString::Printf(TEXT("%s: reading the value raises nothing"), *Label), Errors.Num(), 0))
			{
				continue;
			}

			const FDelegateHandle DrivenHandle = ControlRig->OnExecuted_AnyThread().AddLambda([ControlRig, Control, DrivenValue](URigVMHost*, const FName&)
			{
				if (FRigControlElement* DrivenElement = ControlRig->FindControl(Control))
				{
					ControlRig->GetHierarchy()->SetControlValue(DrivenElement, DrivenValue, ERigControlValueType::Current);
				}
			});
			const int32 KeysBefore = CountAllKeys(Fixture);
			Errors = CaptureScriptErrors([&Set]() { Set(); });
			ControlRig->OnExecuted_AnyThread().Remove(DrivenHandle);
			if (!TestTrue(FString::Printf(TEXT("%s on a driven %s control raises"), *Label, Setter.Name),
				IsSingleError(Errors, *FString::Printf(TEXT("%s: Control '%s' is driven by the rig"), *Label, *Control.ToString()))))
			{
				AddInfo(FString::Join(Errors, TEXT(" | ")));
			}
			TestEqual(FString::Printf(TEXT("%s on a driven %s control adds no key"), *Label, Setter.Name), CountAllKeys(Fixture), KeysBefore);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerConstraintInputsTest,
	"AI.ControlRigEditorSequencer.ConstraintInputs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerConstraintInputsTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::ValueRoundTrips;

	// Without maintaining the offset, the constrained control snaps to its parent.
	{
		FControlRigSequenceFixture Fixture;
		if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
		{
			return false;
		}
		const FTransform ParentTransform(FRotator(0.0, 30.0, 0.0), FVector(100.0, 50.0, 25.0));
		FBoundSkeletalCube ParentCube(Fixture, ParentTransform);
		if (!TestTrue(TEXT("The parent actor is bound"), ParentCube.IsValid()))
		{
			return false;
		}
		UTickableConstraint* Constraint = nullptr;
		ON_SCOPE_EXIT
		{
			if (Constraint)
			{
				UConstraintsScriptingLibrary::RemoveThisConstraint(Fixture.World, Constraint);
			}
		};
		FTransform ChildWorld;
		const TArray<FString> Errors = CaptureScriptErrors([&Fixture, &ParentCube, &Constraint, &ChildWorld]()
		{
			UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, FFrameNumber(10),
				FEulerTransform(FVector(-30.0, 15.0, 5.0), FRotator(0.0, -45.0, 0.0), FVector::OneVector));
			MovePlayhead(Fixture, 10);
			Constraint = UControlRigSequencerEditorLibrary::AddConstraintBetween(Fixture.World, ETransformConstraintType::Parent, Fixture.ControlRig, Fixture.ControlName,
				ParentCube.Actor.Get(), NAME_None, false);
			ChildWorld = UControlRigSequencerEditorLibrary::GetControlRigWorldTransform(Fixture.Sequence.Get(), Fixture.ControlRig, Fixture.ControlName, FFrameNumber(10));
		});
		TestEqual(TEXT("Constraining without an offset raises nothing"), Errors.Num(), 0);
		TestNotNull(TEXT("The constraint without an offset is added"), Constraint);
		if (!TestTrue(TEXT("Without an offset the control takes its parent's world transform"),
			ChildWorld.GetLocation().Equals(ParentTransform.GetLocation(), 0.1) && ChildWorld.GetRotation().Equals(ParentTransform.GetRotation(), 0.001)))
		{
			AddInfo(FString::Printf(TEXT("Parent %s, child %s"), *ParentTransform.ToString(), *ChildWorld.ToString()));
		}

		// Constraining the parent back to its constrained child, or a control to itself, raises and adds nothing.
		UTickableConstraint* CycleConstraint = nullptr;
		UTickableConstraint* SelfConstraint = nullptr;
		const TArray<FString> CycleErrors = CaptureScriptErrors([&Fixture, &ParentCube, &CycleConstraint]()
		{
			CycleConstraint = UControlRigSequencerEditorLibrary::AddConstraintBetween(Fixture.World, ETransformConstraintType::Parent, ParentCube.Actor.Get(), NAME_None,
				Fixture.ControlRig, Fixture.ControlName, true);
		});
		const TArray<FString> SelfErrors = CaptureScriptErrors([&Fixture, &SelfConstraint]()
		{
			SelfConstraint = UControlRigSequencerEditorLibrary::AddConstraintBetween(Fixture.World, ETransformConstraintType::Parent, Fixture.ControlRig, Fixture.ControlName,
				Fixture.ControlRig, Fixture.ControlName, true);
		});
		TestTrue(TEXT("Constraining the parent to its constrained child raises"), CycleErrors.Num() == 1 && HasError(CycleErrors, TEXT("so the constraint would create a cycle")));
		TestNull(TEXT("A cyclic constraint returns null"), CycleConstraint);
		TestTrue(TEXT("A cyclic constraint is not added"),
			UControlRigSequencerEditorLibrary::GetConstraintsForObject(Fixture.World, ParentCube.Actor.Get(), NAME_None).IsEmpty());
		TestTrue(TEXT("Constraining a control to itself raises"), SelfErrors.Num() == 1 && HasError(SelfErrors, TEXT("cannot be constrained to itself")));
		TestNull(TEXT("A constraint on itself returns null"), SelfConstraint);
		TestEqual(TEXT("The control keeps only its constraint to the parent"),
			UControlRigSequencerEditorLibrary::GetConstraintsForObject(Fixture.World, Fixture.ControlRig, Fixture.ControlName).Num(), 1);
	}

	// Bool, Float, ScaleFloat and Integer controls have no transformable handle.
	const TPair<USkeletalMesh*, UObject*> MeshAndRig = LoadMannequinMeshAndRig();
	if (!MeshAndRig.Key)
	{
		AddWarning(TEXT("No Mannequin mesh and Control Rig pair loads; constraining a non-transform control is not checked"));
		return true;
	}
	FControlRigSequenceFixture Fixture(MeshAndRig.Key, FControlRigAssetStrongReference(MeshAndRig.Value));
	if (!TestTrue(TEXT("Fixture is open with the Mannequin Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	FName ScalarControl = NAME_None;
	for (const ERigControlType Type : { ERigControlType::Float, ERigControlType::Bool, ERigControlType::Integer, ERigControlType::ScaleFloat })
	{
		ScalarControl = ScalarControl != NAME_None ? ScalarControl : FindControlOfType(Fixture.ControlRig, Type);
	}
	if (ScalarControl == NAME_None)
	{
		AddInfo(FString::Printf(TEXT("%s has no Bool, Float, ScaleFloat or Integer control; constraining one is not checked"), *GetNameSafe(MeshAndRig.Value)));
		return true;
	}
	FBoundSkeletalCube ParentCube(Fixture, FTransform(FVector(50.0, 0.0, 0.0)));
	if (!TestTrue(TEXT("The parent actor is bound"), ParentCube.IsValid()))
	{
		return false;
	}
	UTickableConstraint* Constraint = nullptr;
	const TArray<FString> Errors = CaptureScriptErrors([&Fixture, &ParentCube, ScalarControl, &Constraint]()
	{
		Constraint = UControlRigSequencerEditorLibrary::AddConstraintBetween(Fixture.World, ETransformConstraintType::Parent, Fixture.ControlRig, ScalarControl,
			ParentCube.Actor.Get(), NAME_None, true);
	});
	TestTrue(TEXT("Constraining a non-transform control raises"), IsSingleError(Errors,
		TEXT("AddConstraintBetween: Could not create a transformable handle for the child; Bool, Float, ScaleFloat and Integer controls cannot be constrained")));
	TestNull(TEXT("Constraining a non-transform control returns null"), Constraint);
	TestTrue(TEXT("Constraining a non-transform control adds no constraint"),
		UControlRigSequencerEditorLibrary::GetConstraintsForObject(Fixture.World, Fixture.ControlRig, ScalarControl).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerActorWorldTransformTickResolutionTest,
	"AI.ControlRigEditorSequencer.ActorWorldTransformTickResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerActorWorldTransformTickResolutionTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	using namespace UE::ControlRigEditor::Tests::ValueRoundTrips;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	ULevelSequence* Sequence = Fixture.Sequence.Get();
	FBoundSkeletalCube Cube(Fixture, FTransform(FVector(20.0, 0.0, 0.0)));
	if (!TestTrue(TEXT("The actor is bound"), Cube.IsValid()))
	{
		return false;
	}

	// Tick resolution frames key the same frame as display rate frames.
	const FTransform Target(FRotator(0.0, 40.0, 10.0), FVector(35.0, -15.0, 20.0));
	TArray<FTransform> ReadAtTick;
	FTransform ReadAtDisplay;
	const TArray<FString> Errors = CaptureScriptErrors([&Fixture, Sequence, &Cube, &Target, &ReadAtTick, &ReadAtDisplay]()
	{
		const FFrameNumber Tick = ToTick(Fixture, 10);
		UControlRigSequencerEditorLibrary::SetActorWorldTransforms(Sequence, Cube.Actor.Get(), { Tick }, { Target }, EMovieSceneTimeUnit::TickResolution);
		ReadAtTick = UControlRigSequencerEditorLibrary::GetActorWorldTransforms(Sequence, Cube.Actor.Get(), { Tick }, EMovieSceneTimeUnit::TickResolution);
		ReadAtDisplay = UControlRigSequencerEditorLibrary::GetActorWorldTransform(Sequence, Cube.Actor.Get(), FFrameNumber(10));
	});
	TestEqual(TEXT("Setting world transforms at tick resolution raises nothing"), Errors.Num(), 0);
	TestTrue(TEXT("A tick resolution world set reads back at tick resolution"), ReadAtTick.Num() == 1 && IsNearlyEqual(ReadAtTick[0], Target));
	if (!TestTrue(TEXT("A tick resolution world set keys the matching display rate frame"), IsNearlyEqual(ReadAtDisplay, Target)))
	{
		AddInfo(FString::Printf(TEXT("Expected %s, got %s"), *Target.ToString(), *ReadAtDisplay.ToString()));
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
