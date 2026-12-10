// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigSequencerEditorLibrary.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimSequence.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "ConstraintsManager.h"
#include "ConstraintsScripting.h"
#include "IControlRigObjectBinding.h"
#include "Constraints/ControlRigTransformableHandle.h"
#include "ISequencer.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "MovieSceneToolHelpers.h"
#include "RigSpacePickerBakeSettings.h"
#include "Rigs/RigHierarchy.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Tests/ControlRigEditorSequencerTestUtilities.h"
#include "Tools/EvaluateSequencerTools.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Transform/TransformConstraint.h"
#include "Transform/TransformConstraintUtil.h"

namespace UE::ControlRigEditor::Tests::SwitchCompensation
{
	/**
	 * The display-rate frames the chain is keyed at, the frame the switch is keyed at, the frame a move takes it to,
	 * and for a switch back to the default parent, the frame it is keyed at and the frame a move takes it to (across the key at 20).
	 */
	const TArray<int32> KeyedFrames = { 0, 10, 20, 30 };
	constexpr int32 SwitchFrame = 15;
	constexpr int32 MovedSwitchFrame = 25;
	constexpr int32 SwitchBackFrame = 25;
	constexpr int32 MovedSwitchBackFrame = 18;

	/** A child control switched to a parent control: the controls of both chains are keyed, the child is switched. */
	struct FRigControls
	{
		TArray<FName> ChildChain;
		TArray<FName> ParentChain;
		FName Child;
		FName Parent;
		/** The bone the child control drives, compared in exported animation. */
		FName ChildBone;
	};

	/** The left FK arm and the head and neck of a Mannequin body rig. */
	const FRigControls MannequinArmToHead = {
		{ TEXT("upperarm_l_fk_ctrl"), TEXT("lowerarm_l_fk_ctrl"), TEXT("hand_l_fk_ctrl") },
		{ TEXT("neck_01_ctrl"), TEXT("neck_02_ctrl"), TEXT("head_ctrl") },
		TEXT("hand_l_fk_ctrl"),
		TEXT("head_ctrl"),
		TEXT("hand_l"),
	};

	/** What the child switches to: the parent control on its own rig, world space, a keyed bound actor, or a keyed control on a second rig. */
	enum class ESwitchTarget
	{
		RigControl,
		World,
		Actor,
		OtherRigControl,
	};

	/**
	 * A space switch when ConstraintType is unset, else a constraint of that type, keyed with maintain offset.
	 * bCompensates is false for LookAt: it replaces the child's rotation, so the keys under it are left as they are and only the world location holds.
	 * bSwitchBack, for spaces, also switches back to the default parent at SwitchBackFrame; move and delete then act on that second switch.
	 */
	struct FSwitchKind
	{
		const TCHAR* Label;
		TOptional<ETransformConstraintType> ConstraintType;
		bool bCompensates = true;
		ESwitchTarget Target = ESwitchTarget::RigControl;
		bool bSwitchBack = false;
	};

	const FSwitchKind SwitchKinds[] = {
		{ TEXT("space"), {} },
		{ TEXT("world space"), {}, true, ESwitchTarget::World },
		{ TEXT("space and back"), {}, true, ESwitchTarget::RigControl, true },
		{ TEXT("parent constraint"), ETransformConstraintType::Parent },
		{ TEXT("translation constraint"), ETransformConstraintType::Translation },
		{ TEXT("rotation constraint"), ETransformConstraintType::Rotation },
		{ TEXT("look at constraint"), ETransformConstraintType::LookAt, false },
		{ TEXT("parent constraint to an actor"), ETransformConstraintType::Parent, true, ESwitchTarget::Actor },
		{ TEXT("parent constraint to another rig"), ETransformConstraintType::Parent, true, ESwitchTarget::OtherRigControl },
	};

	/** A switch key: at Frame the child switches to the target (bOn) or back to its original parent. */
	struct FSwitchKey
	{
		int32 Frame;
		bool bOn;
	};

	/** True when the switch keys put the child under the target at a frame. */
	bool IsSwitchedAt(const TArray<FSwitchKey>& InKeys, int32 InFrame)
	{
		bool bOn = false;
		for (const FSwitchKey& Key : InKeys)
		{
			if (Key.Frame <= InFrame)
			{
				bOn = Key.bOn;
			}
		}
		return bOn;
	}

	enum class EOperation
	{
		Create,
		Move,
		Delete,
		Bake,
		Export,
		Remove,
	};

	const TCHAR* LexToString(EOperation InOperation)
	{
		switch (InOperation)
		{
		case EOperation::Create: return TEXT("create");
		case EOperation::Move: return TEXT("move");
		case EOperation::Delete: return TEXT("delete");
		case EOperation::Bake: return TEXT("bake");
		case EOperation::Export: return TEXT("export");
		case EOperation::Remove: return TEXT("remove");
		}
		return TEXT("");
	}

	FFrameNumber ToTick(const FControlRigSequenceFixture& InFixture, int32 InDisplayFrame)
	{
		const UMovieScene* MovieScene = InFixture.Sequence->GetMovieScene();
		return FFrameRate::TransformTime(FFrameTime(InDisplayFrame), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).RoundToFrame();
	}

	void MovePlayhead(const FControlRigSequenceFixture& InFixture, int32 InDisplayFrame)
	{
		if (const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer())
		{
			Sequencer->SetGlobalTime(FFrameTime(ToTick(InFixture, InDisplayFrame)));
		}
	}

	/** Evaluates the sequence, its constraints and the rig at a display-rate frame and leaves them there. */
	void EvaluateAtFrame(const FControlRigSequenceFixture& InFixture, FName InControl, int32 InDisplayFrame)
	{
		const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
		const TSharedPtr<IControlRigObjectBinding> ObjectBinding = InFixture.ControlRig ? InFixture.ControlRig->GetObjectBinding() : nullptr;
		USceneComponent* Component = ObjectBinding ? Cast<USceneComponent>(ObjectBinding->GetBoundObject()) : nullptr;
		AActor* Actor = Component ? Component->GetOwner() : nullptr;
		if (!Sequencer || !Actor)
		{
			return;
		}
		const double DisplayRate = InFixture.Sequence->GetMovieScene()->GetDisplayRate().AsDecimal();
		const UE::AIE::FControlRigWorldTransformProvider Provider(Actor, Component, InFixture.ControlRig, DisplayRate > 0.0 ? static_cast<float>(1.0 / DisplayRate) : 1.f / 30.f);
		MovieSceneToolHelpers::RunSequencerTask(Sequencer.Get(), InFixture.World, { ToTick(InFixture, InDisplayFrame) }, [&Provider, InControl](int32)
		{
			constexpr bool bUpdateAnimation = true;
			Provider.GetTransform(InControl, bUpdateAnimation);
		});
	}

	TArray<FFrameNumber> ToFrameNumbers(const TArray<int32>& InFrames)
	{
		TArray<FFrameNumber> Frames;
		for (const int32 Frame : InFrames)
		{
			Frames.Add(FFrameNumber(Frame));
		}
		return Frames;
	}

	bool IsNearlyEqual(const FTransform& InA, const FTransform& InB)
	{
		return InA.GetLocation().Equals(InB.GetLocation(), 0.1) && InA.GetRotation().Equals(InB.GetRotation(), 1.e-3) && InA.GetScale3D().Equals(InB.GetScale3D(), 1.e-3);
	}

	/** The control's local value at a display-rate frame as a transform, for EulerTransform and Transform controls. */
	FTransform GetLocal(const FControlRigSequenceFixture& InFixture, FName InControl, int32 InFrame)
	{
		const FRigControlElement* ControlElement = InFixture.ControlRig->FindControl(InControl);
		if (ControlElement && InFixture.ControlRig->GetHierarchy()->GetControlSettingsTopology(ControlElement).ControlType == ERigControlType::Transform)
		{
			return UControlRigSequencerEditorLibrary::GetLocalControlRigTransform(InFixture.Sequence.Get(), InFixture.ControlRig, InControl, FFrameNumber(InFrame));
		}
		return UControlRigSequencerEditorLibrary::GetLocalControlRigEulerTransform(InFixture.Sequence.Get(), InFixture.ControlRig, InControl, FFrameNumber(InFrame)).ToFTransform();
	}

	void SetLocal(const FControlRigSequenceFixture& InFixture, FName InControl, int32 InFrame, const FEulerTransform& InValue)
	{
		const FRigControlElement* ControlElement = InFixture.ControlRig->FindControl(InControl);
		if (ControlElement && InFixture.ControlRig->GetHierarchy()->GetControlSettingsTopology(ControlElement).ControlType == ERigControlType::Transform)
		{
			UControlRigSequencerEditorLibrary::SetLocalControlRigTransform(InFixture.Sequence.Get(), InFixture.ControlRig, InControl, FFrameNumber(InFrame), InValue.ToFTransform());
			return;
		}
		UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(InFixture.Sequence.Get(), InFixture.ControlRig, InControl, FFrameNumber(InFrame), InValue);
	}

	/** Keys every chain control at the keyed frames with a different location and rotation per control and frame. */
	void KeyChains(const FControlRigSequenceFixture& InFixture, const FRigControls& InControls)
	{
		TArray<FName> Controls = InControls.ParentChain;
		Controls.Append(InControls.ChildChain);
		for (int32 ControlIndex = 0; ControlIndex < Controls.Num(); ++ControlIndex)
		{
			for (int32 FrameIndex = 0; FrameIndex < KeyedFrames.Num(); ++FrameIndex)
			{
				const double Step = FrameIndex + 0.5 * ControlIndex;
				const FVector Location(2.0 * Step, -1.5 * Step, 1.0 * FrameIndex);
				const FRotator Rotation(8.0 * Step, -12.0 * FrameIndex + 4.0 * ControlIndex, 6.0 * Step);
				SetLocal(InFixture, Controls[ControlIndex], KeyedFrames[FrameIndex], FEulerTransform(Location, Rotation, FVector::OneVector));
			}
		}
	}

	/** The display-rate key frames, as decimals, across the control's value channels. */
	TArray<double> GetKeyFrames(const FControlRigSequenceFixture& InFixture, FName InControl)
	{
		TArray<double> Frames;
		const FChannelMapInfo* ChannelInfo = InFixture.Section->ControlChannelMap.Find(InControl);
		TArrayView<FMovieSceneFloatChannel*> Channels = InFixture.Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
		const UMovieScene* MovieScene = InFixture.Sequence->GetMovieScene();
		for (int32 Index = ChannelInfo ? ChannelInfo->ChannelIndex : 0; ChannelInfo && Index < ChannelInfo->ChannelIndex + 9 && Channels.IsValidIndex(Index); ++Index)
		{
			for (const FFrameNumber Time : Channels[Index]->GetData().GetTimes())
			{
				const double Frame = FFrameRate::TransformTime(FFrameTime(Time), MovieScene->GetTickResolution(), MovieScene->GetDisplayRate()).AsDecimal();
				if (!Frames.ContainsByPredicate([Frame](double Existing) { return FMath::IsNearlyEqual(Existing, Frame, 1.e-4); }))
				{
					Frames.Add(Frame);
				}
			}
		}
		Frames.Sort();
		return Frames;
	}

	/** True when any of the control's value channels has a key one tick before a display-rate frame, where a switch keys the pose in the old space. */
	bool HasCompensationKey(const FControlRigSequenceFixture& InFixture, FName InControl, int32 InFrame)
	{
		const FChannelMapInfo* ChannelInfo = InFixture.Section->ControlChannelMap.Find(InControl);
		TArrayView<FMovieSceneFloatChannel*> Channels = InFixture.Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
		const FFrameNumber Tick = ToTick(InFixture, InFrame) - 1;
		for (int32 Index = ChannelInfo ? ChannelInfo->ChannelIndex : 0; ChannelInfo && Index < ChannelInfo->ChannelIndex + 9 && Channels.IsValidIndex(Index); ++Index)
		{
			if (Channels[Index]->GetData().FindKey(Tick) != INDEX_NONE)
			{
				return true;
			}
		}
		return false;
	}

	FString DescribeFrames(const TArray<double>& InFrames)
	{
		TArray<FString> Strings;
		for (const double Frame : InFrames)
		{
			Strings.Add(FString::Printf(TEXT("%.3f"), Frame));
		}
		return FString::Join(Strings, TEXT(", "));
	}

	/**
	 * The local value that gives InWorld at a display-rate frame under the switch active there: the rig value under the active space,
	 * re-expressed in the active constraints' space. Evaluates the sequence at the frame first.
	 */
	FTransform ExpectedLocal(const FControlRigSequenceFixture& InFixture, FName InControl, int32 InFrame, const FTransform& InWorld)
	{
		EvaluateAtFrame(InFixture, InControl, InFrame);
		const FTransform ComponentToWorld = InFixture.Actor->GetSkeletalMeshComponent()->GetComponentTransform();
		const FRigControlElement* ControlElement = InFixture.ControlRig->FindControl(InControl);
		if (!ControlElement)
		{
			return FTransform::Identity;
		}
		const FControlSettingsTopology& Settings = InFixture.ControlRig->GetHierarchy()->GetControlSettingsTopology(ControlElement);
		FTransform Local = InFixture.ControlRig->GetControlValueFromGlobalTransform(InControl, InWorld.GetRelativeTransform(ComponentToWorld), ERigTransformType::CurrentGlobal)
			.GetAsTransform(Settings.ControlType, Settings.PrimaryAxis);

		const FConstraintsManagerController& Controller = FConstraintsManagerController::Get(InFixture.World);
		const TArray<TWeakObjectPtr<UTickableConstraint>> Constraints = Controller.GetParentConstraints(UTransformableControlHandle::ComputeHash(InFixture.ControlRig, InControl), true);
		if (Constraints.IsValidIndex(UE::TransformConstraintUtil::GetLastActiveConstraintIndex(Constraints)))
		{
			if (const TOptional<FTransform> Relative = UE::TransformConstraintUtil::GetConstraintsRelativeTransform(Constraints, Local, InWorld))
			{
				Local = *Relative;
			}
		}
		return Local;
	}

	/** The bone's component-space transform in an anim sequence at a time, composing its parents' tracks (the reference pose where a bone has no track). */
	FTransform GetExportedComponentTransform(const UAnimSequence* InAnimation, const FReferenceSkeleton& InReferenceSkeleton, FName InBone, double InSeconds)
	{
		const IAnimationDataModel* Model = InAnimation ? InAnimation->GetDataModel() : nullptr;
		if (!Model)
		{
			return FTransform::Identity;
		}
		const FFrameTime Time = Model->GetFrameRate().AsFrameTime(InSeconds);
		FTransform Result = FTransform::Identity;
		for (int32 BoneIndex = InReferenceSkeleton.FindBoneIndex(InBone); BoneIndex != INDEX_NONE; BoneIndex = InReferenceSkeleton.GetParentIndex(BoneIndex))
		{
			const FName BoneName = InReferenceSkeleton.GetBoneName(BoneIndex);
			const FTransform Local = Model->IsValidBoneTrackName(BoneName)
				? Model->EvaluateBoneTrackTransform(BoneName, Time, EAnimInterpolationType::Linear)
				: InReferenceSkeleton.GetRefBonePose()[BoneIndex];
			Result = Result * Local;
		}
		return Result;
	}

	/** World and local transforms of a control at display-rate frames. */
	struct FControlPose
	{
		TArray<int32> Frames;
		TArray<FTransform> World;
		TArray<FTransform> Local;
	};

	FControlPose CapturePose(const FControlRigSequenceFixture& InFixture, FName InControl, const TArray<int32>& InFrames)
	{
		FControlPose Pose;
		Pose.Frames = InFrames;
		Pose.World = UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(InFixture.Sequence.Get(), InFixture.ControlRig, InControl, ToFrameNumbers(InFrames));
		for (const int32 Frame : InFrames)
		{
			Pose.Local.Add(GetLocal(InFixture, InControl, Frame));
		}
		return Pose;
	}

	/** Runs one switch kind and one operation on a fresh Mannequin fixture, checking world and local values against what they must be. */
	class FSwitchScenarioRunner
	{
	public:
		FSwitchScenarioRunner(FAutomationTestBase& InTest, const FControlRigSequenceFixture& InFixture, const FRigControls& InControls, const FSwitchKind& InKind, EOperation InOperation)
			: Test(InTest)
			, Fixture(InFixture)
			, Controls(InControls)
			, Kind(InKind)
			, Operation(InOperation)
			, Label(FString::Printf(TEXT("[%s %s]"), InKind.Label, LexToString(InOperation)))
		{
		}

		~FSwitchScenarioRunner()
		{
			if (Constraint)
			{
				UConstraintsScriptingLibrary::RemoveThisConstraint(Fixture.World, Constraint);
			}
		}

		void Run()
		{
			const TArray<FString> Errors = CaptureScriptErrors([this]() { RunSteps(); });
			if (!Test.TestEqual(FString::Printf(TEXT("%s raises nothing"), *Label), Errors.Num(), 0))
			{
				Test.AddInfo(FString::Printf(TEXT("%s errors: %s"), *Label, *FString::Join(Errors, TEXT(" | "))));
			}
		}

	private:
		void RunSteps()
		{
			if (!SetUpTarget())
			{
				return;
			}
			KeyChains(Fixture, Controls);
			Test.TestEqual(FString::Printf(TEXT("%s the child starts with keys at the keyed frames"), *Label), GetKeyFrames(Fixture, Controls.Child).Num(), KeyedFrames.Num());
			TArray<int32> CheckFrames = KeyedFrames;
			CheckFrames.Add(SwitchFrame);
			CheckFrames.Sort();
			const FControlPose Original = CapturePose(Fixture, Controls.Child, CheckFrames);
			const TArray<FTransform> OriginalTarget = CaptureTargetWorld();

			TArray<FSwitchKey> Switches = { { SwitchFrame, true } };
			if (!AddSwitchKey(Switches[0]))
			{
				return;
			}
			if (Kind.bSwitchBack)
			{
				Switches.Add({ SwitchBackFrame, false });
				if (!AddSwitchKey(Switches.Last()))
				{
					return;
				}
			}
			ExpectSwitches(TEXT("creating the switch"), Original, CheckFrames, Switches, {});
			ExpectTargetHeld(TEXT("creating the switch"), OriginalTarget);
			const TArray<double> KeysAfterCreate = GetKeyFrames(Fixture, Controls.Child);

			// Move and delete act on the last switch key: the switch itself, or the switch back to the default parent.
			const int32 EditedFrame = Switches.Last().Frame;
			switch (Operation)
			{
			case EOperation::Create:
				break;

			case EOperation::Move:
			{
				// The moved switch takes its compensation key along, and the keys it passes change parent.
				const int32 NewFrame = Kind.bSwitchBack ? MovedSwitchBackFrame : MovedSwitchFrame;
				if (!MoveSwitch(EditedFrame, NewFrame))
				{
					break;
				}
				Switches.Last().Frame = NewFrame;
				if (Kind.bCompensates)
				{
					ExpectSwitches(TEXT("moving the switch"), Original, CheckFrames, Switches, { EditedFrame });
				}
				else
				{
					// Moving a LookAt key leaves the child's keys where they are.
					ExpectCompensationKey(TEXT("moving the switch"), EditedFrame, false);
					ExpectCompensationKey(TEXT("moving the switch"), NewFrame, false);
					Test.TestTrue(FString::Printf(TEXT("%s moving the switch leaves the child's key frames"), *Label), GetKeyFrames(Fixture, Controls.Child) == KeysAfterCreate);
					ExpectWorld(TEXT("moving the switch"), Original, CheckFrames, true);
					ExpectOriginalLocals(TEXT("moving the switch"), Original, CheckFrames);
				}
				break;
			}

			case EOperation::Delete:
				// Deleting the switch removes its compensation key and puts the keys after it back under the previous parent.
				if (!DeleteSwitch(EditedFrame))
				{
					break;
				}
				Switches.Pop();
				ExpectSwitches(TEXT("deleting the switch"), Original, CheckFrames, Switches, { EditedFrame });
				break;

			case EOperation::Bake:
			{
				// Baking holds the switched world pose on every frame and expresses it in the original parent.
				TArray<int32> EveryFrame;
				for (int32 Frame = KeyedFrames[0]; Frame <= KeyedFrames.Last(); ++Frame)
				{
					EveryFrame.Add(Frame);
				}
				const FControlPose Switched = CapturePose(Fixture, Controls.Child, EveryFrame);
				if (!BakeSwitch())
				{
					break;
				}
				ExpectWorld(TEXT("baking the switch"), Switched, EveryFrame);
				ExpectSwitchedLocals(TEXT("baking the switch"), Switched, EveryFrame);
				break;
			}

			case EOperation::Export:
			{
				// The child's bone exports as the rig evaluates it with the switch active, and the same after baking the switch.
				TArray<int32> EveryFrame;
				for (int32 Frame = KeyedFrames[0]; Frame <= KeyedFrames.Last(); ++Frame)
				{
					EveryFrame.Add(Frame);
				}
				UAnimSequence* Switched = ExportAndCompare(TEXT("exporting with the switch"), EveryFrame, nullptr);
				if (!Switched || !BakeSwitch())
				{
					break;
				}
				ExportAndCompare(TEXT("exporting after baking the switch"), EveryFrame, Switched);
				break;
			}

			case EOperation::Remove:
			{
				// Removing the constraint with compensation puts every key back under the original parent.
				if (!Test.TestTrue(FString::Printf(TEXT("%s removing the constraint succeeds"), *Label), UControlRigSequencerEditorLibrary::RemoveConstraint(Fixture.World, Constraint)))
				{
					break;
				}
				UTickableConstraint* Removed = Constraint;
				Constraint = nullptr;
				Test.TestFalse(FString::Printf(TEXT("%s the removed constraint is no longer found for the child"), *Label),
					UControlRigSequencerEditorLibrary::GetConstraintsForObject(Fixture.World, Fixture.ControlRig, Controls.Child).Contains(Removed));
				ExpectWorld(TEXT("removing the constraint"), Original, CheckFrames);
				ExpectOriginalLocals(TEXT("removing the constraint"), Original, CheckFrames);
				break;
			}
			}

			if (bFailed)
			{
				Info();
			}
		}

		/** Binds and keys the actor or second rig the child switches to, when the kind needs one. */
		bool SetUpTarget()
		{
			if (Kind.Target != ESwitchTarget::Actor && Kind.Target != ESwitchTarget::OtherRigControl)
			{
				return true;
			}
			TargetCube = MakeUnique<FBoundSkeletalCube>(Fixture, FTransform(FRotator(0.0, 30.0, 0.0), FVector(80.0, 60.0, 120.0)));
			if (!Test.TestTrue(FString::Printf(TEXT("%s the target actor is bound"), *Label), TargetCube->IsValid()))
			{
				return false;
			}
			if (Kind.Target == ESwitchTarget::Actor)
			{
				UMovieScene3DTransformSection* TargetSection = AddTransformSection(Fixture, TargetCube->Binding.BindingID);
				if (!Test.TestNotNull(FString::Printf(TEXT("%s the target actor has a Transform section"), *Label), TargetSection))
				{
					return false;
				}
				for (int32 Index = 0; Index < KeyedFrames.Num(); ++Index)
				{
					KeyTransform(Fixture, TargetSection, KeyedFrames[Index],
						FTransform(FRotator(5.0 * Index, 30.0 + 15.0 * Index, 0.0), FVector(80.0 + 10.0 * Index, 60.0 - 5.0 * Index, 120.0 + 3.0 * Index)));
				}
				return true;
			}
			TargetRig = AddFKControlRigTrack(Fixture, TargetCube->Binding);
			if (!Test.TestNotNull(FString::Printf(TEXT("%s the target actor has an FK Control Rig track"), *Label), TargetRig))
			{
				return false;
			}
			for (FRigControlElement* Control : TargetRig->GetAvailableControls())
			{
				if (TargetRig->GetHierarchy()->GetControlSettingsTopology(Control).ControlType == ERigControlType::EulerTransform)
				{
					TargetControl = Control->GetFName();
					break;
				}
			}
			if (!Test.TestFalse(FString::Printf(TEXT("%s the target rig has an EulerTransform control"), *Label), TargetControl.IsNone()))
			{
				return false;
			}
			for (int32 Index = 0; Index < KeyedFrames.Num(); ++Index)
			{
				UControlRigSequencerEditorLibrary::SetLocalControlRigEulerTransform(Fixture.Sequence.Get(), TargetRig, TargetControl, FFrameNumber(KeyedFrames[Index]),
					FEulerTransform(FVector(4.0 * Index, -3.0 * Index, 2.0 * Index), FRotator(6.0 * Index, -10.0 * Index, 3.0 * Index), FVector::OneVector));
			}
			return true;
		}

		/** The target's world transform at the keyed frames; empty for world space. */
		TArray<FTransform> CaptureTargetWorld() const
		{
			switch (Kind.Target)
			{
			case ESwitchTarget::RigControl:
				return UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(Fixture.Sequence.Get(), Fixture.ControlRig, Controls.Parent, ToFrameNumbers(KeyedFrames));
			case ESwitchTarget::Actor:
				return UControlRigSequencerEditorLibrary::GetActorWorldTransforms(Fixture.Sequence.Get(), TargetCube->Actor.Get(), ToFrameNumbers(KeyedFrames));
			case ESwitchTarget::OtherRigControl:
				return UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(Fixture.Sequence.Get(), TargetRig, TargetControl, ToFrameNumbers(KeyedFrames));
			case ESwitchTarget::World:
				break;
			}
			return {};
		}

		/** Keys one switch: a space (the target, or the default parent when switching back), or the constraint at the playhead. */
		bool AddSwitchKey(const FSwitchKey& InKey)
		{
			if (!Kind.ConstraintType.IsSet())
			{
				FRigElementKey SpaceKey = URigHierarchy::GetDefaultParentKey();
				if (InKey.bOn)
				{
					SpaceKey = Kind.Target == ESwitchTarget::World ? UControlRigSequencerEditorLibrary::GetWorldSpaceReferenceKey() : FRigElementKey(Controls.Parent, ERigElementType::Control);
				}
				return Test.TestTrue(FString::Printf(TEXT("%s keying the space at frame %d succeeds"), *Label, InKey.Frame),
					UControlRigSequencerEditorLibrary::SetControlRigSpace(Fixture.Sequence.Get(), Fixture.ControlRig, Controls.Child, SpaceKey, FFrameNumber(InKey.Frame)));
			}
			UObject* ParentObject = Fixture.ControlRig;
			FName ParentAttachment = Controls.Parent;
			if (Kind.Target == ESwitchTarget::Actor)
			{
				ParentObject = TargetCube->Actor.Get();
				ParentAttachment = NAME_None;
			}
			else if (Kind.Target == ESwitchTarget::OtherRigControl)
			{
				ParentObject = TargetRig;
				ParentAttachment = TargetControl;
			}
			MovePlayhead(Fixture, InKey.Frame);
			Constraint = UControlRigSequencerEditorLibrary::AddConstraintBetween(Fixture.World, Kind.ConstraintType.GetValue(), Fixture.ControlRig, Controls.Child,
				ParentObject, ParentAttachment, true);
			return Test.TestNotNull(FString::Printf(TEXT("%s adding the constraint succeeds"), *Label), Constraint);
		}

		/**
		 * Checks the child against the switch keys: a compensation key one tick before each (none where InRemovedFrames were),
		 * frames under the target hold as switched, the others hold the original world and local values.
		 */
		void ExpectSwitches(const TCHAR* InStep, const FControlPose& InOriginal, const TArray<int32>& InFrames, const TArray<FSwitchKey>& InSwitches, const TArray<int32>& InRemovedFrames)
		{
			for (const FSwitchKey& Key : InSwitches)
			{
				ExpectCompensationKey(InStep, Key.Frame, Kind.bCompensates);
			}
			for (const int32 Frame : InRemovedFrames)
			{
				if (!InSwitches.ContainsByPredicate([Frame](const FSwitchKey& Key) { return Key.Frame == Frame; }))
				{
					ExpectCompensationKey(InStep, Frame, false);
				}
			}
			TArray<int32> HeldFrames;
			TArray<int32> SwitchedFrames;
			for (const int32 Frame : InFrames)
			{
				if (IsSwitchedAt(InSwitches, Frame))
				{
					SwitchedFrames.Add(Frame);
				}
				else
				{
					HeldFrames.Add(Frame);
				}
			}
			ExpectWorld(InStep, InOriginal, HeldFrames);
			ExpectOriginalLocals(InStep, InOriginal, HeldFrames);
			ExpectSwitched(InStep, InOriginal, SwitchedFrames);
			if (!Kind.ConstraintType.IsSet())
			{
				ExpectSpaceKeys(InStep, InSwitches);
			}
		}

		/** GetControlRigSpaceKeys reports each switch key with its space; any other space key is the default parent. */
		void ExpectSpaceKeys(const TCHAR* InStep, const TArray<FSwitchKey>& InSwitches)
		{
			const FRigElementKey TargetSpace = Kind.Target == ESwitchTarget::World ? UControlRigSequencerEditorLibrary::GetWorldSpaceReferenceKey() : FRigElementKey(Controls.Parent, ERigElementType::Control);
			const TArray<FControlRigSpaceKey> SpaceKeys = UControlRigSequencerEditorLibrary::GetControlRigSpaceKeys(Fixture.Sequence.Get(), Fixture.ControlRig, Controls.Child);
			for (const FSwitchKey& Switch : InSwitches)
			{
				const FControlRigSpaceKey* SpaceKey = SpaceKeys.FindByPredicate([&Switch](const FControlRigSpaceKey& Key) { return Key.Frame.Value == Switch.Frame; });
				const FRigElementKey Expected = Switch.bOn ? TargetSpace : URigHierarchy::GetDefaultParentKey();
				if (!Test.TestTrue(FString::Printf(TEXT("%s %s reads the space key at frame %d as %s"), *Label, InStep, Switch.Frame, *Expected.ToString()), SpaceKey && SpaceKey->Space == Expected))
				{
					bFailed = true;
				}
			}
			for (const FControlRigSpaceKey& SpaceKey : SpaceKeys)
			{
				if (!InSwitches.ContainsByPredicate([&SpaceKey](const FSwitchKey& Switch) { return Switch.Frame == SpaceKey.Frame.Value; })
					&& !Test.TestTrue(FString::Printf(TEXT("%s %s reads the other space key at frame %d as the default parent"), *Label, InStep, SpaceKey.Frame.Value),
						SpaceKey.Space == URigHierarchy::GetDefaultParentKey()))
				{
					bFailed = true;
				}
			}
		}

		/** The switch target's world transform is unchanged at the keyed frames. */
		void ExpectTargetHeld(const TCHAR* InStep, const TArray<FTransform>& InBefore)
		{
			const TArray<FTransform> After = CaptureTargetWorld();
			for (int32 Index = 0; Index < After.Num() && InBefore.IsValidIndex(Index); ++Index)
			{
				if (!Test.TestTrue(FString::Printf(TEXT("%s %s leaves the target at frame %d"), *Label, InStep, KeyedFrames[Index]), IsNearlyEqual(After[Index], InBefore[Index])))
				{
					Test.AddInfo(FString::Printf(TEXT("%s target expected %s, got %s"), *Label, *InBefore[Index].ToString(), *After[Index].ToString()));
					bFailed = true;
				}
			}
		}

		bool MoveSwitch(int32 InFrame, int32 InNewFrame)
		{
			const bool bMoved = Kind.ConstraintType.IsSet()
				? UControlRigSequencerEditorLibrary::MoveConstraintKey(Constraint, nullptr, FFrameNumber(InFrame), FFrameNumber(InNewFrame))
				: UControlRigSequencerEditorLibrary::MoveControlRigSpace(Fixture.Sequence.Get(), Fixture.ControlRig, Controls.Child, FFrameNumber(InFrame), FFrameNumber(InNewFrame));
			return Test.TestTrue(FString::Printf(TEXT("%s moving the switch key succeeds"), *Label), bMoved);
		}

		bool DeleteSwitch(int32 InFrame)
		{
			const bool bDeleted = Kind.ConstraintType.IsSet()
				? UControlRigSequencerEditorLibrary::DeleteConstraintKey(Constraint, nullptr, FFrameNumber(InFrame))
				: UControlRigSequencerEditorLibrary::DeleteControlRigSpace(Fixture.Sequence.Get(), Fixture.ControlRig, Controls.Child, FFrameNumber(InFrame));
			return Test.TestTrue(FString::Printf(TEXT("%s deleting the switch key succeeds"), *Label), bDeleted);
		}

		bool BakeSwitch()
		{
			if (Kind.ConstraintType.IsSet())
			{
				return Test.TestTrue(FString::Printf(TEXT("%s baking the constraint succeeds"), *Label), UControlRigSequencerEditorLibrary::BakeConstraint(Fixture.World, Constraint, {}));
			}
			FRigSpacePickerBakeSettings Settings;
			Settings.TargetSpace = URigHierarchy::GetDefaultParentKey();
			Settings.Settings.StartFrame = FFrameNumber(KeyedFrames[0]);
			Settings.Settings.EndFrame = FFrameNumber(KeyedFrames.Last());
			Settings.Settings.BakingKeySettings = EBakingKeySettings::AllFrames;
			return Test.TestTrue(FString::Printf(TEXT("%s baking the space succeeds"), *Label),
				UControlRigSequencerEditorLibrary::BakeControlRigSpace(Fixture.Sequence.Get(), Fixture.ControlRig, { Controls.Child }, Settings));
		}

		/**
		 * Exports the fixture binding to a new anim sequence and checks the child's bone at each frame against the rig's evaluated bone,
		 * and against InPrevious when set. Returns the exported sequence.
		 */
		UAnimSequence* ExportAndCompare(const TCHAR* InStep, const TArray<int32>& InFrames, const UAnimSequence* InPrevious)
		{
			UAnimSequence* Animation = NewObject<UAnimSequence>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UAnimSequence::StaticClass(), TEXT("SwitchCompensationExport")));
			if (!Test.TestTrue(FString::Printf(TEXT("%s %s succeeds"), *Label, InStep),
				UControlRigSequencerEditorLibrary::ExportAnimSequenceFromSequencer(Animation, nullptr, Fixture.Binding, false)))
			{
				bFailed = true;
				return nullptr;
			}
			const FReferenceSkeleton& ReferenceSkeleton = Fixture.Actor->GetSkeletalMeshComponent()->GetSkeletalMeshAsset()->GetRefSkeleton();
			const FFrameRate DisplayRate = Fixture.Sequence->GetMovieScene()->GetDisplayRate();
			const FRigElementKey BoneKey(Controls.ChildBone, ERigElementType::Bone);
			for (const int32 Frame : InFrames)
			{
				const double Seconds = DisplayRate.AsSeconds(FFrameTime(Frame));
				const FTransform Exported = GetExportedComponentTransform(Animation, ReferenceSkeleton, Controls.ChildBone, Seconds);
				EvaluateAtFrame(Fixture, Controls.Child, Frame);
				const FTransform Evaluated = Fixture.ControlRig->GetHierarchy()->GetGlobalTransform(BoneKey);
				if (!Test.TestTrue(FString::Printf(TEXT("%s %s matches the evaluated %s at frame %d"), *Label, InStep, *Controls.ChildBone.ToString(), Frame), IsNearlyEqual(Exported, Evaluated)))
				{
					Test.AddInfo(FString::Printf(TEXT("%s evaluated %s, exported %s"), *Label, *Evaluated.ToString(), *Exported.ToString()));
					bFailed = true;
				}
				if (InPrevious)
				{
					const FTransform Previous = GetExportedComponentTransform(InPrevious, ReferenceSkeleton, Controls.ChildBone, Seconds);
					if (!Test.TestTrue(FString::Printf(TEXT("%s %s matches the earlier export at frame %d"), *Label, InStep, Frame), IsNearlyEqual(Exported, Previous)))
					{
						Test.AddInfo(FString::Printf(TEXT("%s earlier %s, now %s"), *Label, *Previous.ToString(), *Exported.ToString()));
						bFailed = true;
					}
				}
			}
			return Animation;
		}

		/** The child's world transform, or only its location, at each frame matches the recorded pose. */
		void ExpectWorld(const TCHAR* InStep, const FControlPose& InRecorded, const TArray<int32>& InFrames, bool bInLocationOnly = false)
		{
			const FName Control = Controls.Child;
			const TArray<FTransform> World = UControlRigSequencerEditorLibrary::GetControlRigWorldTransforms(Fixture.Sequence.Get(), Fixture.ControlRig, Control, ToFrameNumbers(InFrames));
			for (int32 Index = 0; Index < InFrames.Num() && World.IsValidIndex(Index); ++Index)
			{
				const int32 RecordedIndex = InRecorded.Frames.IndexOfByKey(InFrames[Index]);
				if (!InRecorded.World.IsValidIndex(RecordedIndex))
				{
					continue;
				}
				const bool bHeld = bInLocationOnly ? World[Index].GetLocation().Equals(InRecorded.World[RecordedIndex].GetLocation(), 0.1) : IsNearlyEqual(World[Index], InRecorded.World[RecordedIndex]);
				if (!Test.TestTrue(FString::Printf(TEXT("%s %s keeps the world %s of %s at frame %d"), *Label, InStep, bInLocationOnly ? TEXT("location") : TEXT("transform"), *Control.ToString(), InFrames[Index]), bHeld))
				{
					Test.AddInfo(FString::Printf(TEXT("%s expected %s, got %s"), *Label, *InRecorded.World[RecordedIndex].ToString(), *World[Index].ToString()));
					bFailed = true;
				}
			}
		}

		/** The child's local value at each frame is the recorded one: the key is back in, or never left, the original parent. */
		void ExpectOriginalLocals(const TCHAR* InStep, const FControlPose& InRecorded, const TArray<int32>& InFrames)
		{
			for (const int32 Frame : InFrames)
			{
				const int32 RecordedIndex = InRecorded.Frames.IndexOfByKey(Frame);
				if (!InRecorded.Local.IsValidIndex(RecordedIndex))
				{
					continue;
				}
				const FTransform Local = GetLocal(Fixture, Controls.Child, Frame);
				if (!Test.TestTrue(FString::Printf(TEXT("%s %s keeps the original local value at frame %d"), *Label, InStep, Frame), IsNearlyEqual(Local, InRecorded.Local[RecordedIndex])))
				{
					Test.AddInfo(FString::Printf(TEXT("%s expected %s, got %s"), *Label, *InRecorded.Local[RecordedIndex].ToString(), *Local.ToString()));
					bFailed = true;
				}
			}
		}

		/** The child's local value at each frame is the one that gives the recorded world transform under the switch active there. */
		void ExpectSwitchedLocals(const TCHAR* InStep, const FControlPose& InRecorded, const TArray<int32>& InFrames)
		{
			for (const int32 Frame : InFrames)
			{
				const int32 RecordedIndex = InRecorded.Frames.IndexOfByKey(Frame);
				if (!InRecorded.World.IsValidIndex(RecordedIndex))
				{
					continue;
				}
				const FTransform Expected = ExpectedLocal(Fixture, Controls.Child, Frame, InRecorded.World[RecordedIndex]);
				const FTransform Local = GetLocal(Fixture, Controls.Child, Frame);
				if (!Test.TestTrue(FString::Printf(TEXT("%s %s gives the local value for the recorded world transform at frame %d"), *Label, InStep, Frame), IsNearlyEqual(Local, Expected)))
				{
					Test.AddInfo(FString::Printf(TEXT("%s expected %s, got %s"), *Label, *Expected.ToString(), *Local.ToString()));
					bFailed = true;
				}
			}
		}

		/**
		 * Frames under the switch: a compensating switch holds the world transform with the local values for it,
		 * a LookAt constraint holds the world location and leaves the local values as they were.
		 */
		void ExpectSwitched(const TCHAR* InStep, const FControlPose& InRecorded, const TArray<int32>& InFrames)
		{
			if (Kind.bCompensates)
			{
				ExpectWorld(InStep, InRecorded, InFrames);
				ExpectSwitchedLocals(InStep, InRecorded, InFrames);
				return;
			}
			ExpectWorld(InStep, InRecorded, InFrames, true);
			ExpectOriginalLocals(InStep, InRecorded, InFrames);
		}

		/** The child has, or has no, compensation key one tick before the frame. */
		void ExpectCompensationKey(const TCHAR* InStep, int32 InFrame, bool bInExpected)
		{
			const bool bHasKey = HasCompensationKey(Fixture, Controls.Child, InFrame);
			if (!Test.TestEqual(FString::Printf(TEXT("%s %s %s a compensation key one tick before frame %d"), *Label, InStep, bInExpected ? TEXT("leaves") : TEXT("leaves no"), InFrame), bHasKey, bInExpected))
			{
				bFailed = true;
			}
		}

		/** Logs the child's key frames and the switch keys. */
		void Info()
		{
			TArray<FString> Switches;
			if (Constraint)
			{
				TArray<bool> Actives;
				TArray<FFrameNumber> Frames;
				UControlRigSequencerEditorLibrary::GetConstraintKeys(Constraint, nullptr, Actives, Frames);
				for (int32 Index = 0; Index < Frames.Num() && Actives.IsValidIndex(Index); ++Index)
				{
					Switches.Add(FString::Printf(TEXT("%d:%s"), Frames[Index].Value, Actives[Index] ? TEXT("on") : TEXT("off")));
				}
			}
			else if (const FSpaceControlNameAndChannel* Space = Fixture.Section->GetSpaceChannel(Controls.Child))
			{
				const UMovieScene* MovieScene = Fixture.Sequence->GetMovieScene();
				for (const FFrameNumber Time : Space->SpaceCurve.GetData().GetTimes())
				{
					Switches.Add(FString::Printf(TEXT("%.3f"), FFrameRate::TransformTime(FFrameTime(Time), MovieScene->GetTickResolution(), MovieScene->GetDisplayRate()).AsDecimal()));
				}
			}
			Test.AddInfo(FString::Printf(TEXT("%s child keys [%s], switch keys [%s]"), *Label, *DescribeFrames(GetKeyFrames(Fixture, Controls.Child)), *FString::Join(Switches, TEXT(", "))));
		}

		FAutomationTestBase& Test;
		const FControlRigSequenceFixture& Fixture;
		const FRigControls& Controls;
		const FSwitchKind& Kind;
		EOperation Operation;
		FString Label;
		UTickableConstraint* Constraint = nullptr;
		TUniquePtr<FBoundSkeletalCube> TargetCube;
		UControlRig* TargetRig = nullptr;
		FName TargetControl;
		bool bFailed = false;
	};

	/** Runs every switch kind with one operation, each on its own fixture. */
	void RunOperation(FAutomationTestBase& InTest, EOperation InOperation)
	{
		const TPair<USkeletalMesh*, UObject*> MeshAndRig = LoadMannequinMeshAndRig();
		if (!MeshAndRig.Key)
		{
			InTest.AddWarning(TEXT("No Mannequin mesh and Control Rig pair loads; skipping"));
			return;
		}
		// Keys are set with linear interpolation, whatever the user's default key type is.
		const FScopedKeyInterpolation LinearInterpolation(FScopedKeyInterpolation::GetLevelSequenceEditorSettings(), EMovieSceneKeyInterpolation::Linear);
		for (const FSwitchKind& Kind : SwitchKinds)
		{
			if (InOperation == EOperation::Remove && !Kind.ConstraintType.IsSet())
			{
				continue;
			}
			FControlRigSequenceFixture Fixture(MeshAndRig.Key, FControlRigAssetStrongReference(MeshAndRig.Value));
			if (!InTest.TestTrue(FString::Printf(TEXT("[%s] Fixture is open with the Mannequin Control Rig track"), Kind.Label), Fixture.IsValid()))
			{
				return;
			}
			TArray<FName> Missing;
			for (const FName Control : MannequinArmToHead.ChildChain)
			{
				if (!Fixture.ControlRig->FindControl(Control))
				{
					Missing.Add(Control);
				}
			}
			for (const FName Control : MannequinArmToHead.ParentChain)
			{
				if (!Fixture.ControlRig->FindControl(Control))
				{
					Missing.Add(Control);
				}
			}
			if (!Missing.IsEmpty())
			{
				InTest.AddWarning(FString::Printf(TEXT("%s has no %s; skipping"), *GetNameSafe(MeshAndRig.Value),
					*FString::JoinBy(Missing, TEXT(", "), [](FName InName) { return InName.ToString(); })));
				return;
			}
			FSwitchScenarioRunner(InTest, Fixture, MannequinArmToHead, Kind, InOperation).Run();
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerSwitchCreateTest,
	"AI.ControlRigEditorSequencer.SwitchCompensation.Create",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerSwitchCreateTest::RunTest(const FString& Parameters)
{
	UE::ControlRigEditor::Tests::SwitchCompensation::RunOperation(*this, UE::ControlRigEditor::Tests::SwitchCompensation::EOperation::Create);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerSwitchMoveTest,
	"AI.ControlRigEditorSequencer.SwitchCompensation.Move",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerSwitchMoveTest::RunTest(const FString& Parameters)
{
	UE::ControlRigEditor::Tests::SwitchCompensation::RunOperation(*this, UE::ControlRigEditor::Tests::SwitchCompensation::EOperation::Move);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerSwitchDeleteTest,
	"AI.ControlRigEditorSequencer.SwitchCompensation.Delete",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerSwitchDeleteTest::RunTest(const FString& Parameters)
{
	UE::ControlRigEditor::Tests::SwitchCompensation::RunOperation(*this, UE::ControlRigEditor::Tests::SwitchCompensation::EOperation::Delete);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerSwitchBakeTest,
	"AI.ControlRigEditorSequencer.SwitchCompensation.Bake",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerSwitchBakeTest::RunTest(const FString& Parameters)
{
	UE::ControlRigEditor::Tests::SwitchCompensation::RunOperation(*this, UE::ControlRigEditor::Tests::SwitchCompensation::EOperation::Bake);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerSwitchExportTest,
	"AI.ControlRigEditorSequencer.SwitchCompensation.Export",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerSwitchExportTest::RunTest(const FString& Parameters)
{
	UE::ControlRigEditor::Tests::SwitchCompensation::RunOperation(*this, UE::ControlRigEditor::Tests::SwitchCompensation::EOperation::Export);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerSwitchRemoveTest,
	"AI.ControlRigEditorSequencer.SwitchCompensation.Remove",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerSwitchRemoveTest::RunTest(const FString& Parameters)
{
	UE::ControlRigEditor::Tests::SwitchCompensation::RunOperation(*this, UE::ControlRigEditor::Tests::SwitchCompensation::EOperation::Remove);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigEditorSequencerSwitchReopenedSequenceTest,
	"AI.ControlRigEditorSequencer.SwitchCompensation.ReopenedSequence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FControlRigEditorSequencerSwitchReopenedSequenceTest::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRigEditor::Tests;
	FControlRigSequenceFixture Fixture;
	if (!TestTrue(TEXT("Fixture is open with an FK Control Rig track"), Fixture.IsValid()))
	{
		return false;
	}
	// Keys are set with linear interpolation, whatever the user's default key type is.
	const FScopedKeyInterpolation LinearInterpolation(EMovieSceneKeyInterpolation::Linear);
	FBoundSkeletalCube Child(Fixture, FTransform(FVector(100.0, 0.0, 0.0)));
	FBoundSkeletalCube Parent(Fixture, FTransform(FVector(0.0, 100.0, 0.0)));
	if (!TestTrue(TEXT("Two actors are bound"), Child.IsValid() && Parent.IsValid()))
	{
		return false;
	}

	// Two 3D Transform tracks on the child, as a transform bake leaves them.
	UMovieScene3DTransformSection* FirstSection = AddTransformSection(Fixture, Child.Binding.BindingID);
	UMovieScene3DTransformTrack* SecondTrack = Fixture.Sequence->GetMovieScene()->AddTrack<UMovieScene3DTransformTrack>(Child.Binding.BindingID);
	TestNotNull(TEXT("The child has a Transform section"), FirstSection);
	TestNotNull(TEXT("The child has a second Transform track"), SecondTrack);
	if (!FirstSection || !SecondTrack)
	{
		return false;
	}
	UMovieScene3DTransformSection* SecondSection = Cast<UMovieScene3DTransformSection>(SecondTrack->CreateNewSection());
	TestNotNull(TEXT("The second Transform track has a section"), SecondSection);
	if (!SecondSection)
	{
		return false;
	}
	SecondTrack->AddSection(*SecondSection);
	KeyTransform(Fixture, FirstSection, 0, FTransform(FVector(100.0, 0.0, 0.0)));

	// Reopens the sequence so Sequencer builds both section interfaces, which bind the Transform track editor to the sections.
	ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
	if (!TestTrue(TEXT("The sequence opens with both Transform tracks"), ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Fixture.Sequence.Get())))
	{
		return false;
	}
	TestTrue(TEXT("The Transform track editor binds both sections"), FirstSection->ConstraintChannelAdded().IsBound() && SecondSection->ConstraintChannelAdded().IsBound());

	ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
	const bool bFirstUnbound = TestFalse(TEXT("Closing Sequencer unbinds its track editor from the first section"), FirstSection->ConstraintChannelAdded().IsBound());
	const bool bSecondUnbound = TestFalse(TEXT("Closing Sequencer unbinds its track editor from the second section"), SecondSection->ConstraintChannelAdded().IsBound());
	if (!bFirstUnbound || !bSecondUnbound)
	{
		return false;
	}
	if (!TestTrue(TEXT("The sequence reopens"), ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(Fixture.Sequence.Get())))
	{
		return false;
	}
	TestTrue(TEXT("The reopened Transform track editor binds both sections"), FirstSection->ConstraintChannelAdded().IsBound() && SecondSection->ConstraintChannelAdded().IsBound());

	UTickableConstraint* Constraint = nullptr;
	ON_SCOPE_EXIT
	{
		if (Constraint)
		{
			UConstraintsScriptingLibrary::RemoveThisConstraint(Fixture.World, Constraint);
		}
	};
	Constraint = UControlRigSequencerEditorLibrary::AddConstraintBetween(Fixture.World, ETransformConstraintType::Parent,
		Child.Actor.Get(), NAME_None, Parent.Actor.Get(), NAME_None, true);
	TestNotNull(TEXT("Adding a parent constraint to the child succeeds"), Constraint);
	TestEqual(TEXT("The constraint channel is on the child's first Transform section"), FirstSection->GetConstraintsChannels().Num(), 1);
	TestEqual(TEXT("The second Transform section has no constraint channel"), SecondSection->GetConstraintsChannels().Num(), 0);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
