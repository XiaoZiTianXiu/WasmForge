// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Tools/ControlRigPoseController.h"

#include "ControlRig.h"
#include "IControlRigObjectBinding.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyElements.h"
#include "Tools/EvaluateSequencerTools.h"
#include "Sequencer/ControlRigSelectedKeys.h"
#include "Sequencer/ControlRigKeyTangentTransfer.h"
#include "Sequencer/ControlRigSequencerHelpers.h"
#include "Sequencer/ControlRigParameterTrackEditor.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "EditMode/ControlRigEditMode.h"
#include "ISequencer.h"
#include "MovieSceneSequence.h"
#include "MovieSceneToolHelpers.h"
#include "SequencerBakingSetupRestore.h"
#include "ScopedTransaction.h"
#include "Misc/ScopeExit.h"

#define LOCTEXT_NAMESPACE "ControlRigPoseController"

void FControlRigPoseController::Reset()
{
	Entries.Reset();
}

void FControlRigPoseController::SavePose(UControlRig* InControlRig, bool bUseAll, bool bSaveValues)
{
	if (!InControlRig)
	{
		return;
	}
	Reset();
	const int32 EntryIndex = AddEntry(TOptional<FFrameNumber>());
	SaveEntryPose(EntryIndex, InControlRig, bUseAll, bSaveValues);
}

void FControlRigPoseController::PastePose(UControlRig* InControlRig, bool bDoKey, bool bDoMirror, bool bDoAdditive, const TSet<FName>* InSelectedControls)
{
	PasteAllEntries(InControlRig, bDoKey, bDoMirror, bDoAdditive, FFrameRate(), InSelectedControls, /*bSetupUndo*/true);
}

void FControlRigPoseController::SelectControls(UControlRig* InControlRig, bool bDoMirror, bool bClearSelection)
{
	if (!InControlRig || Entries.Num() == 0)
	{
		return;
	}

	const bool bSelect = true;
	const bool bUndo = true;

	if (bClearSelection)
	{
		InControlRig->ClearControlSelection(bUndo);
	}

	TArray<FName> Controls;
	for (const FControlRigPoseAtFrame& Entry : Entries)
	{
		for (const FName& Name : Entry.Pose.GetControlNames())
		{
			Controls.AddUnique(Name);
		}
	}
	FControlRigControlPose TempPose;
	if (bDoMirror)
	{
		TempPose.SavePose(InControlRig, true, false /*bSaveValues*/);
	}

	for (const FName& Name : Controls)
	{
		if (bDoMirror)
		{
			if (FRigControlElement* ControlElement = InControlRig->GetHierarchy()->Find<FRigControlElement>(FRigElementKey(Name, ERigElementType::Control)))
			{
				if (ControlElement->IsAnimationChannel())
				{
					continue;
				}
			}
			FRigControlCopy* CopyRigControl = MirrorTable.GetControl(InControlRig, TempPose, Name, bDoMirror);
			InControlRig->SelectControl(CopyRigControl ? CopyRigControl->Name : Name, bSelect, bUndo);
		}
		else
		{
			InControlRig->SelectControl(Name, bSelect, bUndo);
		}
	}
}

void FControlRigPoseController::SavePoseOnKeys(UControlRig* InControlRig, const TSharedPtr<ISequencer>& InSequencer, const FControlRigSelectedKeysResult& InKeys, bool bUseAll)
{
	const TMap<FFrameNumber, TMap<FName, EControlRigContextChannelToKey>>* Frames = InKeys.RigToFrameToControlMask.Find(InControlRig);
	if (!InControlRig || !InSequencer.IsValid() || !Frames || Frames->Num() == 0)
	{
		return;
	}
	Reset();

	TArray<FFrameNumber> SortedFrames;
	Frames->GenerateKeyArray(SortedFrames);
	SortedFrames.Sort();

	{
		//suppress per-frame broadcasts, gizmo/pose refresh and spawnable churn while sampling, as MirrorControlsOnKeys does
		FControlRigEditMode::FTurnOffPosePoseUpdate TurnOffPoseUpdate;
		FAllSpawnableRestoreState SpawnableRestoreState(InSequencer->GetSharedPlaybackState());
		TSharedPtr<ISequencer> SequencerForBaking = InSequencer;
		UE::Sequencer::FSequencerBakingSetupRestore BakingSetupRestore(SequencerForBaking);
		InSequencer->EnterSilentMode();
		ON_SCOPE_EXIT{ InSequencer->ExitSilentMode(); };

		bool bFirstFrame = true;
		for (const FFrameNumber& Frame : SortedFrames)
		{
			const TMap<FName, EControlRigContextChannelToKey>& ControlMasks = Frames->FindChecked(Frame);
			UE::AIE::FEvalHelpers::EvaluateControlRigAtFrame(InSequencer.Get(), InControlRig, Frame, /*bDoubleEvaluate*/bFirstFrame);
			bFirstFrame = false;

			const int32 EntryIndex = AddEntry(Frame);
			if (bUseAll)
			{
				SaveEntryPose(EntryIndex, InControlRig, /*bUseAll*/true);
			}
			else
			{
				TSet<FName> KeyedControls;
				ControlMasks.GetKeys(KeyedControls);
				SaveEntryPose(EntryIndex, InControlRig, KeyedControls);
			}
			if (Entries[EntryIndex].Pose.CopyOfControls.Num() == 0)
			{
				Entries.RemoveAt(EntryIndex);
				continue;
			}

			//keyed controls keep their selected channels; the other controls of a whole save key every channel
			for (const FName& ControlName : Entries[EntryIndex].Pose.GetControlNames())
			{
				const EControlRigContextChannelToKey* KeyedMask = ControlMasks.Find(ControlName);
				SetEntryChannelMask(EntryIndex, ControlName, KeyedMask ? *KeyedMask : EControlRigContextChannelToKey::AllTransform);
			}
		}
	}

	//sampling never moved the playhead; refresh the rig at the current time
	InSequencer->ForceEvaluate();
}

void FControlRigPoseController::PasteEntriesFromCurrentTime(UControlRig* InControlRig, const TSharedPtr<ISequencer>& InSequencer, bool bDoMirror, const TSet<FName>* InSelectedControls)
{
	if (!InControlRig || !InSequencer.IsValid() || !HasFramedEntries())
	{
		return;
	}

	const FFrameRate TickResolution = InSequencer->GetFocusedTickResolution();
	const FFrameNumber CurrentFrame = InSequencer->GetLocalTime().Time.FrameNumber;
	FFrameNumber EarliestFrame = Entries[0].Frame.GetValue();
	TArray<FName> SavedControls;
	for (const FControlRigPoseAtFrame& Entry : Entries)
	{
		if (Entry.Frame.IsSet() && Entry.Frame.GetValue() < EarliestFrame)
		{
			EarliestFrame = Entry.Frame.GetValue();
		}
		for (const FName& Name : Entry.Pose.GetControlNames())
		{
			SavedControls.AddUnique(Name);
		}
	}

	//saved control -> the control it pastes onto (its mirror counterpart when mirroring)
	TMap<FName, FName> TargetNames;
	if (bDoMirror)
	{
		BuildMirrorNameMap(InControlRig, SavedControls, TargetNames);
	}

	{
		//suppress per-frame broadcasts, gizmo/pose refresh and spawnable churn while writing many frames, as MirrorControlsOnKeys does
		FControlRigEditMode::FTurnOffPosePoseUpdate TurnOffPoseUpdate;
		FAllSpawnableRestoreState SpawnableRestoreState(InSequencer->GetSharedPlaybackState());
		TSharedPtr<ISequencer> SequencerForBaking = InSequencer;
		UE::Sequencer::FSequencerBakingSetupRestore BakingSetupRestore(SequencerForBaking);
		InSequencer->EnterSilentMode();
		ON_SCOPE_EXIT{ InSequencer->ExitSilentMode(); };

		bool bFirstFrame = true;
		for (const FControlRigPoseAtFrame& Entry : Entries)
		{
			if (!Entry.Frame.IsSet())
			{
				continue;
			}

			//the entry retargeted to its offset frame, keying only the recorded channels of the controls the paste targets
			FControlRigPoseAtFrame DestEntry;
			DestEntry.Frame = CurrentFrame + (Entry.Frame.GetValue() - EarliestFrame);
			for (const TPair<FName, EControlRigContextChannelToKey>& ControlMask : Entry.ChannelMask)
			{
				const FName TargetName = bDoMirror ? TargetNames.FindRef(ControlMask.Key) : ControlMask.Key;
				const bool bIsTarget = InSelectedControls
					? (InSelectedControls->IsEmpty() || InSelectedControls->Contains(TargetName))
					: InControlRig->IsControlSelected(TargetName);
				if (TargetName != NAME_None && bIsTarget)
				{
					DestEntry.ChannelMask.FindOrAdd(TargetName, EControlRigContextChannelToKey::None) |= ControlMask.Value;
				}
			}
			if (DestEntry.ChannelMask.IsEmpty())
			{
				continue;
			}
			DestEntry.Pose = Entry.Pose;

			//evaluate the rig at the destination frame, then paste and key the entry there
			UE::AIE::FEvalHelpers::EvaluateControlRigAtFrame(InSequencer.Get(), InControlRig, DestEntry.Frame.GetValue(), /*bDoubleEvaluate*/bFirstFrame);
			bFirstFrame = false;
			PasteEntry(DestEntry, InControlRig, /*bDoKey*/true, bDoMirror, TickResolution, nullptr, /*bSetupUndo*/true);
		}
	}

	//sampling never moved the playhead; refresh the rig at the current time
	InSequencer->ForceEvaluate();
}

int32 FControlRigPoseController::AddEntry(const TOptional<FFrameNumber>& InFrame)
{
	const int32 EntryIndex = Entries.AddDefaulted();
	Entries[EntryIndex].Frame = InFrame;
	return EntryIndex;
}

void FControlRigPoseController::SaveEntryPose(int32 EntryIndex, UControlRig* InControlRig, bool bUseAll, bool bSaveValues)
{
	if (!InControlRig || !Entries.IsValidIndex(EntryIndex))
	{
		return;
	}
	Entries[EntryIndex].Pose.SavePose(InControlRig, bUseAll, bSaveValues);
}

void FControlRigPoseController::SaveEntryPose(int32 EntryIndex, UControlRig* InControlRig, const TSet<FName>& InControlNames, bool bSaveValues)
{
	if (!InControlRig || !Entries.IsValidIndex(EntryIndex))
	{
		return;
	}
	Entries[EntryIndex].Pose.SavePose(InControlRig, InControlNames, bSaveValues);
}

void FControlRigPoseController::SetEntryChannelMask(int32 EntryIndex, const FName& ControlName, EControlRigContextChannelToKey Mask)
{
	if (!Entries.IsValidIndex(EntryIndex))
	{
		return;
	}
	EControlRigContextChannelToKey& Existing = Entries[EntryIndex].ChannelMask.FindOrAdd(ControlName, EControlRigContextChannelToKey::None);
	Existing |= Mask;
}

void FControlRigPoseController::PasteAllEntries(UControlRig* InControlRig, bool bDoKey, bool bDoMirror, bool bDoAdditive, FFrameRate InTickResolution, const TSet<FName>* InSelectedControls,
	bool bSetupUndo)
{
	if (!InControlRig)
	{
		return;
	}

	for (FControlRigPoseAtFrame& Entry : Entries)
	{
		if (bDoAdditive == false)
		{
			PasteEntry(Entry, InControlRig, bDoKey, bDoMirror, InTickResolution, InSelectedControls, bSetupUndo);
		}
		else
		{
			//paste-mode additive: blend the stored pose on top of the current pose, as UControlRigPoseAsset does
			FControlRigControlPose TempPose;
			TempPose.SavePose(InControlRig, true);
			Entry.Pose.BlendWithInitialPoses(TempPose, InControlRig, bDoKey, bDoMirror, 1.0f, bDoAdditive);
			InControlRig->Evaluate_AnyThread();
			Entry.Pose.BlendWithInitialPoses(TempPose, InControlRig, bDoKey, bDoMirror, 1.0f, bDoAdditive);
		}
	}
}

void FControlRigPoseController::BuildMirrorNameMap(UControlRig* InControlRig, const TArray<FName>& InNames, TMap<FName, FName>& OutMirrorNames)
{
	OutMirrorNames.Reset();
	if (!InControlRig)
	{
		return;
	}
	FControlRigControlPose TempPose;
	TempPose.SavePose(InControlRig, true, false /*bSaveValues*/);
	for (const FName& Name : InNames)
	{
		FRigControlCopy* CopyRigControl = MirrorTable.GetControl(InControlRig, TempPose, Name, true /*bDoMirror*/);
		OutMirrorNames.Add(Name, CopyRigControl ? CopyRigControl->Name : Name);
	}
}

void FControlRigPoseController::PasteEntry(FControlRigPoseAtFrame& Entry, UControlRig* InControlRig, bool bDoKey, bool bDoMirror, FFrameRate InTickResolution, const TSet<FName>* InSelectedControls,
	bool bSetupUndo)
{
	//fast path for mirror-on-keys entries (a channel mask + a real key time + a live track editor): apply the pose
	//with keying suppressed, then key the whole frame in one batched pass instead of per-control - see PasteEntryBatched
	if (bDoKey && Entry.ChannelMask.Num() > 0 && Entry.Frame.IsSet() && FControlRigParameterTrackEditor::CurrentEditor != nullptr)
	{
		PasteEntryBatched(Entry, InControlRig, bDoMirror, InTickResolution, bSetupUndo);
		return;
	}

	FControlRigPastePoseContext PasteContext;
	PasteContext.SharedMirrorTable = &MirrorTable;
	PasteContext.bSetupUndo = bSetupUndo;
	if (Entry.ChannelMask.Num() > 0)
	{
		PasteContext.ChannelMask = &Entry.ChannelMask;
	}
	else
	{
		PasteContext.SelectedControls = InSelectedControls;
	}
	//only entries with a frame key at a specific time; the caller supplies the tick resolution in that case
	if (Entry.Frame.IsSet())
	{
		PasteContext.LocalTimeSeconds = (float)InTickResolution.AsSeconds(FFrameTime(Entry.Frame.GetValue()));
	}

	//paste twice with an evaluate between, as FControlRigControlPose::PastePose does, so dependent controls resolve
	Entry.Pose.PastePoseInternal(InControlRig, bDoKey, bDoMirror, Entry.Pose.CopyOfControls, PasteContext);
	InControlRig->Evaluate_AnyThread();
	Entry.Pose.PastePoseInternal(InControlRig, bDoKey, bDoMirror, Entry.Pose.CopyOfControls, PasteContext);
}

void FControlRigPoseController::PasteEntryBatched(FControlRigPoseAtFrame& Entry, UControlRig* InControlRig, bool bDoMirror, FFrameRate InTickResolution, bool bSetupUndo)
{
	URigHierarchy* Hierarchy = InControlRig->GetHierarchy();
	if (!Hierarchy)
	{
		return;
	}

	//a non-mirror paste, or a mirror paste onto a control in a non-default space, pastes twice with a solve in between
	bool bHasSpaceSwitchedTarget = false;
	for (const TPair<FName, EControlRigContextChannelToKey>& ControlPair : Entry.ChannelMask)
	{
		const FRigElementKey Key(ControlPair.Key, ERigElementType::Control);
		if (Hierarchy->GetActiveParent(Key) != Hierarchy->GetDefaultParentKey())
		{
			bHasSpaceSwitchedTarget = true;
			break;
		}
	}

	//apply the mirrored pose with keying suppressed (no per-control auto-key fan-out, no additive per-control solve)
	FControlRigPastePoseContext PasteContext;
	PasteContext.SharedMirrorTable = &MirrorTable;
	PasteContext.ChannelMask = &Entry.ChannelMask;
	PasteContext.bSuppressAutoKey = true;
	PasteContext.bSetupUndo = bSetupUndo;
	if (Entry.Frame.IsSet())
	{
		PasteContext.LocalTimeSeconds = (float)InTickResolution.AsSeconds(FFrameTime(Entry.Frame.GetValue()));
	}

	Entry.Pose.PastePoseInternal(InControlRig, /*bDoKey*/false, bDoMirror, Entry.Pose.CopyOfControls, PasteContext);
	if (bHasSpaceSwitchedTarget || !bDoMirror)
	{
		InControlRig->Evaluate_AnyThread();
		Entry.Pose.PastePoseInternal(InControlRig, /*bDoKey*/false, bDoMirror, Entry.Pose.CopyOfControls, PasteContext);
	}

	//additive rigs only apply stored control values during a solve; ensure current values reflect the pose before keying
	if (InControlRig->IsAdditive())
	{
		InControlRig->Evaluate_AnyThread();
	}

	UObject* BoundObject = nullptr;
	if (const TSharedPtr<IControlRigObjectBinding> Binding = InControlRig->GetObjectBinding())
	{
		BoundObject = Binding->GetBoundObject();
	}
	if (!BoundObject)
	{
		return;
	}

	const FName RigName(*InControlRig->GetName());
	const float LocalTimeSeconds = Entry.Frame.IsSet() ? (float)InTickResolution.AsSeconds(FFrameTime(Entry.Frame.GetValue())) : FLT_MAX;

	//key the whole frame in one batched pass: group targets by channel mask (the batch API keys one mask per call),
	//then one AddControlKeys call per group - one Modify() per section and a single hierarchy walk, vs a walk per control
	TMap<uint32, TArray<FControlRigKeyAddParams>> ParamsByMask;
	for (const TPair<FName, EControlRigContextChannelToKey>& ControlPair : Entry.ChannelMask)
	{
		if (FRigControlElement* ControlElement = InControlRig->FindControl(ControlPair.Key))
		{
			FControlRigKeyAddParams Param;
			Param.RigControlName = ControlPair.Key;
			Param.ControlElement = ControlElement;
			ParamsByMask.FindOrAdd((uint32)ControlPair.Value).Add(Param);
		}
	}

	for (TPair<uint32, TArray<FControlRigKeyAddParams>>& MaskGroup : ParamsByMask)
	{
		FControlRigParameterTrackEditor::CurrentEditor->AddControlKeys(BoundObject, InControlRig, RigName,
			MaskGroup.Value, (EControlRigContextChannelToKey)MaskGroup.Key, ESequencerKeyMode::ManualKeyForced, LocalTimeSeconds);
	}
}

void FControlRigPoseController::MirrorControls(const TArray<UControlRig*>& InAllControlRigs, const TArray<UControlRig*>& InSelectedControlRigs, const TSharedPtr<ISequencer>& InSequencer,
	bool bMirrorUnselected, bool bMirrorOnKeys, bool bAtCurrentTime, bool bCopyTangents, bool bFlipTangents)
{
	FControlRigSelectedKeysResult Keys;
	if (bMirrorOnKeys && InSequencer.IsValid() && InAllControlRigs.Num() > 0)
	{
		Keys = FControlRigSelectedKeys::Gather(InSequencer, InAllControlRigs);
	}

	const bool bHasKeys = Keys.HasAnyKeys();
	if (!bHasKeys && InSelectedControlRigs.Num() == 0)
	{
		return;
	}

	const FText TransactionText = bMirrorUnselected
		? LOCTEXT("MirrorUnselectedControls", "Mirror Unselected Controls")
		: LOCTEXT("MirrorSelectedControls", "Mirror Selected Controls");
	FScopedTransaction ScopedTransaction(TransactionText, !GIsTransacting);

	//mirrors a single rig's current pose (the legacy behavior); used for rigs that have selected controls but no selected keys
	auto MirrorCurrentPose = [bMirrorUnselected](UControlRig* ControlRig)
	{
		if (!ControlRig)
		{
			return;
		}
		FControlRigPoseController Controller;
		if (!bMirrorUnselected)
		{
			Controller.SavePose(ControlRig, /*bUseAll*/true);
			Controller.PastePose(ControlRig, /*bDoKey*/false, /*bDoMirror*/true);
		}
		else
		{
			Controller.SavePose(ControlRig, /*bUseAll*/false);
			Controller.SelectControls(ControlRig, /*bDoMirror*/true); //select mirrored controls
			Controller.PastePose(ControlRig, /*bDoKey*/false, /*bDoMirror*/true); //paste it
			Controller.SelectControls(ControlRig, /*bDoMirror*/false); //put selection back
		}
	};

	if (bHasKeys)
	{
		MirrorControlsOnKeys(InAllControlRigs, InSequencer, Keys, bMirrorUnselected, bAtCurrentTime, bCopyTangents, bFlipTangents);
	}

	//rigs that have selected controls but no selected keys still mirror their current pose, so a mixed selection
	//(some rigs keyed, others only control-selected) mirrors every rig rather than silently skipping the un-keyed ones
	for (UControlRig* ControlRig : InSelectedControlRigs)
	{
		if (ControlRig && !Keys.HasKeysForRig(ControlRig))
		{
			MirrorCurrentPose(ControlRig);
		}
	}
}

void FControlRigPoseController::MirrorControlsOnKeys(const TArray<UControlRig*>& InControlRigs, const TSharedPtr<ISequencer>& InSequencer,
	const FControlRigSelectedKeysResult& InKeys, bool bMirrorUnselected, bool bAtCurrentTime, bool bCopyTangents, bool bFlipTangents)
{
	if (!InSequencer.IsValid() || !InKeys.HasAnyKeys())
	{
		return;
	}

	const FFrameRate TickResolution = InSequencer->GetFocusedTickResolution();
	const FFrameNumber CurrentFrame = InSequencer->GetLocalTime().Time.FrameNumber;

	//keys are written via FRigControlModifiedContext::LocalTime (seconds stored as float); replicate the
	//track editor's seconds->frame rounding so the tangent pass looks the key up at exactly where it landed
	auto ResolveKeyFrame = [TickResolution](FFrameNumber InFrame) -> FFrameNumber
	{
		const float Seconds = (float)TickResolution.AsSeconds(FFrameTime(InFrame));
		return TickResolution.AsFrameTime((double)Seconds).RoundToFrame();
	};

	//for the "at current time" option, anchor the earliest selected key (across all rigs) to the current time
	FFrameNumber EarliestFrame;
	bool bEarliestSet = false;
	if (bAtCurrentTime)
	{
		for (const TPair<UControlRig*, TMap<FFrameNumber, TMap<FName, EControlRigContextChannelToKey>>>& RigPair : InKeys.RigToFrameToControlMask)
		{
			for (const TPair<FFrameNumber, TMap<FName, EControlRigContextChannelToKey>>& FramePair : RigPair.Value)
			{
				if (!bEarliestSet || FramePair.Key < EarliestFrame)
				{
					EarliestFrame = FramePair.Key;
					bEarliestSet = true;
				}
			}
		}
	}

	//tangent copying is a separate pass: capture before the paste (it may overwrite source keys), apply after
	FControlRigKeyTangentTransfer TangentTransfer;

	{
		//suppress per-frame broadcasts, path-tracer invalidation, gizmo/pose refresh ("flashing") and spawnable
		//churn while we sample many frames; these restore before the final ForceEvaluate below refreshes the UI
		FControlRigEditMode::FTurnOffPosePoseUpdate TurnOffPoseUpdate;
		FAllSpawnableRestoreState SpawnableRestoreState(InSequencer->GetSharedPlaybackState());
		TSharedPtr<ISequencer> SequencerForBaking = InSequencer;
		UE::Sequencer::FSequencerBakingSetupRestore BakingSetupRestore(SequencerForBaking);
		InSequencer->EnterSilentMode();
		ON_SCOPE_EXIT{ InSequencer->ExitSilentMode(); };

		for (UControlRig* ControlRig : InControlRigs)
		{
			if (!ControlRig)
			{
				continue;
			}
			const TMap<FFrameNumber, TMap<FName, EControlRigContextChannelToKey>>* Frames = InKeys.RigToFrameToControlMask.Find(ControlRig);
			if (!Frames || Frames->Num() == 0)
			{
				continue;
			}

			//gather all of the rig's parameter sections so tangent copying searches them (a selected key, and the
			//key the paste writes, can live in any section when layered/additive sections are used)
			TArray<UMovieSceneControlRigParameterSection*> RigSections;
			if (bCopyTangents)
			{
				if (UMovieSceneSequence* FocusedSequence = InSequencer->GetFocusedMovieSceneSequence())
				{
					if (UMovieSceneControlRigParameterTrack* Track = FControlRigSequencerHelpers::FindControlRigTrack(FocusedSequence, ControlRig))
					{
						for (UMovieSceneSection* SectionObject : Track->GetAllSections())
						{
							if (UMovieSceneControlRigParameterSection* ParameterSection = Cast<UMovieSceneControlRigParameterSection>(SectionObject))
							{
								RigSections.Add(ParameterSection);
							}
						}
					}
				}
			}

			FControlRigPoseController Controller;

			//gather the keyed controls and map each to its mirror counterpart; save only that set (keyed +
			//counterparts) instead of the whole rig - SavePose evaluates once per space-switched control, so
			//snapshotting only what we mirror is the dominant per-frame saving
			TSet<FName> KeyedControls;
			for (const TPair<FFrameNumber, TMap<FName, EControlRigContextChannelToKey>>& FramePair : *Frames)
			{
				for (const TPair<FName, EControlRigContextChannelToKey>& ControlPair : FramePair.Value)
				{
					KeyedControls.Add(ControlPair.Key);
				}
			}
			TMap<FName, FName> MirrorNames;
			Controller.BuildMirrorNameMap(ControlRig, KeyedControls.Array(), MirrorNames);

			//the paste needs both the target controls and the counterparts it reads values from
			TSet<FName> ControlsToSave = KeyedControls;
			for (const TPair<FName, FName>& NamePair : MirrorNames)
			{
				ControlsToSave.Add(NamePair.Value);
			}

			bool bFirstFrame = true;
			for (const TPair<FFrameNumber, TMap<FName, EControlRigContextChannelToKey>>& FramePair : *Frames)
			{
				const FFrameNumber SourceFrame = FramePair.Key;
				//where the mirrored key is written: the original key time, or offset from the current time
				const FFrameNumber DestFrame = (bAtCurrentTime && bEarliestSet) ? (CurrentFrame + (SourceFrame - EarliestFrame)) : SourceFrame;

				//evaluate the rig at the original key time (lightweight; no playhead move) so the captured pose is the pose at that key
				UE::AIE::FEvalHelpers::EvaluateControlRigAtFrame(InSequencer.Get(), ControlRig, SourceFrame, /*bDoubleEvaluate*/bFirstFrame);
				bFirstFrame = false;

				const int32 EntryIndex = Controller.AddEntry(DestFrame);
				Controller.SaveEntryPose(EntryIndex, ControlRig, ControlsToSave);
				for (const TPair<FName, EControlRigContextChannelToKey>& ControlPair : FramePair.Value)
				{
					const FName TargetControl = bMirrorUnselected ? MirrorNames.FindRef(ControlPair.Key) : ControlPair.Key;
					if (TargetControl != NAME_None)
					{
						Controller.SetEntryChannelMask(EntryIndex, TargetControl, ControlPair.Value);
						if (bCopyTangents && RigSections.Num() > 0)
						{
							TangentTransfer.CaptureSource(ControlRig, RigSections, ControlPair.Key, SourceFrame, TargetControl, ResolveKeyFrame(DestFrame), ControlPair.Value);
						}
					}
				}
			}

			Controller.PasteAllEntries(ControlRig, /*bDoKey*/true, /*bDoMirror*/true, /*bDoAdditive*/false, TickResolution);
		}

		//apply the copied tangents to the freshly created mirrored keys
		if (bCopyTangents)
		{
			TangentTransfer.ApplyToDest(bFlipTangents);
		}
	}

	//the playhead never moved (we sampled via EvaluateControlRigAtFrame, not the playhead); refresh the rig at
	//the user's current time now that the suppression scopes have been restored
	InSequencer->ForceEvaluate();
}

#undef LOCTEXT_NAMESPACE
