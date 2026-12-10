// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

/**
* Gathers the Control Rig controls/channels that have selected keys, for mirroring (or other tools) that want
* to act on selected keys rather than the current pose. Curve Editor selection takes precedence; if the Curve
* Editor has no relevant selected keys, the Sequencer key selection is used instead.
*/

#include "CoreMinimal.h"
#include "Misc/FrameNumber.h"
#include "Rigs/RigHierarchyDefines.h"

#define UE_API CONTROLRIGEDITOR_API

class ISequencer;
class UControlRig;
class UMovieSceneControlRigParameterSection;
struct FMovieSceneChannel;

/** The result of gathering selected keys: per rig, per frame, the channels selected on each control. */
struct FControlRigSelectedKeysResult
{
	/** ControlRig -> (Frame -> (ControlName -> channels with a selected key at that frame)). */
	TMap<UControlRig*, TMap<FFrameNumber, TMap<FName, EControlRigContextChannelToKey>>> RigToFrameToControlMask;

	/** True when the keys were taken from the Curve Editor (which has precedence over the Sequencer). */
	bool bFromCurveEditor = false;

	/** True if any rig has at least one selected key. */
	UE_API bool HasAnyKeys() const;

	/** True if the given rig has at least one selected key. */
	UE_API bool HasKeysForRig(UControlRig* InControlRig) const;
};

class FControlRigSelectedKeys
{
public:
	/**
	* Gathers selected keys for the given rigs. Curve Editor selection wins; only when it yields no relevant keys
	* is the Sequencer key selection used.
	*/
	static UE_API FControlRigSelectedKeysResult Gather(const TSharedPtr<ISequencer>& InSequencer, const TArray<UControlRig*>& InControlRigs);

	/** Returns true and fills OutResult if the Curve Editor has selected keys for any of the rigs. */
	static UE_API bool GatherFromCurveEditor(const TSharedPtr<ISequencer>& InSequencer, const TArray<UControlRig*>& InControlRigs, FControlRigSelectedKeysResult& OutResult);

	/** Returns true and fills OutResult if the Sequencer has selected keys for any of the rigs. */
	static UE_API bool GatherFromSequencer(const TSharedPtr<ISequencer>& InSequencer, const TArray<UControlRig*>& InControlRigs, FControlRigSelectedKeysResult& OutResult);

	/** Maps a control's float-channel index (in TX,TY,TZ,RX,RY,RZ,SX,SY,SZ order) to its EControlRigContextChannelToKey bit. */
	static UE_API EControlRigContextChannelToKey ChannelBitForFloatIndex(ERigControlType ControlType, int32 LocalChannelIndex);
};

#undef UE_API
