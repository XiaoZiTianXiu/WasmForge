// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/AnimGenOfflineTestFixtures.h"
#include "AnimGenOfflineMovementSource.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimSequence.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "ScopedTransaction.h"
#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflineFrameData.h"
#include "AnimGenOfflineGenerationJobData.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "AnimGenOfflineHelpers.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Channels/MovieSceneAudioTriggerChannel.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Channels/MovieSceneStringChannel.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Components/SkeletalMeshComponent.h"
#include "ControlRig.h"
#include "ControlRigAssetReference.h"
#include "Rigs/RigHierarchy.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "AnimGenOfflineMenuActions.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "AnimGenOfflineTargetPoseSampling.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "HAL/PlatformTime.h"
#include "Containers/ArrayView.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Commands/GenericCommands.h"
#include "Framework/Commands/UICommandList.h"
#include "Framework/Notifications/NotificationManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Editor.h"
#include "Selection.h"
#include "Components/ActorComponent.h"
#include "Editor/TransBuffer.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Actor.h"
#include "ISequencer.h"
#include "KimodoPoseGenerator.h"
#include "KimodoPoseGeneratorEditor.h"
#include "Misc/AutomationTest.h"
#include "Misc/FrameNumber.h"
#include "Misc/ScopeExit.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "MVVM/Selection/Selection.h"
#include "MVVM/ViewModelPtr.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "ReferenceSkeleton.h"
#include "SAnimGenOfflineAddCharacterDialog.h"
#include "Templates/Function.h"
#include "Tests/AutomationCommon.h"
#include "UObject/UnrealType.h"
#include "Widgets/SWidget.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	using namespace UE::AnimGenOffline;
	using namespace UE::AnimGenOffline::Tests;

	// Shared state of one keying scenario: the Kimodo character the steps act on, its target frame grid, and the
	// editor settings the scenario changed and has to restore.
	struct FKeyingScenarioState
	{
		FAutomationTestBase* Test = nullptr;
		TSharedPtr<FAnimGenOfflineTestLevelSequence> TestSequence;
		FGuid Binding;
		TWeakObjectPtr<UAnimGenOfflineGeneratorSection> Section;
		TWeakObjectPtr<UAnimGenOfflineGeneratorSection> OtherSection;
		FControlRigChannelValues NeighborValues;

		// The section's target frame grid in tick resolution, indexed by model frame.
		TArray<FFrameNumber> GridTicks;
		TMap<int32, FAnimGenOfflineTargetPoseKeyframe> SavedPoses;
		TArray<FTransform> ScrubbedPoseTransforms;
		TSet<int32> AuxiliaryIKBones;
		bool bRetargeted = false;
		FTransform ScrubbedActorTransform = FTransform::Identity;

		// The control a simulated gizmo drag moved and its local transform when the drag ended.
		FName DraggedControlName;
		FTransform DraggedControlLocalTransform = FTransform::Identity;

		bool bRestoreStamping = false;
		bool bRestoreLiveUpdate = true;
		bool bSettingsModified = false;
		TWeakObjectPtr<UAnimGenOfflineEditorSettings> PosingSettings;
		bool bRestoreViewModePosing = true;
		bool bViewModePosingModified = false;

		~FKeyingScenarioState()
		{
			RestoreSettings();
		}

		void OverrideSettings(bool bEnableStamping)
		{
			UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
			UAnimGenOfflineEditorSettings* Settings = GetMutableDefault<UAnimGenOfflineEditorSettings>();
			if (!bSettingsModified)
			{
				bRestoreLiveUpdate = UserState->IsLiveUpdateEnabled();
				bRestoreStamping = Settings->GetEnableTargetPoseStamping();
				bSettingsModified = true;
			}
			UserState->SetLiveUpdateEnabled(false);
			Settings->SetEnableTargetPoseStamping(bEnableStamping);
		}

		bool OverrideViewModePosing()
		{
			UAnimGenOfflineEditorSettings* Settings = GetMutableDefault<UAnimGenOfflineEditorSettings>();
			if (Settings == nullptr)
			{
				return false;
			}
			FBoolProperty* AllowPosingProperty = FindFProperty<FBoolProperty>(Settings->GetClass(), FName("bAllowPosingInViewMode"));
			if (AllowPosingProperty == nullptr)
			{
				return false;
			}
			if (!bViewModePosingModified)
			{
				PosingSettings = Settings;
				bRestoreViewModePosing = Settings->IsPosingAllowedInViewMode();
				bViewModePosingModified = true;
			}
			AllowPosingProperty->SetPropertyValue_InContainer(Settings, true);
			return true;
		}

		void RestoreSettings()
		{
			if (bSettingsModified)
			{
				bSettingsModified = false;
				UAnimGenOfflineEditorSettings* Settings = GetMutableDefault<UAnimGenOfflineEditorSettings>();
				Settings->SetEnableTargetPoseStamping(bRestoreStamping);

				UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
				UserState->SetLiveUpdateEnabled(bRestoreLiveUpdate);
			}
			if (bViewModePosingModified)
			{
				bViewModePosingModified = false;
				UAnimGenOfflineEditorSettings* Settings = PosingSettings.Get();
				if (Settings == nullptr)
				{
					return;
				}
				FBoolProperty* AllowPosingProperty = FindFProperty<FBoolProperty>(Settings->GetClass(), FName("bAllowPosingInViewMode"));
				if (AllowPosingProperty)
				{
					AllowPosingProperty->SetPropertyValue_InContainer(Settings, bRestoreViewModePosing);
				}
			}
		}

		// Set by a step that cannot continue, the remaining steps are skipped.
		bool bAborted = false;

		FFrameNumber Tick(int32 FrameIndex) const
		{
			return GridTicks[FrameIndex];
		}

		TArray<FFrameNumber> Ticks(TConstArrayView<int32> FrameIndices) const
		{
			TArray<FFrameNumber> Result;
			Result.Reserve(FrameIndices.Num());
			for (const int32 FrameIndex : FrameIndices)
			{
				Result.Add(GridTicks[FrameIndex]);
			}
			return Result;
		}
	};

	using FKeyingStep = TFunction<void(FKeyingScenarioState&)>;

	FName GetTargetPoseChannelName()
	{
		return FName(TEXT("TargetPoseChannel"));
	}

	FName GetEffectorTargetChannelName(EAnimGenOfflineEffector Effector)
	{
		switch (Effector)
		{
		case EAnimGenOfflineEffector::LeftHand:
			return FName(TEXT("LeftHandTargetChannel"));
		case EAnimGenOfflineEffector::RightHand:
			return FName(TEXT("RightHandTargetChannel"));
		case EAnimGenOfflineEffector::LeftFoot:
			return FName(TEXT("LeftFootTargetChannel"));
		case EAnimGenOfflineEffector::RightFoot:
			return FName(TEXT("RightFootTargetChannel"));
		case EAnimGenOfflineEffector::Hips:
			return FName(TEXT("HipsTargetChannel"));
		default:
			return NAME_None;
		}
	}

	// Runs the scenario steps one per frame. The reconcile that follows a user edit runs from the generator edit
	// mode's Tick, so each step is followed by a frame that ticks the mode before the next step runs, the way the
	// mode ticks between two edits in the editor. Restores the settings and closes the sequence at the end.
	class FRunKeyingScenarioCommand : public IAutomationLatentCommand
	{
	public:
		FRunKeyingScenarioCommand(TSharedRef<FKeyingScenarioState> InState, TArray<FKeyingStep>&& InSteps)
			: State(InState)
			, Steps(MoveTemp(InSteps))
		{
		}

		virtual bool Update() override
		{
			if (bTickPending)
			{
				bTickPending = false;
				if (!FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode())
				{
					State->Test->AddError(TEXT("The AnimGenOffline generator edit mode is not active."));
					State->bAborted = true;
				}
				return false;
			}

			if (State->bAborted || NextStepIndex >= Steps.Num())
			{
				Finish();
				return true;
			}

			Steps[NextStepIndex](*State);
			++NextStepIndex;
			bTickPending = true;
			return false;
		}

	private:
		void Finish()
		{
			State->RestoreSettings();
			if (State->TestSequence.IsValid())
			{
				State->TestSequence->Close();
				if (GEditor)
				{
					GEditor->ResetTransaction(FText::FromString(TEXT("Kimodo keying test teardown")));
				}
			}
		}

		TSharedRef<FKeyingScenarioState> State;
		TArray<FKeyingStep> Steps;
		int32 NextStepIndex = 0;
		bool bTickPending = false;
	};

	// Resolves the live Sequencer and generator section, aborting the scenario when either went away.
	bool ResolveScenario(FKeyingScenarioState& State, TSharedPtr<ISequencer>& OutSequencer, UAnimGenOfflineGeneratorSection*& OutSection)
	{
		OutSequencer = State.TestSequence.IsValid() ? State.TestSequence->GetSequencer() : nullptr;
		OutSection = State.Section.Get();
		if (!OutSequencer.IsValid() || !OutSection)
		{
			State.Test->AddError(TEXT("The Sequencer or the generator section went away during the scenario."));
			State.bAborted = true;
			return false;
		}
		return true;
	}

	// Resolves the generator track owning the scenario's section, aborting the scenario when either went away.
	UAnimGenOfflineGeneratorTrack* ResolveGeneratorTrack(FKeyingScenarioState& State)
	{
		TSharedPtr<ISequencer> Sequencer;
		UAnimGenOfflineGeneratorSection* Section = nullptr;
		if (!ResolveScenario(State, Sequencer, Section))
		{
			return nullptr;
		}
		UAnimGenOfflineGeneratorTrack* Track = Section->GetTypedOuter<UAnimGenOfflineGeneratorTrack>();
		if (!State.Test->TestNotNull(TEXT("Generator section has an owning track"), Track))
		{
			State.bAborted = true;
			return nullptr;
		}
		return Track;
	}

	// Ticks as model frame indices where they sit on the grid, raw ticks otherwise, for failure messages.
	FString DescribeTicks(const FKeyingScenarioState& State, TConstArrayView<FFrameNumber> Ticks)
	{
		TArray<FString> Parts;
		Parts.Reserve(Ticks.Num());
		for (const FFrameNumber Tick : Ticks)
		{
			const int32 FrameIndex = State.GridTicks.IndexOfByKey(Tick);
			Parts.Add(FrameIndex != INDEX_NONE ? FString::FromInt(FrameIndex) : FString::Printf(TEXT("tick %d"), Tick.Value));
		}
		return FString::Join(Parts, TEXT(", "));
	}

	bool SameTicks(TConstArrayView<FFrameNumber> Left, TConstArrayView<FFrameNumber> Right)
	{
		if (Left.Num() != Right.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < Left.Num(); ++Index)
		{
			if (Left[Index] != Right[Index])
			{
				return false;
			}
		}
		return true;
	}

	void ExpectTargetPoseKeys(FKeyingScenarioState& State, const TCHAR* Context, TConstArrayView<FFrameNumber> Expected)
	{
		TSharedPtr<ISequencer> Sequencer;
		UAnimGenOfflineGeneratorSection* Section = nullptr;
		if (!ResolveScenario(State, Sequencer, Section))
		{
			return;
		}

		TArray<FFrameNumber> Actual;
		FAnimGenOfflineTargetPoseKeyingDriver::GetTargetPoseKeyTicks(*Section, Actual);
		if (!SameTicks(Actual, Expected))
		{
			State.Test->AddError(FString::Printf(TEXT("%s: expected target pose keys at frames [%s], found [%s]."),
				Context, *DescribeTicks(State, Expected), *DescribeTicks(State, Actual)));
		}
	}

	void ExpectEffectorTargetKeys(FKeyingScenarioState& State, const TCHAR* Context, EAnimGenOfflineEffector Effector,
	                              TConstArrayView<FFrameNumber> Expected)
	{
		TSharedPtr<ISequencer> Sequencer;
		UAnimGenOfflineGeneratorSection* Section = nullptr;
		if (!ResolveScenario(State, Sequencer, Section))
		{
			return;
		}

		UAnimGenOfflinePoseGenerator* PoseGenerator = Section->GetPoseGenerator();
		FMovieSceneAudioTriggerChannel* Channel = PoseGenerator ? PoseGenerator->GetEffectorTargetChannel(Effector) : nullptr;
		if (!Channel)
		{
			State.Test->AddError(TEXT("The requested effector target channel was not available."));
			return;
		}

		TArray<FFrameNumber> Actual;
		const TArrayView<const FFrameNumber> KeyTimes = Channel->GetTimes();
		Actual.Reserve(KeyTimes.Num());
		for (const FFrameNumber KeyTime : KeyTimes)
		{
			Actual.Add(KeyTime);
		}
		if (!SameTicks(Actual, Expected))
		{
			State.Test->AddError(FString::Printf(TEXT("%s: expected effector target keys at frames [%s], found [%s]."),
				Context, *DescribeTicks(State, Expected), *DescribeTicks(State, Actual)));
		}
	}

	void ExpectControlRigKeys(FKeyingScenarioState& State, const TCHAR* Context, TConstArrayView<FFrameNumber> Expected)
	{
		TSharedPtr<ISequencer> Sequencer;
		UAnimGenOfflineGeneratorSection* Section = nullptr;
		if (!ResolveScenario(State, Sequencer, Section))
		{
			return;
		}

		TArray<FFrameNumber> Actual;
		FAnimGenOfflineTargetPoseKeyingDriver::GetControlRigKeyTicks(*Sequencer, State.Binding, Actual);
		if (!SameTicks(Actual, Expected))
		{
			State.Test->AddError(FString::Printf(TEXT("%s: expected Control Rig keys at frames [%s], found [%s]."),
				Context, *DescribeTicks(State, Expected), *DescribeTicks(State, Actual)));
		}
	}

	constexpr float InvalidAutoTangent = 12345.0f;

	void CorruptControlRigAutoTangents(FKeyingScenarioState& State)
	{
		TSharedPtr<ISequencer> Sequencer;
		UAnimGenOfflineGeneratorSection* Section = nullptr;
		if (!ResolveScenario(State, Sequencer, Section))
		{
			return;
		}

		int32 NumCorruptedTangents = 0;
		TArray<UMovieSceneControlRigParameterTrack*> Tracks;
		FAnimGenOfflineEditorHelpers::FindControlRigTracksForBinding(*Sequencer, State.Binding, Tracks);
		for (const UMovieSceneControlRigParameterTrack* Track : Tracks)
		{
			for (UMovieSceneSection* TrackSection : Track->GetAllSections())
			{
				UMovieSceneControlRigParameterSection* ControlRigSection =
					Cast<UMovieSceneControlRigParameterSection>(TrackSection);
				if (!ControlRigSection)
				{
					continue;
				}

				for (FMovieSceneFloatChannel* FloatChannel :
					ControlRigSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>())
				{
					if (!FloatChannel)
					{
						continue;
					}
					for (FMovieSceneFloatValue& Value : FloatChannel->GetData().GetValues())
					{
						Value.InterpMode = RCIM_Cubic;
						Value.TangentMode = RCTM_Auto;
						Value.Tangent.ArriveTangent = InvalidAutoTangent;
						Value.Tangent.LeaveTangent = InvalidAutoTangent;
						++NumCorruptedTangents;
					}
				}
			}
		}
		State.Test->TestTrue(TEXT("The Control Rig has auto tangents to validate"), NumCorruptedTangents > 0);
	}

	void ExpectControlRigAutoTangentsRecomputed(FKeyingScenarioState& State)
	{
		TSharedPtr<ISequencer> Sequencer;
		UAnimGenOfflineGeneratorSection* Section = nullptr;
		if (!ResolveScenario(State, Sequencer, Section))
		{
			return;
		}

		int32 NumInvalidTangents = 0;
		TArray<UMovieSceneControlRigParameterTrack*> Tracks;
		FAnimGenOfflineEditorHelpers::FindControlRigTracksForBinding(*Sequencer, State.Binding, Tracks);
		for (const UMovieSceneControlRigParameterTrack* Track : Tracks)
		{
			for (UMovieSceneSection* TrackSection : Track->GetAllSections())
			{
				const UMovieSceneControlRigParameterSection* ControlRigSection =
					Cast<UMovieSceneControlRigParameterSection>(TrackSection);
				if (!ControlRigSection)
				{
					continue;
				}

				for (const FMovieSceneFloatChannel* FloatChannel :
					ControlRigSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>())
				{
					if (!FloatChannel)
					{
						continue;
					}
					for (const FMovieSceneFloatValue& Value : FloatChannel->GetData().GetValues())
					{
						NumInvalidTangents += FMath::IsNearlyEqual(
							Value.Tangent.ArriveTangent, InvalidAutoTangent) ? 1 : 0;
						NumInvalidTangents += FMath::IsNearlyEqual(
							Value.Tangent.LeaveTangent, InvalidAutoTangent) ? 1 : 0;
					}
				}
			}
		}
		State.Test->TestEqual(TEXT("Every Control Rig auto tangent was recomputed"), NumInvalidTangents, 0);
	}

	// Adds a target pose key at the grid frame the way the actor TAB menu does.
	void AddTargetPoseKey(FKeyingScenarioState& State, int32 FrameIndex)
	{
		TSharedPtr<ISequencer> Sequencer;
		UAnimGenOfflineGeneratorSection* Section = nullptr;
		if (!ResolveScenario(State, Sequencer, Section))
		{
			return;
		}

		FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, State.Tick(FrameIndex));
		if (!FAnimGenOfflineTargetPoseKeyingDriver::AddTargetPoseKeyAtPlayhead(*Sequencer, *Section))
		{
			State.Test->AddError(FString::Printf(TEXT("Adding a target pose key at frame %d failed."), FrameIndex));
		}
	}

	void AddEffectorTargetKey(FKeyingScenarioState& State, int32 FrameIndex, EAnimGenOfflineEffector Effector)
	{
		TSharedPtr<ISequencer> Sequencer;
		UAnimGenOfflineGeneratorSection* Section = nullptr;
		if (!ResolveScenario(State, Sequencer, Section))
		{
			return;
		}

		FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, State.Tick(FrameIndex));
		if (!AddEffectorTargetKeyAtPlayhead(*Sequencer, *Section, Effector))
		{
			State.Test->AddError(FString::Printf(TEXT("Adding an effector target key at frame %d failed."), FrameIndex));
			return;
		}
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
	}

	void MoveEffectorTargetKey(FKeyingScenarioState& State, int32 FromFrameIndex, int32 ToFrameIndex,
		EAnimGenOfflineEffector Effector)
	{
		TSharedPtr<ISequencer> Sequencer;
		UAnimGenOfflineGeneratorSection* Section = nullptr;
		if (!ResolveScenario(State, Sequencer, Section))
		{
			return;
		}

		UAnimGenOfflinePoseGenerator* PoseGenerator = Section->GetPoseGenerator();
		FMovieSceneAudioTriggerChannel* Channel = PoseGenerator
			? PoseGenerator->GetEffectorTargetChannel(Effector)
			: nullptr;
		if (!Channel)
		{
			State.Test->AddError(TEXT("The effector target channel is unavailable."));
			return;
		}

		TMovieSceneChannelData<bool> ChannelData = Channel->GetData();
		const int32 KeyIndex = ChannelData.GetTimes().IndexOfByKey(State.Tick(FromFrameIndex));
		if (KeyIndex == INDEX_NONE)
		{
			State.Test->AddError(FString::Printf(
				TEXT("No effector target key exists at frame %d."), FromFrameIndex));
			return;
		}
		ChannelData.MoveKey(KeyIndex, State.Tick(ToFrameIndex));
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
	}

	void SelectTargetChannels(FKeyingScenarioState& State, UAnimGenOfflineGeneratorSection& Section,
	                          TConstArrayView<FName> ChannelNames, bool bClearSelection)
	{
		TSharedPtr<ISequencer> Sequencer = State.TestSequence.IsValid() ? State.TestSequence->GetSequencer() : nullptr;
		if (!Sequencer.IsValid())
		{
			State.Test->AddError(TEXT("The Sequencer went away during target channel selection."));
			State.bAborted = true;
			return;
		}

		if (bClearSelection)
		{
			Sequencer->EmptySelection();
		}

		TArray<FName> ChannelNamesToSelect;
		ChannelNamesToSelect.Reserve(ChannelNames.Num());
		for (const FName& ChannelName : ChannelNames)
		{
			ChannelNamesToSelect.Add(ChannelName);
		}
		Sequencer->SelectByChannels(&Section, ChannelNamesToSelect, false, true);
	}

	void SelectTargetChannels(FKeyingScenarioState& State, TConstArrayView<FName> ChannelNames)
	{
		TSharedPtr<ISequencer> Sequencer;
		UAnimGenOfflineGeneratorSection* Section = nullptr;
		if (!ResolveScenario(State, Sequencer, Section))
		{
			return;
		}
		SelectTargetChannels(State, *Section, ChannelNames, true);
	}

	// Poses the authoring rig at the grid frame the way a gizmo drag does.
	void EditControl(FKeyingScenarioState& State, int32 FrameIndex)
	{
		TSharedPtr<ISequencer> Sequencer;
		UAnimGenOfflineGeneratorSection* Section = nullptr;
		if (!ResolveScenario(State, Sequencer, Section))
		{
			return;
		}

		FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, State.Tick(FrameIndex));
		FString Error;
		if (!FAnimGenOfflineTargetPoseKeyingDriver::EditControlRigControl(*Sequencer, State.Binding, FVector(0.0, 0.0, 10.0), Error))
		{
			State.Test->AddError(Error);
			State.bAborted = true;
		}
	}

	void EditTargetPoseControl(FKeyingScenarioState& State, int32 FrameIndex)
	{
		SelectTargetChannels(State, { GetTargetPoseChannelName() });
		EditControl(State, FrameIndex);
	}

	void MoveTargetPoseKey(FKeyingScenarioState& State, FFrameNumber FromTick, FFrameNumber ToTick)
	{
		TSharedPtr<ISequencer> Sequencer;
		UAnimGenOfflineGeneratorSection* Section = nullptr;
		if (!ResolveScenario(State, Sequencer, Section))
		{
			return;
		}

		if (!FAnimGenOfflineTargetPoseKeyingDriver::MoveTargetPoseKeys(*Sequencer, *Section, FromTick, ToTick))
		{
			State.Test->AddError(FString::Printf(TEXT("No target pose key to move at frame %s."), *DescribeTicks(State, MakeArrayView(&FromTick, 1))));
		}
	}

	void DeleteTargetPoseKey(FKeyingScenarioState& State, FFrameNumber Tick)
	{
		TSharedPtr<ISequencer> Sequencer;
		UAnimGenOfflineGeneratorSection* Section = nullptr;
		if (!ResolveScenario(State, Sequencer, Section))
		{
			return;
		}

		if (!FAnimGenOfflineTargetPoseKeyingDriver::DeleteTargetPoseKeys(*Sequencer, *Section, Tick))
		{
			State.Test->AddError(FString::Printf(TEXT("No target pose key to delete at frame %s."), *DescribeTicks(State, MakeArrayView(&Tick, 1))));
		}
	}

	void MoveControlRigKeys(FKeyingScenarioState& State, FFrameNumber FromTick, FFrameNumber ToTick, int32 MaxChannels = INDEX_NONE)
	{
		TSharedPtr<ISequencer> Sequencer;
		UAnimGenOfflineGeneratorSection* Section = nullptr;
		if (!ResolveScenario(State, Sequencer, Section))
		{
			return;
		}

		if (!FAnimGenOfflineTargetPoseKeyingDriver::MoveControlRigKeys(*Sequencer, State.Binding, FromTick, ToTick, MaxChannels))
		{
			State.Test->AddError(FString::Printf(TEXT("No Control Rig keys to move at frame %s."), *DescribeTicks(State, MakeArrayView(&FromTick, 1))));
		}
	}

	void DeleteAllControlRigKeys(FKeyingScenarioState& State)
	{
		TSharedPtr<ISequencer> Sequencer;
		UAnimGenOfflineGeneratorSection* Section = nullptr;
		if (!ResolveScenario(State, Sequencer, Section))
		{
			return;
		}

		if (!FAnimGenOfflineTargetPoseKeyingDriver::DeleteControlRigKeys(*Sequencer, State.Binding, {}))
		{
			State.Test->AddError(TEXT("No Control Rig keys to delete."));
		}
	}

	/**
	 * Scenario notation used by the step descriptions below. Frame numbers are model frames on the section's target
	 * frame grid (30 fps for Kimodo, so frame 30 is one second into the section). Every scenario starts from a fresh
	 * Kimodo character with no target pose keys or rig keys. Scenarios use a Control Rig unless they explicitly
	 * test keying without one. Each step is followed by a generator edit mode tick that reconciles target poses:
	 * it records the key handles, captures the poses, and carries rig keys along with moved target keys. "Rig keys"
	 * always means the keys of the Control Rig's animatable control channels, read as distinct frames.
	 * Target pose stamping is off unless the scenario says otherwise.
	 */

	/**
	 * 1. Leave the target channel selection empty and edit a rig control at frame 30.
	 * 2. Verify the default selection creates Target Pose and rig keys at frame 30.
	 */
	void BuildControlEditDefaultsToTargetPose(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				EditControl(State, 30);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After the default control edit"), State.Ticks({30}));
				ExpectControlRigKeys(State, TEXT("After the default control edit"), State.Ticks({30}));
			});
	}

	/**
	 * ControlEditUsesAutoKeyChannels. Auto key choices apply to edits with no selected target channel. Explicit
	 * channel selection still keys that channel.
	 * 1. Turn off full body auto keying, turn on the left hand and hips, clear the target channel selection, and
	 *    edit a rig control at frame 30.
	 * 2. Expect left hand, hips, and rig keys at frame 30 with Target Pose and the right hand unkeyed. Then turn
	 *    off every auto key channel and edit a rig control at frame 60.
	 * 3. Expect the effector keys unchanged at frame 30, still no Target Pose key, and rig keys at frames 30 and
	 *    60. Then select Target Pose explicitly and edit a rig control at frame 90.
	 * 4. Expect a Target Pose key at frame 90, the effector keys still at frame 30, and rig keys at frames 30, 60,
	 *    and 90.
	 */
	void BuildControlEditUsesAutoKeyChannels(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				UAnimGenOfflineGeneratorTrack* Track = ResolveGeneratorTrack(State);
				if (!Track)
				{
					return;
				}
				Track->SetAutoKeyFullBody(false);
				Track->SetAutoKeyEffector(EAnimGenOfflineEffector::LeftHand, true);
				Track->SetAutoKeyEffector(EAnimGenOfflineEffector::Hips, true);
				SelectTargetChannels(State, {});
				EditControl(State, 30);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After the configured control edit"), {});
				ExpectEffectorTargetKeys(State, TEXT("After the configured control edit"), EAnimGenOfflineEffector::LeftHand, State.Ticks({30}));
				ExpectEffectorTargetKeys(State, TEXT("After the configured control edit"), EAnimGenOfflineEffector::Hips, State.Ticks({30}));
				ExpectEffectorTargetKeys(State, TEXT("After the configured control edit"), EAnimGenOfflineEffector::RightHand, {});
				ExpectControlRigKeys(State, TEXT("After the configured control edit"), State.Ticks({30}));

				UAnimGenOfflineGeneratorTrack* Track = ResolveGeneratorTrack(State);
				if (!Track)
				{
					return;
				}
				Track->SetAutoKeyEffector(EAnimGenOfflineEffector::LeftHand, false);
				Track->SetAutoKeyEffector(EAnimGenOfflineEffector::Hips, false);
				SelectTargetChannels(State, {});
				EditControl(State, 60);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After disabling all auto key channels"), {});
				ExpectEffectorTargetKeys(State, TEXT("After disabling all auto key channels"), EAnimGenOfflineEffector::LeftHand, State.Ticks({30}));
				ExpectEffectorTargetKeys(State, TEXT("After disabling all auto key channels"), EAnimGenOfflineEffector::Hips, State.Ticks({30}));
				ExpectControlRigKeys(State, TEXT("After disabling all auto key channels"), State.Ticks({30, 60}));

				SelectTargetChannels(State, { GetTargetPoseChannelName() });
				EditControl(State, 90);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After explicitly selecting Full Body"), State.Ticks({90}));
				ExpectEffectorTargetKeys(State, TEXT("After explicitly selecting Full Body"), EAnimGenOfflineEffector::LeftHand, State.Ticks({30}));
				ExpectEffectorTargetKeys(State, TEXT("After explicitly selecting Full Body"), EAnimGenOfflineEffector::Hips, State.Ticks({30}));
				ExpectControlRigKeys(State, TEXT("After explicitly selecting Full Body"), State.Ticks({30, 60, 90}));
			});
	}

	/**
	 * 1. Select only the left hand effector channel and edit a rig control at frame 30.
	 * 2. Verify left hand and rig keys are created, while Target Pose and right hand remain unkeyed.
	 */
	void BuildControlEditKeysSelectedEffector(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				SelectTargetChannels(State, { GetEffectorTargetChannelName(EAnimGenOfflineEffector::LeftHand) });
				EditControl(State, 30);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After the effector edit"), {});
				ExpectEffectorTargetKeys(State, TEXT("After the effector edit"), EAnimGenOfflineEffector::LeftHand, State.Ticks({30}));
				ExpectEffectorTargetKeys(State, TEXT("After the effector edit"), EAnimGenOfflineEffector::RightHand, {});
				ExpectControlRigKeys(State, TEXT("After the effector edit"), State.Ticks({30}));
			});
	}

	/**
	 * 1. Select both hand effector channels and edit a rig control at frame 30.
	 * 2. Verify both hands and the rig are keyed at frame 30, while Target Pose remains unkeyed.
	 */
	void BuildControlEditKeysMultipleEffectors(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				SelectTargetChannels(State,
					{
						GetEffectorTargetChannelName(EAnimGenOfflineEffector::LeftHand),
						GetEffectorTargetChannelName(EAnimGenOfflineEffector::RightHand)
					});
				EditControl(State, 30);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After the multi-effector edit"), {});
				ExpectEffectorTargetKeys(State, TEXT("After the multi-effector edit"), EAnimGenOfflineEffector::LeftHand, State.Ticks({30}));
				ExpectEffectorTargetKeys(State, TEXT("After the multi-effector edit"), EAnimGenOfflineEffector::RightHand, State.Ticks({30}));
				ExpectControlRigKeys(State, TEXT("After the multi-effector edit"), State.Ticks({30}));
			});
	}

	/**
	 * 1. Select Target Pose and both hand effector channels, then edit a rig control at frame 30.
	 * 2. Verify every selected target channel and the rig have keys at frame 30.
	 */
	void BuildControlEditKeysPoseAndEffectors(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				SelectTargetChannels(State,
					{
						GetTargetPoseChannelName(),
						GetEffectorTargetChannelName(EAnimGenOfflineEffector::LeftHand),
						GetEffectorTargetChannelName(EAnimGenOfflineEffector::RightHand)
					});
				EditControl(State, 30);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After the combined edit"), State.Ticks({30}));
				ExpectEffectorTargetKeys(State, TEXT("After the combined edit"), EAnimGenOfflineEffector::LeftHand, State.Ticks({30}));
				ExpectEffectorTargetKeys(State, TEXT("After the combined edit"), EAnimGenOfflineEffector::RightHand, State.Ticks({30}));
				ExpectControlRigKeys(State, TEXT("After the combined edit"), State.Ticks({30}));
			});
	}

	/**
	 * 1. Add target pose keys at frames 30 and 90, allowing reconciliation after each addition.
	 * 2. Corrupt the rig's automatic tangents, then rekey all rig controls at frame 90.
	 * 3. Verify rekeying restores the expected automatic tangents.
	 */
	void BuildTargetPoseKeyRecomputesControlRigTangents(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 30);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After the first key"), State.Ticks({30}));
				ExpectControlRigKeys(State, TEXT("After the first key"), State.Ticks({30}));
				AddTargetPoseKey(State, 90);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After the second key"), State.Ticks({30, 90}));
				ExpectControlRigKeys(State, TEXT("After the second key"), State.Ticks({30, 90}));
				CorruptControlRigAutoTangents(State);
				TSharedPtr<ISequencer> Sequencer;
				UAnimGenOfflineGeneratorSection* Section = nullptr;
				if (ResolveScenario(State, Sequencer, Section))
				{
					State.Test->TestTrue(TEXT("Rekeying the Control Rig pose succeeds"),
						FAnimGenOfflineEditorHelpers::KeyAllControlRigControls(
							*Sequencer, State.Binding, State.Tick(90)));
				}
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectControlRigAutoTangentsRecomputed(State);
			});
	}

	void BuildReplacedTransactionBufferPairsExplicitKeys(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
		{
			TSharedPtr<ISequencer> Sequencer;
			UAnimGenOfflineGeneratorSection* Section = nullptr;
			if (!ResolveScenario(State, Sequencer, Section))
			{
				return;
			}
			const TStrongObjectPtr<UTransBuffer> Transactions(NewObject<UTransBuffer>());
			UTransBuffer* Buffer = Transactions.Get();
			if (!GEditor || !Buffer || GEditor->IsTransactionActive())
			{
				State.Test->AddError(TEXT("Explicit key buffer replacement requires an idle editor and undo buffer"));
				State.bAborted = true;
				return;
			}
			Buffer->Initialize(1024 * 1024);
			TGuardValue<decltype(GEditor->Trans)> BufferGuard(GEditor->Trans, Buffer);
			{
				const FScopedTransaction Transaction(FText::FromString(TEXT("Explicit rig key in a replacement buffer")));
				if (!FAnimGenOfflineEditorHelpers::KeyAllControlRigControls(*Sequencer, State.Binding, State.Tick(30)))
				{
					State.Test->AddError(TEXT("The replacement buffer requires an explicit rig key"));
					State.bAborted = true;
					return;
				}
				Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
				ExpectTargetPoseKeys(State, TEXT("Replacement buffer defers pairing until finalization"), {});
			}
			ExpectTargetPoseKeys(State, TEXT("Replacement buffer finalization pairs the explicit key"), State.Ticks({30}));
			if (!Buffer->Undo())
			{
				State.Test->AddError(TEXT("Replacement buffer undo failed"));
				State.bAborted = true;
				return;
			}
			ExpectTargetPoseKeys(State, TEXT("One undo removes the paired key"), {});
		});
	}

	void BuildCanceledExplicitRigKeyDoesNotPair(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				TSharedPtr<ISequencer> Sequencer;
				UAnimGenOfflineGeneratorSection* Section = nullptr;
				if (!ResolveScenario(State, Sequencer, Section))
				{
					return;
				}
				FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, State.Tick(30));
				FScopedTransaction Transaction(FText::FromString(TEXT("Cancel explicit rig key")));
				if (!FAnimGenOfflineEditorHelpers::KeyAllControlRigControls(*Sequencer, State.Binding, State.Tick(30)))
				{
					State.Test->AddError(TEXT("Explicit rig key insertion failed."));
					State.bAborted = true;
					return;
				}
				Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
				ExpectTargetPoseKeys(State, TEXT("Before canceling explicit rig key insertion"), {});
				Transaction.Cancel();
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After canceling explicit rig key insertion"), {});
				ExpectControlRigKeys(State, TEXT("Cancellation preserves direct rig edits"), State.Ticks({30}));
			});
	}


	void BuildDeferredKeySurvivesPendingOverwrite(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State) { AddTargetPoseKey(State, 30); });
		Steps.Add([](FKeyingScenarioState& State) { AddTargetPoseKey(State, 60); });
		Steps.Add([](FKeyingScenarioState& State)
		{
			TSharedPtr<ISequencer> Sequencer;
			UAnimGenOfflineGeneratorSection* Section = nullptr;
			if (!ResolveScenario(State, Sequencer, Section))
			{
				return;
			}
			UMovieScene* MovieScene = Section->GetMovieScene();
			if (!MovieScene)
			{
				State.Test->AddError(TEXT("Combined overwrite requires a movie scene"));
				State.bAborted = true;
				return;
			}
			ON_SCOPE_EXIT
			{
				MovieScene->SetReadOnly(false);
			};
			{
				const FScopedTransaction Transaction(FText::FromString(TEXT("Move and insert rig keys")));
				if (!FAnimGenOfflineEditorHelpers::KeyAllControlRigControls(*Sequencer, State.Binding, State.Tick(90)))
				{
					State.Test->AddError(TEXT("Combined overwrite requires an explicit new rig key"));
					State.bAborted = true;
					return;
				}
				MoveControlRigKeys(State, State.Tick(30), State.Tick(60));
				Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
				ExpectControlRigKeys(State, TEXT("The combined transaction moves old keys and creates the new key"), State.Ticks({60, 90}));
				ExpectTargetPoseKeys(State, TEXT("New rig keys defer while the overwrite is pending"), State.Ticks({30, 60}));
				MovieScene->SetReadOnly(true);
			}
			ExpectTargetPoseKeys(State, TEXT("Locked finalization retains both pending operations"), State.Ticks({30, 60}));
			MovieScene->SetReadOnly(false);
			Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
			ExpectTargetPoseKeys(State, TEXT("Unlock pairs the deferred key after resolving the overwrite"), State.Ticks({60, 90}));
		});
	}

	void BuildUnrelatedCancelPreservesPendingMoves(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
		{
			AddTargetPoseKey(State, 30);
		});
		Steps.Add([](FKeyingScenarioState& State)
		{
			AddTargetPoseKey(State, 60);
		});
		Steps.Add([](FKeyingScenarioState& State)
		{
			{
				const FScopedTransaction Transaction(FText::FromString(TEXT("Drag rig keys onto an occupied frame")));
				MoveControlRigKeys(State, State.Tick(30), State.Tick(60));
				ExpectTargetPoseKeys(State, TEXT("Overwrite remains pending while dragging"), State.Ticks({30, 60}));
			}
			FScopedTransaction UnrelatedTransaction(FText::FromString(TEXT("Cancel unrelated property edit")));
			UnrelatedTransaction.Cancel();
		});
		Steps.Add([](FKeyingScenarioState& State)
		{
			ExpectTargetPoseKeys(State, TEXT("Unrelated cancellation preserves the pending overwrite"), State.Ticks({60}));
			ExpectControlRigKeys(State, TEXT("Rig and target keys stay aligned"), State.Ticks({60}));
		});
	}

	void BuildRigReplacementPreservesDeferredKeys(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
		{
			TSharedPtr<ISequencer> Sequencer;
			UAnimGenOfflineGeneratorSection* Section = nullptr;
			if (!ResolveScenario(State, Sequencer, Section))
			{
				return;
			}
			FScopedTransaction Transaction(FText::FromString(TEXT("Explicit key across rig replacement")));
			if (!FAnimGenOfflineEditorHelpers::KeyAllControlRigControls(*Sequencer, State.Binding, State.Tick(30)))
			{
				State.Test->AddError(TEXT("Rig replacement requires a deferred explicit key"));
				State.bAborted = true;
				return;
			}
			Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
			ExpectTargetPoseKeys(State, TEXT("Explicit keys remain deferred before rig replacement"), {});
			UMovieSceneControlRigParameterTrack* Track = FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, State.Binding);
			UControlRig* Rig = Track ? Track->GetControlRig() : nullptr;
			if (!Track || !Rig)
			{
				State.Test->AddError(TEXT("Rig replacement requires a managed rig"));
				State.bAborted = true;
				return;
			}
			UControlRig* ReplacementRig = Rig->GetAssetReference().CreateInstance(Track, NAME_None, RF_Transactional);
			if (!ReplacementRig)
			{
				State.Test->AddError(TEXT("The replacement rig could not be created"));
				State.bAborted = true;
				return;
			}
			ReplacementRig->Initialize();
			URigHierarchy* ReplacementHierarchy = ReplacementRig->GetHierarchy();
			URigHierarchy* OriginalHierarchy = Rig->GetHierarchy();
			if (!ReplacementHierarchy || !OriginalHierarchy)
			{
				State.Test->AddError(TEXT("Rig replacement requires both hierarchies"));
				State.bAborted = true;
				return;
			}
			ReplacementHierarchy->CopyHierarchy(OriginalHierarchy);
			ReplacementRig->SetIsAdditive(Rig->IsAdditive());
			Track->ReplaceControlRig(ReplacementRig, false);
			ExpectControlRigKeys(State, TEXT("Equivalent replacement retains rig key channels"), State.Ticks({30}));
			Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
			ExpectTargetPoseKeys(State, TEXT("Replacement preserves deferral until finalization"), {});
		});
		Steps.Add([](FKeyingScenarioState& State)
		{
			ExpectTargetPoseKeys(State, TEXT("Finalization pairs deferred keys after rig replacement"), State.Ticks({30}));
			ExpectControlRigKeys(State, TEXT("Rig replacement preserves explicit keys"), State.Ticks({30}));
		});
	}

	void BuildReadOnlyCancelPreservesDeferredKeys(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				TSharedPtr<ISequencer> Sequencer;
				UAnimGenOfflineGeneratorSection* Section = nullptr;
				if (!ResolveScenario(State, Sequencer, Section))
				{
					return;
				}
				UMovieScene* MovieScene = Section->GetMovieScene();
				UMovieSceneControlRigParameterTrack* Track = FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, State.Binding);
				UMovieSceneControlRigParameterSection* RigSection = Track && !Track->GetAllSections().IsEmpty()
					? Cast<UMovieSceneControlRigParameterSection>(Track->GetAllSections()[0]) : nullptr;
				if (!MovieScene || !RigSection)
				{
					State.Test->AddError(TEXT("Deferred keys require a movie scene and rig section"));
					State.bAborted = true;
					return;
				}
				FMovieSceneFloatChannel* Channel = RigSection->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0);
				if (!Channel)
				{
					State.Test->AddError(TEXT("Deferred keys require a rig channel"));
					State.bAborted = true;
					return;
				}
				MovieScene->SetReadOnly(true);
				ON_SCOPE_EXIT
				{
					MovieScene->SetReadOnly(false);
				};
				Channel->GetData().AddKey(State.Tick(30), FMovieSceneFloatValue(1.0f));
				RigSection->MarkAsChanged();
				Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
				ExpectTargetPoseKeys(State, TEXT("Locked rig keys remain deferred"), {});
				FScopedTransaction Transaction(FText::FromString(TEXT("Cancel unrelated locked transaction")));
				Transaction.Cancel();
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				TSharedPtr<ISequencer> Sequencer;
				UAnimGenOfflineGeneratorSection* Section = nullptr;
				if (!ResolveScenario(State, Sequencer, Section))
				{
					return;
				}
				Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("Unlocking pairs keys after unrelated cancellation"), State.Ticks({30}));
			});
	}

	void BuildReadOnlyOutlinerNavigation(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				TSharedPtr<ISequencer> Sequencer;
				UAnimGenOfflineGeneratorSection* Section = nullptr;
				if (!ResolveScenario(State, Sequencer, Section))
				{
					return;
				}
				UMovieScene* MovieScene = Section->GetMovieScene();
				UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
				FMovieSceneAudioTriggerChannel* Channel = Generator ? Generator->GetTargetPoseChannel() : nullptr;
				if (!MovieScene || !Channel)
				{
					State.Test->AddError(TEXT("Navigation requires a movie scene and target channel"));
					State.bAborted = true;
					return;
				}
				Channel->GetData().AddKey(State.Tick(30), true);
				Channel->GetData().AddKey(State.Tick(90), true);
				MovieScene->SetReadOnly(true);
				ON_SCOPE_EXIT
				{
					MovieScene->SetReadOnly(false);
				};
				for (bool bKeyColumnVisible : {false, true})
				{
					FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, State.Tick(60));
					State.Test->TestTrue(TEXT("Locked sequences allow previous key navigation"),
						FAnimGenOfflineTargetPoseKeyingDriver::NavigateChannelThroughOutliner(*Sequencer, *Section, GetTargetPoseChannelName(), false, bKeyColumnVisible));
					State.Test->TestEqual(TEXT("Previous navigation reaches the earlier key"), Sequencer->GetLocalTime().Time, FFrameTime(State.Tick(30)));
					State.Test->TestTrue(TEXT("Locked sequences allow next key navigation"),
						FAnimGenOfflineTargetPoseKeyingDriver::NavigateChannelThroughOutliner(*Sequencer, *Section, GetTargetPoseChannelName(), true, bKeyColumnVisible));
					State.Test->TestEqual(TEXT("Next navigation reaches the later key"), Sequencer->GetLocalTime().Time, FFrameTime(State.Tick(90)));
				}
				for (bool bNavigationColumn : {false, true})
				{
					State.Test->TestFalse(TEXT("Locked sequence key buttons remain disabled"),
						FAnimGenOfflineTargetPoseKeyingDriver::AddChannelKeyThroughOutliner(*Sequencer, *Section, GetTargetPoseChannelName(), bNavigationColumn));
				}
				ExpectTargetPoseKeys(State, TEXT("Navigation preserves all keys"), State.Ticks({30, 90}));
			});
	}

	void BuildExplicitRigKeySharesUndo(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				TSharedPtr<ISequencer> Sequencer;
				UAnimGenOfflineGeneratorSection* Section = nullptr;
				if (!ResolveScenario(State, Sequencer, Section))
				{
					return;
				}
				FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, State.Tick(30));
				{
					const FScopedTransaction Transaction(FText::FromString(TEXT("Insert explicit rig key")));
					if (!FAnimGenOfflineEditorHelpers::KeyAllControlRigControls(*Sequencer, State.Binding, State.Tick(30)))
					{
						State.Test->AddError(TEXT("Explicit rig key insertion failed."));
						State.bAborted = true;
						return;
					}
					Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
					ExpectTargetPoseKeys(State, TEXT("Before explicit rig key transaction finalizes"), {});
				}
				ExpectTargetPoseKeys(State, TEXT("After explicit rig key transaction finalizes"), State.Ticks({30}));
				ExpectControlRigKeys(State, TEXT("After explicit rig key transaction finalizes"), State.Ticks({30}));
				if (!FAnimGenOfflineTargetPoseKeyingDriver::Undo())
				{
					State.Test->AddError(TEXT("Explicit rig key undo failed."));
					State.bAborted = true;
				}
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After undoing explicit rig key insertion"), {});
				ExpectControlRigKeys(State, TEXT("After undoing explicit rig key insertion"), {});
			});
	}

	/**
	 * MoveControlRigKeysMovesTargetPoseKey. Dragging all rig keys of a frame takes the target pose key along.
	 * 1. Add a target pose key at frame 30, which pins the rig at frame 30.
	 * 2. Move every rig key sitting at frame 30 to frame 60, on all animatable control channels, and notify
	 *    Sequencer like a timeline drag does. The rig key listener sees known keys at a new frame with nothing
	 *    left at the source frame and relocates the target pose key.
	 * 3. Expect the target pose key at frame 60 only and the rig keys at frame 60 only.
	 */
	void BuildMoveControlRigKeysMovesTargetPoseKey(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 30);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				MoveControlRigKeys(State, State.Tick(30), State.Tick(60));
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After moving the rig keys"), State.Ticks({60}));
				ExpectControlRigKeys(State, TEXT("After moving the rig keys"), State.Ticks({60}));
			});
	}

	/**
	 * PartialControlRigKeyMoveKeepsTargetPoseKey. Moving only some rig keys of a frame is not a move of the pose.
	 * 1. Add a target pose key at frame 30, which pins the rig at frame 30.
	 * 2. Move the rig keys of a single control channel from frame 30 to frame 60, leaving the other channels keyed
	 *    at frame 30.
	 * 3. Expect the target pose key still at frame 30, because the source frame still carries rig keys. Expect rig
	 *    keys at frames 30 and 60, the moved channel's key at 60 and the untouched channels at 30.
	 */
	void BuildPartialControlRigKeyMoveKeepsTargetPoseKey(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 30);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				MoveControlRigKeys(State, State.Tick(30), State.Tick(60), /*MaxChannels*/ 1);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After moving one rig channel"), State.Ticks({30}));
				ExpectControlRigKeys(State, TEXT("After moving one rig channel"), State.Ticks({30, 60}));
			});
	}

	/**
	 * MoveTargetPoseKeyBeforeSectionKeepsControlRigKeys. A target pose key dragged out of the section keeps its rig
	 * keys where they were, so they are back in use when the key returns.
	 * 1. Add a target pose key at frame 30, which pins the rig at frame 30.
	 * 2. Move the target pose key to two model frames before the section start, which is outside the target frame
	 *    grid.
	 * 3. Expect the target pose key at that off-grid tick and the rig keys still at frame 30. Then move the key from
	 *    the off-grid tick back to frame 30.
	 * 4. Expect the target pose key at frame 30 and the rig keys at frame 30 only, with no duplicate pin added
	 *    when the key came back onto a frame that was still keyed on the rig.
	 */
	void BuildMoveTargetPoseKeyBeforeSectionKeepsControlRigKeys(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 30);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				const FFrameNumber BeforeSectionTick = State.Tick(0) - (State.Tick(1) - State.Tick(0)) * 2;
				MoveTargetPoseKey(State, State.Tick(30), BeforeSectionTick);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				const FFrameNumber BeforeSectionTick = State.Tick(0) - (State.Tick(1) - State.Tick(0)) * 2;
				ExpectTargetPoseKeys(State, TEXT("After moving the key before the section"), MakeArrayView(&BeforeSectionTick, 1));
				ExpectControlRigKeys(State, TEXT("After moving the key before the section"), State.Ticks({30}));
				MoveTargetPoseKey(State, BeforeSectionTick, State.Tick(30));
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After moving the key back"), State.Ticks({30}));
				ExpectControlRigKeys(State, TEXT("After moving the key back"), State.Ticks({30}));
			});
	}

	/**
	 * MoveTargetPoseKeyToSectionEndFoldsToLastFrame. Sequencer lets a key sit on the section's exclusive end tick,
	 * which is one frame past the last grid frame. The grid folds that key onto the last frame instead of dropping it.
	 * 1. Add a target pose key at frame 30, which pins the rig at frame 30.
	 * 2. Move the target pose key from frame 30 to the section range's upper bound tick.
	 * 3. Expect the target pose key at the upper bound tick itself, as Sequencer stores it, and the rig keys at the
	 *    last grid frame only, which is where the folded key is sampled and pinned.
	 */
	void BuildMoveTargetPoseKeyToSectionEndFoldsToLastFrame(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 30);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				const UAnimGenOfflineGeneratorSection* Section = State.Section.Get();
				if (!Section)
				{
					State.bAborted = true;
					return;
				}
				MoveTargetPoseKey(State, State.Tick(30), Section->GetRange().GetUpperBoundValue());
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				const UAnimGenOfflineGeneratorSection* Section = State.Section.Get();
				if (!Section)
				{
					State.bAborted = true;
					return;
				}
				const FFrameNumber EndTick = Section->GetRange().GetUpperBoundValue();
				ExpectTargetPoseKeys(State, TEXT("After moving the key to the section end"), MakeArrayView(&EndTick, 1));
				ExpectControlRigKeys(State, TEXT("After moving the key to the section end"), State.Ticks({State.GridTicks.Num() - 1}));
			});
	}

	/**
	 * MoveTargetPoseKeyStackedOnTargetPoseKeyOverwritesIt. A target pose key that ends up stacked on another target
	 * pose key without Sequencer's drop cleanup, as a typed key time does, is resolved by the reconcile once no
	 * transaction is open: the key that was there is deleted, the moved key keeps its own pose, and its rig keys
	 * replace the rig keys that pinned the deleted key. Undo brings everything back.
	 * 1. Add a target pose key at frame 30, pinning the rig at frame 30.
	 * 2. Add a target pose key at frame 60, pinning the rig at frame 60.
	 * 3. Move the target pose key from frame 30 onto frame 60 leaving both keys stacked there, in a transaction
	 *    that closes right away. The following edit mode tick sees the committed stacking and overwrites.
	 * 4. Expect exactly one target pose key, at frame 60, and rig keys at frame 60 only. Then undo once.
	 * 5. Expect the overwrite undone: two target pose keys stacked at frame 60 and rig keys at frames 30 and 60,
	 *    with the moved key's pins back where they came from. Then undo again.
	 * 6. Expect the move undone as well: target pose keys at frames 30 and 60 and rig keys at frames 30 and 60.
	 */
	void BuildMoveTargetPoseKeyStackedOnTargetPoseKeyOverwritesIt(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 30);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 60);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				TSharedPtr<ISequencer> Sequencer;
				UAnimGenOfflineGeneratorSection* Section = nullptr;
				if (ResolveScenario(State, Sequencer, Section) &&
					!FAnimGenOfflineTargetPoseKeyingDriver::MoveTargetPoseKeys(*Sequencer, *Section, State.Tick(30), State.Tick(60), /*bRemoveDuplicateKeys*/ false))
				{
					State.Test->AddError(TEXT("No target pose key to move at frame 30."));
				}
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After stacking the key on the other key"), State.Ticks({60}));
				ExpectControlRigKeys(State, TEXT("After stacking the key on the other key"), State.Ticks({60}));
				if (!FAnimGenOfflineTargetPoseKeyingDriver::Undo())
				{
					State.Test->AddError(TEXT("Undoing the overwrite failed."));
				}
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After undoing the overwrite"), State.Ticks({60, 60}));
				ExpectControlRigKeys(State, TEXT("After undoing the overwrite"), State.Ticks({30, 60}));
				if (!FAnimGenOfflineTargetPoseKeyingDriver::Undo())
				{
					State.Test->AddError(TEXT("Undoing the key move failed."));
				}
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After undoing the move"), State.Ticks({30, 60}));
				ExpectControlRigKeys(State, TEXT("After undoing the move"), State.Ticks({30, 60}));
			});
	}

	/**
	 * MoveControlRigKeysOntoTargetPoseKeyOverwritesIt. Rig keys dropped onto a frame that already carries rig keys
	 * and a target pose key overwrite both: Sequencer deletes the rig keys that were there inside the drag
	 * transaction, and the target pose key following the rig keys overwrites the target pose key at the destination
	 * in a transaction of its own. Undo brings everything back.
	 * 1. Add a target pose key at frame 30, pinning the rig at frame 30.
	 * 2. Add a target pose key at frame 60, pinning the rig at frame 60.
	 * 3. Drop every rig key at frame 30 onto frame 60 the way a Sequencer drag does: the rig keys already at frame
	 *    60 are deleted in the same transaction, which closes before Sequencer notifies.
	 * 4. Expect exactly one target pose key, at frame 60, and rig keys at frame 60 only: the target pose key from
	 *    frame 30 replaced the one at frame 60. Then undo once.
	 * 5. Expect the target pose key overwrite undone: target pose keys at frames 30 and 60 again, while the rig keys
	 *    still sit at frame 60 only. Then undo again.
	 * 6. Expect the drop undone as well: target pose keys at frames 30 and 60 and rig keys at frames 30 and 60.
	 */
	void BuildMoveControlRigKeysOntoTargetPoseKeyOverwritesIt(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 30);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 60);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				MoveControlRigKeys(State, State.Tick(30), State.Tick(60));
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After dropping the rig keys onto a keyed frame"), State.Ticks({60}));
				ExpectControlRigKeys(State, TEXT("After dropping the rig keys onto a keyed frame"), State.Ticks({60}));
				if (!FAnimGenOfflineTargetPoseKeyingDriver::Undo())
				{
					State.Test->AddError(TEXT("Undoing the target pose key overwrite failed."));
				}
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After undoing the target pose key overwrite"), State.Ticks({30, 60}));
				ExpectControlRigKeys(State, TEXT("After undoing the target pose key overwrite"), State.Ticks({60}));
				if (!FAnimGenOfflineTargetPoseKeyingDriver::Undo())
				{
					State.Test->AddError(TEXT("Undoing the rig key drop failed."));
				}
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After undoing the drop"), State.Ticks({30, 60}));
				ExpectControlRigKeys(State, TEXT("After undoing the drop"), State.Ticks({30, 60}));
			});
	}

	/**
	 * StampingKeysOnlyDirectNeighbors. Stamping stops at the direct neighbors, target pose keys further away are
	 * left unpinned. Stamping on.
	 * 1. Add a target pose key at frame 15.
	 * 2. Add a target pose key at frame 45.
	 * 3. Add a target pose key at frame 75.
	 * 4. Add a target pose key at frame 105.
	 * 5. Delete every rig key.
	 * 6. Add a target pose key at frame 60, between the keys at 45 and 75.
	 * 7. Expect target pose keys at frames 15, 45, 60, 75, and 105. Expect rig keys at exactly frames 45, 60, and
	 *    75, so the keys at 15 and 105 were not stamped.
	 */
	void BuildStampingKeysOnlyDirectNeighbors(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 15);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 45);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 75);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 105);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				DeleteAllControlRigKeys(State);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectControlRigKeys(State, TEXT("After deleting the rig keys"), {});
				AddTargetPoseKey(State, 60);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After the stamped key"), State.Ticks({15, 45, 60, 75, 105}));
				ExpectControlRigKeys(State, TEXT("After the stamped key"), State.Ticks({45, 60, 75}));
			});
	}

	/**
	 * StampingAtSequenceEdges. A key before the first or after the last target pose key has only one neighbor, and
	 * only that one is stamped. Stamping on.
	 * 1. Add a target pose key at frame 45.
	 * 2. Delete every rig key.
	 * 3. Add a target pose key at frame 15, before the first existing key.
	 * 4. Expect rig keys at exactly frames 15 and 45, the pin at the new key and the stamp on its only neighbor.
	 *    Then delete every rig key again.
	 * 5. Add a target pose key at frame 120, after the last existing key.
	 * 6. Expect target pose keys at frames 15, 45, and 120. Expect rig keys at exactly frames 45 and 120, so the key
	 *    at 15 two keys away was not stamped.
	 */
	void BuildStampingAtSequenceEdges(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 45);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				DeleteAllControlRigKeys(State);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 15);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectControlRigKeys(State, TEXT("After the key before the first one"), State.Ticks({15, 45}));
				DeleteAllControlRigKeys(State);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 120);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After the key past the last one"), State.Ticks({15, 45, 120}));
				ExpectControlRigKeys(State, TEXT("After the key past the last one"), State.Ticks({45, 120}));
			});
	}

	/**
	 * StampingAfterDeletingAndMovingTargetPoseKeys. The neighbors a stamp picks are the target pose keys as they
	 * are now, after keys were deleted and dragged in the Target Pose track. Stamping on.
	 * 1. Add a target pose key at frame 15.
	 * 2. Add a target pose key at frame 45.
	 * 3. Add a target pose key at frame 75.
	 * 4. Add a target pose key at frame 105.
	 * 5. Delete the target pose key at frame 45 from the Target Pose track.
	 * 6. Move the target pose key from frame 75 to frame 90.
	 * 7. Expect target pose keys at frames 15, 90, and 105. Then delete every rig key.
	 * 8. Add a target pose key at frame 60, which now sits between the keys at 15 and 90.
	 * 9. Expect target pose keys at frames 15, 60, 90, and 105. Expect rig keys at exactly frames 15, 60, and 90.
	 *    A stamp at 45 or 75 would mean the deleted or the pre-move key frame was used as a neighbor.
	 */
	void BuildStampingAfterDeletingAndMovingTargetPoseKeys(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 15);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 45);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 75);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 105);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				DeleteTargetPoseKey(State, State.Tick(45));
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				MoveTargetPoseKey(State, State.Tick(75), State.Tick(90));
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After deleting and moving keys"), State.Ticks({15, 90, 105}));
				DeleteAllControlRigKeys(State);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 60);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After the stamped key"), State.Ticks({15, 60, 90, 105}));
				ExpectControlRigKeys(State, TEXT("After the stamped key"), State.Ticks({15, 60, 90}));
			});
	}

	/**
	 * StampingAfterMovingControlRigKeys. A target pose key that was relocated by dragging its rig keys is the
	 * neighbor at its new frame, not at its old one. Stamping on.
	 * 1. Add a target pose key at frame 15.
	 * 2. Add a target pose key at frame 45.
	 * 3. Add a target pose key at frame 75.
	 * 4. Move every rig key at frame 45 to frame 30, which relocates the target pose key at 45 to 30.
	 * 5. Expect target pose keys at frames 15, 30, and 75 and rig keys at frames 15, 30, and 75. Then delete every
	 *    rig key.
	 * 6. Add a target pose key at frame 60, between the keys at 30 and 75.
	 * 7. Expect target pose keys at frames 15, 30, 60, and 75. Expect rig keys at exactly frames 30, 60, and 75. A
	 *    stamp at 45 would mean the pre-move frame was used as a neighbor.
	 */
	void BuildStampingAfterMovingControlRigKeys(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 15);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 45);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 75);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				MoveControlRigKeys(State, State.Tick(45), State.Tick(30));
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After moving the rig keys"), State.Ticks({15, 30, 75}));
				ExpectControlRigKeys(State, TEXT("After moving the rig keys"), State.Ticks({15, 30, 75}));
				DeleteAllControlRigKeys(State);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 60);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After the stamped key"), State.Ticks({15, 30, 60, 75}));
				ExpectControlRigKeys(State, TEXT("After the stamped key"), State.Ticks({30, 60, 75}));
			});
	}

	/**
	 * StampingOnControlEdit. A Target Pose selected control edit without a target pose key authors it and stamps
	 * neighbors, like a manual key does. Stamping on.
	 * 1. Add a target pose key at frame 30.
	 * 2. Add a target pose key at frame 90.
	 * 3. Delete every rig key.
	 * 4. Move the playhead to frame 60 and offset one animatable transform control of the authoring rig, followed by
	 *    a rig evaluation, like a gizmo drag does.
	 * 5. Expect target pose keys at frames 30, 60, and 90. Expect rig keys at exactly frames 30, 60, and 90: the
	 *    whole-rig key at the playhead plus one stamp on each neighbor.
	 */
	void BuildStampingOnControlEdit(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 30);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 90);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				DeleteAllControlRigKeys(State);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				EditTargetPoseControl(State, 60);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After the control edit"), State.Ticks({30, 60, 90}));
				ExpectControlRigKeys(State, TEXT("After the control edit"), State.Ticks({30, 60, 90}));
			});
	}

	/**
	 * StampingOnControlEditAtExistingKey. A Target Pose selected control edit at an existing target pose flags that
	 * key for recapture and stamps its neighbors. The key's own frame is never treated as its neighbor. Stamping on.
	 * 1. Add a target pose key at frame 30.
	 * 2. Add a target pose key at frame 60.
	 * 3. Add a target pose key at frame 90.
	 * 4. Delete every rig key.
	 * 5. Move the playhead to frame 60, the middle key, and offset one animatable transform control of the layered
	 *    rig, followed by a rig evaluation, like a gizmo drag does.
	 * 6. Expect the target pose keys unchanged at frames 30, 60, and 90, so no second key was added at 60. Expect
	 *    rig keys at exactly frames 30, 60, and 90.
	 */
	void BuildStampingOnControlEditAtExistingKey(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 30);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 60);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 90);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				DeleteAllControlRigKeys(State);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				EditTargetPoseControl(State, 60);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After the control edit"), State.Ticks({30, 60, 90}));
				ExpectControlRigKeys(State, TEXT("After the control edit"), State.Ticks({30, 60, 90}));
			});
	}

	const FAnimGenOfflineTargetPoseKeyframe* FindCapturedPose(FKeyingScenarioState& State, int32 FrameIndex)
	{
		const UAnimGenOfflineGeneratorSection* Section = State.Section.Get();
		const FAnimGenOfflineTargetPoseKeyframe* Pose = Section ? Section->GetTargetPoseData().PoseKeyframes.FindByPredicate(
			[FrameIndex](const FAnimGenOfflineTargetPoseKeyframe& Candidate)
			{
				return Candidate.FrameIndex == FrameIndex;
			}) : nullptr;
		if (!Pose || Pose->BonePositions.IsEmpty() || Pose->BonePositions.Num() != Pose->BoneRotations.Num())
		{
			State.Test->AddError(FString::Printf(TEXT("No complete captured pose at frame %d."), FrameIndex));
			State.bAborted = true;
			return nullptr;
		}
		return Pose;
	}

	void SaveCapturedPose(FKeyingScenarioState& State, int32 FrameIndex, int32 SnapshotIndex)
	{
		if (const FAnimGenOfflineTargetPoseKeyframe* Pose = FindCapturedPose(State, FrameIndex))
		{
			State.SavedPoses.Add(SnapshotIndex, *Pose);
		}
	}

	void ExpectCapturedPose(FKeyingScenarioState& State, int32 FrameIndex, int32 SnapshotIndex)
	{
		const FAnimGenOfflineTargetPoseKeyframe* Actual = FindCapturedPose(State, FrameIndex);
		const FAnimGenOfflineTargetPoseKeyframe* Expected = State.SavedPoses.Find(SnapshotIndex);
		if (!Actual || !Expected)
		{
			State.Test->AddError(TEXT("A pose snapshot is unavailable for comparison."));
			State.bAborted = true;
			return;
		}
		if (!State.Test->TestEqual(TEXT("Captured bone count survives the edit"), Actual->BonePositions.Num(), Expected->BonePositions.Num()))
		{
			return;
		}
		for (int32 BoneIndex = 0; BoneIndex < Expected->BonePositions.Num(); ++BoneIndex)
		{
			State.Test->TestTrue(FString::Printf(TEXT("Frame %d bone %d preserves its captured position"), FrameIndex, BoneIndex),
				Actual->BonePositions[BoneIndex].Equals(Expected->BonePositions[BoneIndex], 0.01f));
			State.Test->TestTrue(FString::Printf(TEXT("Frame %d bone %d preserves its captured rotation"), FrameIndex, BoneIndex),
				Actual->BoneRotations[BoneIndex].Equals(Expected->BoneRotations[BoneIndex], 1.e-4f));
		}
	}

	void SeedGeneratedAnimation(FKeyingScenarioState& State, bool bArticulated = false)
	{
		TSharedPtr<ISequencer> Sequencer;
		UAnimGenOfflineGeneratorSection* Section = nullptr;
		if (!ResolveScenario(State, Sequencer, Section))
		{
			return;
		}

		UAnimGenOfflinePoseGenerator* PoseGenerator = Section->GetPoseGenerator();
		if (!PoseGenerator)
		{
			State.Test->AddError(TEXT("The character cannot provide a generated animation fixture."));
			State.bAborted = true;
			return;
		}

		TStrongObjectPtr<UKimodoPoseGeneratorEditor> GeneratorEditor(
			UKimodoPoseGeneratorEditor::MakeInstance(GetTransientPackage()));
		GeneratorEditor->SetPoseGenerator(PoseGenerator);
		GeneratorEditor->Init();
		USkeletalMesh* GenerationMesh = GeneratorEditor->GetGenerationSkeletalMesh();
		if (!GenerationMesh)
		{
			State.Test->AddError(TEXT("The character cannot provide a generated animation fixture."));
			State.bAborted = true;
			return;
		}

		const FReferenceSkeleton& RefSkeleton = GenerationMesh->GetRefSkeleton();
		const TArray<FTransform>& RefBonePose = RefSkeleton.GetRefBonePose();
		TArray<FName> BoneNames;
		BoneNames.SetNumUninitialized(RefSkeleton.GetNum());
		for (int32 BoneIndex = 0; BoneIndex < RefSkeleton.GetNum(); ++BoneIndex)
		{
			BoneNames[BoneIndex] = RefSkeleton.GetBoneName(BoneIndex);
		}

		FAnimGenOfflineFrameData FrameData(
			State.GridTicks.Num(), BoneNames, PoseGenerator->GetModelFrameRate());
		for (int32 FrameIndex = 0; FrameIndex < FrameData.GetNumFrames(); ++FrameIndex)
		{
			for (int32 BoneIndex = 0; BoneIndex < RefBonePose.Num(); ++BoneIndex)
			{
				FrameData.SetBoneTransform(FrameIndex, BoneIndex, RefBonePose[BoneIndex]);
			}
		}

		const int32 PosedBoneIndex = RefSkeleton.GetNum() > 1 ? 1 : 0;
		const FQuat PoseRotation(FVector::UpVector, FMath::DegreesToRadians(45.0));
		for (int32 FrameIndex = 0; FrameIndex < FrameData.GetNumFrames(); ++FrameIndex)
		{
			FTransform PosedTransform = FrameData.GetTransformForBone(FrameIndex, PosedBoneIndex);
			PosedTransform.SetRotation(PoseRotation * PosedTransform.GetRotation());
			FrameData.SetBoneTransform(FrameIndex, PosedBoneIndex, PosedTransform);
		}
		if (bArticulated)
		{
			const FName PosedBones[] = {FName("LeftForeArm"), FName("RightShin"), FName("RightFoot"), FName("Head")};
			const FQuat JointRotation(FVector::ForwardVector, FMath::DegreesToRadians(15.0));
			for (FName BoneName : PosedBones)
			{
				const int32 BoneIndex = RefSkeleton.FindBoneIndex(BoneName);
				if (BoneIndex == INDEX_NONE)
				{
					State.Test->AddError(FString::Printf(TEXT("Missing articulated fixture bone %s"), *BoneName.ToString()));
					State.bAborted = true;
					return;
				}
				for (int32 FrameIndex = 0; FrameIndex < FrameData.GetNumFrames(); ++FrameIndex)
				{
					FTransform Transform = FrameData.GetTransformForBone(FrameIndex, BoneIndex);
					Transform.SetRotation(JointRotation * Transform.GetRotation());
					FrameData.SetBoneTransform(FrameIndex, BoneIndex, Transform);
				}
			}
		}
		TArray<FTransform> TrajectoryTransforms;
		TrajectoryTransforms.SetNumUninitialized(FrameData.GetNumFrames());
		for (int32 FrameIndex = 0; FrameIndex < FrameData.GetNumFrames(); ++FrameIndex)
		{
			TrajectoryTransforms[FrameIndex] = FTransform(FVector(FrameIndex * 5.0, 0.0, 0.0));
		}
		FrameData.SetTrajectoryTransforms(TrajectoryTransforms);
		FrameData.SetTrajectoryDrivesActor(true);
		Section->SetFrameData(FrameData);

		if (!GeneratorEditor->ApplyFrameDataToAnimSequence(*Section, GenerationMesh, *Sequencer))
		{
			State.Test->AddError(TEXT("The generated animation fixture could not be applied to Sequencer."));
			State.bAborted = true;
			return;
		}
		const UAnimSequence* GeneratedSequence = Section->GetAnimSequence();
		if (!State.Test->TestNotNull(TEXT("Generated animation fixture exists"), GeneratedSequence) ||
			!State.Test->TestFalse(TEXT("Generated animation is compressed before preview"),
				GeneratedSequence->IsCompressedDataOutOfDate()))
		{
			State.bAborted = true;
			return;
		}
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
	}

	void CaptureScrubbedPose(FKeyingScenarioState& State, int32 FrameIndex)
	{
		TSharedPtr<ISequencer> Sequencer;
		UAnimGenOfflineGeneratorSection* Section = nullptr;
		if (!ResolveScenario(State, Sequencer, Section))
		{
			return;
		}

		USkeletalMeshComponent* MeshComponent =
			FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(Section, *Sequencer);
		AActor* Actor = MeshComponent ? MeshComponent->GetOwner() : nullptr;
		const USkeletalMesh* SkeletalMesh = MeshComponent ? MeshComponent->GetSkeletalMeshAsset() : nullptr;
		if (!MeshComponent || !Actor || !SkeletalMesh)
		{
			State.Test->AddError(TEXT("The scrubbed character has no skeletal mesh component."));
			State.bAborted = true;
			return;
		}

		FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, State.Tick(FrameIndex));
		MeshComponent->TickAnimation(0.0f, false);
		MeshComponent->RefreshBoneTransforms();
		MeshComponent->HandleExistingParallelEvaluationTask(true, true);
		const TArray<FTransform>& ComponentSpaceTransforms = MeshComponent->GetComponentSpaceTransforms();
		State.ScrubbedPoseTransforms.SetNumUninitialized(ComponentSpaceTransforms.Num());
		State.ScrubbedActorTransform = Actor->GetTransform();

		// The component transform is the general world space frame of the bones, the actor transform only matches
		// it while the mesh component is the actor root.
		const FTransform ComponentTransform = MeshComponent->GetComponentTransform();
		for (int32 BoneIndex = 0; BoneIndex < ComponentSpaceTransforms.Num(); ++BoneIndex)
		{
			State.ScrubbedPoseTransforms[BoneIndex] =
				ComponentSpaceTransforms[BoneIndex] * ComponentTransform;
		}

		const FReferenceSkeleton& RefSkeleton = SkeletalMesh->GetRefSkeleton();
		const TArray<FTransform>& RefBonePose = RefSkeleton.GetRefBonePose();
		TArray<FTransform> RefComponentSpaceTransforms;
		RefComponentSpaceTransforms.SetNumUninitialized(RefBonePose.Num());
		bool bDiffersFromBindPose = false;
		for (int32 BoneIndex = 0; BoneIndex < RefBonePose.Num(); ++BoneIndex)
		{
			const int32 ParentBoneIndex = RefSkeleton.GetParentIndex(BoneIndex);
			RefComponentSpaceTransforms[BoneIndex] = ParentBoneIndex == INDEX_NONE
				? RefBonePose[BoneIndex]
				: RefBonePose[BoneIndex] * RefComponentSpaceTransforms[ParentBoneIndex];
			bDiffersFromBindPose |= !ComponentSpaceTransforms[BoneIndex].Equals(
				RefComponentSpaceTransforms[BoneIndex], 0.001);
		}
		if (!State.Test->TestTrue(TEXT("Sequencer displays the generated non-bind pose"), bDiffersFromBindPose))
		{
			State.bAborted = true;
		}
	}

	void ExpectDisplayedCharacterMatchesScrubbedPose(FKeyingScenarioState& State, const TCHAR* Context = TEXT("Displayed"))
	{
		TSharedPtr<ISequencer> Sequencer;
		UAnimGenOfflineGeneratorSection* Section = nullptr;
		if (!ResolveScenario(State, Sequencer, Section))
		{
			return;
		}

		USkeletalMeshComponent* MeshComponent =
			FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(Section, *Sequencer);
		AActor* Actor = MeshComponent ? MeshComponent->GetOwner() : nullptr;
		const USkeletalMesh* SkeletalMesh = MeshComponent ? MeshComponent->GetSkeletalMeshAsset() : nullptr;
		if (!MeshComponent || !Actor || !SkeletalMesh)
		{
			State.Test->AddError(TEXT("The selected character has no skeletal mesh component."));
			return;
		}

		MeshComponent->TickAnimation(0.0f, false);
		MeshComponent->RefreshBoneTransforms();
		MeshComponent->HandleExistingParallelEvaluationTask(true, true);
		FTransform ExpectedActorTransform = State.ScrubbedActorTransform;
		const UAnimGenOfflineGeneratorTrack* GeneratorTrack = Cast<UAnimGenOfflineGeneratorTrack>(Section->GetOuter());
		if (GeneratorTrack && GeneratorTrack->AuthoringTransformTrack
			&& FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, State.Binding))
		{
			State.Test->TestTrue(TEXT("Authoring transform can be evaluated"),
				FAnimGenOfflineHelpers::EvaluateTransformAtTime(GeneratorTrack->AuthoringTransformTrack,
					Sequencer->GetLocalTime().Time.FrameNumber, ExpectedActorTransform));
		}
		State.Test->TestTrue(TEXT("Displayed actor uses the selected transform source"),
			Actor->GetTransform().Equals(ExpectedActorTransform, 0.001));
		const TArray<FTransform>& ComponentSpaceTransforms = MeshComponent->GetComponentSpaceTransforms();
		if (!State.Test->TestEqual(TEXT("Section selection preserves the displayed bone count"),
			ComponentSpaceTransforms.Num(), State.ScrubbedPoseTransforms.Num()))
		{
			return;
		}

		const FTransform ComponentTransform = MeshComponent->GetComponentTransform();
		const FReferenceSkeleton& RefSkeleton = SkeletalMesh->GetRefSkeleton();
		for (int32 BoneIndex = 0; BoneIndex < ComponentSpaceTransforms.Num(); ++BoneIndex)
		{
			if (State.AuxiliaryIKBones.Contains(BoneIndex))
			{
				continue;
			}
			const FTransform ActualTransform = ComponentSpaceTransforms[BoneIndex] * ComponentTransform;
			State.Test->TestTrue(
				FString::Printf(TEXT("%s bone %s matches the sampled pose (%.6f cm, %.6f degrees)"), Context,
					*RefSkeleton.GetBoneName(BoneIndex).ToString(),
					FVector::Distance(ActualTransform.GetLocation(), State.ScrubbedPoseTransforms[BoneIndex].GetLocation()),
					FMath::RadiansToDegrees(ActualTransform.GetRotation().AngularDistance(State.ScrubbedPoseTransforms[BoneIndex].GetRotation()))),
				ActualTransform.Equals(State.ScrubbedPoseTransforms[BoneIndex], 0.001));
		}
	}

	void ExpectCapturedPoseMatchesScrubbedPose(FKeyingScenarioState& State, int32 FrameIndex)
	{
		const FAnimGenOfflineTargetPoseKeyframe* CapturedPose = FindCapturedPose(State, FrameIndex);
		if (!CapturedPose || !State.Test->TestEqual(TEXT("Captured pose has every scrubbed bone"),
			CapturedPose->BonePositions.Num(), State.ScrubbedPoseTransforms.Num()))
		{
			return;
		}

		for (int32 BoneIndex = 0; BoneIndex < State.ScrubbedPoseTransforms.Num(); ++BoneIndex)
		{
			if (State.AuxiliaryIKBones.Contains(BoneIndex))
			{
				continue;
			}
			const FTransform& ScrubbedTransform = State.ScrubbedPoseTransforms[BoneIndex];
			State.Test->TestTrue(
				FString::Printf(TEXT("Bone %d captures the position displayed by Sequencer"), BoneIndex),
				CapturedPose->BonePositions[BoneIndex].Equals(
					FVector3f(ScrubbedTransform.GetTranslation()), 0.01f));
			State.Test->TestTrue(
				FString::Printf(TEXT("Bone %d captures the rotation displayed by Sequencer"), BoneIndex),
				CapturedPose->BoneRotations[BoneIndex].Equals(
					FQuat4f(ScrubbedTransform.GetRotation()), State.bRetargeted ? 0.001f : 1.e-4f));
		}
	}

	void ExpectCapturedPoseShape(FKeyingScenarioState& State, int32 FrameIndex, int32 SnapshotIndex)
	{
		const FAnimGenOfflineTargetPoseKeyframe* Actual = FindCapturedPose(State, FrameIndex);
		const FAnimGenOfflineTargetPoseKeyframe* Expected = State.SavedPoses.Find(SnapshotIndex);
		if (!Actual || !Expected)
		{
			State.Test->AddError(TEXT("A pose snapshot is unavailable for comparison."));
			State.bAborted = true;
			return;
		}
		if (!State.Test->TestEqual(TEXT("Moved pose preserves its bone count"),
				Actual->BonePositions.Num(), Expected->BonePositions.Num()) ||
			!State.Test->TestTrue(TEXT("Moved poses retain actor anchors"),
				Actual->bHasActorTransform && Expected->bHasActorTransform))
		{
			return;
		}

		const FTransform ActualActorInverse = Actual->ActorTransform.Inverse();
		const FTransform ExpectedActorInverse = Expected->ActorTransform.Inverse();
		const FQuat4f ActualActorRotationInverse(Actual->ActorTransform.GetRotation().Inverse());
		const FQuat4f ExpectedActorRotationInverse(Expected->ActorTransform.GetRotation().Inverse());
		for (int32 BoneIndex = 0; BoneIndex < Expected->BonePositions.Num(); ++BoneIndex)
		{
			const FVector ActualLocalPosition = ActualActorInverse.TransformPosition(
				FVector(Actual->BonePositions[BoneIndex]));
			const FVector ExpectedLocalPosition = ExpectedActorInverse.TransformPosition(
				FVector(Expected->BonePositions[BoneIndex]));
			const FQuat4f ActualLocalRotation = ActualActorRotationInverse * Actual->BoneRotations[BoneIndex];
			const FQuat4f ExpectedLocalRotation = ExpectedActorRotationInverse * Expected->BoneRotations[BoneIndex];
			State.Test->TestTrue(
				FString::Printf(TEXT("Frame %d bone %d preserves its actor-local position"), FrameIndex, BoneIndex),
				ActualLocalPosition.Equals(ExpectedLocalPosition, 0.01));
			State.Test->TestTrue(
				FString::Printf(TEXT("Frame %d bone %d preserves its actor-local rotation"), FrameIndex, BoneIndex),
				ActualLocalRotation.Equals(ExpectedLocalRotation, 1.e-4f));
		}
	}

	void ExpectDifferentPoses(FKeyingScenarioState& State, int32 FirstSnapshot, int32 SecondSnapshot)
	{
		const FAnimGenOfflineTargetPoseKeyframe* First = State.SavedPoses.Find(FirstSnapshot);
		const FAnimGenOfflineTargetPoseKeyframe* Second = State.SavedPoses.Find(SecondSnapshot);
		if (!First || !Second || First->BonePositions.Num() != Second->BonePositions.Num())
		{
			State.Test->AddError(TEXT("Distinct pose snapshots are unavailable."));
			State.bAborted = true;
			return;
		}
		bool bDifferent = false;
		for (int32 BoneIndex = 0; BoneIndex < First->BonePositions.Num(); ++BoneIndex)
		{
			bDifferent |= !First->BonePositions[BoneIndex].Equals(Second->BonePositions[BoneIndex], 0.1f)
				|| !First->BoneRotations[BoneIndex].Equals(Second->BoneRotations[BoneIndex], 1.e-3f);
		}
		if (!State.Test->TestTrue(TEXT("Control edits produce numerically different skeletal poses"), bDifferent))
		{
			State.bAborted = true;
		}
	}

	/**
	 * 1. Seed moving animation, add a Target Pose at frame 30 and a left hand target at frame 45, and save both captures.
	 * 2. Scrub to frame 60, snapshot the displayed character, and change the generator section selection.
	 * 3. Verify selecting and deselecting leave the displayed pose and both saved target captures unchanged.
	 */
	void BuildSectionSelectionPreservesScrubbedCharacter(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				SeedGeneratedAnimation(State);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 30);
				AddEffectorTargetKey(State, 45, EAnimGenOfflineEffector::LeftHand);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				SaveCapturedPose(State, 30, 0);
				SaveCapturedPose(State, 45, 1);
				CaptureScrubbedPose(State, 60);

				TSharedPtr<ISequencer> Sequencer;
				UAnimGenOfflineGeneratorSection* Section = nullptr;
				if (!ResolveScenario(State, Sequencer, Section))
				{
					return;
				}
				Sequencer->EmptySelection();
				Sequencer->SelectSection(Section);
				if (!FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode())
				{
					State.Test->AddError(TEXT("The generator edit mode did not process section selection."));
					return;
				}
				ExpectDisplayedCharacterMatchesScrubbedPose(State);
				ExpectCapturedPose(State, 30, 0);
				ExpectCapturedPose(State, 45, 1);
			});
	}

	/**
	 * MoveEffectorTargetPreservesCapturedPose. Moves an end-effector target and verifies its shared captured pose
	 * survives both the move reconciliation and the following tick without changing to the reference pose.
	 * 1. Seed generated animation, then add a left hand effector target at frame 30.
	 * 2. Save the captured pose and move the effector key from frame 30 to frame 60.
	 * 3. Verify the moved key kept the saved pose shape.
	 * 4. Verify it again after another edit mode tick to ensure subsequent reconciliation preserves the capture.
	 */
	void BuildMoveEffectorTargetPreservesCapturedPose(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				SeedGeneratedAnimation(State);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddEffectorTargetKey(State, 30, EAnimGenOfflineEffector::LeftHand);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				SaveCapturedPose(State, 30, 0);
				MoveEffectorTargetKey(State, 30, 60, EAnimGenOfflineEffector::LeftHand);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectCapturedPoseShape(State, 60, 0);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectCapturedPoseShape(State, 60, 0);
			});
	}

	/**
	 * 1. Seed generated motion, scrub to frame 60, and snapshot every displayed character bone.
	 * 2. Manually add a target pose at frame 60 and allow reconciliation.
	 * 3. Compare captured positions and rotations with the displayed snapshot to verify capture uses the evaluated pose.
	 */
	void BuildManualTargetPoseCapturesScrubbedCharacter(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				SeedGeneratedAnimation(State);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				CaptureScrubbedPose(State, 60);
				AddTargetPoseKey(State, 60);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectCapturedPoseMatchesScrubbedPose(State, 60);
			});
	}

	/**
	 * 1. Add a Target Pose at frame 30 with stamping disabled, save its pose, and edit the authoring rig there.
	 * 2. Save the edited capture and verify it is numerically different from the original.
	 * 3. Move the Target Pose to frame 60 and verify target and rig keys exist only at the destination.
	 * 4. Compare every captured bone with the saved edited pose, then repeat after another tick to verify capture stability.
	 */
	void BuildMovePreservesCapturedPoseValues(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 30);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				SaveCapturedPose(State, 30, 0);
				EditTargetPoseControl(State, 30);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				SaveCapturedPose(State, 30, 1);
				ExpectDifferentPoses(State, 0, 1);
				MoveTargetPoseKey(State, State.Tick(30), State.Tick(60));
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After moving the authored pose"), State.Ticks({60}));
				ExpectControlRigKeys(State, TEXT("After moving the authored pose"), State.Ticks({60}));
				ExpectCapturedPose(State, 60, 1);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectCapturedPose(State, 60, 1);
			});
	}

	/**
	 * 1. Author distinct rig poses at frames 30 and 60 with stamping disabled and save both captures.
	 * 2. Drop the frame 30 Target Pose onto frame 60 and verify only the destination key remains with the moved pose values.
	 * 3. Undo the rig pin replacement and key drop, then verify target and rig keys return at both frames.
	 * 4. Compare each restored capture's bone positions and rotations with that frame's saved original pose.
	 */
	void BuildOverwriteUndoRestoresCapturedPoseValues(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				EditTargetPoseControl(State, 30);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				SaveCapturedPose(State, 30, 1);
				EditTargetPoseControl(State, 60);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				SaveCapturedPose(State, 60, 2);
				ExpectDifferentPoses(State, 1, 2);
				MoveTargetPoseKey(State, State.Tick(30), State.Tick(60));
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After overwriting the other pose"), State.Ticks({60}));
				ExpectControlRigKeys(State, TEXT("After overwriting the other pose"), State.Ticks({60}));
				ExpectCapturedPose(State, 60, 1);
				State.Test->TestTrue(TEXT("Undo the rig pin replacement"), FAnimGenOfflineTargetPoseKeyingDriver::Undo());
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After undoing the rig pin replacement"), State.Ticks({60}));
				ExpectControlRigKeys(State, TEXT("After undoing the rig pin replacement"), State.Ticks({30, 60}));
				State.Test->TestTrue(TEXT("Undo the target pose drop"), FAnimGenOfflineTargetPoseKeyingDriver::Undo());
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After restoring both authored poses"), State.Ticks({30, 60}));
				ExpectControlRigKeys(State, TEXT("After restoring both authored poses"), State.Ticks({30, 60}));
				ExpectCapturedPose(State, 30, 1);
				ExpectCapturedPose(State, 60, 2);
			});
	}
	/**
	 * 1. Create overlapping sections with Target Pose neighbors at frames 30/90 and 45/75 around playhead frame 60.
	 * 2. Restore each section's distinct channel keys, save evaluable neighbor values, and remove all rig keys.
	 * 3. Enable stamping and edit a control at frame 60, checking immediately before reconciliation can supply missing pins.
	 * 4. Verify both sections receive the edited key and the rig is pinned at all four neighbors and frame 60.
	 * 5. Compare previously evaluable neighbor channels with their saved values to verify stamping preserves their authored poses.
	 */
	void BuildStampingAcrossOverlappingSections(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 30);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 90);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				TSharedPtr<ISequencer> Sequencer;
				UAnimGenOfflineGeneratorSection* Section = nullptr;
				if (!ResolveScenario(State, Sequencer, Section))
				{
					return;
				}
				UAnimGenOfflineGeneratorTrack* Track = Section->GetTypedOuter<UAnimGenOfflineGeneratorTrack>();
				if (!State.Test->TestNotNull(TEXT("Generator section has an outer track"), Track))
				{
					State.bAborted = true;
					return;
				}
				UAnimGenOfflineGeneratorSection* OtherSection = NewObject<UAnimGenOfflineGeneratorSection>(Track, NAME_None, RF_Transactional);
				OtherSection->SetRange(Section->GetRange());
				OtherSection->SetRowIndex(1);
				UKimodoPoseGenerator* OtherGenerator = NewObject<UKimodoPoseGenerator>(OtherSection);
				OtherSection->SetPoseGenerator(OtherGenerator, /*bTriggerPropertyChangedEvent*/ false);
				FMovieSceneAudioTriggerChannel* OtherPoseChannel = OtherGenerator->GetTargetPoseChannel();
				if (!State.Test->TestNotNull(TEXT("Overlapping section has a target pose channel"), OtherPoseChannel))
				{
					State.bAborted = true;
					return;
				}
				OtherPoseChannel->GetData().AddKey(State.Tick(45), true);
				OtherPoseChannel->GetData().AddKey(State.Tick(75), true);
				Track->UMovieSceneTrack::AddSection(*OtherSection);
				State.OtherSection = OtherSection;
				Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemAdded);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				DeleteAllControlRigKeys(State);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				TSharedPtr<ISequencer> Sequencer;
				UAnimGenOfflineGeneratorSection* Section = nullptr;
				if (!ResolveScenario(State, Sequencer, Section))
				{
					return;
				}
				UAnimGenOfflineGeneratorSection* OtherSection = State.OtherSection.Get();
				if (!State.Test->TestNotNull(TEXT("Overlapping section exists before the edit"), OtherSection))
				{
					State.bAborted = true;
					return;
				}
				FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, State.Tick(60));
				ExpectControlRigKeys(State, TEXT("Before editing overlapping sections"), {});
				TArray<UMovieSceneControlRigParameterTrack*> Tracks;
				FAnimGenOfflineEditorHelpers::FindControlRigTracksForBinding(*Sequencer, State.Binding, Tracks);
				FAnimGenOfflineEditorHelpers::CaptureControlRigChannelValues(Tracks, State.Ticks({30, 45, 75, 90}), /*bForce*/ true, State.NeighborValues);
				UAnimGenOfflinePoseGenerator* FirstGenerator = Section->GetPoseGenerator();
				UAnimGenOfflinePoseGenerator* SecondGenerator = OtherSection->GetPoseGenerator();
				FMovieSceneAudioTriggerChannel* FirstChannel = FirstGenerator ? FirstGenerator->GetTargetPoseChannel() : nullptr;
				FMovieSceneAudioTriggerChannel* SecondChannel = SecondGenerator ? SecondGenerator->GetTargetPoseChannel() : nullptr;
				if (!State.Test->TestNotNull(TEXT("First section has a target pose channel"), FirstChannel) ||
					!State.Test->TestNotNull(TEXT("Second section has a target pose channel"), SecondChannel))
				{
					State.bAborted = true;
					return;
				}
				FirstChannel->Reset();
				FirstChannel->GetData().AddKey(State.Tick(30), true);
				FirstChannel->GetData().AddKey(State.Tick(90), true);
				SecondChannel->Reset();
				SecondChannel->GetData().AddKey(State.Tick(45), true);
				SecondChannel->GetData().AddKey(State.Tick(75), true);
				const FFrameNumber PlayheadTick = State.Tick(60);
				TArray<FFrameNumber> NeighborTicks;
				CollectNeighborTargetPoseStampTicks(*Sequencer, *State.Section, MakeArrayView(&PlayheadTick, 1), NeighborTicks);
				State.Test->TestTrue(TEXT("First section has distinct neighbors"), SameTicks(NeighborTicks, State.Ticks({30, 90})));
				CollectNeighborTargetPoseStampTicks(*Sequencer, *OtherSection, MakeArrayView(&PlayheadTick, 1), NeighborTicks);
				State.Test->TestTrue(TEXT("Second section has distinct neighbors"), SameTicks(NeighborTicks, State.Ticks({45, 75})));
				SelectTargetChannels(State, *Section, { GetTargetPoseChannelName() }, true);
				SelectTargetChannels(State, *OtherSection, { GetTargetPoseChannelName() }, false);
				FString EditError;
				if (!FAnimGenOfflineTargetPoseKeyingDriver::EditControlRigControl(*Sequencer, State.Binding, FVector(0.0, 0.0, 10.0), EditError))
				{
					State.Test->AddError(EditError);
					State.bAborted = true;
					return;
				}
				TArray<FFrameNumber> FirstKeys;
				FAnimGenOfflineTargetPoseKeyingDriver::GetTargetPoseKeyTicks(*State.Section, FirstKeys);
				State.Test->TestTrue(TEXT("First section receives the control edit"), FirstKeys.Contains(State.Tick(60)));
				ExpectControlRigKeys(State, TEXT("Both sections receive neighbor stamps"), State.Ticks({30, 45, 60, 75, 90}));
				if (!State.Test->TestNotNull(TEXT("Overlapping section survives the edit"), State.OtherSection.Get()))
				{
					return;
				}
				TArray<FFrameNumber> OtherKeys;
				FAnimGenOfflineTargetPoseKeyingDriver::GetTargetPoseKeyTicks(*State.OtherSection, OtherKeys);
				State.Test->TestTrue(TEXT("Second section receives its own pose key"), OtherKeys.Contains(State.Tick(60)));
				int32 NumComparedValues = 0;
				for (const FControlRigChannelValues::FSectionValues& Before : State.NeighborValues.Sections)
				{
					if (!Before.Section.IsValid())
					{
						State.Test->AddError(TEXT("Neighbor snapshot lost its rig section."));
						continue;
					}
					const TArrayView<FMovieSceneFloatChannel*> Channels = Before.Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
					if (!State.Test->TestEqual(TEXT("Neighbor channel layout is unchanged"), Channels.Num(), Before.NumChannels))
					{
						continue;
					}
					for (int32 TickIndex = 0; TickIndex < Before.Ticks.Num(); ++TickIndex)
					{
						for (int32 ChannelIndex = 0; ChannelIndex < Before.NumChannels; ++ChannelIndex)
						{
							const int32 ValueIndex = TickIndex * Before.NumChannels + ChannelIndex;
							if (!Before.HasValue[ValueIndex])
							{
								continue;
							}
							if (!State.Test->TestNotNull(TEXT("Neighbor channel exists"), Channels[ChannelIndex]))
							{
								continue;
							}
							float Value = 0.0f;
							State.Test->TestTrue(TEXT("Neighbor channel still evaluates"), Channels[ChannelIndex]->Evaluate(Before.Ticks[TickIndex], Value));
							State.Test->TestTrue(TEXT("Neighbor channel preserves its value before the control edit"), FMath::IsNearlyEqual(Value, Before.Values[ValueIndex], 0.001f));
							++NumComparedValues;
						}
					}
				}
				State.Test->TestTrue(TEXT("Neighbor preservation compares actual channel values"), NumComparedValues > 0);
			});
	}

	/**
	 * 1. Capture a target pose at frame 30, then assign it a generated actor anchor with no generated frames remaining.
	 * 2. Save the pose and move its channel key to frame 60 while the playhead stays at frame zero.
	 * 3. Reconcile without rig key movement and verify the captured pose, anchor, and generated provenance survive.
	 */
	void BuildClearedAnchorMoveMaintainsAnchors(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 30);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				TSharedPtr<ISequencer> Sequencer;
				UAnimGenOfflineGeneratorSection* Section = nullptr;
				if (!ResolveScenario(State, Sequencer, Section) || !FindCapturedPose(State, 30))
				{
					return;
				}
				FAnimGenOfflineTargetPoseData Data = Section->GetTargetPoseData();
				for (FAnimGenOfflineTargetPoseKeyframe& Pose : Data.PoseKeyframes)
				{
					Pose.ActorTransform.SetTranslation(FVector(1000.0, 2000.0, 0.0));
					Pose.bHasActorTransform = true;
					Pose.bAnchorFromGeneratedMotion = true;
				}
				Section->SetTargetPoseData(MoveTemp(Data));
				State.Test->TestFalse(TEXT("Cleared animation has no generated frames"), Section->GetFrameData().IsValid());
				SaveCapturedPose(State, 30, 0);
				if (State.bAborted)
				{
					return;
				}
				FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, State.Tick(0));
				UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
				FMovieSceneAudioTriggerChannel* Channel = Generator ? Generator->GetTargetPoseChannel() : nullptr;
				if (!State.Test->TestNotNull(TEXT("Target pose channel exists"), Channel))
				{
					State.bAborted = true;
					return;
				}
				TMovieSceneChannelData<bool> ChannelData = Channel->GetData();
				const int32 KeyIndex = ChannelData.GetTimes().IndexOfByKey(State.Tick(30));
				if (!State.Test->TestTrue(TEXT("Original key exists"), KeyIndex != INDEX_NONE))
				{
					State.bAborted = true;
					return;
				}
				ChannelData.MoveKey(KeyIndex, State.Tick(60));
				State.Test->TestTrue(TEXT("Pose only move reconciles"),
					ReconcileTargetPoses(*Sequencer, *Section, ETargetSampleMode::Incremental, false));
				ExpectCapturedPose(State, 60, 0);
				if (const FAnimGenOfflineTargetPoseKeyframe* Pose = FindCapturedPose(State, 60))
				{
					State.Test->TestTrue(TEXT("Generated anchor survives a move after clearing"),
						Pose->ActorTransform.Equals(State.SavedPoses.FindChecked(0).ActorTransform));
					State.Test->TestTrue(TEXT("Generated anchor provenance survives"), Pose->bAnchorFromGeneratedMotion);
				}
			});
	}

	/**
	 * 1. Seed generated animation and add a target pose key at frame 60.
	 * 2. Scrub to frame 60 after reconciliation and verify the captured pose matches the evaluated character.
	 */
	void BuildNewTargetPoseEvaluatesBeforeCapture(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				SeedGeneratedAnimation(State);
				AddTargetPoseKey(State, 60);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				CaptureScrubbedPose(State, 60);
				ExpectCapturedPoseMatchesScrubbedPose(State, 60);
			});
	}

	/**
	 * 1. Seed generated animation and capture target poses at frames 30 and 60.
	 * 2. Verify the frame 60 capture matches the scrubbed pose, then save it.
	 * 3. Move the other key from frame 30 to 90, then to 45, reconciling after each move.
	 * 4. Verify the target key times update and the saved frame 60 pose remains unchanged, with or without a rig.
	 */
	void BuildMovePreservesOtherCapturedPoses(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				SeedGeneratedAnimation(State);
				AddTargetPoseKey(State, 30);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				CaptureScrubbedPose(State, 60);
				AddTargetPoseKey(State, 60);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectCapturedPoseMatchesScrubbedPose(State, 60);
				SaveCapturedPose(State, 60, 0);
				MoveTargetPoseKey(State, State.Tick(30), State.Tick(90));
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After moving the other target"), State.Ticks({60, 90}));
				ExpectCapturedPose(State, 60, 0);
				MoveTargetPoseKey(State, State.Tick(90), State.Tick(45));
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After moving the other target again"), State.Ticks({45, 60}));
				ExpectCapturedPose(State, 60, 0);
			});
	}

	/**
	 * 1. Seed articulated generated motion, scrub to frame 60, and snapshot the displayed bones.
	 *    For Manny, verify the authoring rig includes deformation bones and exclude auxiliary IK bones from pose comparisons.
	 * 2. Capture the generated pose and verify generated viewing and the displayed world pose are preserved with rig keys only at frame 60.
	 *    Manny repeats capture to verify the same rig key is replaced.
	 * 3. Explicitly enable authored editing in the next step and allow an intervening editor tick before pose comparisons.
	 * 4. Compare displayed and captured bones with the saved snapshot and edit an animatable control at frame 60.
	 * 5. After reconciliation, verify target and rig keys still exist only at frame 60.
	 */
	void AddGeneratedPoseAuthoringSteps(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
		{
			SeedGeneratedAnimation(State, true);
			CaptureScrubbedPose(State, 60);
			if (State.bAborted)
			{
				return;
			}
			TSharedPtr<ISequencer> Sequencer;
			UAnimGenOfflineGeneratorSection* Section = nullptr;
			if (!ResolveScenario(State, Sequencer, Section))
			{
				return;
			}
			if (State.bRetargeted)
			{
				USkeletalMeshComponent* MeshComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(Section, *Sequencer);
				USkeletalMesh* Mesh = MeshComponent ? MeshComponent->GetSkeletalMeshAsset() : nullptr;
				UMovieSceneControlRigParameterTrack* RigTrack = FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, State.Binding);
				UControlRig* Rig = RigTrack ? RigTrack->GetControlRig() : nullptr;
				URigHierarchy* Hierarchy = Rig ? Rig->GetHierarchy() : nullptr;
				State.Test->TestNotNull(TEXT("Retargeted skeletal mesh"), Mesh);
				State.Test->TestNotNull(TEXT("Managed rig hierarchy"), Hierarchy);
				if (!Mesh || !Hierarchy)
				{
					State.bAborted = true;
					return;
				}
				const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
				for (int32 BoneIndex = 0; BoneIndex < Skeleton.GetNum(); ++BoneIndex)
				{
					const FName BoneName = Skeleton.GetBoneName(BoneIndex);
					if (BoneName.ToString().StartsWith(TEXT("ik_")))
					{
						State.AuxiliaryIKBones.Add(BoneIndex);
					}
					else
					{
						State.Test->TestTrue(TEXT("Every deformation bone is present in the authoring rig"),
							Hierarchy->Contains(FRigElementKey(BoneName, ERigElementType::Bone)));
					}
				}
			}
			FText Error;
			if (!FAnimGenOfflineControlRigAuthoring::AddKeyFromGeneratedPose(*Sequencer, *Section, Error))
			{
				State.Test->AddError(Error.ToString());
				State.bAborted = true;
				return;
			}
			State.Test->TestFalse(TEXT("Generated pose capture preserves generated viewing"),
				FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, State.Binding));
			ExpectDisplayedCharacterMatchesScrubbedPose(State, TEXT("Generated viewing after import"));
			ExpectControlRigKeys(State, TEXT("Captured generated frame"), State.Ticks({60}));
			if (State.bRetargeted)
			{
				if (!FAnimGenOfflineControlRigAuthoring::AddKeyFromGeneratedPose(*Sequencer, *Section, Error))
				{
					State.Test->AddError(Error.ToString());
					State.bAborted = true;
					return;
				}
				ExpectControlRigKeys(State, TEXT("Repeated capture replaces the same key"), State.Ticks({60}));
			}
		});
		Steps.Add([](FKeyingScenarioState& State)
		{
			TSharedPtr<ISequencer> Sequencer;
			UAnimGenOfflineGeneratorSection* Section = nullptr;
			if (!ResolveScenario(State, Sequencer, Section))
			{
				return;
			}
			if (!State.Test->TestTrue(TEXT("Captured pose keys can be edited explicitly"),
				FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, State.Binding, true)))
			{
				State.bAborted = true;
			}
		});
		Steps.Add([](FKeyingScenarioState& State)
		{
			ExpectDisplayedCharacterMatchesScrubbedPose(State, TEXT("Authored viewing after import"));
			ExpectCapturedPoseMatchesScrubbedPose(State, 60);
			EditControl(State, 60);
		});
		Steps.Add([](FKeyingScenarioState& State)
		{
			ExpectTargetPoseKeys(State, TEXT("Editing captured pose"), State.Ticks({60}));
			ExpectControlRigKeys(State, TEXT("Editing captured pose"), State.Ticks({60}));
		});
	}



	/**
	 * GeneratedPoseEditUsesAutoKeyChannels. Beginning and editing a generated pose keys the track's auto key
	 * channels, not the Target Pose channel, while no target channel is selected.
	 * 1. Seed generated animation, turn off full body auto keying, turn on the left hand and hips, clear the target
	 *    channel selection, and begin a generated pose edit at frame 60.
	 * 2. Expect left hand and hips keys at frame 60 with Target Pose unkeyed, then edit a rig control there.
	 * 3. Expect the same effector keys, still no Target Pose key, and rig keys at frame 60 only.
	 */
	void BuildGeneratedPoseEditUsesAutoKeyChannels(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				if (!State.OverrideViewModePosing())
				{
					State.Test->AddError(TEXT("Generated pose editing requires view mode posing settings"));
					State.bAborted = true;
					return;
				}
				SeedGeneratedAnimation(State);
				if (State.bAborted)
				{
					return;
				}
				TSharedPtr<ISequencer> Sequencer;
				UAnimGenOfflineGeneratorSection* Section = nullptr;
				if (!ResolveScenario(State, Sequencer, Section))
				{
					return;
				}
				UAnimGenOfflineGeneratorTrack* Track = Section->GetTypedOuter<UAnimGenOfflineGeneratorTrack>();
				if (!State.Test->TestNotNull(TEXT("Generated section has an owning track"), Track))
				{
					State.bAborted = true;
					return;
				}
				Track->SetAutoKeyFullBody(false);
				Track->SetAutoKeyEffector(EAnimGenOfflineEffector::LeftHand, true);
				Track->SetAutoKeyEffector(EAnimGenOfflineEffector::Hips, true);
				SelectTargetChannels(State, {});
				FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, State.Tick(60));
				FText Error;
				if (!FAnimGenOfflineControlRigAuthoring::BeginGeneratedPoseEdit(*Sequencer, *Section, Error))
				{
					State.Test->AddError(Error.ToString());
					State.bAborted = true;
				}
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After beginning a generated pose edit"), {});
				ExpectEffectorTargetKeys(State, TEXT("After beginning a generated pose edit"), EAnimGenOfflineEffector::LeftHand, State.Ticks({60}));
				ExpectEffectorTargetKeys(State, TEXT("After beginning a generated pose edit"), EAnimGenOfflineEffector::Hips, State.Ticks({60}));
				EditControl(State, 60);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After editing a generated pose"), {});
				ExpectEffectorTargetKeys(State, TEXT("After editing a generated pose"), EAnimGenOfflineEffector::LeftHand, State.Ticks({60}));
				ExpectEffectorTargetKeys(State, TEXT("After editing a generated pose"), EAnimGenOfflineEffector::Hips, State.Ticks({60}));
				ExpectControlRigKeys(State, TEXT("After editing a generated pose"), State.Ticks({60}));
			});
	}

	/**
	 * 1. Run AddGeneratedPoseAuthoringSteps with articulated generated motion so imported limb rotations are also compared.
	 * 2. Verify displayed and captured poses survive explicit editing and reconciliation, including deformation bones in the Manny variant.
	 */
	void BuildArticulatedGeneratedPoseAuthoring(TArray<FKeyingStep>& Steps)
	{
		AddGeneratedPoseAuthoringSteps(Steps);
	}

	/**
	 * GeneratedHipsWorldSpaceAfterRegeneration. Target poses are world space, so a hips constraint captured from the
	 * generated motion stays where the character was and marshals forward for the next generation.
	 * 1. Seed generated animation, stop following the Sequencer trajectory, and add target pose keys at frames 30
	 *    and 60.
	 * 2. Scrub to frame 90, snapshot the displayed character, and add a hips effector target there.
	 * 3. Verify the frame 90 capture matches the displayed pose, its hips sit ahead of the starting frame, and it
	 *    keeps its generated actor provenance. Save frames 90 and 60, then switch to the authored pose source.
	 * 4. Gather regeneration inputs and verify both saved poses survive and the hips constraint marshals as a
	 *    forward world space position.
	 * 5. Delete the frame 60 full body key, key the hips channel there instead, and reconcile.
	 * 6. Verify the transferred key keeps its captured pose but now constrains the hips rather than the full body.
	 */
	void BuildGeneratedHipsWorldSpaceAfterRegeneration(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
		{
			SeedGeneratedAnimation(State);
			TSharedPtr<ISequencer> Sequencer;
			UAnimGenOfflineGeneratorSection* Section = nullptr;
			if (State.bAborted || !ResolveScenario(State, Sequencer, Section))
			{
				return;
			}
			UKimodoPoseGenerator* Generator = Cast<UKimodoPoseGenerator>(Section->GetPoseGenerator());
			const UAnimGenOfflineGeneratorTrack* GeneratorTrack = Section->GetTypedOuter<UAnimGenOfflineGeneratorTrack>();
			if (!State.Test->TestNotNull(TEXT("Kimodo generator exists"), Generator) ||
				!State.Test->TestTrue(TEXT("Generated actor transform sources exist"),
					GeneratorTrack && GeneratorTrack->AuthoringTransformTrack && GeneratorTrack->GeneratedTransformTrack))
			{
				State.bAborted = true;
				return;
			}
			Generator->SetMovementSource(EAnimGenOfflineMovementSource::GeneratedAnimation);
			AddTargetPoseKey(State, 30);
		});
		Steps.Add([](FKeyingScenarioState& State)
		{
			AddTargetPoseKey(State, 60);
		});
		Steps.Add([](FKeyingScenarioState& State)
		{
			CaptureScrubbedPose(State, 90);
			if (!State.bAborted)
			{
				AddEffectorTargetKey(State, 90, EAnimGenOfflineEffector::Hips);
			}
		});
		Steps.Add([](FKeyingScenarioState& State)
		{
			TSharedPtr<ISequencer> Sequencer;
			UAnimGenOfflineGeneratorSection* Section = nullptr;
			if (!ResolveScenario(State, Sequencer, Section))
			{
				return;
			}
			ExpectCapturedPoseMatchesScrubbedPose(State, 90);
			const FAnimGenOfflineTargetPoseKeyframe* HipsPose = FindCapturedPose(State, 90);
			const int32 HipsBoneIndex = Section->GetTargetPoseData().BoneNames.IndexOfByKey(FName("Hips"));
			if (!State.Test->TestTrue(TEXT("Captured hips bone exists"), HipsPose && HipsPose->BonePositions.IsValidIndex(HipsBoneIndex)) || HipsPose == nullptr)
			{
				State.bAborted = true;
				return;
			}
			State.Test->TestTrue(TEXT("Hips target is ahead of the starting frame"),
				HipsPose->BonePositions[HipsBoneIndex].X > 300.0f);
			State.Test->TestTrue(TEXT("Hips target retains generated actor provenance"), HipsPose->bAnchorFromGeneratedMotion);
			SaveCapturedPose(State, 90, 0);
			SaveCapturedPose(State, 60, 1);
			State.Test->TestTrue(TEXT("Switch to authored pose source"),
				FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, State.Binding, true));
		});
		Steps.Add([](FKeyingScenarioState& State)
		{
			TSharedPtr<ISequencer> Sequencer;
			UAnimGenOfflineGeneratorSection* Section = nullptr;
			if (!ResolveScenario(State, Sequencer, Section))
			{
				return;
			}
			TStrongObjectPtr<UKimodoPoseGeneratorEditor> GeneratorEditor(
				UKimodoPoseGeneratorEditor::MakeInstance(GetTransientPackage()));
			GeneratorEditor->SetPoseGenerator(Section->GetPoseGenerator());
			GeneratorEditor->Init();
			USkeletalMesh* GenerationMesh = GeneratorEditor->GetGenerationSkeletalMesh();
			if (!State.Test->TestNotNull(TEXT("Generation mesh exists"), GenerationMesh) || GenerationMesh == nullptr)
			{
				State.bAborted = true;
				return;
			}
			FAnimGenOfflineInferenceInput Input;
			if (!State.Test->TestTrue(TEXT("Regeneration inputs gather"),
				GeneratorEditor->GatherInputs(*Section, GenerationMesh->GetRefSkeleton(), *Sequencer, Input, false)))
			{
				State.bAborted = true;
				return;
			}
			ExpectCapturedPose(State, 60, 1);
			ExpectCapturedPose(State, 90, 0);
			const TArray<int32>* PoseFrames = Input.IntArrayParams.Find(TEXT("target_pose_frame_indices"));
			const TArray<FString>* BoneNames = Input.StringArrayParams.Find(TEXT("target_pose_bone_names"));
			const TArray<float>* Positions = Input.FloatArrayParams.Find(TEXT("target_pose_positions"));
			if (PoseFrames == nullptr || BoneNames == nullptr)
			{
				State.Test->AddError(TEXT("Regeneration inputs are missing pose frame indices or bone names."));
				State.bAborted = true;
				return;
			}
			const int32 PoseIndex = PoseFrames->IndexOfByKey(90);
			const int32 HipsBoneIndex = BoneNames->IndexOfByKey(FString(TEXT("Hips")));
			const int32 PositionOffset = PoseIndex != INDEX_NONE && HipsBoneIndex != INDEX_NONE
				? (PoseIndex * BoneNames->Num() + HipsBoneIndex) * 3 : INDEX_NONE;
			if (!State.Test->TestTrue(TEXT("Hips constraint is marshaled"),
				Positions && PositionOffset != INDEX_NONE && Positions->IsValidIndex(PositionOffset + 2)) || Positions == nullptr)
			{
				State.bAborted = true;
				return;
			}
			const FVector3f HipsPosition((*Positions)[PositionOffset], (*Positions)[PositionOffset + 1],
				(*Positions)[PositionOffset + 2]);
			State.Test->TestTrue(TEXT("Marshaled hips constraint remains forward in world space"),
				HipsPosition.Size() > 3.0f);
		});
		Steps.Add([](FKeyingScenarioState& State)
		{
			TSharedPtr<ISequencer> Sequencer;
			UAnimGenOfflineGeneratorSection* Section = nullptr;
			if (!ResolveScenario(State, Sequencer, Section))
			{
				return;
			}
			UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
			FMovieSceneAudioTriggerChannel* PoseChannel = Generator ? Generator->GetTargetPoseChannel() : nullptr;
			FMovieSceneAudioTriggerChannel* HipsChannel = Generator
				? Generator->GetEffectorTargetChannel(EAnimGenOfflineEffector::Hips)
				: nullptr;
			if (!State.Test->TestNotNull(TEXT("Full body channel exists"), PoseChannel) ||
				!State.Test->TestNotNull(TEXT("Hips channel exists"), HipsChannel) || PoseChannel == nullptr || HipsChannel == nullptr)
			{
				State.bAborted = true;
				return;
			}
			const int32 PoseKeyIndex = PoseChannel->GetTimes().IndexOfByKey(State.Tick(60));
			if (!State.Test->TestTrue(TEXT("Full body key is available to transfer"), PoseKeyIndex != INDEX_NONE))
			{
				State.bAborted = true;
				return;
			}
			const FKeyHandle PoseKeyHandle = PoseChannel->GetHandle(PoseKeyIndex);
			PoseChannel->DeleteKeys(MakeArrayView(&PoseKeyHandle, 1));
			HipsChannel->GetData().AddKey(State.Tick(60), true);
			Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
			State.Test->TestTrue(TEXT("Transferred hips key reconciles for regeneration"),
				ReconcileTargetPoses(*Sequencer, *Section, ETargetSampleMode::Full));
			ExpectCapturedPose(State, 60, 1);
			if (const FAnimGenOfflineTargetPoseKeyframe* HipsPose = FindCapturedPose(State, 60))
			{
				State.Test->TestFalse(TEXT("Transferred key no longer constrains the full body"), HipsPose->bIsFullBodyTarget);
				State.Test->TestTrue(TEXT("Transferred key constrains the hips"),
					EnumHasAnyFlags(HipsPose->Effectors, EAnimGenOfflineEffector::Hips));
			}
		});
	}

	// Appends the text of every text widget below Widget, so a notification's message can be matched.
	void CollectWidgetText(const TSharedRef<SWidget>& Widget, FString& OutText)
	{
		static const FName TextBlockTypeName(TEXT("STextBlock"));
		if (Widget->GetType() == TextBlockTypeName)
		{
			OutText += StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString();
			OutText += TEXT(" ");
		}
		FChildren* Children = Widget->GetChildren();
		const int32 NumChildren = Children ? Children->Num() : 0;
		for (int32 ChildIndex = 0; ChildIndex < NumChildren; ++ChildIndex)
		{
			CollectWidgetText(Children->GetChildAt(ChildIndex), OutText);
		}
	}

	void CopyPasteTargetKey(FKeyingScenarioState& State, FMovieSceneAudioTriggerChannel& SourceChannel,
		FMovieSceneAudioTriggerChannel& DestinationChannel, FFrameNumber SourceTime, FFrameNumber DestinationTime)
	{
		TSharedPtr<ISequencer> Sequencer;
		UAnimGenOfflineGeneratorSection* Section = nullptr;
		if (!ResolveScenario(State, Sequencer, Section))
		{
			return;
		}
		const int32 SourceKeyIndex = SourceChannel.GetTimes().IndexOfByKey(SourceTime);
		if (!State.Test->TestTrue(TEXT("Source key exists for channel paste"), SourceKeyIndex != INDEX_NONE))
		{
			State.bAborted = true;
			return;
		}
		// Both target channels are outliner rows of the same section, so one walk resolves the source and the
		// destination.
		const TSharedPtr<UE::Sequencer::FViewModel> RootModel = Sequencer->GetViewModel()->GetRootModel();
		TSharedPtr<UE::Sequencer::FChannelModel> SourceModel;
		TSharedPtr<UE::Sequencer::FChannelGroupOutlinerModel> DestinationGroup;
		for (const UE::Sequencer::TViewModelPtr<UE::Sequencer::FChannelGroupOutlinerModel>& Group : RootModel->GetDescendantsOfType<UE::Sequencer::FChannelGroupOutlinerModel>())
		{
			const TSharedPtr<UE::Sequencer::FChannelModel> ChannelModel = Group->GetChannel(Section);
			if (!ChannelModel.IsValid())
			{
				continue;
			}
			if (ChannelModel->GetChannel() == &SourceChannel)
			{
				SourceModel = ChannelModel;
			}
			else if (ChannelModel->GetChannel() == &DestinationChannel)
			{
				DestinationGroup = Group;
			}
			if (SourceModel.IsValid() && DestinationGroup.IsValid())
			{
				break;
			}
		}
		const TSharedPtr<FUICommandList> Commands = Sequencer->GetCommandBindings();
		if (!State.Test->TestTrue(TEXT("Both channel models and commands are available"),
			SourceModel.IsValid() && DestinationGroup.IsValid() && Commands.IsValid()))
		{
			State.bAborted = true;
			return;
		}
		Sequencer->EmptySelection();
		const TSharedPtr<UE::Sequencer::FSequencerSelection> Selection = Sequencer->GetViewModel()->GetSelection();
		Selection->KeySelection.Select(SourceModel, SourceChannel.GetHandle(SourceKeyIndex));

		// The copy under test writes the machine-wide clipboard, so put the developer's content back afterwards.
		FString OriginalClipboardText;
		FPlatformApplicationMisc::ClipboardPaste(OriginalClipboardText);
		ON_SCOPE_EXIT
		{
			FPlatformApplicationMisc::ClipboardCopy(*OriginalClipboardText);
		};
		if (!State.Test->TestTrue(TEXT("Copy selected channel key"), Commands->ExecuteAction(FGenericCommands::Get().Copy.ToSharedRef())))
		{
			State.bAborted = true;
			return;
		}
		FString ClipboardText;
		FPlatformApplicationMisc::ClipboardPaste(ClipboardText);
		State.Test->TestTrue(TEXT("Key copy clears the system object clipboard"), ClipboardText.IsEmpty());
		FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, DestinationTime);
		Sequencer->EmptySelection();
		Selection->Outliner.Select(DestinationGroup);
		if (!State.Test->TestTrue(TEXT("Destination outliner row is selected"), Selection->Outliner.Num() > 0) ||
			!State.Test->TestTrue(TEXT("Slate notifications are available"),
				FSlateApplication::IsInitialized() && FSlateNotificationManager::Get().AreNotificationsAllowed()))
		{
			State.bAborted = true;
			return;
		}
		TArray<TSharedRef<SWindow>> NotificationsBefore;
		TArray<TSharedRef<SWindow>> NotificationsAfter;
		FSlateNotificationManager::Get().GetWindows(NotificationsBefore);
		const bool bPasteCommandExecuted = Commands->ExecuteAction(FGenericCommands::Get().Paste.ToSharedRef());
		FSlateNotificationManager::Get().GetWindows(NotificationsAfter);
		State.Test->TestTrue(TEXT("Paste command executes"), bPasteCommandExecuted);

		// Unrelated toasts appear and expire while the scenario runs, so look for the decoration error text itself
		// instead of comparing notification counts.
		FString DecorationErrorText;
		for (const TSharedRef<SWindow>& Notification : NotificationsAfter)
		{
			if (NotificationsBefore.Contains(Notification))
			{
				continue;
			}
			FString NotificationText;
			CollectWidgetText(Notification, NotificationText);
			if (NotificationText.Contains(TEXT("paste decoration")))
			{
				DecorationErrorText = MoveTemp(NotificationText);
				break;
			}
		}
		State.Test->TestTrue(
			FString::Printf(TEXT("Key paste creates no decoration error notification (%s)"), *DecorationErrorText),
			DecorationErrorText.IsEmpty());
		State.Test->TestTrue(TEXT("Destination channel receives pasted key"),
			DestinationChannel.GetTimes().Contains(DestinationTime));
	}

	// Resolves the section's Full Body and hips target channels, aborting the scenario when either is unavailable.
	bool ResolveFullBodyAndHipsChannels(FKeyingScenarioState& State, const UAnimGenOfflineGeneratorSection& Section,
		FMovieSceneAudioTriggerChannel*& OutFullBodyChannel, FMovieSceneAudioTriggerChannel*& OutHipsChannel)
	{
		UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		OutFullBodyChannel = Generator ? Generator->GetTargetPoseChannel() : nullptr;
		OutHipsChannel = Generator ? Generator->GetEffectorTargetChannel(EAnimGenOfflineEffector::Hips) : nullptr;
		if (!State.Test->TestNotNull(TEXT("Full Body channel exists"), OutFullBodyChannel) ||
			!State.Test->TestNotNull(TEXT("Hips target channel exists"), OutHipsChannel))
		{
			State.bAborted = true;
			return false;
		}
		return true;
	}

	/**
	 * 1. Add a Full Body target key at frame 30 and notify Sequencer like a channel edit does.
	 * 2. Copy it to the hips channel at frame 60, then copy the hips key back to Full Body at frame 90.
	 * 3. Verify copy and paste commands succeed, destination keys appear, and neither paste reports a decoration error.
	 * 4. Restore the developer's system clipboard after each copy and paste operation.
	 */
	void BuildCopyPasteBetweenFullBodyAndHips(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
		{
			TSharedPtr<ISequencer> Sequencer;
			UAnimGenOfflineGeneratorSection* Section = nullptr;
			if (!ResolveScenario(State, Sequencer, Section))
			{
				return;
			}
			FMovieSceneAudioTriggerChannel* FullBodyChannel = nullptr;
			FMovieSceneAudioTriggerChannel* HipsChannel = nullptr;
			if (!ResolveFullBodyAndHipsChannels(State, *Section, FullBodyChannel, HipsChannel))
			{
				return;
			}
			FullBodyChannel->GetData().AddKey(State.Tick(30), true);
			Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
		});
		Steps.Add([](FKeyingScenarioState& State)
		{
			TSharedPtr<ISequencer> Sequencer;
			UAnimGenOfflineGeneratorSection* Section = nullptr;
			FMovieSceneAudioTriggerChannel* FullBodyChannel = nullptr;
			FMovieSceneAudioTriggerChannel* HipsChannel = nullptr;
			if (ResolveScenario(State, Sequencer, Section) &&
				ResolveFullBodyAndHipsChannels(State, *Section, FullBodyChannel, HipsChannel))
			{
				CopyPasteTargetKey(State, *FullBodyChannel, *HipsChannel, State.Tick(30), State.Tick(60));
			}
		});
		Steps.Add([](FKeyingScenarioState& State)
		{
			TSharedPtr<ISequencer> Sequencer;
			UAnimGenOfflineGeneratorSection* Section = nullptr;
			FMovieSceneAudioTriggerChannel* FullBodyChannel = nullptr;
			FMovieSceneAudioTriggerChannel* HipsChannel = nullptr;
			if (ResolveScenario(State, Sequencer, Section) &&
				ResolveFullBodyAndHipsChannels(State, *Section, FullBodyChannel, HipsChannel))
			{
				CopyPasteTargetKey(State, *HipsChannel, *FullBodyChannel, State.Tick(60), State.Tick(90));
			}
		});
	}

	void AddVisibleTargetTransformSteps(TArray<FKeyingStep>& Steps, bool bEditing, bool bOutliner = false)
	{
		Steps.Add([bEditing, bOutliner](FKeyingScenarioState& State)
		{
			SeedGeneratedAnimation(State, true);
			TSharedPtr<ISequencer> Sequencer;
			UAnimGenOfflineGeneratorSection* Section = nullptr;
			if (State.bAborted || !ResolveScenario(State, Sequencer, Section))
			{
				return;
			}
			FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, State.Tick(60));
			UMovieSceneControlRigParameterTrack* RigTrack = FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, State.Binding);
			UControlRig* Rig = RigTrack ? RigTrack->GetControlRig() : nullptr;
			USkeletalMeshComponent* MeshComponent = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(Section, *Sequencer);
			USkeletalMesh* Mesh = MeshComponent ? MeshComponent->GetSkeletalMeshAsset() : nullptr;
			State.Test->TestNotNull(TEXT("Managed authoring rig"), Rig);
			State.Test->TestNotNull(TEXT("Character skeletal mesh"), Mesh);
			if (!RigTrack || !Rig || !MeshComponent || !Mesh)
			{
				State.bAborted = true;
				return;
			}
			if (bEditing)
			{
				FText Error;
				if (!State.Test->TestTrue(TEXT("Import a generated pose for editing"),
					FAnimGenOfflineControlRigAuthoring::AddKeyFromGeneratedPose(*Sequencer, *Section, Error)))
				{
					State.Test->AddError(Error.ToString());
					return;
				}
				State.Test->TestFalse(TEXT("Visual target pose import preserves generated viewing"),
					FAnimGenOfflineControlRigAuthoring::IsEditing(*Sequencer, State.Binding));
				if (!State.Test->TestTrue(TEXT("Enable authored pose evaluation before editing the global control"),
					FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, State.Binding, true)))
				{
					State.bAborted = true;
					return;
				}
				const FName GlobalControl = State.bRetargeted ? FName("global_ctrl") : FName("Root/global_ctrl");
				if (!State.Test->TestNotNull(TEXT("Global control exists"), Rig->FindControl(GlobalControl)))
				{
					return;
				}
				const FScopedTransaction Transaction(FText::FromString(TEXT("Offset visual character")));
				FTransform GlobalTransform = Rig->GetControlGlobalTransform(GlobalControl);
				GlobalTransform.AddToTranslation(FVector(125.0, -80.0, 0.0));
				GlobalTransform.SetRotation(FQuat(FVector::UpVector, FMath::DegreesToRadians(35.0)) * GlobalTransform.GetRotation());
				FRigControlModifiedContext Context;
				Context.SetKey = EControlRigSetKey::Never;
				Rig->SetControlGlobalTransform(GlobalControl, GlobalTransform, /*bNotify*/ false, Context, /*bSetupUndo*/ false);
				Rig->Evaluate_AnyThread();
				FAnimGenOfflineEditorHelpers::KeyAllControlRigControls(*Sequencer, State.Binding, State.Tick(60), Rig);
			}
			Sequencer->ForceEvaluate();
			MeshComponent->TickAnimation(0.0f, false);
			MeshComponent->RefreshBoneTransforms();
			MeshComponent->HandleExistingParallelEvaluationTask(true, true);
			const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
			const int32 HipsIndex = Skeleton.FindBoneIndex(State.bRetargeted ? FName("pelvis") : FName("Hips"));
			const TArray<FTransform>& Pose = MeshComponent->GetComponentSpaceTransforms();
			if (!State.Test->TestTrue(TEXT("Visible hips exist"), HipsIndex != INDEX_NONE) ||
				!State.Test->TestTrue(TEXT("Visible hips and root are evaluated"),
					Pose.IsValidIndex(HipsIndex) && Pose.IsValidIndex(0)))
			{
				return;
			}
			const FTransform ComponentTransform = MeshComponent->GetComponentTransform();
			const FTransform HipsWorld = Pose[HipsIndex] * ComponentTransform;
			const FTransform RootWorld = Pose[0] * ComponentTransform;
			const FVector ExpectedPosition(HipsWorld.GetLocation().X, HipsWorld.GetLocation().Y, RootWorld.GetLocation().Z);
			if (bEditing)
			{
				const AActor* MeshOwner = MeshComponent->GetOwner();
				State.Test->TestNotNull(TEXT("The visible character has an owning actor"), MeshOwner);
				if (!MeshOwner)
				{
					return;
				}
				State.Test->TestTrue(TEXT("The visible character is away from its actor origin"),
					FVector::Dist2D(ExpectedPosition, MeshOwner->GetActorLocation()) > 100.0);
			}
			const TArray<UMovieSceneSection*>& RigSections = RigTrack->GetAllSections();
			if (!State.Test->TestTrue(TEXT("The authoring rig track has a section"), RigSections.Num() > 0))
			{
				return;
			}
			UMovieSceneControlRigParameterSection* RigSection = CastChecked<UMovieSceneControlRigParameterSection>(RigSections[0]);
			TArray<FMovieSceneFloatChannel> OriginalChannels;
			{
				const TArrayView<FMovieSceneFloatChannel*> RigChannels = RigSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
				OriginalChannels.Reserve(RigChannels.Num());
				for (const FMovieSceneFloatChannel* Channel : RigChannels)
				{
					State.Test->TestNotNull(TEXT("CR channel exists"), Channel);
					if (!Channel)
					{
						return;
					}
					OriginalChannels.Add(*Channel);
				}
			}
			UAnimGenOfflineGeneratorTrack* GeneratorTrack = CastChecked<UAnimGenOfflineGeneratorTrack>(Section->GetOuter());
			const bool bGeneratorDisabled = GeneratorTrack->IsEvalDisabled();
			const bool bRigDisabled = RigTrack->IsEvalDisabled();
			const FFrameTime OriginalTime = Sequencer->GetLocalTime().Time;
			if (!GEditor)
			{
				State.Test->AddError(TEXT("An editor is required to exercise the viewport TAB menu"));
				State.bAborted = true;
				return;
			}
			const TSharedPtr<UE::Sequencer::FSequencerEditorViewModel> ViewModel = Sequencer->GetViewModel();
			const TSharedPtr<UE::Sequencer::FSequencerSelection> Selection = ViewModel ? ViewModel->GetSelection() : nullptr;
			USelection* ActorSelection = GEditor->GetSelectedActors();
			USelection* ComponentSelection = GEditor->GetSelectedComponents();
			if (!Selection || !ActorSelection || !ComponentSelection)
			{
				State.Test->AddError(TEXT("Visual key actions require editor and Sequencer selections"));
				State.bAborted = true;
				return;
			}
			TArray<TWeakObjectPtr<UObject>> SelectedActors;
			TArray<TWeakObjectPtr<UObject>> SelectedComponents;
			ActorSelection->GetSelectedObjects(SelectedActors);
			ComponentSelection->GetSelectedObjects(SelectedComponents);
			const TArray<FName> SelectedControls = Rig->CurrentControlSelection();
			const TSet<UE::Sequencer::TWeakViewModelPtr<UE::Sequencer::IOutlinerExtension>> SelectedOutliner = Selection->Outliner.GetSelected();
			const TSet<UE::Sequencer::FWeakViewModelPtr> SelectedTrackArea = Selection->TrackArea.GetSelected();
			const TSet<int32> SelectedMarkedFrames = Selection->MarkedFrames.GetSelected();
			const UE::Sequencer::FSavedSelection SavedSelection = Selection->SavedSelection;
			TMap<FKeyHandle, UE::Sequencer::TViewModelPtr<UE::Sequencer::FChannelModel>> SelectedKeys;
			SelectedKeys.Reserve(Selection->KeySelection.Num());
			for (const FKeyHandle Key : Selection->KeySelection.GetSelected())
			{
				SelectedKeys.Add(Key, Selection->KeySelection.GetModelForKey(Key));
			}
			const double StartTime = FPlatformTime::Seconds();
			bool bKeyActionExecuted = false;
			{
				ON_SCOPE_EXIT
				{
					TGuardValue<bool> SelectionTransactionGuard(GIsTransacting, true);
					GEditor->SelectNone(true, true, false);
					for (const TWeakObjectPtr<UObject>& SelectedActor : SelectedActors)
					{
						if (AActor* Actor = Cast<AActor>(SelectedActor.Get()))
						{
							GEditor->SelectActor(Actor, true, false, true);
						}
					}
					for (const TWeakObjectPtr<UObject>& SelectedComponent : SelectedComponents)
					{
						if (UActorComponent* Component = Cast<UActorComponent>(SelectedComponent.Get()))
						{
							GEditor->SelectComponent(Component, true, false, true);
						}
					}
					GEditor->NoteSelectionChange();
					Rig->ClearControlSelection();
					for (const FName ControlName : SelectedControls)
					{
						Rig->SelectControl(ControlName, true);
					}
					Sequencer->EmptySelection();
					for (const UE::Sequencer::TWeakViewModelPtr<UE::Sequencer::IOutlinerExtension>& OutlinerItem : SelectedOutliner)
					{
						Selection->Outliner.Select(OutlinerItem);
					}
					for (const UE::Sequencer::FWeakViewModelPtr& TrackAreaItem : SelectedTrackArea)
					{
						Selection->TrackArea.Select(TrackAreaItem);
					}
					for (const int32 MarkedFrame : SelectedMarkedFrames)
					{
						Selection->MarkedFrames.Select(MarkedFrame);
					}
					for (const TPair<FKeyHandle, UE::Sequencer::TViewModelPtr<UE::Sequencer::FChannelModel>>& SelectedKey : SelectedKeys)
					{
						if (SelectedKey.Value)
						{
							Selection->KeySelection.Select(SelectedKey.Value, SelectedKey.Key);
						}
					}
					Selection->SavedSelection = SavedSelection;
				};
				{
					TGuardValue<bool> SelectionTransactionGuard(GIsTransacting, true);
					GEditor->SelectNone(true, true, false);
					Rig->ClearControlSelection();
					Sequencer->EmptySelection();
					Sequencer->SelectObject(State.Binding);
				}
				State.Test->TestTrue(TEXT("Visual key action selects its character"), Selection->Outliner.Num() > 0);
				bKeyActionExecuted = bOutliner
					? FAnimGenOfflineTargetPoseKeyingDriver::AddTargetTransformKeyThroughOutliner(*Sequencer, *Section)
					: FAnimGenOfflineTargetPoseKeyingDriver::AddTargetTransformKeyThroughTabMenu();
			}
			State.Test->TestTrue(TEXT("Visual key action restores rig control selection"), Rig->CurrentControlSelection() == SelectedControls);
			State.Test->TestEqual(TEXT("Visual key action restores outliner selection count"), Selection->Outliner.Num(), SelectedOutliner.Num());
			if (!State.Test->TestTrue(TEXT("The transform target key action executes in the current mode"), bKeyActionExecuted))
			{
				State.bAborted = true;
				return;
			}
			FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode();
			ReconcileTargetTransforms(*Sequencer, *Section, ETargetSampleMode::Incremental);
			const FAnimGenOfflineTargetTransformKeyframe* Keyframe = Section->FindTargetTransformKeyframe(State.Tick(60));
			State.Test->TestNotNull(TEXT("Visual transform target was captured"), Keyframe);
			if (!Keyframe)
			{
				return;
			}
			State.Test->TestTrue(TEXT("Target is under the visible character, not at the actor origin"),
				Keyframe->Transform.GetLocation().Equals(ExpectedPosition, 0.01));
			const FTransform CapturedTransform = Keyframe->Transform;
			if (bOutliner)
			{
				UAnimGenOfflinePoseGenerator* Generator = Section->GetPoseGenerator();
				const FMovieSceneAudioTriggerChannel* Channel = Generator ? Generator->GetTargetTransformChannel() : nullptr;
				if (!Channel)
				{
					State.Test->AddError(TEXT("The outliner requires a target transform channel"));
					State.bAborted = true;
					return;
				}
				State.Test->TestEqual(TEXT("The outliner button inserts a single key"), Channel->GetNumKeys(), 1);
				State.Test->TestTrue(TEXT("The navigation column key button executes when the key column is hidden"),
					FAnimGenOfflineTargetPoseKeyingDriver::AddTargetTransformKeyThroughOutliner(*Sequencer, *Section, true));
				State.Test->TestEqual(TEXT("Repeated keying does not duplicate the target"), Channel->GetNumKeys(), 1);
				Section->SetIsLocked(true);
				State.Test->TestFalse(TEXT("Locked sections disable the target transform button"),
					FAnimGenOfflineTargetPoseKeyingDriver::AddTargetTransformKeyThroughOutliner(*Sequencer, *Section));
				Section->SetIsLocked(false);
				Section->SetIsActive(false);
				State.Test->TestTrue(TEXT("Inactive sections allow the target transform button"),
					FAnimGenOfflineTargetPoseKeyingDriver::AddTargetTransformKeyThroughOutliner(*Sequencer, *Section));
				Section->SetIsActive(true);
				GeneratorTrack->SetRowEvalDisabled(true, Section->GetRowIndex());
				State.Test->TestTrue(TEXT("Muted rows allow the target transform button"),
					FAnimGenOfflineTargetPoseKeyingDriver::AddTargetTransformKeyThroughOutliner(*Sequencer, *Section));
				GeneratorTrack->SetRowEvalDisabled(false, Section->GetRowIndex());
				if (!bEditing)
				{
					GeneratorTrack->SetEvalDisabled(true);
					State.Test->TestTrue(TEXT("A manually muted generator in View mode allows the target transform button"),
						FAnimGenOfflineTargetPoseKeyingDriver::AddTargetTransformKeyThroughOutliner(*Sequencer, *Section));
					GeneratorTrack->SetEvalDisabled(bGeneratorDisabled);
				}
				if (!State.Test->TestTrue(TEXT("One undo removes the outliner transform target"),
					FAnimGenOfflineTargetPoseKeyingDriver::Undo()))
				{
					State.bAborted = true;
					return;
				}
				State.Test->TestEqual(TEXT("Undo removes the transform channel key"), Channel->GetNumKeys(), 0);
				State.Test->TestNull(TEXT("Undo removes the captured transform"), Section->FindTargetTransformKeyframe(State.Tick(60)));
				if (!GEditor || !State.Test->TestTrue(TEXT("Redo restores the outliner transform target"), GEditor->RedoTransaction()))
				{
					State.bAborted = true;
					return;
				}
				State.Test->TestEqual(TEXT("Redo restores one transform channel key"), Channel->GetNumKeys(), 1);
				const FAnimGenOfflineTargetTransformKeyframe* RestoredKey = Section->FindTargetTransformKeyframe(State.Tick(60));
				State.Test->TestTrue(TEXT("Redo restores the visible captured transform"),
					RestoredKey && RestoredKey->Transform.Equals(CapturedTransform, 0.001));
			}
			if (!bEditing)
			{
				const FScopedTransaction Transaction(FText::FromString(TEXT("Add targets away from the playhead")));
				Section->Modify();
				UAnimGenOfflinePoseGenerator* BatchGenerator = Section->GetPoseGenerator();
				FMovieSceneAudioTriggerChannel* Channel = BatchGenerator ? BatchGenerator->GetTargetTransformChannel() : nullptr;
				State.Test->TestNotNull(TEXT("Target transform channel exists"), Channel);
				if (!Channel)
				{
					return;
				}
				Channel->GetData().UpdateOrAddKey(State.Tick(30), true);
				Channel->GetData().UpdateOrAddKey(State.Tick(90), true);
				State.Test->TestTrue(TEXT("Batch target capture succeeds"), ReconcileTargetTransforms(*Sequencer, *Section, ETargetSampleMode::Full));
				for (int32 FrameIndex : {30, 90})
				{
					const FAnimGenOfflineTargetTransformKeyframe* BatchKey = Section->FindTargetTransformKeyframe(State.Tick(FrameIndex));
					const FVector BatchPosition = ExpectedPosition + FVector((FrameIndex - 60) * 5.0, 0.0, 0.0);
					State.Test->TestTrue(TEXT("Batch capture uses each visible generated frame, not the authoring reference"),
						BatchKey && BatchKey->Transform.GetLocation().Equals(BatchPosition, 0.05));
				}
			}
			State.Test->TestEqual(TEXT("Capturing keeps the generator mute state"), GeneratorTrack->IsEvalDisabled(), bGeneratorDisabled);
			State.Test->TestEqual(TEXT("Capturing keeps the rig mute state"), RigTrack->IsEvalDisabled(), bRigDisabled);
			State.Test->TestTrue(TEXT("Capturing keeps the playhead"), Sequencer->GetLocalTime().Time == OriginalTime);

			// The capture path can rebuild the channel proxy, which frees the earlier channel array, so read it again.
			const TArrayView<FMovieSceneFloatChannel*> CurrentRigChannels = RigSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
			if (State.Test->TestEqual(TEXT("Transform targets keep the CR channel layout"),
				CurrentRigChannels.Num(), OriginalChannels.Num()))
			{
				for (int32 ChannelIndex = 0; ChannelIndex < CurrentRigChannels.Num(); ++ChannelIndex)
				{
					State.Test->TestNotNull(TEXT("CR channel exists"), CurrentRigChannels[ChannelIndex]);
					if (!CurrentRigChannels[ChannelIndex])
					{
						continue;
					}
					State.Test->TestTrue(TEXT("Transform targets do not alter CR curves"),
						FMovieSceneFloatChannel::StaticStruct()->CompareScriptStruct(&OriginalChannels[ChannelIndex], CurrentRigChannels[ChannelIndex], 0));
				}
			}
			FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, State.Tick(90));
			for (int32 ReconcileIndex = 0; ReconcileIndex < 30; ++ReconcileIndex)
			{
				ReconcileTargetTransforms(*Sequencer, *Section, ETargetSampleMode::Full);
			}
			Keyframe = Section->FindTargetTransformKeyframe(State.Tick(60));
			State.Test->TestTrue(TEXT("Existing transform targets do not follow later evaluations"),
				Keyframe && Keyframe->Transform.Equals(CapturedTransform, 0.001));
			const double ElapsedSeconds = FPlatformTime::Seconds() - StartTime;
			State.Test->AddInfo(FString::Printf(TEXT("Visual target capture and thirty cached reconciles took %.3f seconds."), ElapsedSeconds));
		});
	}

	/**
	 * 1. Seed articulated motion and import frame 60, verifying capture preserves generated viewing.
	 * 2. Explicitly enable authored editing, then translate the global rig control by (125, -80, 0) centimeters and rotate it 35 degrees.
	 * 3. Evaluate the character, verify it is away from its actor origin, and capture a transform target through the TAB menu.
	 * 4. Compare the target with visible hips XY and root Z and verify track states, playhead time, and rig curves are preserved.
	 * 5. Scrub away and reconcile thirty times, verifying the captured target remains fixed.
	 */
	void BuildVisibleTargetTransform(TArray<FKeyingStep>& Steps)
	{
		AddVisibleTargetTransformSteps(Steps, true);
	}

	/**
	 * 1. Seed articulated motion and evaluate frame 60 with generated animation active.
	 * 2. Add a transform target through the TAB menu and verify it follows the visible hips and root.
	 * 3. Capture targets at frames 30 and 90 in a batch and verify each uses its own generated frame.
	 * 4. Verify track states, playhead time, and rig curves are preserved, then check repeated reconciliation keeps captures fixed.
	 */
	void BuildGeneratedVisibleTargetTransform(TArray<FKeyingStep>& Steps)
	{
		AddVisibleTargetTransformSteps(Steps, false);
	}

	void BuildOutlinerVisibleTargetTransform(TArray<FKeyingStep>& Steps)
	{
		AddVisibleTargetTransformSteps(Steps, true, true);
	}

	void BuildOutlinerGeneratedVisibleTargetTransform(TArray<FKeyingStep>& Steps)
	{
		AddVisibleTargetTransformSteps(Steps, false, true);
	}

	FMovieSceneChannel* FindGeneratorChannel(UAnimGenOfflineGeneratorSection& Section, FName ChannelName)
	{
		for (const FMovieSceneChannelEntry& Entry : Section.GetChannelProxy().GetAllEntries())
		{
			const TArrayView<const FMovieSceneChannelMetaData> Metadata = Entry.GetMetaData();
			const TArrayView<FMovieSceneChannel* const> Channels = Entry.GetChannels();
			for (int32 ChannelIndex = 0; ChannelIndex < Metadata.Num(); ++ChannelIndex)
			{
				if (Metadata[ChannelIndex].Name == ChannelName && Channels.IsValidIndex(ChannelIndex))
				{
					return Channels[ChannelIndex];
				}
			}
		}
		return nullptr;
	}

	void AddDisabledOutlinerChannelSteps(TArray<FKeyingStep>& Steps, bool bEditing)
	{
		Steps.Add([bEditing](FKeyingScenarioState& State)
		{
			SeedGeneratedAnimation(State, true);
			TSharedPtr<ISequencer> Sequencer;
			UAnimGenOfflineGeneratorSection* Section = nullptr;
			if (State.bAborted || !ResolveScenario(State, Sequencer, Section))
			{
				return;
			}
			FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, State.Tick(30));
			UKimodoPoseGenerator* Generator = Cast<UKimodoPoseGenerator>(Section->GetPoseGenerator());
			if (!Generator)
			{
				State.Test->AddError(TEXT("Disabled channel keying requires a Kimodo generator"));
				State.bAborted = true;
				return;
			}
			FMovieSceneStringChannel* DescriptionKeys = Generator->GetAnimDescriptionKeys();
			if (!DescriptionKeys)
			{
				State.Test->AddError(TEXT("Disabled channel keying requires anim description keys"));
				State.bAborted = true;
				return;
			}
			DescriptionKeys->SetDefault(TEXT("Walk forward"));
			if (bEditing)
			{
				FText Error;
				if (!FAnimGenOfflineControlRigAuthoring::AddKeyFromGeneratedPose(*Sequencer, *Section, Error))
				{
					State.Test->AddError(FString::Printf(TEXT("Cannot import a generated pose: %s"), *Error.ToString()));
					State.bAborted = true;
					return;
				}
				if (!FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, State.Binding, true))
				{
					State.Test->AddError(TEXT("Cannot enter Edit mode after importing a generated pose"));
					State.bAborted = true;
				}
			}
		});
		struct FDisabledChannelCase
		{
			FName ChannelName;
			int32 DisabledStates[2];
		};
		const FDisabledChannelCase ChannelCases[] = {
			{ "AnimDescriptionChannel", { 0, 3 } },
			{ "TargetPoseChannel", { 1, 2 } },
			{ "HipsTargetChannel", { 0, 3 } },
			{ "LeftHandTargetChannel", { 1, 2 } },
			{ "RightHandTargetChannel", { 0, 3 } },
			{ "LeftFootTargetChannel", { 1, 2 } },
			{ "RightFootTargetChannel", { 0, 3 } },
			{ "TargetTransformChannel", { 1, 2 } }
		};
		for (int32 DisabledStateIndex = 0; DisabledStateIndex < 4; ++DisabledStateIndex)
		{
			for (int32 ChannelIndex = 0; ChannelIndex < static_cast<int32>(UE_ARRAY_COUNT(ChannelCases)); ++ChannelIndex)
			{
				const FDisabledChannelCase& ChannelCase = ChannelCases[ChannelIndex];
				if (DisabledStateIndex != ChannelCase.DisabledStates[0] && DisabledStateIndex != ChannelCase.DisabledStates[1])
				{
					continue;
				}
				const FName ChannelName = ChannelCase.ChannelName;
				const int32 FrameIndex = 40 + DisabledStateIndex * static_cast<int32>(UE_ARRAY_COUNT(ChannelCases)) + ChannelIndex;
				Steps.Add([ChannelName, DisabledStateIndex, FrameIndex](FKeyingScenarioState& State)
				{
					TSharedPtr<ISequencer> Sequencer;
					UAnimGenOfflineGeneratorSection* Section = nullptr;
					if (!ResolveScenario(State, Sequencer, Section))
					{
						return;
					}
					UAnimGenOfflineGeneratorTrack* Track = Section->GetTypedOuter<UAnimGenOfflineGeneratorTrack>();
					FMovieSceneChannel* Channel = FindGeneratorChannel(*Section, ChannelName);
					if (!Track || !Channel)
					{
						State.Test->AddError(TEXT("Generator channel or track is missing"));
						State.bAborted = true;
						return;
					}
					FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, State.Tick(FrameIndex));
					const bool bOriginalTrackDisabled = Track->IsEvalDisabled();
					const bool bOriginalRowDisabled = Track->IsRowEvalDisabled(Section->GetRowIndex());
					const bool bOriginalActive = Section->IsActive();
					const bool bSectionActive = DisabledStateIndex != 0 && DisabledStateIndex != 3;
					const bool bTrackDisabled = bOriginalTrackDisabled || DisabledStateIndex == 1 || DisabledStateIndex == 3;
					const bool bRowDisabled = DisabledStateIndex == 2 || DisabledStateIndex == 3;
					Section->SetIsActive(bSectionActive);
					Track->SetEvalDisabled(bTrackDisabled);
					Track->SetRowEvalDisabled(bRowDisabled, Section->GetRowIndex());
					ON_SCOPE_EXIT
					{
						Section->SetIsActive(bOriginalActive);
						Track->SetEvalDisabled(bOriginalTrackDisabled);
						Track->SetRowEvalDisabled(bOriginalRowDisabled, Section->GetRowIndex());
					};
					const int32 OriginalKeyCount = Channel->GetNumKeys();
					Section->SetIsLocked(true);
					State.Test->TestFalse(TEXT("Locking prevents disabled channel keying"),
						FAnimGenOfflineTargetPoseKeyingDriver::AddChannelKeyThroughOutliner(*Sequencer, *Section, ChannelName));
					Section->SetIsLocked(false);
					if (!State.Test->TestTrue(FString::Printf(TEXT("Key %s with disabled state %d"), *ChannelName.ToString(), DisabledStateIndex),
						FAnimGenOfflineTargetPoseKeyingDriver::AddChannelKeyThroughOutliner(*Sequencer, *Section, ChannelName, DisabledStateIndex % 2 != 0)))
					{
						State.bAborted = true;
						return;
					}
					Channel = FindGeneratorChannel(*Section, ChannelName);
					if (!Channel)
					{
						State.Test->AddError(TEXT("The generator channel disappeared after outliner keying"));
						State.bAborted = true;
						return;
					}
					State.Test->TestEqual(TEXT("The button inserts one channel key"), Channel->GetNumKeys(), OriginalKeyCount + 1);
					FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode();
					if (ChannelName == FName("TargetTransformChannel"))
					{
						State.Test->TestNotNull(TEXT("Disabled transform target is captured"), Section->FindTargetTransformKeyframe(State.Tick(FrameIndex)));
					}
					else if (ChannelName != FName("AnimDescriptionChannel"))
					{
						State.Test->TestNotNull(TEXT("Disabled pose target is captured"), Section->GetTargetPoseData().PoseKeyframes.FindByPredicate(
							[&State, FrameIndex](const FAnimGenOfflineTargetPoseKeyframe& Keyframe)
							{
								return Keyframe.KeyTick == State.Tick(FrameIndex);
							}));
					}
					else
					{
						UKimodoPoseGenerator* Generator = Cast<UKimodoPoseGenerator>(Section->GetPoseGenerator());
						if (!Generator)
						{
							State.Test->AddError(TEXT("The Kimodo generator disappeared after description keying"));
							State.bAborted = true;
							return;
						}
						const FMovieSceneStringChannel* DescriptionKeys = Generator->GetAnimDescriptionKeys();
						const FString* Prompt = DescriptionKeys ? DescriptionKeys->Evaluate(State.Tick(FrameIndex)) : nullptr;
						State.Test->TestNotNull(TEXT("Disabled description key evaluates"), Prompt);
						if (!Prompt)
						{
							State.bAborted = true;
							return;
						}
						State.Test->TestEqual(TEXT("Description key retains the channel value"), *Prompt, FString(TEXT("Walk forward")));
					}
					if (!FAnimGenOfflineTargetPoseKeyingDriver::Undo())
					{
						State.Test->AddError(TEXT("Disabled outliner key undo failed"));
						State.bAborted = true;
						return;
					}
					Channel = FindGeneratorChannel(*Section, ChannelName);
					if (!Channel)
					{
						State.Test->AddError(TEXT("The generator channel disappeared after undo"));
						State.bAborted = true;
						return;
					}
					State.Test->TestEqual(TEXT("One undo removes the new channel key"), Channel->GetNumKeys(), OriginalKeyCount);
					if (!GEditor || !GEditor->RedoTransaction())
					{
						State.Test->AddError(TEXT("Disabled outliner key redo failed"));
						State.bAborted = true;
						return;
					}
					Channel = FindGeneratorChannel(*Section, ChannelName);
					if (!Channel)
					{
						State.Test->AddError(TEXT("The generator channel disappeared after redo"));
						State.bAborted = true;
						return;
					}
					State.Test->TestEqual(TEXT("Redo restores one channel key"), Channel->GetNumKeys(), OriginalKeyCount + 1);
					State.Test->TestEqual(TEXT("Keying preserves section activation"), Section->IsActive(), bSectionActive);
					State.Test->TestEqual(TEXT("Keying preserves track mute"), Track->IsEvalDisabled(), bTrackDisabled);
					State.Test->TestEqual(TEXT("Keying preserves row mute"), Track->IsRowEvalDisabled(Section->GetRowIndex()), bRowDisabled);
					State.Test->TestTrue(TEXT("Keying preserves the playhead"), Sequencer->GetLocalTime().Time == State.Tick(FrameIndex));
				});
			}
		}
	}

	void BuildDeferredExplicitKeySurvivesControlEdit(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
		{
			TSharedPtr<ISequencer> Sequencer;
			UAnimGenOfflineGeneratorSection* Section = nullptr;
			if (!ResolveScenario(State, Sequencer, Section))
			{
				return;
			}
			SelectTargetChannels(State, {GetTargetPoseChannelName()});
			{
				const FScopedTransaction Transaction(FText::FromString(TEXT("Explicit key followed by control edit")));
				State.Test->TestTrue(TEXT("The mixed transaction creates an explicit rig key"),
					FAnimGenOfflineEditorHelpers::KeyAllControlRigControls(*Sequencer, State.Binding, State.Tick(30)));
				Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged);
				ExpectTargetPoseKeys(State, TEXT("Explicit keys wait while the mixed transaction is active"), {});
				EditControl(State, 60);
			}
			ExpectTargetPoseKeys(State, TEXT("Control editing preserves explicit keys at another tick"), State.Ticks({30, 60}));
		});
	}

	void BuildSubframeOutlinerSectionBoundary(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
		{
			TSharedPtr<ISequencer> Sequencer;
			UAnimGenOfflineGeneratorSection* Section = nullptr;
			if (!ResolveScenario(State, Sequencer, Section))
			{
				return;
			}
			UKimodoPoseGenerator* Generator = Cast<UKimodoPoseGenerator>(Section->GetPoseGenerator());
			if (!Generator || !Section->HasEndFrame())
			{
				State.Test->AddError(TEXT("Subframe keying requires a bounded Kimodo section"));
				State.bAborted = true;
				return;
			}
			const FFrameNumber FinalTick = Section->GetExclusiveEndFrame() - 1;
			const FFrameTime SubframeTime(FinalTick, 0.75f);
			Sequencer->SetLocalTimeDirectly(SubframeTime);
			State.Test->TestTrue(TEXT("The outliner keys the containing section at a subframe near its end"),
				FAnimGenOfflineTargetPoseKeyingDriver::AddChannelKeyThroughOutliner(*Sequencer, *Section, "AnimDescriptionChannel"));
			const FMovieSceneStringChannel* DescriptionKeys = Generator->GetAnimDescriptionKeys();
			if (!DescriptionKeys)
			{
				State.Test->AddError(TEXT("Subframe keying requires anim description keys"));
				State.bAborted = true;
				return;
			}
			const TArrayView<const FFrameNumber> KeyTimes = DescriptionKeys->GetData().GetTimes();
			State.Test->TestTrue(TEXT("Subframe outliner keying floors the generic channel tick"), KeyTimes.Contains(FinalTick));
			State.Test->TestTrue(TEXT("Subframe outliner keying preserves precise playhead time"), Sequencer->GetLocalTime().Time == SubframeTime);
		});
	}

	void BuildDisabledOutlinerChannelsInView(TArray<FKeyingStep>& Steps)
	{
		AddDisabledOutlinerChannelSteps(Steps, false);
	}

	void BuildDisabledOutlinerChannelsInEdit(TArray<FKeyingStep>& Steps)
	{
		AddDisabledOutlinerChannelSteps(Steps, true);
	}

	void AddGeneratedPoseKey(FKeyingScenarioState& State, int32 FrameIndex)
	{
		TSharedPtr<ISequencer> Sequencer;
		UAnimGenOfflineGeneratorSection* Section = nullptr;
		if (!ResolveScenario(State, Sequencer, Section))
		{
			return;
		}

		FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, State.Tick(FrameIndex));
		FText Error;
		if (!FAnimGenOfflineControlRigAuthoring::AddKeyFromGeneratedPose(*Sequencer, *Section, Error))
		{
			State.Test->AddError(FString::Printf(TEXT("Keying the generated pose at frame %d failed: %s"), FrameIndex, *Error.ToString()));
			State.bAborted = true;
		}
	}

	// A character on a spline stands at a different place at every key, so its captured poses must sit apart.
	void ExpectCapturedPosesApart(FKeyingScenarioState& State, int32 FirstFrameIndex, int32 SecondFrameIndex)
	{
		const FAnimGenOfflineTargetPoseKeyframe* FirstPose = FindCapturedPose(State, FirstFrameIndex);
		const FAnimGenOfflineTargetPoseKeyframe* SecondPose = FindCapturedPose(State, SecondFrameIndex);
		if (FirstPose == nullptr || SecondPose == nullptr)
		{
			return;
		}
		const float Distance = FVector3f::Dist(FirstPose->BonePositions[0], SecondPose->BonePositions[0]);
		State.Test->TestTrue(FString::Printf(TEXT("Frames %d and %d capture the character at different places along the spline, found %.1f cm apart"),
			FirstFrameIndex, SecondFrameIndex, Distance), Distance > 10.0f);
	}

	// Shared start of the spline scenarios, whose character follows its spline through Sequencer. Seeds generated animation,
	// keys target poses at frames 30 and 90 in view mode, snapshots them, and optionally switches to edit mode.
	void AddSplineCapturedPoseSetup(TArray<FKeyingStep>& Steps, bool bEditMode)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				SeedGeneratedAnimation(State, true);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 30);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 90);
			});
		Steps.Add([bEditMode](FKeyingScenarioState& State)
			{
				ExpectCapturedPosesApart(State, 30, 90);
				SaveCapturedPose(State, 30, 0);
				SaveCapturedPose(State, 90, 1);
				if (!bEditMode)
				{
					return;
				}
				TSharedPtr<ISequencer> Sequencer;
				UAnimGenOfflineGeneratorSection* Section = nullptr;
				if (!ResolveScenario(State, Sequencer, Section))
				{
					return;
				}
				if (!State.Test->TestTrue(TEXT("The character switches to edit mode"),
					FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, State.Binding, true)))
				{
					State.bAborted = true;
				}
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectCapturedPose(State, 30, 0);
				ExpectCapturedPose(State, 90, 1);
			});
	}

	// Keys the generated pose at frame 60 and verifies the poses captured at frames 30 and 90 stay in place.
	void AddSplineGeneratedPoseKeySteps(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddGeneratedPoseKey(State, 60);
				ExpectCapturedPose(State, 30, 0);
				ExpectCapturedPose(State, 90, 1);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After keying the generated pose"), State.Ticks({30, 60, 90}));
				ExpectCapturedPose(State, 30, 0);
				ExpectCapturedPose(State, 90, 1);
				ExpectCapturedPosesApart(State, 30, 60);
				ExpectCapturedPosesApart(State, 60, 90);
			});
	}

	// SplineEditModeAddKeyPreservesCapturedPoses. In edit mode, keying the generated pose at frame 60 the way the keyframe
	// button does must leave the poses at frames 30 and 90 in place, with all three apart along the spline.
	void BuildSplineEditModeAddKeyPreservesCapturedPoses(TArray<FKeyingStep>& Steps)
	{
		AddSplineCapturedPoseSetup(Steps, true);
		AddSplineGeneratedPoseKeySteps(Steps);
	}

	// SplineViewModeAddKeyPreservesCapturedPoses. The same keyframe button in view mode must also leave the poses at
	// frames 30 and 90 in place, with all three apart along the spline.
	void BuildSplineViewModeAddKeyPreservesCapturedPoses(TArray<FKeyingStep>& Steps)
	{
		AddSplineCapturedPoseSetup(Steps, false);
		AddSplineGeneratedPoseKeySteps(Steps);
	}

	// SplineEditModeControlEditPreservesCapturedPoses. Editing a rig control at frame 60 in edit mode authors a pose there
	// and must leave the poses at frames 30 and 90 in place, with all three apart along the spline.
	void BuildSplineEditModeControlEditPreservesCapturedPoses(TArray<FKeyingStep>& Steps)
	{
		AddSplineCapturedPoseSetup(Steps, true);
		Steps.Add([](FKeyingScenarioState& State)
			{
				EditTargetPoseControl(State, 60);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After the control edit"), State.Ticks({30, 60, 90}));
				ExpectCapturedPose(State, 30, 0);
				ExpectCapturedPose(State, 90, 1);
				ExpectCapturedPosesApart(State, 30, 60);
				ExpectCapturedPosesApart(State, 60, 90);
			});
	}

	// The authoring rig of the scenario's binding and its first animatable transform control, the one EditControlRigControl moves.
	UControlRig* FindDraggableControl(ISequencer& Sequencer, const FGuid& Binding, FName& OutControlName)
	{
		OutControlName = NAME_None;
		TArray<UMovieSceneControlRigParameterTrack*> ControlRigTracks;
		FAnimGenOfflineEditorHelpers::FindControlRigTracksForBinding(Sequencer, Binding, ControlRigTracks);
		for (const UMovieSceneControlRigParameterTrack* ControlRigTrack : ControlRigTracks)
		{
			if (ControlRigTrack == nullptr || !FAnimGenOfflineControlRigAuthoring::IsPoseTrack(ControlRigTrack))
			{
				continue;
			}
			UControlRig* ControlRig = ControlRigTrack->GetControlRig();
			if (ControlRig == nullptr)
			{
				continue;
			}
			URigHierarchy* Hierarchy = ControlRig->GetHierarchy();
			if (Hierarchy == nullptr)
			{
				continue;
			}
			TArray<FRigControlElement*> Controls;
			ControlRig->GetControlsInOrder(Controls);
			for (FRigControlElement* Control : Controls)
			{
				if (Control == nullptr || !Hierarchy->IsAnimatable(Control))
				{
					continue;
				}
				const FControlSettingsTopology& ControlSettings = Hierarchy->GetControlSettingsTopology(Control);
				if (ControlSettings.AnimationType == ERigControlAnimationType::AnimationControl &&
					(ControlSettings.ControlType == ERigControlType::EulerTransform ||
					 ControlSettings.ControlType == ERigControlType::Transform ||
					 ControlSettings.ControlType == ERigControlType::TransformNoScale))
				{
					OutControlName = Control->GetFName();
					return ControlRig;
				}
			}
		}
		return nullptr;
	}

	// The pose at the frame is captured and no capture is pending, checked before the generator edit mode ticks again.
	void ExpectFinalPoseCapturedWithoutTick(FKeyingScenarioState& State, int32 FrameIndex, const TCHAR* Context)
	{
		const UAnimGenOfflineGeneratorSection* Section = State.Section.Get();
		if (Section == nullptr)
		{
			State.Test->AddError(TEXT("The generator section went away during the drag."));
			State.bAborted = true;
			return;
		}
		State.Test->TestNotNull(FString::Printf(TEXT("%s, the drag frame has a captured pose"), Context), FindCapturedPose(State, FrameIndex));
		State.Test->TestTrue(FString::Printf(TEXT("%s, no target pose capture is pending"), Context),
			Section->GetTargetPoseData().PendingRecaptureTicks.IsEmpty());
	}

	/**
	 * Simulates one gizmo drag at a grid frame: a single transaction stays open while the control moves a centimeter
	 * per drag frame, and the generator edit mode ticks after every move as the editor does between mouse moves.
	 * Logs the average and worst cost of the control edit and of the tick, which is the per frame overhead of posing.
	 * A last move without a tick ends the drag, then verifies the transaction captured that final pose before any tick.
	 * @param State The scenario, which records the dragged control and its final local transform.
	 * @param FrameIndex The model frame the playhead sits on during the drag.
	 * @param NumDragFrames How many mouse moves the drag makes.
	 */
	void DragTargetPoseControl(FKeyingScenarioState& State, int32 FrameIndex, int32 NumDragFrames)
	{
		TSharedPtr<ISequencer> Sequencer;
		UAnimGenOfflineGeneratorSection* Section = nullptr;
		if (!ResolveScenario(State, Sequencer, Section))
		{
			return;
		}

		SelectTargetChannels(State, { GetTargetPoseChannelName() });
		FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, State.Tick(FrameIndex));
		if (FAnimGenOfflineControlRigAuthoring::FindTrack(*Sequencer, State.Binding))
		{
			FAnimGenOfflineControlRigAuthoring::SetEditing(*Sequencer, State.Binding, true);
		}
		FName ControlName;
		UControlRig* ControlRig = FindDraggableControl(*Sequencer, State.Binding, ControlName);
		if (ControlRig == nullptr)
		{
			State.Test->AddError(TEXT("The authoring rig has no animatable transform control to drag."));
			State.bAborted = true;
			return;
		}

		double TotalEditSeconds = 0.0;
		double TotalTickSeconds = 0.0;
		double WorstEditSeconds = 0.0;
		double WorstTickSeconds = 0.0;
		FTransform LocalTransform = ControlRig->GetControlLocalTransform(ControlName);
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(Kimodo_DragTargetPoseControlBenchmark);
			const FScopedTransaction DragTransaction(NSLOCTEXT("KimodoTargetPoseKeyingTest", "DragControl", "Drag Control"));
			for (int32 DragFrame = 0; DragFrame < NumDragFrames; ++DragFrame)
			{
				LocalTransform.AddToTranslation(FVector(0.0, 0.0, 1.0));
				const double EditStartSeconds = FPlatformTime::Seconds();
				ControlRig->SetControlLocalTransform(ControlName, LocalTransform, /*bNotify*/ true,
					FRigControlModifiedContext(EControlRigSetKey::DoNotCare), /*bSetupUndo*/ true);
				ControlRig->Evaluate_AnyThread();
				const double TickStartSeconds = FPlatformTime::Seconds();
				if (!FAnimGenOfflineTargetPoseKeyingDriver::TickGeneratorEditMode())
				{
					State.Test->AddError(TEXT("The AnimGenOffline generator edit mode is not active."));
					State.bAborted = true;
					return;
				}
				const double TickEndSeconds = FPlatformTime::Seconds();
				TotalEditSeconds += TickStartSeconds - EditStartSeconds;
				TotalTickSeconds += TickEndSeconds - TickStartSeconds;
				WorstEditSeconds = FMath::Max(WorstEditSeconds, TickStartSeconds - EditStartSeconds);
				WorstTickSeconds = FMath::Max(WorstTickSeconds, TickEndSeconds - TickStartSeconds);
			}

			// The mouse releases right after a last move that no tick sees, so only the transaction finalize can capture it.
			LocalTransform.AddToTranslation(FVector(0.0, 0.0, 1.0));
			ControlRig->SetControlLocalTransform(ControlName, LocalTransform, /*bNotify*/ true,
				FRigControlModifiedContext(EControlRigSetKey::DoNotCare), /*bSetupUndo*/ true);
			ControlRig->Evaluate_AnyThread();
		}
		State.DraggedControlName = ControlName;
		State.DraggedControlLocalTransform = LocalTransform;

		// Closing the drag transaction captures its final pose inside it, before the edit mode ticks again.
		ExpectFinalPoseCapturedWithoutTick(State, FrameIndex, TEXT("When the drag ends"));

		const int32 NumControls = ControlRig->GetHierarchy() ? ControlRig->GetHierarchy()->Num(ERigElementType::Control) : 0;
		State.Test->AddInfo(FString::Printf(
			TEXT("Drag benchmark: rig %s with %d controls, %d drag frames. Control edit mean %.3f ms worst %.3f ms, edit mode tick mean %.3f ms worst %.3f ms, total per drag frame %.3f ms."),
			*ControlRig->GetClass()->GetName(), NumControls, NumDragFrames,
			TotalEditSeconds * 1000.0 / NumDragFrames, WorstEditSeconds * 1000.0,
			TotalTickSeconds * 1000.0 / NumDragFrames, WorstTickSeconds * 1000.0,
			(TotalEditSeconds + TotalTickSeconds) * 1000.0 / NumDragFrames));
	}

	// After a drag, the dragged control evaluates at the drag frame to the value the drag ended with.
	void ExpectDraggedControlKeyed(FKeyingScenarioState& State, int32 FrameIndex)
	{
		TSharedPtr<ISequencer> Sequencer;
		UAnimGenOfflineGeneratorSection* Section = nullptr;
		if (!ResolveScenario(State, Sequencer, Section))
		{
			return;
		}
		FAnimGenOfflineTargetPoseKeyingDriver::SetPlayhead(*Sequencer, State.Tick(FrameIndex));
		FName ControlName;
		UControlRig* ControlRig = FindDraggableControl(*Sequencer, State.Binding, ControlName);
		if (ControlRig == nullptr || ControlName != State.DraggedControlName)
		{
			State.Test->AddError(TEXT("The dragged control is no longer on the authoring rig."));
			State.bAborted = true;
			return;
		}
		const FTransform Evaluated = ControlRig->GetControlLocalTransform(ControlName);
		State.Test->TestTrue(FString::Printf(TEXT("The drag frame keys the final control location (%s, expected %s)"),
				*Evaluated.GetTranslation().ToString(), *State.DraggedControlLocalTransform.GetTranslation().ToString()),
			Evaluated.GetTranslation().Equals(State.DraggedControlLocalTransform.GetTranslation(), 0.01));
	}

	/**
	 * ControlDragCapturesFinalPose. With stamping on and target poses at frames 30 and 90, drags a rig control at frame 60
	 * for 60 ticked mouse moves plus a last unticked one inside one transaction and logs the per frame cost. When the
	 * transaction closes, the pose at 60 is captured with nothing pending before any further tick. Afterwards frames 30, 60 and 90 hold target and rig keys, the
	 * rig key at 60 holds the final drag value, the pose captured at 60 matches the character Sequencer displays there, one
	 * undo removes the frame 60 target and rig keys again, and redo restores them with the captured pose and nothing pending.
	 */
	void BuildControlDragCapturesFinalPose(TArray<FKeyingStep>& Steps)
	{
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 30);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				AddTargetPoseKey(State, 90);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				DragTargetPoseControl(State, 60, 60);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After the drag"), State.Ticks({30, 60, 90}));
				ExpectControlRigKeys(State, TEXT("After the drag"), State.Ticks({30, 60, 90}));
				ExpectDraggedControlKeyed(State, 60);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				CaptureScrubbedPose(State, 60);
				ExpectCapturedPoseMatchesScrubbedPose(State, 60);
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				State.Test->TestTrue(TEXT("The drag undoes"), FAnimGenOfflineTargetPoseKeyingDriver::Undo());
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				ExpectTargetPoseKeys(State, TEXT("After undoing the drag"), State.Ticks({30, 90}));
				ExpectControlRigKeys(State, TEXT("After undoing the drag"), State.Ticks({30, 90}));
			});
		Steps.Add([](FKeyingScenarioState& State)
			{
				State.Test->TestTrue(TEXT("The drag redoes"), GEditor != nullptr && GEditor->RedoTransaction());
				ExpectTargetPoseKeys(State, TEXT("After redoing the drag"), State.Ticks({30, 60, 90}));
				ExpectControlRigKeys(State, TEXT("After redoing the drag"), State.Ticks({30, 60, 90}));
				ExpectFinalPoseCapturedWithoutTick(State, 60, TEXT("After redoing the drag"));
			});
	}

	// bRetargeted uses Manny instead of Kimodo, and bSetupLayeredControlRig controls authoring rig creation.
	// bFollowSpline attaches the character to a spline with a transform track, so Sequencer moves the actor.
	struct FKeyingScenario
	{
		const TCHAR* Name = nullptr;
		bool bStamping = false;
		void (*BuildSteps)(TArray<FKeyingStep>& OutSteps) = nullptr;
		bool bRetargeted = false;
		bool bSetupLayeredControlRig = true;
		bool bFollowSpline = false;
	};

	const FKeyingScenario KeyingScenarios[] =
	{
		{ TEXT("SplineEditModeAddKeyPreservesCapturedPoses"), false, &BuildSplineEditModeAddKeyPreservesCapturedPoses, /*bRetargeted*/ false, /*bSetupLayeredControlRig*/ true, /*bFollowSpline*/ true },
		{ TEXT("RetargetedMannySplineEditModeAddKeyPreservesCapturedPoses"), false, &BuildSplineEditModeAddKeyPreservesCapturedPoses, /*bRetargeted*/ true, /*bSetupLayeredControlRig*/ true, /*bFollowSpline*/ true },
		{ TEXT("SplineViewModeAddKeyPreservesCapturedPoses"), false, &BuildSplineViewModeAddKeyPreservesCapturedPoses, /*bRetargeted*/ false, /*bSetupLayeredControlRig*/ true, /*bFollowSpline*/ true },
		{ TEXT("SplineEditModeControlEditPreservesCapturedPoses"), false, &BuildSplineEditModeControlEditPreservesCapturedPoses, /*bRetargeted*/ false, /*bSetupLayeredControlRig*/ true, /*bFollowSpline*/ true },
		{ TEXT("DeferredExplicitKeySurvivesControlEdit"), false, &BuildDeferredExplicitKeySurvivesControlEdit },
		{ TEXT("SubframeOutlinerSectionBoundary"), false, &BuildSubframeOutlinerSectionBoundary },
		{ TEXT("DisabledOutlinerChannelsInView"), false, &BuildDisabledOutlinerChannelsInView },
		{ TEXT("DisabledOutlinerChannelsInEdit"), false, &BuildDisabledOutlinerChannelsInEdit },
		{ TEXT("RetargetedMannyOutlinerVisibleTargetTransform"), false, &BuildOutlinerVisibleTargetTransform, true },
		{ TEXT("OutlinerGeneratedVisibleTargetTransform"), false, &BuildOutlinerGeneratedVisibleTargetTransform },
		{ TEXT("VisibleTargetTransform"), false, &BuildVisibleTargetTransform },
		{ TEXT("RetargetedMannyGeneratedVisibleTargetTransform"), false, &BuildGeneratedVisibleTargetTransform, /*bRetargeted*/ true },
		{ TEXT("GeneratedPoseEditUsesAutoKeyChannels"), false, &BuildGeneratedPoseEditUsesAutoKeyChannels },
		{ TEXT("GeneratedHipsWorldSpaceAfterRegeneration"), false, &BuildGeneratedHipsWorldSpaceAfterRegeneration },
		{ TEXT("CopyPasteBetweenFullBodyAndHips"), false, &BuildCopyPasteBetweenFullBodyAndHips },
		{ TEXT("ArticulatedGeneratedPoseAuthoring"), false, &BuildArticulatedGeneratedPoseAuthoring },
		{ TEXT("RetargetedMannyGeneratedPoseAuthoring"), false, &BuildArticulatedGeneratedPoseAuthoring, /*bRetargeted*/ true },
		{ TEXT("NewTargetPoseEvaluatesBeforeCapture"), false, &BuildNewTargetPoseEvaluatesBeforeCapture, /*bRetargeted*/ false, /*bSetupLayeredControlRig*/ false },
		{ TEXT("MovePreservesOtherCapturedPoses"), false, &BuildMovePreservesOtherCapturedPoses },
		{ TEXT("MovePreservesOtherCapturedPosesWithoutRig"), false, &BuildMovePreservesOtherCapturedPoses, /*bRetargeted*/ false, /*bSetupLayeredControlRig*/ false },
		{ TEXT("ClearedAnchorMoveMaintainsAnchors"), false, &BuildClearedAnchorMoveMaintainsAnchors },
		{ TEXT("StampingAcrossOverlappingSections"), true, &BuildStampingAcrossOverlappingSections },
		{ TEXT("SectionSelectionPreservesScrubbedCharacter"), false, &BuildSectionSelectionPreservesScrubbedCharacter },
		{ TEXT("MoveEffectorTargetPreservesCapturedPose"), false, &BuildMoveEffectorTargetPreservesCapturedPose },
		{ TEXT("ManualTargetPoseCapturesScrubbedCharacter"), false, &BuildManualTargetPoseCapturesScrubbedCharacter, /*bRetargeted*/ false, /*bSetupLayeredControlRig*/ false },
		{ TEXT("MovePreservesCapturedPoseValues"), false, &BuildMovePreservesCapturedPoseValues },
		{ TEXT("OverwriteUndoRestoresCapturedPoseValues"), false, &BuildOverwriteUndoRestoresCapturedPoseValues },
		{ TEXT("ControlEditDefaultsToTargetPose"), false, &BuildControlEditDefaultsToTargetPose },
		{ TEXT("ControlEditUsesAutoKeyChannels"), false, &BuildControlEditUsesAutoKeyChannels },
		{ TEXT("ExplicitRigKeySharesUndo"), false, &BuildExplicitRigKeySharesUndo },
		{ TEXT("ReplacedTransactionBufferPairsExplicitKeys"), false, &BuildReplacedTransactionBufferPairsExplicitKeys },
		{ TEXT("CanceledExplicitRigKeyDoesNotPair"), false, &BuildCanceledExplicitRigKeyDoesNotPair },
		{ TEXT("ReadOnlyCancelPreservesDeferredKeys"), false, &BuildReadOnlyCancelPreservesDeferredKeys },
		{ TEXT("RigReplacementPreservesDeferredKeys"), false, &BuildRigReplacementPreservesDeferredKeys },
		{ TEXT("DeferredKeySurvivesPendingOverwrite"), false, &BuildDeferredKeySurvivesPendingOverwrite },
		{ TEXT("UnrelatedCancelPreservesPendingMoves"), false, &BuildUnrelatedCancelPreservesPendingMoves },
		{ TEXT("ReadOnlyOutlinerNavigation"), false, &BuildReadOnlyOutlinerNavigation },
		{ TEXT("ControlEditKeysSelectedEffector"), false, &BuildControlEditKeysSelectedEffector },
		{ TEXT("ControlEditKeysMultipleEffectors"), false, &BuildControlEditKeysMultipleEffectors },
		{ TEXT("ControlEditKeysPoseAndEffectors"), false, &BuildControlEditKeysPoseAndEffectors },
		{ TEXT("TargetPoseKeyRecomputesControlRigTangents"), false, &BuildTargetPoseKeyRecomputesControlRigTangents },
		{ TEXT("MoveControlRigKeysMovesTargetPoseKey"), false, &BuildMoveControlRigKeysMovesTargetPoseKey },
		{ TEXT("PartialControlRigKeyMoveKeepsTargetPoseKey"), false, &BuildPartialControlRigKeyMoveKeepsTargetPoseKey },
		{ TEXT("MoveTargetPoseKeyBeforeSectionKeepsControlRigKeys"), false, &BuildMoveTargetPoseKeyBeforeSectionKeepsControlRigKeys },
		{ TEXT("MoveTargetPoseKeyToSectionEndFoldsToLastFrame"), false, &BuildMoveTargetPoseKeyToSectionEndFoldsToLastFrame },
		{ TEXT("MoveTargetPoseKeyStackedOnTargetPoseKeyOverwritesIt"), false, &BuildMoveTargetPoseKeyStackedOnTargetPoseKeyOverwritesIt },
		{ TEXT("MoveControlRigKeysOntoTargetPoseKeyOverwritesIt"), false, &BuildMoveControlRigKeysOntoTargetPoseKeyOverwritesIt },
		{ TEXT("StampingKeysOnlyDirectNeighbors"), true, &BuildStampingKeysOnlyDirectNeighbors },
		{ TEXT("StampingAtSequenceEdges"), true, &BuildStampingAtSequenceEdges },
		{ TEXT("StampingAfterDeletingAndMovingTargetPoseKeys"), true, &BuildStampingAfterDeletingAndMovingTargetPoseKeys },
		{ TEXT("StampingAfterMovingControlRigKeys"), true, &BuildStampingAfterMovingControlRigKeys },
		{ TEXT("StampingOnControlEdit"), true, &BuildStampingOnControlEdit },
		{ TEXT("StampingOnControlEditAtExistingKey"), true, &BuildStampingOnControlEditAtExistingKey },
		{ TEXT("ControlDragCapturesFinalPose"), true, &BuildControlDragCapturesFinalPose },
		{ TEXT("RetargetedMannyControlDragCapturesFinalPose"), true, &BuildControlDragCapturesFinalPose, /*bRetargeted*/ true },
	};

	// The scenarios key frames up to 120 and the section end, which a default five second section at 30 fps covers.
	constexpr int32 MinScenarioGridFrames = 121;
}

// 1. Set the case's Target Pose Stamping, turn Live Updates off, open a fresh test sequence and add a Kimodo character with its authoring rig, then verify a target frame grid of at least 121 frames. Cases can use the Manny mesh and rig, skip the layered rig, or follow a spline with a transform track.
// 2. After two editor frames, run the steps of the selected Build scenario one per frame, ticking the generator edit mode between steps so its reconcile runs as in the editor.
// 3. Verify the scenario's target key times, captured poses, rig channels, visible transforms or undo results. A step that cannot continue aborts the rest.
// 4. Cleanup: restore stamping, Live Updates and view mode posing, close the sequence, reset the undo history and wait two more frames for editor teardown.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FKimodoTargetPoseKeyingTest, "Animation.AnimGenOffline.Kimodo.Sequencer.TargetPoseKeying",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FKimodoTargetPoseKeyingTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	for (const FKeyingScenario& Scenario : KeyingScenarios)
	{
		OutBeautifiedNames.Add(Scenario.Name);
		OutTestCommands.Add(Scenario.Name);
	}
}

bool FKimodoTargetPoseKeyingTest::RunTest(const FString& Parameters)
{
	const FKeyingScenario* Scenario = nullptr;
	for (const FKeyingScenario& Candidate : KeyingScenarios)
	{
		if (Parameters == Candidate.Name)
		{
			Scenario = &Candidate;
			break;
		}
	}
	if (!Scenario)
	{
		AddError(FString::Printf(TEXT("Unknown keying scenario '%s'."), *Parameters));
		return false;
	}

	const TSharedRef<FKeyingScenarioState> State = MakeShared<FKeyingScenarioState>();
	State->Test = this;
	State->bRetargeted = Scenario->bRetargeted;

	// Live updates would queue a Kimodo regeneration for every key edit, which the keying under test never needs.
	State->OverrideSettings(Scenario->bStamping);
	State->TestSequence = MakeShared<FAnimGenOfflineTestLevelSequence>(FString::Printf(TEXT("LS_KimodoKeying_%s"), Scenario->Name));
	if (!TestTrue(TEXT("The test level sequence is open in Sequencer"), State->TestSequence->IsOpen()))
	{
		return false;
	}

	// The keying under test needs the Kimodo character and its authoring rig. Only the spline scenarios add a spline
	// and a transform track from the rest of the Add Character setup.
	const UKimodoPoseGenerator* DefaultGenerator = GetDefault<UKimodoPoseGenerator>();
	FAnimGenOfflineAddCharacterOptions Options;
	Options.PoseGeneratorClass = UKimodoPoseGenerator::StaticClass();
	Options.SkeletalMeshPath = DefaultGenerator->GetGenerationSkeletalMeshPath();
	Options.ControlRigAssetPath = DefaultGenerator->GetControlRigAssetPath();
	if (Scenario->bRetargeted)
	{
		Options.SkeletalMeshPath = FSoftObjectPath(TEXT("/AnimGenOffline/Characters/UE5_Mannequins/Meshes/SKM_Manny.SKM_Manny"));
		Options.ControlRigAssetPath = FSoftObjectPath(TEXT("/AnimGenOffline/Characters/UE5_Mannequins/Rigs/CR_Mannequin_Body.CR_Mannequin_Body"));
	}
	Options.bCreateSpline = Scenario->bFollowSpline;
	Options.bAddTransformTrack = Scenario->bFollowSpline;
	Options.bSetupLayeredControlRig = Scenario->bSetupLayeredControlRig;

	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
	if (!TestTrue(TEXT("Add Character succeeds"), FAnimGenOfflineMenuActions::AddCharacter(Options, Creation)))
	{
		State->TestSequence->Close();
		return false;
	}

	State->Binding = Creation.MainActorBinding;
	State->Section = Creation.GeneratorSection.Get();
	const TSharedPtr<ISequencer> Sequencer = State->TestSequence->GetSequencer();
	UAnimGenOfflineGeneratorSection* Section = State->Section.Get();
	if (!Sequencer.IsValid() || !Section ||
		!FAnimGenOfflineTargetPoseKeyingDriver::GetTargetFrameGridTicks(*Sequencer, *Section, State->GridTicks))
	{
		AddError(TEXT("The character has no generator section with a target frame grid."));
		State->TestSequence->Close();
		return false;
	}
	if (State->GridTicks.Num() < MinScenarioGridFrames)
	{
		AddError(FString::Printf(TEXT("The section grid has %d frames, the scenarios need at least %d."), State->GridTicks.Num(), MinScenarioGridFrames));
		State->TestSequence->Close();
		return false;
	}

	TArray<FKeyingStep> Steps;
	Scenario->BuildSteps(Steps);

	// Sequencer evaluation binds the rig before the scenario starts. Editor teardown gets two frames after closure.
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForEngineFramesCommand(2));
	ADD_LATENT_AUTOMATION_COMMAND(FRunKeyingScenarioCommand(State, MoveTemp(Steps)));
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForEngineFramesCommand(2));
	return true;
}

// 1. Record the stamping, Live Updates and view mode posing settings and restore them on scope exit.
// 2. For each initial stamping and posing preference, verify an unused fixture changes nothing.
// 3. Verify a fixture that overrides stamping and posing and is destroyed with a latent command that never ran restores all three settings.
// 4. Verify an aborted command and an empty completed command, the latter after repeated posing overrides, restore all three settings when Update finishes.
// 5. Change all three settings after completion and verify the later fixture destruction keeps those changes.
// 6. Cleanup: the scope exit restores the recorded settings.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FKimodoKeyingSettingsLifetimeTest, "Animation.AnimGenOffline.Kimodo.Sequencer.SettingsLifetimeRestoresEditorSettings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FKimodoKeyingSettingsLifetimeTest::RunTest(const FString& Parameters)
{
	UAnimGenOfflineEditorSettings* Settings = GetMutableDefault<UAnimGenOfflineEditorSettings>();
	UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
	if (Settings == nullptr || UserState == nullptr)
	{
		AddError(TEXT("Settings lifetime regression requires editor settings and user state"));
		return false;
	}
	FBoolProperty* AllowPosingProperty = FindFProperty<FBoolProperty>(Settings->GetClass(), FName("bAllowPosingInViewMode"));
	if (AllowPosingProperty == nullptr)
	{
		AddError(TEXT("Settings lifetime regression requires the view mode posing property"));
		return false;
	}
	const bool bOriginalStamping = Settings->GetEnableTargetPoseStamping();
	const bool bOriginalLiveUpdate = UserState->IsLiveUpdateEnabled();
	const bool bOriginalViewModePosing = Settings->IsPosingAllowedInViewMode();
	ON_SCOPE_EXIT
	{
		Settings->SetEnableTargetPoseStamping(bOriginalStamping);
		UserState->SetLiveUpdateEnabled(bOriginalLiveUpdate);
		AllowPosingProperty->SetPropertyValue_InContainer(Settings, bOriginalViewModePosing);
	};

	for (const bool bInitialStamping : {false, true})
	{
		for (const bool bInitialViewModePosing : {false, true})
		{
			Settings->SetEnableTargetPoseStamping(bInitialStamping);
			UserState->SetLiveUpdateEnabled(true);
			AllowPosingProperty->SetPropertyValue_InContainer(Settings, bInitialViewModePosing);
			{
				FKeyingScenarioState UnmodifiedState;
			}
			TestEqual(TEXT("Unused fixture preserves stamping"), Settings->GetEnableTargetPoseStamping(), bInitialStamping);
			TestTrue(TEXT("Unused fixture preserves live update"), UserState->IsLiveUpdateEnabled());
			TestEqual(TEXT("Unused fixture preserves view mode posing"), Settings->IsPosingAllowedInViewMode(), bInitialViewModePosing);
			{
				const TSharedRef<FKeyingScenarioState> State = MakeShared<FKeyingScenarioState>();
				State->OverrideSettings(!bInitialStamping);
				if (!TestTrue(TEXT("Unticked fixture enables view mode posing"), State->OverrideViewModePosing()))
				{
					return false;
				}
				TestTrue(TEXT("Posing override enables the generated pose edit preference"), Settings->IsPosingAllowedInViewMode());
				FRunKeyingScenarioCommand AbandonedCommand(State, {});
			}
			TestEqual(TEXT("Unticked command restores stamping"), Settings->GetEnableTargetPoseStamping(), bInitialStamping);
			TestTrue(TEXT("Unticked command restores live update"), UserState->IsLiveUpdateEnabled());
			TestEqual(TEXT("Unticked command restores view mode posing"), Settings->IsPosingAllowedInViewMode(), bInitialViewModePosing);
			{
				const TSharedRef<FKeyingScenarioState> State = MakeShared<FKeyingScenarioState>();
				State->OverrideSettings(!bInitialStamping);
				if (!TestTrue(TEXT("Aborted fixture enables view mode posing"), State->OverrideViewModePosing()))
				{
					return false;
				}
				State->bAborted = true;
				FRunKeyingScenarioCommand AbortedCommand(State, {});
				TestTrue(TEXT("Aborted scenario completes"), AbortedCommand.Update());
				TestEqual(TEXT("Aborted scenario restores stamping"), Settings->GetEnableTargetPoseStamping(), bInitialStamping);
				TestTrue(TEXT("Aborted scenario restores live update"), UserState->IsLiveUpdateEnabled());
				TestEqual(TEXT("Aborted scenario restores view mode posing"), Settings->IsPosingAllowedInViewMode(), bInitialViewModePosing);
			}
			{
				const TSharedRef<FKeyingScenarioState> State = MakeShared<FKeyingScenarioState>();
				State->OverrideSettings(!bInitialStamping);
				if (!TestTrue(TEXT("Completed fixture enables view mode posing"), State->OverrideViewModePosing()) ||
					!TestTrue(TEXT("Repeated posing override succeeds"), State->OverrideViewModePosing()))
				{
					return false;
				}
				FRunKeyingScenarioCommand CompletedCommand(State, {});
				TestTrue(TEXT("Empty scenario completes"), CompletedCommand.Update());
				TestEqual(TEXT("Completion restores stamping"), Settings->GetEnableTargetPoseStamping(), bInitialStamping);
				TestTrue(TEXT("Completion restores live update"), UserState->IsLiveUpdateEnabled());
				TestEqual(TEXT("Completion restores the original posing preference after repeated overrides"),
					Settings->IsPosingAllowedInViewMode(), bInitialViewModePosing);
				Settings->SetEnableTargetPoseStamping(!bInitialStamping);
				UserState->SetLiveUpdateEnabled(false);
				AllowPosingProperty->SetPropertyValue_InContainer(Settings, !bInitialViewModePosing);
			}
			TestEqual(TEXT("Destruction after completion preserves later stamping changes"), Settings->GetEnableTargetPoseStamping(), !bInitialStamping);
			TestFalse(TEXT("Destruction after completion preserves later live update changes"), UserState->IsLiveUpdateEnabled());
			TestEqual(TEXT("Destruction after completion preserves later posing changes"), Settings->IsPosingAllowedInViewMode(), !bInitialViewModePosing);
		}
	}
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
