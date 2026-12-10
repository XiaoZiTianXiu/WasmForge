// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CurveEditorTypes.h"
#include "Channels/MovieSceneChannelData.h"
#include "Channels/MovieSceneChannelHandle.h"
#include "Curves/RealCurve.h"
#include "EaseCurveToolUtils.h"
#include "MVVM/ViewModelPtr.h"
#include "Misc/Optional.h"
#include "EaseCurveKeySelection.generated.h"

class FCurveModel;
class ISequencer;
class UMovieSceneSection;
struct FEaseCurveTangents;
struct FKeyHandle;
struct FMovieSceneChannelHandle;

namespace UE::Sequencer
{
	class FChannelModel;
	class FSequencerSelection;
}

UENUM(meta = (PythonType))
enum class EEaseCurveToolError : uint8
{
	/** All selected keys are valid ease-able keys */
	None = 0,
	/** All selected keys are the last key of the channel and have no next key to ease to */
	LastKey = 1 << 1,
	/** All selected keys have the same values (easing would result in no change) */
	SameValues = 1 << 2,
	/** All selected keys are not weighted, broken, cubic tangents */
	NoWeightedBrokenCubicTangents = 1 << 3
};
ENUM_CLASS_FLAGS(EEaseCurveToolError)

/** Which of the two tangents between a selected key and the key after it an ease sets */
UENUM(meta = (PythonType))
enum class EEaseCurveToolOperation : uint8
{
	/** The leave tangent of the selected key and the arrive tangent of the key after it */
	InOut,
	/** Only the arrive tangent of the key after the selected key */
	In,
	/** Only the leave tangent of the selected key */
	Out
};

namespace UE::EaseCurveTool
{

/** Cached set of key handles for a channel */
struct FEaseCurveChannelKeyCache
{
	TObjectPtr<UMovieSceneSection> Section;
	/** The object the channel's data lives in, the section or a decoration of it, recorded before an ease writes the keys */
	TObjectPtr<UObject> OwningObject;
	FMovieSceneChannelHandle ChannelHandle;
	TMap<FKeyHandle, EEaseCurveToolError> KeyHandles;

	template <class InChannelHandleType, class InChannelValueType>
	TMovieSceneChannelData<InChannelValueType> GetChannelData()
	{
		const TMovieSceneChannelHandle<InChannelHandleType> Channel = ChannelHandle.Cast<InChannelHandleType>();
		return Channel.Get()->GetData();
	}
};

/** Represents a key selection, either Curve Editor (prioritized) or Sequencer, that can be operated on by the Ease Curve Tool */
struct FEaseCurveKeySelection
{
	/** Constructs an empty ease curve key selection */
	FEaseCurveKeySelection() {}
	/** Constructs an ease curve key selection from a sequencer key selection */
	FEaseCurveKeySelection(const TSharedPtr<ISequencer>& InSequencer);

	FEaseCurveTangents AverageTangents(const FFrameRate& InDisplayRate
		, const FFrameRate& InTickResolution
		, const bool bInAutoFlipTangents
		, const bool bInFirstOnly = false);

	void SetTangents(const FEaseCurveTangents& InTangents
		, const EEaseCurveToolOperation InOperation
		, const FFrameRate& InDisplayRate
		, const FFrameRate& InTickResolution
		, const bool bInAutoFlipTangents);

	/** @return True when at least one selected key was read, on any channel, so the selection is not empty */
	bool HasCachedKeysToEase() const;

	/** @return True when an ease writes at least one tangent: a selected float or double key with a key after it */
	bool CanEase();

	/** @return The sections holding the keys an ease reads or writes, each once, from the Curve Editor selection when it has any */
	TArray<UMovieSceneSection*> GetSections() const;

	/** @return True when a selected key sits on a float or double channel, the channels an ease can set */
	bool HasFloatOrDoubleKeys() const;

	/** @return True when every selected key's section still sits on a track of its movie scene, its channel still exists, and every
	 * selected float or double key is still in its channel */
	bool AreAllKeysLive() const;

	/** @return True when a key selected in the Curve Editor or the Sequencer was not read because its curve or channel is gone, so
	 * the keys held here are not the ones selected */
	bool HasUnresolvedKeys() const;

	/** @return True when a selected float or double key with a key after it starts a segment the channel evaluates without
	 * tangents: a constant key, or a linear one while Sequencer.LinearCubicInterpolation is off */
	bool HasSegmentWithoutTangents();

	/** @return The interpolation the channel plays between every selected float or double key and the key after it when they all
	 * play the same one, cubic when they differ, and unset when no such key is selected */
	TOptional<ERichCurveInterpMode> GetPlayedInterpMode();

	/** @return True when InTangents, scaled to each selected key as SetTangents scales them, fit the float tangents of every key InOperation writes */
	bool CanSetTangents(const FEaseCurveTangents& InTangents
		, const EEaseCurveToolOperation InOperation
		, const FFrameRate& InDisplayRate
		, const FFrameRate& InTickResolution
		, const bool bInAutoFlipTangents);

	/** @return The number of selected keys read, on any channel, from either the Curve Editor or Sequencer selection */
	int32 GetTotalSelectedKeys() const;

	/** @return True when the keys held here came from the Curve Editor selection rather than the Sequencer selection */
	bool IsCurveEditorSelection() const;

	/** @return The number of channels holding a selected key, from the Curve Editor selection when it has any and the Sequencer selection otherwise */
	int32 GetKeyChannelCount() const;

	/** @return Error code specifying why the key selection is not valid to be used by the Ease Curve Tool to perform operations on */
	EEaseCurveToolError GetSelectionError() const;

protected:
	using FProcessKeySignature = TFunctionRef<bool(const FKeyHandle& /*InKeyHandle*/
		, const FKeyHandle& /*InNextKeyHandle*/
		, const FMovieSceneChannelHandle& /*InChannelHandle*/
		, const TObjectPtr<UMovieSceneSection>& /*InSection*/)>;

	void SetSelectionError();

	EEaseCurveToolError FindErrorForKey(const FMovieSceneChannelHandle& InChannelHandle, const FKeyHandle& InKey);

	/** Records the object owning each selected channel for undo where that object is not the channel's section */
	void ModifyChannelOwners() const;

	template <class InChannelType, class InValueType>
	static EEaseCurveToolError FindErrorForKey_Internal(const FKeyHandle& InKeyHandle, const FMovieSceneChannelHandle& InChannelHandle)
	{
		EEaseCurveToolError OutError = EEaseCurveToolError::None;

		InChannelType* const Channel = static_cast<InChannelType*>(InChannelHandle.Get());
		if (!Channel)
		{
			return OutError;
		}

		const int32 KeyIndex = Channel->GetIndex(InKeyHandle);
		if (KeyIndex == INDEX_NONE)
		{
			return OutError;
		}

		const TArrayView<const InValueType> ChannelValues = Channel->GetValues();
		if (!ChannelValues.IsValidIndex(KeyIndex))
		{
			return OutError;
		}

		const int32 NextKeyIndex = KeyIndex + 1;
		if (ChannelValues.IsValidIndex(NextKeyIndex))
		{
			if (ChannelValues[KeyIndex].Value == ChannelValues[NextKeyIndex].Value)
			{
				OutError |= EEaseCurveToolError::SameValues;
			}
		}
		else
		{
			OutError |= EEaseCurveToolError::LastKey;
		}

		if (!FEaseCurveToolUtils::HasWeightedBrokenTangents(ChannelValues[KeyIndex]))
		{
			OutError |= EEaseCurveToolError::NoWeightedBrokenCubicTangents;
		}

		return OutError;
	}

	bool ProcessSequencerKeySelection(const TSharedPtr<Sequencer::FSequencerSelection>& InSequencerSelection, const FKeyHandle InKey);
	bool ProcessCurveEditorKeySelection(FCurveModel& CurveModel, const FMovieSceneChannelHandle& ChannelHandle, const FKeyHandle& InKey);

	void ForEachEaseableKey(const FProcessKeySignature& InCallable);

	bool ForEachChannelKey(const FMovieSceneChannelHandle& InChannelHandle
		, const TMap<FKeyHandle, EEaseCurveToolError>& InKeyHandles
		, const TObjectPtr<UMovieSceneSection>& InSection
		, const FProcessKeySignature& InCallable);

	template <class InChannelType, class InValueType>
	bool ForEachChannelKey_Internal(const FMovieSceneChannelHandle& InChannelHandle
		, const TMap<FKeyHandle, EEaseCurveToolError>& InKeyHandles
		, const TObjectPtr<UMovieSceneSection>& InSection
		, const FProcessKeySignature& InCallable)
	{
		if (!InChannelHandle.Get())
		{
			return false;
		}

		TMovieSceneChannelHandle<InChannelType> Channel = InChannelHandle.Cast<InChannelType>();
		TMovieSceneChannelData<InValueType> ChannelData = Channel.Get()->GetData();

		const TArrayView<InValueType> ChannelValues = ChannelData.GetValues();
		const int32 KeyCount = ChannelValues.Num();

		for (const TPair<FKeyHandle, EEaseCurveToolError>& KeyHandlePair : InKeyHandles)
		{
			if (KeyHandlePair.Key == FKeyHandle::Invalid())
			{
				continue;
			}

			const int32 KeyIndex = ChannelData.GetIndex(KeyHandlePair.Key);
			if (KeyIndex == INDEX_NONE)
			{
				continue;
			}

			// If there is no key after the selected key, we don't need to process.
			// The arrive tangents of this key will be set by the previous key's processing.
			int32 NextKeyIndex = KeyIndex + 1;
			NextKeyIndex = (NextKeyIndex < KeyCount) ? NextKeyIndex : INDEX_NONE;
			if (NextKeyIndex == INDEX_NONE)
			{
				continue;
			}

			// Need to check if the next key index is valid, otherwise GetHandle() will fail.
			const FKeyHandle NextKeyHandle = ChannelData.GetHandle(NextKeyIndex);
			if (NextKeyHandle == FKeyHandle::Invalid())
			{
				continue;
			}

			if (!InCallable(KeyHandlePair.Key, NextKeyHandle, InChannelHandle, InSection))
			{
				return false;
			}
		}

		return true;
	}

	TMap<UE::Sequencer::TViewModelPtr<UE::Sequencer::FChannelModel>, FEaseCurveChannelKeyCache> SequencerKeyData;
	TMap<FCurveModelID, FEaseCurveChannelKeyCache> CurveEditorKeyData;

	int32 TotalSelectedKeys = 0;

	/** Set when a selected key could not be read because its curve or channel is gone. The widgets act on the keys that were
	 * read, and fall back from a Curve Editor selection to the Sequencer selection when none of it was read. */
	bool bSelectedKeysUnresolved = false;

	EEaseCurveToolError SelectionError = EEaseCurveToolError::None;
};

} // namespace UE::EaseCurveTool
