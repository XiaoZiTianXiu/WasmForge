// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EaseCurveKeySelection.h"
#include "Channels/ChannelCurveModel.h"
#include "Channels/DoubleChannelCurveModel.h"
#include "Channels/FloatChannelCurveModel.h"
#include "Channels/MovieSceneChannel.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "CurveEditor.h"
#include "Decorations/IMovieSceneSectionProviderDecoration.h"
#include "EaseCurveTangents.h"
#include "EaseCurveTool.h"
#include "EaseCurveToolUtils.h"
#include "HAL/IConsoleManager.h"
#include "IKeyArea.h"
#include "MVVM/Selection/Selection.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "MVVM/ViewModels/SequenceModel.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "MovieScene.h"
#include "MovieSceneTrack.h"
#include "ScopedTransaction.h"

using namespace UE::Sequencer;

namespace UE::EaseCurveTool
{

template <class InChannelType, class InChannelValue>
void NormalizeChannelValues(const FKeyHandle& InKeyHandle, const FKeyHandle& InNextKeyHandle
	, const FMovieSceneChannelHandle& InChannelHandle
	, const bool bInAutoFlipTangents
	, const FFrameRate& InDisplayRate, const FFrameRate& InTickResolution
	, TArray<FEaseCurveTangents>& OutKeySetTangents
	, TArray<FEaseCurveTangents>& OutChangingTangents)
{
	TMovieSceneChannelHandle<InChannelType> Channel = InChannelHandle.Cast<InChannelType>();
	TMovieSceneChannelData<InChannelValue> ChannelData = Channel.Get()->GetData();

	const TArrayView<InChannelValue> ChannelValues = ChannelData.GetValues();
	const TArrayView<FFrameNumber> ChannelTimes = ChannelData.GetTimes();

	const int32 KeyIndex = ChannelData.GetIndex(InKeyHandle);
	const int32 NextKeyIndex = ChannelData.GetIndex(InNextKeyHandle);

	// If there is a key frame after this key frame that we are editing, we check if the that key frame value is less
	// than or greater than this key frame value. If less, flip the tangent (if option is set).
	const bool bIncreasingValue = ChannelValues[NextKeyIndex].Value >= ChannelValues[KeyIndex].Value;

	FEaseCurveTangents Tangents = FEaseCurveTangents(ChannelValues[KeyIndex], ChannelValues[NextKeyIndex]);

	if (bInAutoFlipTangents && !bIncreasingValue)
	{
		Tangents.Start *= -1.f;
		Tangents.End *= -1.f;
	}

	// Scale time/value to normalized tangent range
	FEaseCurveTangents ScaledTangents = Tangents;
	ScaledTangents.Normalize(ChannelTimes[KeyIndex], ChannelValues[KeyIndex].Value
		, ChannelTimes[NextKeyIndex], ChannelValues[NextKeyIndex].Value
		, InDisplayRate, InTickResolution);

	OutKeySetTangents.Add(ScaledTangents);
	if (ChannelValues[KeyIndex].Value != ChannelValues[NextKeyIndex].Value)
	{
		OutChangingTangents.Add(ScaledTangents);
	}
}

/** @return True when the sides of InTangents that InOperation writes fit a key's float tangents */
static bool FitsKey(const FEaseCurveTangents& InTangents, const EEaseCurveToolOperation InOperation)
{
	const bool bStartFits = FEaseCurveTangents::IsFinite(InTangents.Start) && FEaseCurveTangents::IsFinite(InTangents.StartWeight);
	const bool bEndFits = FEaseCurveTangents::IsFinite(InTangents.End) && FEaseCurveTangents::IsFinite(InTangents.EndWeight);

	switch (InOperation)
	{
	case EEaseCurveToolOperation::In:
		return bEndFits;
	case EEaseCurveToolOperation::Out:
		return bStartFits;
	default:
		return bStartFits && bEndFits;
	}
}

/** @return InTangents flipped for a falling segment when asked, then scaled from the unit square to the span between the two keys */
template <class InValueType>
static FEaseCurveTangents ScaleTangentsToKeys(const FEaseCurveTangents& InTangents
	, const bool bInAutoFlipTangents
	, const FFrameRate& InDisplayRate, const FFrameRate& InTickResolution
	, TMovieSceneChannelData<InValueType>& InChannelData
	, const int32 InKeyIndex, const int32 InNextKeyIndex)
{
	const TArrayView<InValueType> ChannelValues = InChannelData.GetValues();
	const TArrayView<FFrameNumber> ChannelTimes = InChannelData.GetTimes();

	FEaseCurveTangents ScaledTangents = InTangents;

	// If there is a key frame after this key frame that we are editing, we check if the that key frame value is less
	// than or greater than this key frame value. If less, flip the tangent (if option is set).
	const bool bIncreasingValue = ChannelValues[InNextKeyIndex].Value >= ChannelValues[InKeyIndex].Value;

	if (bInAutoFlipTangents && !bIncreasingValue)
	{
		ScaledTangents.Start *= -1.f;
		ScaledTangents.End *= -1.f;
	}

	// Scale normalized tangents to time/value range
	ScaledTangents.ScaleUp(ChannelTimes[InKeyIndex], ChannelValues[InKeyIndex].Value
		, ChannelTimes[InNextKeyIndex], ChannelValues[InNextKeyIndex].Value
		, InDisplayRate, InTickResolution);

	return ScaledTangents;
}

template <class InChannelType, class InValueType>
void SetChannelValues(const FEaseCurveTangents& InTangents
	, const EEaseCurveToolOperation InOperation
	, const FKeyHandle& InKeyHandle, const FKeyHandle& InNextKeyHandle
	, const FMovieSceneChannelHandle& InChannelHandle
	, const bool bInAutoFlipTangents
	, const FFrameRate& InDisplayRate, const FFrameRate& InTickResolution
	, const TObjectPtr<UMovieSceneSection>& InSection)
{
	TMovieSceneChannelHandle<InChannelType> Channel = InChannelHandle.Cast<InChannelType>();
	TMovieSceneChannelData<InValueType> ChannelData = Channel.Get()->GetData();
	TArrayView<InValueType> ChannelValues = ChannelData.GetValues();

	const int32 KeyIndex = ChannelData.GetIndex(InKeyHandle);
	const int32 NextKeyIndex = ChannelData.GetIndex(InNextKeyHandle);

	const FEaseCurveTangents ScaledTangents = ScaleTangentsToKeys(InTangents, bInAutoFlipTangents, InDisplayRate, InTickResolution, ChannelData, KeyIndex, NextKeyIndex);

	// Left as it is rather than given a tangent its float cannot hold, which would corrupt the curve
	if (!FitsKey(ScaledTangents, InOperation))
	{
		return;
	}

	const FScopedTransaction Transaction(NSLOCTEXT("EaseCurveTool", "SetSequencerCurveTangents", "Set Sequencer Curve Tangents"));

	// Mark the section as changed to force the curve editor to update its display
	if (InSection)
	{
		InSection->Modify();
		InSection->MarkAsChanged();
	}

	// Set this keys leave tangent
	if (InOperation == EEaseCurveToolOperation::Out || InOperation == EEaseCurveToolOperation::InOut)
	{
		ChannelValues[KeyIndex].InterpMode = ERichCurveInterpMode::RCIM_Cubic;
		ChannelValues[KeyIndex].Tangent.TangentWeightMode = ERichCurveTangentWeightMode::RCTWM_WeightedBoth;
		ChannelValues[KeyIndex].TangentMode = ERichCurveTangentMode::RCTM_Break;
		ChannelValues[KeyIndex].Tangent.LeaveTangent = ScaledTangents.Start;
		ChannelValues[KeyIndex].Tangent.LeaveTangentWeight = ScaledTangents.StartWeight;
	}

	// Set the next keys arrive tangent
	if (NextKeyIndex != INDEX_NONE && (InOperation == EEaseCurveToolOperation::In || InOperation == EEaseCurveToolOperation::InOut))
	{
		// The next key goes cubic and broken even when it was linear, because the channel's auto tangent pass rewrites every
		// linear key's tangents and would drop the arrive tangent set here. The selected key is left as it is: the channel
		// evaluates a linear key followed by a cubic one as cubic (GSequencerLinearCubicInterpolation), and promoting it would
		// also turn the segment before it cubic when that key is linear.
		ChannelValues[NextKeyIndex].InterpMode = ERichCurveInterpMode::RCIM_Cubic;
		ChannelValues[NextKeyIndex].Tangent.TangentWeightMode = ERichCurveTangentWeightMode::RCTWM_WeightedBoth;
		ChannelValues[NextKeyIndex].TangentMode = ERichCurveTangentMode::RCTM_Break;
		ChannelValues[NextKeyIndex].Tangent.ArriveTangent = ScaledTangents.End;
		ChannelValues[NextKeyIndex].Tangent.ArriveTangentWeight = ScaledTangents.EndWeight;
	}
}

/** @return True when InTangents, scaled to the two keys as SetChannelValues scales them, fit the float tangents InOperation writes */
template <class InChannelType, class InValueType>
static bool CanSetChannelValues(const FEaseCurveTangents& InTangents
	, const EEaseCurveToolOperation InOperation
	, const FKeyHandle& InKeyHandle, const FKeyHandle& InNextKeyHandle
	, const FMovieSceneChannelHandle& InChannelHandle
	, const bool bInAutoFlipTangents
	, const FFrameRate& InDisplayRate, const FFrameRate& InTickResolution)
{
	TMovieSceneChannelHandle<InChannelType> Channel = InChannelHandle.Cast<InChannelType>();
	TMovieSceneChannelData<InValueType> ChannelData = Channel.Get()->GetData();

	const FEaseCurveTangents ScaledTangents = ScaleTangentsToKeys(InTangents, bInAutoFlipTangents, InDisplayRate, InTickResolution
		, ChannelData, ChannelData.GetIndex(InKeyHandle), ChannelData.GetIndex(InNextKeyHandle));

	return FitsKey(ScaledTangents, InOperation);
}

FEaseCurveKeySelection::FEaseCurveKeySelection(const TSharedPtr<ISequencer>& InSequencer)
{
	if (!InSequencer.IsValid())
	{
		return;
	}

	if (const TSharedPtr<FCurveEditor> CurveEditor = FEaseCurveToolUtils::GetCurveEditorFromSequencer(InSequencer.ToSharedRef()))
	{
		const FCurveEditorSelection& CurveEditorSelection = CurveEditor->GetSelection();
		const TMap<FCurveModelID, FKeyHandleSet> SelectedKeys = CurveEditorSelection.GetAll();
		if (!SelectedKeys.IsEmpty())
		{
			const TMap<FCurveModelID, TUniquePtr<FCurveModel>>& Curves = CurveEditor->GetCurves();

			int32 CurveEditorKeyCount = 0;
			for (const TPair<FCurveModelID, FKeyHandleSet>& SelectedKeyPair : SelectedKeys)
			{
				CurveEditorKeyCount += SelectedKeyPair.Value.Num();
			}

			// Keys on a curve that maps to no channel of a section, which an ease cannot set, are as far as the tool reads them
			int32 UnaddressableKeyCount = 0;
			for (const TPair<FCurveModelID, FKeyHandleSet>& SelectedKeyPair : SelectedKeys)
			{
				const TUniquePtr<FCurveModel>* CurveModelUniquePtr = Curves.Find(SelectedKeyPair.Key);
				if (!CurveModelUniquePtr)
				{
					continue;
				}

				FCurveModel& CurveModel = *CurveModelUniquePtr->Get();

				bool bContinueProcessing = true;

				FMovieSceneChannelHandle ChannelHandle;
				if (FEaseCurveToolUtils::FindChannelHandleFromCurveModel(CurveModel, ChannelHandle))
				{
					for (const FKeyHandle& SelectedKey : SelectedKeyPair.Value.AsArray())
					{
						if (!ProcessCurveEditorKeySelection(CurveModel, ChannelHandle, SelectedKey))
						{
							bContinueProcessing = false;
							break;
						}
					}
				}
				else if (!CurveModel.GetOwningObjectOrOuter<UMovieSceneSection>())
				{
					// A curve outside any section is one an ease cannot set. One on a section whose channel is gone is a key
					// that was not read.
					UnaddressableKeyCount += SelectedKeyPair.Value.Num();
				}

				if (!bContinueProcessing)
				{
					break;
				}
			}

			// Only Curve Editor keys are counted so far, so a shortfall is a key it shows selected whose curve or channel is gone
			bSelectedKeysUnresolved = TotalSelectedKeys + UnaddressableKeyCount != CurveEditorKeyCount;
		}
	}

	// Fallback to sequencer key selection if available
	if (SelectionError == EEaseCurveToolError::None && CurveEditorKeyData.IsEmpty())
	{
		const TSharedPtr<FSequencerEditorViewModel> SequencerViewModel = InSequencer->GetViewModel();
		if (!SequencerViewModel.IsValid())
		{
			return;
		}

		const TSharedPtr<FSequencerSelection> SequencerSelection = SequencerViewModel->GetSelection();
		if (!SequencerSelection.IsValid())
		{
			return;
		}

		for (const FKeyHandle& Key : SequencerSelection->KeySelection)
		{
			if (!ProcessSequencerKeySelection(SequencerSelection, Key))
			{
				break;
			}
		}

		// No Curve Editor key was read when this runs, so a shortfall is a Sequencer key that was not
		bSelectedKeysUnresolved = bSelectedKeysUnresolved || TotalSelectedKeys != SequencerSelection->KeySelection.Num();
	}

	SetSelectionError();
}

/** @return True when InChannelHandle is a float or double channel, the channels an ease can set */
static bool IsEaseableChannel(const FMovieSceneChannelHandle& InChannelHandle)
{
	const FName ChannelTypeName = InChannelHandle.GetChannelTypeName();
	return ChannelTypeName == FMovieSceneDoubleChannel::StaticStruct()->GetFName()
		|| ChannelTypeName == FMovieSceneFloatChannel::StaticStruct()->GetFName();
}

/** @return The interpolation the channel plays between a key with InInterpMode and the key after it with InNextInterpMode */
static ERichCurveInterpMode PlayedSegmentInterpMode(const ERichCurveInterpMode InInterpMode, const ERichCurveInterpMode InNextInterpMode)
{
	if (InInterpMode == RCIM_Constant)
	{
		return RCIM_Constant;
	}

	// The channel evaluates a linear key followed by a cubic one as cubic unless this variable is off
	static const IConsoleVariable* const LinearCubicInterpolation = IConsoleManager::Get().FindConsoleVariable(TEXT("Sequencer.LinearCubicInterpolation"));
	const bool bLinearThenCubicIsCubic = !LinearCubicInterpolation || LinearCubicInterpolation->GetInt() != 0;
	if (InInterpMode == RCIM_Linear && (!bLinearThenCubicIsCubic || InNextInterpMode != RCIM_Cubic))
	{
		return RCIM_Linear;
	}

	return RCIM_Cubic;
}

/** @return True when a key with InInterpMode starts a segment the channel evaluates without tangents once an ease has made the key after it cubic */
static bool IsSegmentWithoutTangents(const ERichCurveInterpMode InInterpMode)
{
	return PlayedSegmentInterpMode(InInterpMode, RCIM_Cubic) != RCIM_Cubic;
}

/** @return True when the key InKeyHandle names on InChannelHandle starts a segment the channel evaluates without tangents */
template <class InChannelType, class InValueType>
static bool IsKeySegmentWithoutTangents(const FKeyHandle& InKeyHandle, const FMovieSceneChannelHandle& InChannelHandle)
{
	TMovieSceneChannelHandle<InChannelType> Channel = InChannelHandle.Cast<InChannelType>();
	TMovieSceneChannelData<InValueType> ChannelData = Channel.Get()->GetData();

	return IsSegmentWithoutTangents(ChannelData.GetValues()[ChannelData.GetIndex(InKeyHandle)].InterpMode);
}

/** @return The interpolation the channel plays between the key InKeyHandle names on InChannelHandle and the key InNextKeyHandle names */
template <class InChannelType, class InValueType>
static ERichCurveInterpMode GetKeySegmentInterpMode(const FKeyHandle& InKeyHandle, const FKeyHandle& InNextKeyHandle, const FMovieSceneChannelHandle& InChannelHandle)
{
	TMovieSceneChannelHandle<InChannelType> Channel = InChannelHandle.Cast<InChannelType>();
	TMovieSceneChannelData<InValueType> ChannelData = Channel.Get()->GetData();
	const TArrayView<InValueType> ChannelValues = ChannelData.GetValues();

	return PlayedSegmentInterpMode(ChannelValues[ChannelData.GetIndex(InKeyHandle)].InterpMode, ChannelValues[ChannelData.GetIndex(InNextKeyHandle)].InterpMode);
}

bool FEaseCurveKeySelection::HasCachedKeysToEase() const
{
	return !CurveEditorKeyData.IsEmpty() || !SequencerKeyData.IsEmpty();
}

bool FEaseCurveKeySelection::CanEase()
{
	// Walks the keys the apply walks, which reaches only a float or double key with a key after it, so the first one answers
	bool bAnyKey = false;
	ForEachEaseableKey([&bAnyKey](const FKeyHandle& InKeyHandle, const FKeyHandle& InNextKeyHandle
		, const FMovieSceneChannelHandle& InChannelHandle, const TObjectPtr<UMovieSceneSection>& InSection)
		{
			bAnyKey = true;

			return false;
		});

	return bAnyKey;
}

TArray<UMovieSceneSection*> FEaseCurveKeySelection::GetSections() const
{
	TArray<UMovieSceneSection*> OutSections;

	if (!CurveEditorKeyData.IsEmpty())
	{
		for (const TPair<FCurveModelID, FEaseCurveChannelKeyCache>& KeyDataPair : CurveEditorKeyData)
		{
			if (KeyDataPair.Value.Section)
			{
				OutSections.AddUnique(KeyDataPair.Value.Section);
			}
		}

		return OutSections;
	}

	for (const auto& [ChannelModel, KeyCache] : SequencerKeyData)
	{
		if (KeyCache.Section)
		{
			OutSections.AddUnique(KeyCache.Section);
		}
	}

	return OutSections;
}

bool FEaseCurveKeySelection::HasFloatOrDoubleKeys() const
{
	if (!CurveEditorKeyData.IsEmpty())
	{
		for (const TPair<FCurveModelID, FEaseCurveChannelKeyCache>& KeyDataPair : CurveEditorKeyData)
		{
			if (IsEaseableChannel(KeyDataPair.Value.ChannelHandle))
			{
				return true;
			}
		}

		return false;
	}

	for (const auto& [ChannelModel, KeyCache] : SequencerKeyData)
	{
		if (IsEaseableChannel(KeyCache.ChannelHandle))
		{
			return true;
		}
	}

	return false;
}

/** @return True when InChannelHandle still names a channel and, on a float or double channel, every key in InKeyHandles is still in it */
static bool AreChannelKeysLive(const FMovieSceneChannelHandle& InChannelHandle, const TMap<FKeyHandle, EEaseCurveToolError>& InKeyHandles)
{
	FMovieSceneChannel* const Channel = InChannelHandle.Get();
	if (!Channel)
	{
		return false;
	}

	// Only the float and double channels answer the index lookup, and only their keys are read
	if (!IsEaseableChannel(InChannelHandle))
	{
		return true;
	}

	for (const TPair<FKeyHandle, EEaseCurveToolError>& KeyHandlePair : InKeyHandles)
	{
		if (Channel->GetIndex(KeyHandlePair.Key) == INDEX_NONE)
		{
			return false;
		}
	}

	return true;
}

/** @return True when InTrack is still a track of InMovieScene: a root track, the camera cut track or a binding's track */
static bool IsTrackInMovieScene(const UMovieScene& InMovieScene, const UMovieSceneTrack& InTrack)
{
	FGuid BindingGuid;
	return InMovieScene.ContainsTrack(InTrack)
		|| InMovieScene.GetCameraCutTrack() == &InTrack
		|| InMovieScene.FindTrackBinding(InTrack, BindingGuid);
}

/** @return True when InContainer still holds InDecoration */
static bool ContainerHoldsDecoration(const UMovieSceneDecorationContainerObject* const InContainer, const UObject* const InDecoration)
{
	if (!InContainer)
	{
		return false;
	}

	bool bHolds = false;
	InContainer->ForEachObjectDecoration([InDecoration, &bHolds](UObject* const InHeld)
		{
			bHolds = bHolds || InHeld == InDecoration;
		});

	return bHolds;
}

/** @return True when InSection still sits on a track of its movie scene, so the keys an ease writes on it are evaluated. A section
 * a track lists is found by membership rather than through its outer, which a move between tracks need not update. A section a
 * decoration hosts, such as a mixer layer's, is resolved through its outer as the engine resolves it, and the decoration has to
 * still sit on its track or on the container of the row the section names. */
static bool IsSectionInMovieScene(const UMovieSceneSection* const InSection)
{
	const UMovieScene* const MovieScene = InSection ? InSection->GetTypedOuter<UMovieScene>() : nullptr;
	if (!MovieScene)
	{
		return false;
	}

	UObject* const Owner = InSection->GetOuter();
	if (IMovieSceneSectionProviderDecoration* const Provider = Cast<IMovieSceneSectionProviderDecoration>(Owner))
	{
		const UMovieSceneTrack* const Track = Owner->GetTypedOuter<UMovieSceneTrack>();
		return Provider->GetSections().Contains(InSection)
			&& Track
			&& (ContainerHoldsDecoration(Track, Owner) || ContainerHoldsDecoration(Track->GetDecorationContainerForRow(InSection->GetRowIndex()), Owner))
			&& IsTrackInMovieScene(*MovieScene, *Track);
	}

	const auto TrackHoldsSection = [InSection](const UMovieSceneTrack* const InTrack)
	{
		return InTrack && InTrack->GetAllSections().Contains(InSection);
	};

	if (TrackHoldsSection(MovieScene->GetCameraCutTrack())
		|| MovieScene->GetTracks().ContainsByPredicate(TrackHoldsSection))
	{
		return true;
	}

	for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
	{
		if (Binding.GetTracks().ContainsByPredicate(TrackHoldsSection))
		{
			return true;
		}
	}

	return false;
}

bool FEaseCurveKeySelection::AreAllKeysLive() const
{
	if (!CurveEditorKeyData.IsEmpty())
	{
		for (const TPair<FCurveModelID, FEaseCurveChannelKeyCache>& KeyDataPair : CurveEditorKeyData)
		{
			if (!IsSectionInMovieScene(KeyDataPair.Value.Section) || !AreChannelKeysLive(KeyDataPair.Value.ChannelHandle, KeyDataPair.Value.KeyHandles))
			{
				return false;
			}
		}

		return true;
	}

	for (const auto& [ChannelModel, KeyCache] : SequencerKeyData)
	{
		if (!IsSectionInMovieScene(KeyCache.Section) || !AreChannelKeysLive(KeyCache.ChannelHandle, KeyCache.KeyHandles))
		{
			return false;
		}
	}

	return true;
}

bool FEaseCurveKeySelection::HasUnresolvedKeys() const
{
	return bSelectedKeysUnresolved;
}

bool FEaseCurveKeySelection::HasSegmentWithoutTangents()
{
	bool bAnyWithoutTangents = false;

	ForEachEaseableKey([&bAnyWithoutTangents](const FKeyHandle& InKeyHandle, const FKeyHandle& InNextKeyHandle
		, const FMovieSceneChannelHandle& InChannelHandle, const TObjectPtr<UMovieSceneSection>& InSection)
		{
			const FName ChannelTypeName = InChannelHandle.GetChannelTypeName();
			if (ChannelTypeName == FMovieSceneDoubleChannel::StaticStruct()->GetFName())
			{
				bAnyWithoutTangents = IsKeySegmentWithoutTangents<FMovieSceneDoubleChannel, FMovieSceneDoubleValue>(InKeyHandle, InChannelHandle);
			}
			else if (ChannelTypeName == FMovieSceneFloatChannel::StaticStruct()->GetFName())
			{
				bAnyWithoutTangents = IsKeySegmentWithoutTangents<FMovieSceneFloatChannel, FMovieSceneFloatValue>(InKeyHandle, InChannelHandle);
			}

			return !bAnyWithoutTangents;
		});

	return bAnyWithoutTangents;
}

TOptional<ERichCurveInterpMode> FEaseCurveKeySelection::GetPlayedInterpMode()
{
	TOptional<ERichCurveInterpMode> PlayedInterpMode;

	ForEachEaseableKey([&PlayedInterpMode](const FKeyHandle& InKeyHandle, const FKeyHandle& InNextKeyHandle
		, const FMovieSceneChannelHandle& InChannelHandle, const TObjectPtr<UMovieSceneSection>& InSection)
		{
			ERichCurveInterpMode SegmentInterpMode = RCIM_Cubic;

			const FName ChannelTypeName = InChannelHandle.GetChannelTypeName();
			if (ChannelTypeName == FMovieSceneDoubleChannel::StaticStruct()->GetFName())
			{
				SegmentInterpMode = GetKeySegmentInterpMode<FMovieSceneDoubleChannel, FMovieSceneDoubleValue>(InKeyHandle, InNextKeyHandle, InChannelHandle);
			}
			else if (ChannelTypeName == FMovieSceneFloatChannel::StaticStruct()->GetFName())
			{
				SegmentInterpMode = GetKeySegmentInterpMode<FMovieSceneFloatChannel, FMovieSceneFloatValue>(InKeyHandle, InNextKeyHandle, InChannelHandle);
			}

			// Keys that play differently draw the ease, which is what an apply gives the keys that take it
			if (PlayedInterpMode.IsSet() && PlayedInterpMode.GetValue() != SegmentInterpMode)
			{
				PlayedInterpMode = RCIM_Cubic;
				return false;
			}

			PlayedInterpMode = SegmentInterpMode;
			return true;
		});

	return PlayedInterpMode;
}

bool FEaseCurveKeySelection::CanSetTangents(const FEaseCurveTangents& InTangents
	, const EEaseCurveToolOperation InOperation
	, const FFrameRate& InDisplayRate
	, const FFrameRate& InTickResolution
	, const bool bInAutoFlipTangents)
{
	bool bAllFit = true;

	ForEachEaseableKey([&InDisplayRate, &InTickResolution, &InTangents, InOperation, bInAutoFlipTangents, &bAllFit]
			(const FKeyHandle& InKeyHandle
			, const FKeyHandle& InNextKeyHandle
			, const FMovieSceneChannelHandle& InChannelHandle
			, const TObjectPtr<UMovieSceneSection>& InSection)
		{
			const FName ChannelTypeName = InChannelHandle.GetChannelTypeName();
			if (ChannelTypeName == FMovieSceneDoubleChannel::StaticStruct()->GetFName())
			{
				bAllFit = CanSetChannelValues<FMovieSceneDoubleChannel, FMovieSceneDoubleValue>(InTangents
					, InOperation, InKeyHandle, InNextKeyHandle, InChannelHandle
					, bInAutoFlipTangents, InDisplayRate, InTickResolution);
			}
			else if (ChannelTypeName == FMovieSceneFloatChannel::StaticStruct()->GetFName())
			{
				bAllFit = CanSetChannelValues<FMovieSceneFloatChannel, FMovieSceneFloatValue>(InTangents
					, InOperation, InKeyHandle, InNextKeyHandle, InChannelHandle
					, bInAutoFlipTangents, InDisplayRate, InTickResolution);
			}

			return bAllFit;
		});

	return bAllFit;
}

void FEaseCurveKeySelection::SetSelectionError()
{
	bool bAllLast = true;
	bool bAllWeightedBroken = true;
	bool bAllSameValue = true;
	bool bAnySameValue = false;
	bool bAnyKey = false;

	auto LoopKeyHandles = [&bAllLast, &bAllWeightedBroken, &bAllSameValue, &bAnySameValue, &bAnyKey](const TMap<FKeyHandle, EEaseCurveToolError>& InKeyErrors)
	{
		bAnyKey = bAnyKey || !InKeyErrors.IsEmpty();

		for (const TPair<FKeyHandle, EEaseCurveToolError>& KeyHandlePair : InKeyErrors)
		{
			if (EnumHasAnyFlags(KeyHandlePair.Value, EEaseCurveToolError::SameValues))
			{
				bAnySameValue = true;
			}
			else
			{
				bAllSameValue = false;
			}
			if (!EnumHasAnyFlags(KeyHandlePair.Value, EEaseCurveToolError::LastKey))
			{
				bAllLast = false;
			}
			if (EnumHasAnyFlags(KeyHandlePair.Value, EEaseCurveToolError::NoWeightedBrokenCubicTangents))
			{
				bAllWeightedBroken = false;
			}
		}
	};

	// Keys on channels an ease cannot set carry no flags, so counted they would hide the error of the keys it can
	if (CurveEditorKeyData.Num() > 0)
	{
		for (const TPair<FCurveModelID, FEaseCurveChannelKeyCache>& KeyDataPair : CurveEditorKeyData)
		{
			if (IsEaseableChannel(KeyDataPair.Value.ChannelHandle))
			{
				LoopKeyHandles(KeyDataPair.Value.KeyHandles);
			}
		}
	}
	else
	{
		for (const auto& [ChannelModel, KeyCache] : SequencerKeyData)
		{
			if (IsEaseableChannel(KeyCache.ChannelHandle))
			{
				LoopKeyHandles(KeyCache.KeyHandles);
			}
		}
	}

	// With no key an ease can set, the flags above still read as all true and would name a key that is not there
	if (!bAnyKey)
	{
		return;
	}

	if (bAllSameValue)
	{
		if (bAllLast)
		{
			SelectionError = EEaseCurveToolError::LastKey;
		}
		else
		{
			SelectionError = EEaseCurveToolError::SameValues;
		}
	}
	else if (bAllLast)
	{
		if (bAnySameValue)
		{
			SelectionError = EEaseCurveToolError::SameValues;
		}
		else
		{
			SelectionError = EEaseCurveToolError::LastKey;
		}
	}
	else if (!bAllWeightedBroken)
	{
		SelectionError = EEaseCurveToolError::NoWeightedBrokenCubicTangents;
	}
}

bool FEaseCurveKeySelection::ProcessSequencerKeySelection(const TSharedPtr<FSequencerSelection>& InSequencerSelection, const FKeyHandle InKey)
{
	if (!InSequencerSelection.IsValid() || InKey == FKeyHandle::Invalid())
	{
		return false;
	}

	const TViewModelPtr<FChannelModel> ChannelModel = InSequencerSelection->KeySelection.GetModelForKey(InKey);
	if (!ChannelModel.IsValid())
	{
		return false;
	}

	const TSharedPtr<IKeyArea> KeyArea = ChannelModel->GetKeyArea();
	if (!KeyArea.IsValid())
	{
		return false;
	}

	const FMovieSceneChannelHandle& ChannelHandle = KeyArea->GetChannel();
	FEaseCurveChannelKeyCache& Entry = SequencerKeyData.FindOrAdd(ChannelModel);
	Entry.Section = ChannelModel->GetSection();
	Entry.OwningObject = ChannelModel->GetOwningObject();
	Entry.ChannelHandle = ChannelHandle;
	Entry.KeyHandles.Add(InKey, FindErrorForKey(ChannelHandle, InKey));

	TotalSelectedKeys++;

	return true;
}

bool FEaseCurveKeySelection::ProcessCurveEditorKeySelection(FCurveModel& InCurveModel
	, const FMovieSceneChannelHandle& InChannelHandle, const FKeyHandle& InKey)
{
	if (!InChannelHandle.Get())
	{
		return false;
	}

	const FCurveModelID CurveId = InCurveModel.GetId().GetValue();

	FEaseCurveChannelKeyCache& Entry = CurveEditorKeyData.FindOrAdd(CurveId);
	Entry.Section = InCurveModel.GetOwningObjectOrOuter<UMovieSceneSection>();
	Entry.OwningObject = InCurveModel.GetOwningObject();
	Entry.ChannelHandle = InChannelHandle;
	Entry.KeyHandles.Add(InKey, FindErrorForKey(InChannelHandle, InKey));

	TotalSelectedKeys++;

	return true;
}

EEaseCurveToolError FEaseCurveKeySelection::FindErrorForKey(const FMovieSceneChannelHandle& InChannelHandle, const FKeyHandle& InKey)
{
	const FName ChannelTypeName = InChannelHandle.GetChannelTypeName();

	if (ChannelTypeName == FMovieSceneDoubleChannel::StaticStruct()->GetFName())
	{
		return FindErrorForKey_Internal<FMovieSceneDoubleChannel, FMovieSceneDoubleValue>(InKey, InChannelHandle);
	}
	if (ChannelTypeName == FMovieSceneFloatChannel::StaticStruct()->GetFName())
	{
		return FindErrorForKey_Internal<FMovieSceneFloatChannel, FMovieSceneFloatValue>(InKey, InChannelHandle);
	}

	return EEaseCurveToolError::None;
}

void FEaseCurveKeySelection::ForEachEaseableKey(const FProcessKeySignature& InCallable)
{
	if (!CurveEditorKeyData.IsEmpty())
	{
		for (const TPair<FCurveModelID, FEaseCurveChannelKeyCache>& Entry : CurveEditorKeyData)
		{
			if (!ForEachChannelKey(Entry.Value.ChannelHandle
				, Entry.Value.KeyHandles, Entry.Value.Section, InCallable))
			{
				return;
			}
		}

		// Prioritize curve editor key selections or sequencer key selections
		return;
	}

	for (const auto& [ChannelModel, KeyCache] : SequencerKeyData)
	{
		if (!ForEachChannelKey(KeyCache.ChannelHandle, KeyCache.KeyHandles, KeyCache.Section, InCallable))
		{
			return;
		}
	}
}

bool FEaseCurveKeySelection::ForEachChannelKey(const FMovieSceneChannelHandle& InChannelHandle
	, const TMap<FKeyHandle, EEaseCurveToolError>& InKeyHandles
	, const TObjectPtr<UMovieSceneSection>& InSection
	, const FProcessKeySignature& InCallable)
{
	const FName ChannelTypeName = InChannelHandle.GetChannelTypeName();

	if (ChannelTypeName == FMovieSceneDoubleChannel::StaticStruct()->GetFName())
	{
		return ForEachChannelKey_Internal<FMovieSceneDoubleChannel, FMovieSceneDoubleValue>(InChannelHandle
			, InKeyHandles, InSection, InCallable);
	}
	if (ChannelTypeName == FMovieSceneFloatChannel::StaticStruct()->GetFName())
	{
		return ForEachChannelKey_Internal<FMovieSceneFloatChannel, FMovieSceneFloatValue>(InChannelHandle
			, InKeyHandles, InSection, InCallable);
	}

	return true;
}

FEaseCurveTangents FEaseCurveKeySelection::AverageTangents(const FFrameRate& InDisplayRate
	, const FFrameRate& InTickResolution
	, const bool bInAutoFlipTangents
	, const bool bInFirstOnly)
{
	TArray<FEaseCurveTangents> KeySetTangents;
	TArray<FEaseCurveTangents> ChangingTangents;

	ForEachEaseableKey([&InDisplayRate, &InTickResolution, bInAutoFlipTangents, bInFirstOnly, &KeySetTangents, &ChangingTangents]
			(const FKeyHandle& InKeyHandle
			, const FKeyHandle& InNextKeyHandle
			, const FMovieSceneChannelHandle& InChannelHandle
			, const TObjectPtr<UMovieSceneSection>& InSection)
		{
			const FName ChannelTypeName = InChannelHandle.GetChannelTypeName();
			if (ChannelTypeName == FMovieSceneDoubleChannel::StaticStruct()->GetFName())
			{
				NormalizeChannelValues<FMovieSceneDoubleChannel, FMovieSceneDoubleValue>(InKeyHandle, InNextKeyHandle, InChannelHandle
					, bInAutoFlipTangents, InDisplayRate, InTickResolution, KeySetTangents, ChangingTangents);
			}
			else if (ChannelTypeName == FMovieSceneFloatChannel::StaticStruct()->GetFName())
			{
				NormalizeChannelValues<FMovieSceneFloatChannel, FMovieSceneFloatValue>(InKeyHandle, InNextKeyHandle, InChannelHandle
					, bInAutoFlipTangents, InDisplayRate, InTickResolution, KeySetTangents, ChangingTangents);
			}

			return !bInFirstOnly;
		});

	return FEaseCurveTangents::Average(ChangingTangents);
}

void FEaseCurveKeySelection::SetTangents(const FEaseCurveTangents& InTangents
	, const EEaseCurveToolOperation InOperation
	, const FFrameRate& InDisplayRate
	, const FFrameRate& InTickResolution
	, const bool bInAutoFlipTangents)
{
	if (TotalSelectedKeys == 0)
	{
		return;
	}

	// A channel a decoration owns keeps its data outside the section the write records, so its owner is recorded too, as the
	// Sequencer's own key editors record it
	ModifyChannelOwners();

	ForEachEaseableKey([&InDisplayRate, &InTickResolution, &InTangents, InOperation, bInAutoFlipTangents]
			(const FKeyHandle& InKeyHandle
			, const FKeyHandle& InNextKeyHandle
			, const FMovieSceneChannelHandle& InChannelHandle
			, const TObjectPtr<UMovieSceneSection>& InSection)
		{
			const FName ChannelTypeName = InChannelHandle.GetChannelTypeName();
			if (ChannelTypeName == FMovieSceneDoubleChannel::StaticStruct()->GetFName())
			{
				SetChannelValues<FMovieSceneDoubleChannel, FMovieSceneDoubleValue>(InTangents
					, InOperation, InKeyHandle, InNextKeyHandle, InChannelHandle
					, bInAutoFlipTangents, InDisplayRate, InTickResolution, InSection);
			}
			else if (ChannelTypeName == FMovieSceneFloatChannel::StaticStruct()->GetFName())
			{
				SetChannelValues<FMovieSceneFloatChannel, FMovieSceneFloatValue>(InTangents
					, InOperation, InKeyHandle, InNextKeyHandle, InChannelHandle
					, bInAutoFlipTangents, InDisplayRate, InTickResolution, InSection);
			}

			return true;
		});
}

int32 FEaseCurveKeySelection::GetTotalSelectedKeys() const
{
	return TotalSelectedKeys;
}

bool FEaseCurveKeySelection::IsCurveEditorSelection() const
{
	return !CurveEditorKeyData.IsEmpty();
}

void FEaseCurveKeySelection::ModifyChannelOwners() const
{
	const auto ModifyOwner = [](const FEaseCurveChannelKeyCache& InKeyCache)
	{
		UObject* const OwningObject = InKeyCache.OwningObject;
		if (OwningObject && OwningObject != InKeyCache.Section)
		{
			OwningObject->Modify();
		}
	};

	if (!CurveEditorKeyData.IsEmpty())
	{
		for (const TPair<FCurveModelID, FEaseCurveChannelKeyCache>& KeyDataPair : CurveEditorKeyData)
		{
			ModifyOwner(KeyDataPair.Value);
		}

		return;
	}

	for (const auto& [ChannelModel, KeyCache] : SequencerKeyData)
	{
		ModifyOwner(KeyCache);
	}
}

int32 FEaseCurveKeySelection::GetKeyChannelCount() const
{
	const int32 CurveEditorKeyCount = CurveEditorKeyData.Num();
	if (CurveEditorKeyCount > 0)
	{
		return CurveEditorKeyCount;
	}

	const int32 SequencerKeyCount = SequencerKeyData.Num();
	if (SequencerKeyCount > 0)
	{
		return SequencerKeyCount;
	}

	return 0;
}

EEaseCurveToolError FEaseCurveKeySelection::GetSelectionError() const
{
	return SelectionError;
}

} // namespace UE::EaseCurveTool
