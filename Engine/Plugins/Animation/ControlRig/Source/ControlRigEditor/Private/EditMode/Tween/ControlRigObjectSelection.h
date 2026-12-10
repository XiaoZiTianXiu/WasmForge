// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "HAL/Platform.h"
#include "Misc/FrameNumber.h"
#include "Templates/SharedPointerFwd.h"

class FControlRigEditMode;
class ISequencer;
class UControlRig;
class UMovieSceneSection;
struct FKeyHandle;
struct FMovieSceneDoubleChannel;
struct FMovieSceneFloatChannel;

namespace UE::ControlRigEditor
{
/** Key bounds and their values used to blend with Controls and Actor float channels */
struct FChannelKeyBounds
{
	FChannelKeyBounds()
		: bValid(false), bExtrapolatable(false), FloatChannel(nullptr), DoubleChannel(nullptr)
		, PreviousIndex(INDEX_NONE), NextIndex(INDEX_NONE), PrevPrevIndex(INDEX_NONE), NextNextIndex(INDEX_NONE)
		, PreviousFrame(0), NextFrame(0), CurrentFrame(0), PrevPrevFrame(0), NextNextFrame(0)
		, PreviousValue(0.0), NextValue(0.0), CurrentValue(0.0), PrevPrevValue(0.0), NextNextValue(0.0)
	{}

	bool bValid;
	// True when scrub is outside the keyed range but there are at least 2 keys on one side, enough to define a slope.
	// Mutually exclusive with bValid in practice (bValid only fires when scrub is between keys).
	bool bExtrapolatable;
	FMovieSceneFloatChannel* FloatChannel;
	FMovieSceneDoubleChannel* DoubleChannel;
	int32 PreviousIndex;
	int32 NextIndex;
	// Indices for the second key on each side; INDEX_NONE when there isn't one. Used by trajectory-style blends that need a slope.
	int32 PrevPrevIndex;
	int32 NextNextIndex;
	FFrameNumber PreviousFrame;
	FFrameNumber NextFrame;
	FFrameNumber CurrentFrame;
	FFrameNumber PrevPrevFrame;
	FFrameNumber NextNextFrame;
	double PreviousValue;
	double NextValue;
	double CurrentValue;
	double PrevPrevValue;
	double NextNextValue;
};

/** Contains the selection state for a set of Control Rig Controls to blend with the anim slider */
struct FControlRigObjectSelection
{
	//set of possible float channels
	struct FObjectChannels
	{
		FObjectChannels() : Section(nullptr) {};
		TArray<FChannelKeyBounds>  KeyBounds;
		UMovieSceneSection* Section;
	};

	bool Setup(const TWeakPtr<ISequencer>& InSequencer, const TWeakPtr<FControlRigEditMode>& InEditMode);
	bool Setup(const TArray<UControlRig*>& SelectedControlRigs, const TWeakPtr<ISequencer>& InSequencer);

	TArray<FObjectChannels>  ChannelsArray;

	/**
	 * Channels whose scrub frame is outside the keyed range (before the first key or after the last key) and
	 * therefore aren't captured by the regular ChannelsArray (which requires keys to bracket the scrub frame).
	 *
	 * For each entry, FChannelKeyBounds populates PrevPrev / Prev (when scrub is after the last key) OR
	 * Next / NextNext (when scrub is before the first key), but bValid stays false because the standard
	 * Prev/Next bracket isn't available. Tween functions that opt into TweeningUtilsEditor::SupportsExtrapolation
	 * iterate over this list separately to insert a key at the scrub time using the surrounding keys as a slope reference.
	 */
	TArray<FObjectChannels>  ExtrapolationChannelsArray;

private:

	// Either float or double will be non-null
	void SetupChannel(
		FFrameNumber CurrentFrame, TArray<FFrameNumber>& KeyTimes, TArray<FKeyHandle>& Handles,
		FMovieSceneFloatChannel* FloatChannel, FMovieSceneDoubleChannel* DoubleChannel, FChannelKeyBounds& KeyBounds
		);

	TArray<UControlRig*> GetControlRigs(const TWeakPtr<FControlRigEditMode>& InEditMode);
};
}
