// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

/**
* Copies key tangent information from selected source keys onto the mirrored destination keys, as a pass that
* is separate from the value/key paste. Capture the source tangents before pasting (a source key may be
* overwritten in place when mirroring onto itself), then apply them to the destination keys afterwards. Only
* the tangent data (interp mode, tangent mode and tangents) is copied; the mirrored value set by the paste is
* left untouched.
*/

#include "CoreMinimal.h"
#include "Misc/FrameNumber.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Rigs/RigHierarchyDefines.h"
#include "UObject/WeakObjectPtr.h"

#define UE_API CONTROLRIGEDITOR_API

class UControlRig;
class UMovieSceneControlRigParameterSection;

class FControlRigKeyTangentTransfer
{
public:
	/**
	* Captures the source key's tangents (call before pasting). InSections are all of the rig's Control Rig
	* parameter sections; a selected key may live in any of them (layered/additive), so they are searched rather
	* than assuming a single section. InChannels selects which of the control's channels to capture; the captured
	* tangents are remembered against the destination control/frame.
	*/
	UE_API void CaptureSource(UControlRig* InControlRig, const TArray<UMovieSceneControlRigParameterSection*>& InSections,
		const FName& InSourceControl, FFrameNumber InSourceFrame,
		const FName& InDestControl, FFrameNumber InDestFrame, EControlRigContextChannelToKey InChannels);

	/**
	* Applies the captured tangents to the destination keys (call after pasting created them). The rig's sections
	* are searched for the destination key (the paste writes into whichever section keys the rig). When
	* bFlipMirroredTangents is true, tangent slopes on channels whose values the mirror negates are flipped so the
	* tangent shape follows the mirrored motion.
	*/
	UE_API void ApplyToDest(bool bFlipMirroredTangents);

	bool HasAny() const { return Captured.Num() > 0; }

private:
	struct FCapturedTangent
	{
		TWeakObjectPtr<UControlRig> ControlRig;
		FName DestControl = NAME_None;
		FFrameNumber DestFrame;
		int32 ChannelIndex = INDEX_NONE;
		ERigControlType ControlType = ERigControlType::Transform;
		FMovieSceneFloatValue SourceValue;
	};

	/** The parameter sections that were passed in per rig; searched (not assumed to be one) when applying tangents. */
	TMap<TWeakObjectPtr<UControlRig>, TArray<TWeakObjectPtr<UMovieSceneControlRigParameterSection>>> RigSections;
	TArray<FCapturedTangent> Captured;
};

#undef UE_API
