// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

/**
* Editor-only helper that saves, selects and pastes one or many Control Rig poses.
*/

#include "CoreMinimal.h"
#include "Misc/FrameRate.h"
#include "Misc/Optional.h"
#include "Tools/ControlRigPose.h"
#include "Tools/ControlRigPoseMirrorTable.h"
#include "Rigs/RigHierarchyDefines.h"

#define UE_API CONTROLRIGEDITOR_API

class UControlRig;
class ISequencer;
struct FControlRigSelectedKeysResult;

/** One stored pose together with the frame it is keyed at and the per-control channels to key. */
struct FControlRigPoseAtFrame
{
	/** The captured pose. */
	FControlRigControlPose Pose;

	/** Frame to write keys at. Unset means "use the current time" (no specific key time). */
	TOptional<FFrameNumber> Frame;

	/** Per-control channels to key. Empty means key all transform channels for every pasted control. */
	TMap<FName, EControlRigContextChannelToKey> ChannelMask;
};

/**
* Saves, selects and pastes Control Rig poses, single or multiple. A single pose is just an array with one
* entry. Multiple entries let callers mirror/paste different poses at different times (e.g. on selected keys),
* keying only the channels each entry asks for. The same mirror table is shared across the whole operation.
*
* This lives in the editor module so the Control Rig edit mode (and other editor tools) can save/paste poses
* without allocating a transient UControlRigPoseAsset. The runtime UControlRigPoseAsset is unaffected.
*/
class FControlRigPoseController
{
public:
	/**
	* Mirrors a set of control rigs. When bMirrorOnKeys is on and there are selected keys (Curve Editor first,
	* otherwise Sequencer), each selected key time is mirrored, keying only the channels with selected keys;
	* otherwise the current pose of the rigs that have selected controls is mirrored. bMirrorUnselected mirrors the
	* selected controls onto their (originally unselected) mirror counterparts. bAtCurrentTime offsets the mirrored
	* keys from the current time; bCopyTangents copies the source key tangents; bFlipTangents flips them per mirror.
	*/
	static UE_API void MirrorControls(const TArray<UControlRig*>& InAllControlRigs, const TArray<UControlRig*>& InSelectedControlRigs, const TSharedPtr<ISequencer>& InSequencer,
		bool bMirrorUnselected, bool bMirrorOnKeys, bool bAtCurrentTime, bool bCopyTangents, bool bFlipTangents);

	/**
	* Mirrors an already gathered set of selected keys, writing a mirrored key per key time. This is the keyed half of
	* MirrorControls, split out so callers that gather their own key set (e.g. the Blend To Mirror tween, which mirrors
	* the same keys repeatedly while the slider moves) can reuse it. Unlike MirrorControls this opens no transaction -
	* the caller owns that - and it does not touch rigs that are absent from InKeys.
	*/
	static UE_API void MirrorControlsOnKeys(const TArray<UControlRig*>& InControlRigs, const TSharedPtr<ISequencer>& InSequencer,
		const FControlRigSelectedKeysResult& InKeys, bool bMirrorUnselected, bool bAtCurrentTime, bool bCopyTangents, bool bFlipTangents);

	/** Clears all stored entries (the shared mirror table is kept; it is just a lookup cache). */
	UE_API void Reset();

	int32 NumEntries() const { return Entries.Num(); }

	/** True when a pose is stored at the given index and it captured at least one control (i.e. there is something to paste). */
	bool HasPose(int32 InIndex = 0) const { return Entries.IsValidIndex(InIndex) && Entries[InIndex].Pose.CopyOfControls.Num() > 0; }

	//~ Single-entry convenience. These reproduce the classic UControlRigPoseAsset behavior: all transform
	//~ channels, keyed at the current time.

	/** Replaces all entries with a single pose captured from the rig. */
	UE_API void SavePose(UControlRig* InControlRig, bool bUseAll, bool bSaveValues = true);

	/**
	* Pastes every stored entry. bDoAdditive blends the pose onto the current pose (paste mode), as on the asset.
	* InSelectedControls overrides which controls paste (see FControlRigPastePoseContext::SelectedControls): null keeps
	* the legacy "currently selected controls" rule, an empty set pastes the whole pose, a non-empty set only its controls.
	* Honored on the non-additive paste path only; the additive blend keeps the rig's current control selection.
	*/
	UE_API void PastePose(UControlRig* InControlRig, bool bDoKey, bool bDoMirror, bool bDoAdditive = false, const TSet<FName>* InSelectedControls = nullptr);

	/** Selects the controls of every entry (optionally their mirror counterparts). */
	UE_API void SelectControls(UControlRig* InControlRig, bool bDoMirror = false, bool bClearSelection = true);

	//~ Selected-keys poses: one entry per selected key frame, pasted relative to the current time.

	/**
	* Replaces all entries with one pose per frame of the rig's selected keys, recording each frame's selected channels.
	* bUseAll saves every control at each frame (controls without a selected key there key every channel); otherwise
	* only the controls with selected keys at that frame.
	*/
	UE_API void SavePoseOnKeys(UControlRig* InControlRig, const TSharedPtr<ISequencer>& InSequencer, const FControlRigSelectedKeysResult& InKeys, bool bUseAll);

	/** True when the entries were saved from selected keys (each entry has a frame). */
	bool HasFramedEntries() const { return Entries.Num() > 0 && Entries[0].Frame.IsSet(); }

	/**
	* Keys every framed entry relative to the current time: the earliest entry lands on the current frame and the rest
	* keep their spacing. Each entry keys only its recorded channels, on the controls InSelectedControls allows (same
	* rule as PastePose); with bDoMirror the channels go onto the mirror counterparts.
	*/
	UE_API void PasteEntriesFromCurrentTime(UControlRig* InControlRig, const TSharedPtr<ISequencer>& InSequencer, bool bDoMirror, const TSet<FName>* InSelectedControls = nullptr);

	//~ Multi-entry, time and channel aware.

	/** Adds an empty entry for the given frame (unset frame == current time) and returns its index. */
	UE_API int32 AddEntry(const TOptional<FFrameNumber>& InFrame);

	/** Captures the rig's current pose into the given entry. */
	UE_API void SaveEntryPose(int32 EntryIndex, UControlRig* InControlRig, bool bUseAll, bool bSaveValues = true);

	/** Captures only the named controls into the given entry (cheaper than bUseAll for a mirrored subset). */
	UE_API void SaveEntryPose(int32 EntryIndex, UControlRig* InControlRig, const TSet<FName>& InControlNames, bool bSaveValues = true);

	/** Adds the channels to key for a control in the given entry (combined with any already set). */
	UE_API void SetEntryChannelMask(int32 EntryIndex, const FName& ControlName, EControlRigContextChannelToKey Mask);

	/**
	* Pastes every entry. When an entry has a frame and InTickResolution is valid, its keys are written at that
	* time; otherwise they go to the current time. When an entry has a channel mask, only those controls/channels
	* are pasted and keyed. bSetupUndo sets the control values with undo (the hierarchy's transform undo stack).
	*/
	UE_API void PasteAllEntries(UControlRig* InControlRig, bool bDoKey, bool bDoMirror, bool bDoAdditive = false, FFrameRate InTickResolution = FFrameRate(), const TSet<FName>* InSelectedControls = nullptr,
		bool bSetupUndo = false);

	/** Maps each name to its mirror counterpart (or itself when no match), using the shared mirror table. */
	UE_API void BuildMirrorNameMap(UControlRig* InControlRig, const TArray<FName>& InNames, TMap<FName, FName>& OutMirrorNames);

private:
	void PasteEntry(FControlRigPoseAtFrame& Entry, UControlRig* InControlRig, bool bDoKey, bool bDoMirror, FFrameRate InTickResolution, const TSet<FName>* InSelectedControls = nullptr,
		bool bSetupUndo = false);
	//fast path used when keying at specific times with a live track editor: applies the pose with keying suppressed
	//then keys the whole frame in one batched pass (grouped by channel mask) instead of per-control
	void PasteEntryBatched(FControlRigPoseAtFrame& Entry, UControlRig* InControlRig, bool bDoMirror, FFrameRate InTickResolution, bool bSetupUndo = false);

	TArray<FControlRigPoseAtFrame> Entries;
	FControlRigPoseMirrorTable MirrorTable;
};

#undef UE_API
