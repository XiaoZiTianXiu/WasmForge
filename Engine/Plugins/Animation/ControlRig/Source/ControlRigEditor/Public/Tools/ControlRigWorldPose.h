// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "CoreTypes.h"
#include "Math/Transform.h"
#include "Misc/FrameNumber.h"
#include "Misc/Optional.h"
#include "Rigs/RigHierarchyDefines.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtrTemplates.h"

#define UE_API CONTROLRIGEDITOR_API

class UControlRig;
class ISequencer;
struct FControlRigSelectedKeysResult;

/** One control's saved state in a world pose. */
struct FControlRigWorldPoseControl
{
	/** Absolute world transform at save time. */
	FTransform World;

	/** Local transform at save time; restored when the control's nearest control ancestor is pasted too. */
	FTransform Local;

	/** Active parent at save time; a different active parent at paste time forces the world path. */
	FRigElementKey ActiveParent;

	/** Channels keyed when a selected-keys save is pasted: the selected channels, or all of them for a control without a selected key. */
	EControlRigContextChannelToKey ChannelMask = EControlRigContextChannelToKey::AllTransform;
};

/** A captured world-space pose: per control, its world and local transform at save time. */
struct FControlRigControlsWorldPose
{
	/** Control name -> its saved state. */
	TMap<FName, FControlRigWorldPoseControl> Controls;

	/** Selected key frame the pose was sampled at; unset for a current-time save. */
	TOptional<FFrameNumber> Frame;

	bool HasPose() const { return Controls.Num() > 0; }
	void Reset() { Controls.Reset(); Frame.Reset(); }
};

/** The control a relative world paste is relative to: pasted controls keep their saved offset from it at every pasted frame. */
struct FControlRigWorldPoseAnchor
{
	TWeakObjectPtr<UControlRig> ControlRig;
	FName ControlName;

	bool IsValid() const { return ControlRig.IsValid() && !ControlName.IsNone(); }
};

/**
* Editor helper that saves whole rigs' poses in true world space and pastes them onto selected controls, compensating
* for the bound (skeletal mesh) component's world transform - including its offset under the actor root and every
* attach parent above it - which may differ, or be animated, at paste time. Poses are stored per rig; a rig without
* its own saved pose pastes one from a saved rig of the same class, matched by control name.
* With Curve Editor (else Sequencer) keys selected, save stores one pose per selected key frame and paste keys those
* frames relative to the current time. A current-time save pastes onto the selected keys if any, else at the current time
* (keyed per auto-key).
*/
class FControlRigWorldPoseController
{
public:
	/**
	* Captures the world pose of every viewport control, replacing all stored poses. With selected keys on any of
	* InControlRigs, saves one pose per selected key frame of each rig with keys, recording the selected channels;
	* otherwise saves the current pose of each rig in InSelectedControlRigs.
	*/
	UE_API void SaveWholeWorldPose(const TArray<UControlRig*>& InControlRigs, const TArray<UControlRig*>& InSelectedControlRigs, const TSharedPtr<ISequencer>& InSequencer);

	/**
	* Applies the stored world pose onto each rig's selected controls, or every saved control with bPasteEntirePose.
	* A selected-keys save is keyed relative to the current time (the earliest saved frame lands on the current frame);
	* a current-time save goes onto the selected keys (Curve Editor/Sequencer) or, with none, the current time.
	*/
	UE_API void PasteSelectedWorldPose(const TArray<UControlRig*>& InControlRigs, const TSharedPtr<ISequencer>& InSequencer, bool bPasteEntirePose = false);

	/**
	* Same as PasteSelectedWorldPose, but each pasted control keeps its saved world offset from the anchor (FindRelativeAnchor),
	* read at every pasted frame. The anchor itself is not pasted.
	*/
	UE_API void PasteSelectedWorldPoseRelative(const TArray<UControlRig*>& InControlRigs, const TSharedPtr<ISequencer>& InSequencer);

	/** The anchor for a relative paste: the last selected control a world pose saves, from the last rig (in InControlRigs order) with one. */
	static UE_API FControlRigWorldPoseAnchor FindRelativeAnchor(const TArray<UControlRig*>& InControlRigs);

	/** True when any rig has a stored world pose. */
	UE_API bool HasPose() const;

	/** True when the stored poses were saved from selected keys (one per key frame) rather than as a single pose. */
	bool IsSavedOnKeys() const { return bSavedOnKeys; }

private:
	//captures the current world pose of each rig
	void SaveAtCurrentTime(const TArray<UControlRig*>& InControlRigs);
	//captures one world pose per selected key frame of each rig with selected keys
	void SaveOnKeys(const TArray<UControlRig*>& InControlRigs, const TSharedPtr<ISequencer>& InSequencer, const FControlRigSelectedKeysResult& InKeys);
	//dispatches to the paste below that fits the save and key selection; a non-null anchor makes it a relative paste
	void Paste(const TArray<UControlRig*>& InControlRigs, const TSharedPtr<ISequencer>& InSequencer, const FControlRigWorldPoseAnchor* InAnchor, bool bPasteEntirePose);
	//applies the stored world pose to each rig's selected controls (or all with bPasteEntirePose) at the current time, keyed per auto-key
	void PasteAtCurrentTime(const TArray<UControlRig*>& InControlRigs, const FControlRigWorldPoseAnchor* InAnchor, bool bPasteEntirePose);
	//writes the stored world pose at each selected key time, compensating for the bound component's per-frame world transform
	void PasteOnKeys(const TArray<UControlRig*>& InControlRigs, const TSharedPtr<ISequencer>& InSequencer, const FControlRigSelectedKeysResult& InKeys, const FControlRigWorldPoseAnchor* InAnchor);
	//keys the selected-keys poses onto each rig's selected controls (or all with bPasteEntirePose), offset so the earliest saved frame lands on the current frame
	void PasteFramesFromCurrentTime(const TArray<UControlRig*>& InControlRigs, const TSharedPtr<ISequencer>& InSequencer, const FControlRigWorldPoseAnchor* InAnchor,
		bool bPasteEntirePose);
	//the anchor's world transform in the saved pose sampled at InFrame (unset for a current-time save)
	TOptional<FTransform> FindAnchorSavedWorld(const FControlRigWorldPoseAnchor& InAnchor, const TOptional<FFrameNumber>& InFrame) const;

	/** Stored world poses per rig: one for a current-time save, one per selected key frame for a selected-keys save. */
	TMap<TWeakObjectPtr<UControlRig>, TArray<FControlRigControlsWorldPose>> StoredPoses;

	/** True when the stored poses were saved from selected keys. */
	bool bSavedOnKeys = false;
};

#undef UE_API
