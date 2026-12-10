// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Sequencer/SequencerSwitchBoundaryTracker.h"

#include "Algo/BinarySearch.h"
#include "Channels/MovieSceneChannel.h"
#include "Channels/MovieSceneChannelData.h"
#include "Channels/MovieSceneChannelEditorData.h"
#include "Channels/MovieSceneChannelHandle.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "CoreGlobals.h"
#include "HAL/IConsoleManager.h"
#include "CurveEditor.h"
#include "CurveEditorSelection.h"
#include "CurveEditorTypes.h"
#include "CurveModel.h"
#include "Editor.h"
#include "Modification/Utils/ScopedKeyMoveContext.h"
#include "ISequencer.h"
#include "MovieScene.h"
#include "MovieSceneSection.h"
#include "MovieSceneSignedObject.h"
#include "MVVM/CurveEditorExtension.h"
#include "MVVM/Selection/Selection.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "Sections/MovieSceneKeyExemptionsSection.h"

// Shared by the constraint and space adapters (see GetSwitchBoundaryOccupiedLandingMode in the header). Default 3.
static int32 GSwitchBoundaryOccupiedLandingMode = 3;
static FAutoConsoleVariableRef CVarSwitchBoundaryOccupiedLandingMode(
	TEXT("Sequencer.SwitchBoundary.OccupiedLandingMode"),
	GSwitchBoundaryOccupiedLandingMode,
	TEXT("How a switch key sweeping over a child key that enters the now-active space re-expresses it: 0 = impose the ")
	TEXT("boundary's local (constraint offset / control's local in the target space); 1 = keep the swept key's world; ")
	TEXT("2 = keep world AND, if any key was swept, restore the child's original pose at the drag-start frame; ")
	TEXT("3 = like 2, but the moving boundary also keeps the child's existing world at each frame (the offset changes)."),
	ECVF_Default);

// Set by the tracker while it recompensates a switch-key move whose moving set includes non-switch keys.
static bool GSwitchBoundaryForceImposeOffset = false;

int32 GetSwitchBoundaryOccupiedLandingMode()
{
	return GSwitchBoundaryForceImposeOffset ? 0 : GSwitchBoundaryOccupiedLandingMode;
}

#define LOCTEXT_NAMESPACE "SequencerSwitchBoundaryTracker"

namespace UE::MovieSceneTools::SwitchBoundaryTrackerPrivate
{
	/** Collect boundary-adjacent keys (those whose time is in InBoundaryFrames) of a channel, keyed by stable handle. */
	template<typename ChannelType>
	void SnapshotChannelKeys(ChannelType* InChannel, const TSet<FFrameNumber>& InBoundaryFrames,
		TMap<FKeyHandle, TPair<FFrameNumber, double>>& OutKeys)
	{
		if (!InChannel)
		{
			return;
		}

		auto Data = InChannel->GetData();
		const TArrayView<const FFrameNumber> Times = Data.GetTimes();
		const auto Values = Data.GetValues();
		for (int32 Index = 0; Index < Times.Num(); ++Index)
		{
			if (InBoundaryFrames.Contains(Times[Index]))
			{
				OutKeys.Add(Data.GetHandle(Index), TPair<FFrameNumber, double>(Times[Index], static_cast<double>(Values[Index].Value)));
			}
		}
	}

	/** True if every companion channel has a key exactly at InFrame (i.e. that side of the boundary is intact). */
	bool AllCompanionChannelsHaveKeyAtFrame(const TArray<FMovieSceneFloatChannel*>& InFloatChannels,
		const TArray<FMovieSceneDoubleChannel*>& InDoubleChannels, FFrameNumber InFrame)
	{
		bool bAnyChannel = false;
		for (FMovieSceneFloatChannel* Channel : InFloatChannels)
		{
			if (!Channel)
			{
				continue;
			}
			bAnyChannel = true;
			if (!Channel->GetData().GetTimes().Contains(InFrame))
			{
				return false;
			}
		}
		for (FMovieSceneDoubleChannel* Channel : InDoubleChannels)
		{
			if (!Channel)
			{
				continue;
			}
			bAnyChannel = true;
			if (!Channel->GetData().GetTimes().Contains(InFrame))
			{
				return false;
			}
		}
		return bAnyChannel;
	}

	/** True if any companion channel has a key exactly at InFrame (i.e. the switch key is landing on existing keys). */
	bool AnyCompanionChannelHasKeyAtFrame(const TArray<FMovieSceneFloatChannel*>& InFloatChannels,
		const TArray<FMovieSceneDoubleChannel*>& InDoubleChannels, FFrameNumber InFrame)
	{
		for (FMovieSceneFloatChannel* Channel : InFloatChannels)
		{
			if (Channel && Channel->GetData().GetTimes().Contains(InFrame))
			{
				return true;
			}
		}
		for (FMovieSceneDoubleChannel* Channel : InDoubleChannels)
		{
			if (Channel && Channel->GetData().GetTimes().Contains(InFrame))
			{
				return true;
			}
		}
		return false;
	}

	/** Index of the key exactly at InFrame within a channel's data, or INDEX_NONE. */
	template<typename ChannelDataType>
	int32 FindKeyIndexAtFrame(ChannelDataType& InData, FFrameNumber InFrame)
	{
		const TArrayView<const FFrameNumber> Times = InData.GetTimes();
		for (int32 Index = 0; Index < Times.Num(); ++Index)
		{
			if (Times[Index] == InFrame)
			{
				return Index;
			}
		}
		return INDEX_NONE;
	}

	/** Per-companion-channel values at InFrame (float then double, GetCompanionChannels order); no key -> sentinel.
	 *  Stable ordering lets two same-frame arrays compare element-wise across an edit. */
	void BuildCompanionValuesAtFrame(const TArray<FMovieSceneFloatChannel*>& InFloatChannels,
		const TArray<FMovieSceneDoubleChannel*>& InDoubleChannels, FFrameNumber InFrame, TArray<double>& OutValues)
	{
		OutValues.Reset();
		OutValues.Reserve(InFloatChannels.Num() + InDoubleChannels.Num());
		for (FMovieSceneFloatChannel* Channel : InFloatChannels)
		{
			double Value = TNumericLimits<double>::Lowest();
			if (Channel)
			{
				auto Data = Channel->GetData();
				const int32 Index = FindKeyIndexAtFrame(Data, InFrame);
				if (Index != INDEX_NONE)
				{
					Value = static_cast<double>(Data.GetValues()[Index].Value);
				}
			}
			OutValues.Add(Value);
		}
		for (FMovieSceneDoubleChannel* Channel : InDoubleChannels)
		{
			double Value = TNumericLimits<double>::Lowest();
			if (Channel)
			{
				auto Data = Channel->GetData();
				const int32 Index = FindKeyIndexAtFrame(Data, InFrame);
				if (Index != INDEX_NONE)
				{
					Value = static_cast<double>(Data.GetValues()[Index].Value);
				}
			}
			OutValues.Add(Value);
		}
	}

	/** True if the current companion values at InFrame differ from the cached baseline (element-wise, with tolerance). */
	bool CompanionValuesChangedAtFrame(const TArray<FMovieSceneFloatChannel*>& InFloatChannels,
		const TArray<FMovieSceneDoubleChannel*>& InDoubleChannels, FFrameNumber InFrame, const TArray<double>* InCachedValues)
	{
		if (!InCachedValues)
		{
			return false; // no baseline to compare against -> don't act
		}
		TArray<double> Current;
		BuildCompanionValuesAtFrame(InFloatChannels, InDoubleChannels, InFrame, Current);
		if (Current.Num() != InCachedValues->Num())
		{
			return true;
		}
		for (int32 Index = 0; Index < Current.Num(); ++Index)
		{
			if (!FMath::IsNearlyEqual(Current[Index], (*InCachedValues)[Index]))
			{
				return true;
			}
		}
		return false;
	}

	/** Resolve the Curve Editor model whose curve is InChannel (identity compare on GetCurve()), or unset when the
	 *  channel isn't shown. Resolved fresh so it survives FCurveModelID churn. */
	TOptional<FCurveModelID> FindCurveModelForChannel(const FCurveEditor& InCurveEditor, const void* InChannel)
	{
		for (const TPair<FCurveModelID, TUniquePtr<FCurveModel>>& Pair : InCurveEditor.GetCurves())
		{
			if (Pair.Value && Pair.Value->GetCurve() == InChannel)
			{
				return Pair.Key;
			}
		}
		return {};
	}

	/** True if the section treats InChannel as a switch (space/constraint) channel. */
	bool IsSectionSwitchChannel(const UObject* InSection, const FMovieSceneChannel* InChannel)
	{
		const IMovieSceneKeyExemptionsSection* Exemptions = Cast<IMovieSceneKeyExemptionsSection>(InSection);
		return Exemptions && Exemptions->IsSwitchChannel(InChannel);
	}

	/** True if Sequencer's key selection holds a key on a non-switch channel (an unresolved key counts as one). */
	bool SequencerSelectionHasNonSwitchKey(const UE::Sequencer::FSequencerSelection& InSelection)
	{
		using namespace UE::Sequencer;
		for (const FKeyHandle Key : InSelection.KeySelection)
		{
			const TViewModelPtr<FChannelModel> ChannelModel = InSelection.KeySelection.GetModelForKey(Key);
			if (!ChannelModel || !IsSectionSwitchChannel(ChannelModel->GetSection(), ChannelModel->GetChannel()))
			{
				return true;
			}
		}
		return false;
	}

	/** True if the Curve Editor selection holds a key on a non-switch curve (an unresolved curve counts as one). */
	bool CurveEditorSelectionHasNonSwitchKey(const FCurveEditor& InCurveEditor)
	{
		for (const TPair<FCurveModelID, FKeyHandleSet>& Pair : InCurveEditor.GetSelection().GetAll())
		{
			const FCurveModel* Model = InCurveEditor.FindCurve(Pair.Key);
			if (Pair.Value.Num() > 0 && !(Model && Model->DrivesOtherKeysOnMove()))
			{
				return true;
			}
		}
		return false;
	}

	/** The channel's current key handle at InFrame, or unset when the channel has no key there. */
	template<typename ChannelType>
	TOptional<FKeyHandle> KeyHandleAtFrame(ChannelType* InChannel, FFrameNumber InFrame)
	{
		if (!InChannel)
		{
			return {};
		}
		auto Data = InChannel->GetData();
		const int32 Index = FindKeyIndexAtFrame(Data, InFrame);
		if (Index == INDEX_NONE)
		{
			return {};
		}
		return Data.GetHandle(Index);
	}

	/** True if the channel's key at InFrame is currently selected (as a key point) in the Curve Editor. */
	template<typename ChannelType>
	bool IsChannelKeySelectedAtFrame(const FCurveEditor& InCurveEditor, ChannelType* InChannel, FFrameNumber InFrame)
	{
		const TOptional<FKeyHandle> Handle = KeyHandleAtFrame(InChannel, InFrame);
		if (!Handle.IsSet())
		{
			return false;
		}
		const TOptional<FCurveModelID> ModelId = FindCurveModelForChannel(InCurveEditor, static_cast<const void*>(InChannel));
		if (!ModelId.IsSet())
		{
			return false;
		}
		return InCurveEditor.GetSelection().Contains(*ModelId, *Handle, ECurvePointType::Key);
	}

	/** Re-select the channel's key at InFrame if present and not already selected (additive - never deselects).
	 *  No-op when the channel isn't shown. Returns true if it added to the selection. */
	template<typename ChannelType>
	bool ReselectChannelKeyAtFrame(FCurveEditor& InCurveEditor, ChannelType* InChannel, FFrameNumber InFrame)
	{
		const TOptional<FKeyHandle> Handle = KeyHandleAtFrame(InChannel, InFrame);
		if (!Handle.IsSet())
		{
			return false;
		}
		const TOptional<FCurveModelID> ModelId = FindCurveModelForChannel(InCurveEditor, static_cast<const void*>(InChannel));
		if (!ModelId.IsSet())
		{
			return false;
		}
		FCurveEditorSelection& Selection = InCurveEditor.GetSelection();
		if (Selection.Contains(*ModelId, *Handle, ECurvePointType::Key))
		{
			return false;
		}
		Selection.Add(*ModelId, ECurvePointType::Key, *Handle);
		return true;
	}

	/** Remove the channel's key at InFrame from a captured selection snapshot, if present. The moving boundary pair is
	 *  pruned here so the verbatim snapshot restore holds no stale handles; it is re-selected by frame afterwards. */
	template<typename ChannelType>
	void PruneChannelKeyFromSnapshot(const FCurveEditor& InCurveEditor, ChannelType* InChannel, FFrameNumber InFrame,
		TMap<FCurveModelID, FKeyHandleSet>& InOutSnapshot)
	{
		const TOptional<FKeyHandle> Handle = KeyHandleAtFrame(InChannel, InFrame);
		if (!Handle.IsSet())
		{
			return;
		}
		const TOptional<FCurveModelID> ModelId = FindCurveModelForChannel(InCurveEditor, static_cast<const void*>(InChannel));
		if (!ModelId.IsSet())
		{
			return;
		}
		if (FKeyHandleSet* HandleSet = InOutSnapshot.Find(*ModelId))
		{
			HandleSet->Remove(*Handle, ECurvePointType::Key);
		}
	}

	// Wind one rotation channel's keys in [InLo, InHi] against their predecessor, then carry the shift applied to the last
	// key in range onto the following stretch (up to the next 1-tick pair) so it meets the range without a jump.
	template<typename ChannelType>
	bool WindRotationChannel(ChannelType* InChannel, FFrameNumber InLo, FFrameNumber InHi, bool bSkipOneTickPairs)
	{
		if (!InChannel)
		{
			return false;
		}
		auto Data = InChannel->GetData();
		const TArrayView<const FFrameNumber> Times = Data.GetTimes();
		auto Values = Data.GetValues();
		auto IsOneTickPair = [&Times, bSkipOneTickPairs](int32 Index)
		{
			return bSkipOneTickPairs && (Times[Index] - Times[Index - 1]).Value <= 1;
		};

		bool bChanged = false;
		decltype(Values[0].Value) LastShift = 0;
		int32 Index = FMath::Max(Algo::LowerBound(Times, InLo), 1);
		for (; Index < Times.Num() && Times[Index] <= InHi; ++Index)
		{
			LastShift = 0;
			// A key 1 tick after the previous one starts fresh.
			if (IsOneTickPair(Index))
			{
				continue;
			}
			auto Wound = Values[Index].Value;
			FMath::WindRelativeAnglesDegrees(Values[Index - 1].Value, Wound);
			LastShift = Wound - Values[Index].Value;
			bChanged |= LastShift != 0;
			Values[Index].Value = Wound;
		}

		// Shift the stretch after the range by the same amount (keeps its authored deltas).
		if (LastShift != 0)
		{
			for (int32 Shift = Index; Shift < Times.Num() && !IsOneTickPair(Shift); ++Shift)
			{
				Values[Shift].Value += LastShift;
			}
		}
		return bChanged;
	}
}

bool IsSwitchBoundaryTickShorterThanFrame(const UMovieSceneSection* InSection)
{
	const UMovieScene* MovieScene = InSection ? InSection->GetTypedOuter<UMovieScene>() : nullptr;
	return MovieScene && MovieScene->GetTickResolution().AsDecimal() > MovieScene->GetDisplayRate().AsDecimal();
}

bool WindSwitchBoundaryRotation(
	const UMovieSceneSection* InSection,
	const TArray<FMovieSceneFloatChannel*>& InFloatRotationChannels,
	const TArray<FMovieSceneDoubleChannel*>& InDoubleRotationChannels,
	FFrameNumber InLo, FFrameNumber InHi)
{
	using namespace UE::MovieSceneTools::SwitchBoundaryTrackerPrivate;

	const bool bSkipOneTickPairs = IsSwitchBoundaryTickShorterThanFrame(InSection);
	bool bChanged = false;
	for (FMovieSceneFloatChannel* Channel : InFloatRotationChannels) { bChanged |= WindRotationChannel(Channel, InLo, InHi, bSkipOneTickPairs); }
	for (FMovieSceneDoubleChannel* Channel : InDoubleRotationChannels) { bChanged |= WindRotationChannel(Channel, InLo, InHi, bSkipOneTickPairs); }
	return bChanged;
}

void RelocateSweptSwitchBoundaryPair(
	const TArray<FMovieSceneFloatChannel*>& InFloatChannels,
	const TArray<FMovieSceneDoubleChannel*>& InDoubleChannels,
	FFrameNumber InOldFrame, FFrameNumber InNewFrame, bool bOldFrameAuthored,
	const FSwitchBoundaryPairValues& InCarriedPair,
	TFunctionRef<void(const TArray<FFrameNumber>& InFlipFrames)> InReexpressFlippedFrames)
{
	auto FrameHasAnyCompanionKey = [&InFloatChannels, &InDoubleChannels](FFrameNumber Frame) -> bool
	{
		for (FMovieSceneFloatChannel* Channel : InFloatChannels)
		{
			if (Channel && Channel->GetData().GetTimes().Contains(Frame))
			{
				return true;
			}
		}
		for (FMovieSceneDoubleChannel* Channel : InDoubleChannels)
		{
			if (Channel && Channel->GetData().GetTimes().Contains(Frame))
			{
				return true;
			}
		}
		return false;
	};

	// An occupied destination holds an authored key (or the boundary's own T) the relocation must not overwrite.
	// Captured before any write so a freshly-relocated T-1 cannot be mistaken for a pre-existing key.
	const bool bDestinationOccupied = FrameHasAnyCompanionKey(InNewFrame);

	// Capture the moving pair's raw values (T at InOldFrame, T-1 at InOldFrame-1) to relocate verbatim - no pose re-derive.
	auto CaptureKeyValue = [](auto* InChannel, FFrameNumber InFrame, auto& OutValue)
	{
		OutValue.Reset();
		if (!InChannel)
		{
			return;
		}
		const TArrayView<const FFrameNumber> Times = InChannel->GetData().GetTimes();
		for (int32 Index = 0; Index < Times.Num(); ++Index)
		{
			if (Times[Index] == InFrame)
			{
				OutValue = InChannel->GetData().GetValues()[Index];
				return;
			}
		}
	};
	TArray<TOptional<FMovieSceneFloatValue>> FloatBoundaryT, FloatBoundaryT1;
	TArray<TOptional<FMovieSceneDoubleValue>> DoubleBoundaryT, DoubleBoundaryT1;
	FloatBoundaryT.SetNum(InFloatChannels.Num());
	FloatBoundaryT1.SetNum(InFloatChannels.Num());
	DoubleBoundaryT.SetNum(InDoubleChannels.Num());
	DoubleBoundaryT1.SetNum(InDoubleChannels.Num());
	for (int32 Index = 0; Index < InFloatChannels.Num(); ++Index)
	{
		CaptureKeyValue(InFloatChannels[Index], InOldFrame,     FloatBoundaryT[Index]);
		CaptureKeyValue(InFloatChannels[Index], InOldFrame - 1, FloatBoundaryT1[Index]);
	}
	for (int32 Index = 0; Index < InDoubleChannels.Num(); ++Index)
	{
		CaptureKeyValue(InDoubleChannels[Index], InOldFrame,     DoubleBoundaryT[Index]);
		CaptureKeyValue(InDoubleChannels[Index], InOldFrame - 1, DoubleBoundaryT1[Index]);
	}

	// Prefer the tracker's carried pair over what sits at InOldFrame: after a sweep over an authored frame InOldFrame
	// holds the swept key's value, not the switch's. Unset carried arrays leave the InOldFrame capture standing.
	for (int32 Index = 0; Index < InFloatChannels.Num(); ++Index)
	{
		if (InCarriedPair.FloatT.IsValidIndex(Index) && InCarriedPair.FloatT[Index].IsSet())
		{
			FloatBoundaryT[Index] = InCarriedPair.FloatT[Index];
		}
		if (InCarriedPair.FloatT1.IsValidIndex(Index) && InCarriedPair.FloatT1[Index].IsSet())
		{
			FloatBoundaryT1[Index] = InCarriedPair.FloatT1[Index];
		}
	}
	for (int32 Index = 0; Index < InDoubleChannels.Num(); ++Index)
	{
		if (InCarriedPair.DoubleT.IsValidIndex(Index) && InCarriedPair.DoubleT[Index].IsSet())
		{
			DoubleBoundaryT[Index] = InCarriedPair.DoubleT[Index];
		}
		if (InCarriedPair.DoubleT1.IsValidIndex(Index) && InCarriedPair.DoubleT1[Index].IsSet())
		{
			DoubleBoundaryT1[Index] = InCarriedPair.DoubleT1[Index];
		}
	}

	// Collect the frames that flip sides of the boundary (excluding the switch's own sub-tick pair) and hand them to the
	// subsystem callback to re-express.
	{
		TSet<FFrameNumber> CompanionTimes;
		for (FMovieSceneFloatChannel* Channel : InFloatChannels)
		{
			if (Channel)
			{
				for (const FFrameNumber& Time : Channel->GetData().GetTimes())
				{
					CompanionTimes.Add(Time);
				}
			}
		}
		for (FMovieSceneDoubleChannel* Channel : InDoubleChannels)
		{
			if (Channel)
			{
				for (const FFrameNumber& Time : Channel->GetData().GetTimes())
				{
					CompanionTimes.Add(Time);
				}
			}
		}

		TArray<FFrameNumber> FlipFrames;
		for (const FFrameNumber& Time : CompanionTimes)
		{
			// Skip the switch's own sub-tick T-1 companions, and InOldFrame's relocated key unless it sat on authored
			// content; InNewFrame stays because the flip test below handles it.
			if (Time == InOldFrame - 1 || Time == InNewFrame - 1)
			{
				continue;
			}
			if (Time == InOldFrame && !bOldFrameAuthored)
			{
				continue;
			}

			// Flip iff the frame's side of the switch changes between the old and the new switch position.
			const bool bWasAfter = Time >= InOldFrame;
			const bool bNowAfter = Time >= InNewFrame;
			if (bWasAfter != bNowAfter)
			{
				FlipFrames.Add(Time);
			}
		}

		if (FlipFrames.Num() > 0)
		{
			InReexpressFlippedFrames(FlipFrames);
		}
	}

	// 1) Relocate the moving pair to the new position unchanged: T-1 to InNewFrame-1 always, T to InNewFrame only when
	//    the destination is empty (an occupied one holds authored content to keep). Sources are removed in step 2.
	auto WriteKeyValue = [](auto* InChannel, FFrameNumber InFrame, const auto& InValue)
	{
		if (!InChannel || !InValue.IsSet())
		{
			return;
		}
		auto Data = InChannel->GetData();
		const TArrayView<const FFrameNumber> Times = Data.GetTimes();
		for (int32 Index = 0; Index < Times.Num(); ++Index)
		{
			if (Times[Index] == InFrame)
			{
				Data.GetValues()[Index] = InValue.GetValue();
				return;
			}
		}
		Data.AddKey(InFrame, InValue.GetValue());
	};
	for (int32 Index = 0; Index < InFloatChannels.Num(); ++Index)
	{
		WriteKeyValue(InFloatChannels[Index], InNewFrame - 1, FloatBoundaryT1[Index]);
		if (!bDestinationOccupied)
		{
			WriteKeyValue(InFloatChannels[Index], InNewFrame, FloatBoundaryT[Index]);
		}
	}
	for (int32 Index = 0; Index < InDoubleChannels.Num(); ++Index)
	{
		WriteKeyValue(InDoubleChannels[Index], InNewFrame - 1, DoubleBoundaryT1[Index]);
		if (!bDestinationOccupied)
		{
			WriteKeyValue(InDoubleChannels[Index], InNewFrame, DoubleBoundaryT[Index]);
		}
	}

	// 2) Vacate the old position so the pair follows the switch. A sub-frame T-1 at InOldFrame-1 only exists as a
	//    boundary companion, proving InOldFrame is the boundary's own T, so removing it deletes no user key.
	auto RemoveKeyAtFrame = [](auto* Channel, FFrameNumber Frame)
	{
		if (!Channel)
		{
			return;
		}
		auto Data = Channel->GetData();
		const TArrayView<const FFrameNumber> Times = Data.GetTimes();
		for (int32 Index = 0; Index < Times.Num(); ++Index)
		{
			if (Times[Index] == Frame)
			{
				Data.RemoveKey(Index);
				return;
			}
		}
	};
	// Never touch the pair just written at InNewFrame / InNewFrame-1. Defensive: switch keys snap to display-rate
	// frames far apart, but this keeps a hypothetical tick-adjacent drag from deleting the freshly-keyed boundary.
	auto RemoveVacatedFrame = [&InFloatChannels, &InDoubleChannels, &RemoveKeyAtFrame, InNewFrame](FFrameNumber Frame)
	{
		if (Frame == InNewFrame || Frame == InNewFrame - 1)
		{
			return;
		}
		for (FMovieSceneFloatChannel* Channel : InFloatChannels)
		{
			RemoveKeyAtFrame(Channel, Frame);
		}
		for (FMovieSceneDoubleChannel* Channel : InDoubleChannels)
		{
			RemoveKeyAtFrame(Channel, Frame);
		}
	};

	if (FrameHasAnyCompanionKey(InOldFrame - 1))
	{
		RemoveVacatedFrame(InOldFrame - 1);
		// Keep InOldFrame when it held authored content the boundary landed on; otherwise it is the boundary's own key
		// that slid onto an empty frame, so vacate it too.
		if (!bOldFrameAuthored)
		{
			RemoveVacatedFrame(InOldFrame);
		}
	}

	// 3) Re-solve tangents on the channels we touched: steps 1-2 moved raw values and left stale neighbour handles.
	//    AutoSetTangents only recomputes auto/smart/linear keys, so it never clobbers explicit tangents.
	for (FMovieSceneFloatChannel* Channel : InFloatChannels)
	{
		if (Channel)
		{
			Channel->AutoSetTangents();
		}
	}
	for (FMovieSceneDoubleChannel* Channel : InDoubleChannels)
	{
		if (Channel)
		{
			Channel->AutoSetTangents();
		}
	}
}

FSequencerSwitchBoundaryTracker::FSequencerSwitchBoundaryTracker(TWeakPtr<ISequencer> InSequencer)
	: WeakSequencer(InSequencer)
{
}

FSequencerSwitchBoundaryTracker::~FSequencerSwitchBoundaryTracker()
{
	UntrackAll();
}

TSharedPtr<FCurveEditor> FSequencerSwitchBoundaryTracker::ResolveCurveEditor() const
{
	// Null at every hop: the Curve Editor is optional (its tab may be closed) and the sequence can be tearing down.
	// A null result simply means "no selection to read/restore" - every caller treats it as a no-op.
	const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer)
	{
		return nullptr;
	}

	const TSharedPtr<UE::Sequencer::FSequencerEditorViewModel> ViewModel = Sequencer->GetViewModel();
	if (!ViewModel)
	{
		return nullptr;
	}

	const UE::Sequencer::FCurveEditorExtension* CurveEditorExtension = ViewModel->CastDynamic<UE::Sequencer::FCurveEditorExtension>();
	if (!CurveEditorExtension)
	{
		return nullptr;
	}

	return CurveEditorExtension->GetCurveEditor();
}

void FSequencerSwitchBoundaryTracker::AddInterface(TSharedRef<ISwitchBoundaryInterface> InInterface)
{
	Interfaces.AddUnique(InInterface);
}

void FSequencerSwitchBoundaryTracker::TrackSection(UMovieSceneSection* InSection)
{
	if (!InSection)
	{
		return;
	}

	const FObjectKey Key(InSection);
	FTrackedSection& Tracked = TrackedSections.FindOrAdd(Key);
	Tracked.Section = InSection;

	// Bind the section signature exactly once — this is the coarse gate + the only signal for value edits.
	if (!Tracked.SignatureHandle.IsValid())
	{
		TWeakObjectPtr<UMovieSceneSection> WeakSection(InSection);
		Tracked.SignatureHandle = InSection->OnSignatureChanged().AddRaw(
			this, &FSequencerSwitchBoundaryTracker::OnSectionSignatureChanged, WeakSection);
	}

	// (Re)discover boundaries and take a fresh baseline snapshot. TrackSection is idempotent and may be
	// called again as additional space/constraint channels appear on the same section.
	SnapshotSection(Tracked);
}

void FSequencerSwitchBoundaryTracker::UntrackSection(UMovieSceneSection* InSection)
{
	if (!InSection)
	{
		return;
	}

	const FObjectKey Key(InSection);
	if (FTrackedSection* Tracked = TrackedSections.Find(Key))
	{
		if (Tracked->SignatureHandle.IsValid())
		{
			InSection->OnSignatureChanged().Remove(Tracked->SignatureHandle);
		}
		TrackedSections.Remove(Key);
		PendingSections.Remove(Key);
		PendingCompensations.Remove(Key);
		SwitchKeyMovedSections.Remove(Key);
		AuthoredBoundaryFrames.Remove(Key);
		BoundaryPairValues.Remove(Key);
		KeyDragStarts.Remove(Key);
	}
}

void FSequencerSwitchBoundaryTracker::UntrackAll()
{
	for (TPair<FObjectKey, FTrackedSection>& Pair : TrackedSections)
	{
		if (UMovieSceneSection* Section = Pair.Value.Section.Get())
		{
			if (Pair.Value.SignatureHandle.IsValid())
			{
				Section->OnSignatureChanged().Remove(Pair.Value.SignatureHandle);
			}
		}
	}
	TrackedSections.Reset();
	PendingSections.Reset();
	PendingCompensations.Reset();
	SwitchKeyMovedSections.Reset();
	AuthoredBoundaryFrames.Empty();
	BoundaryPairValues.Empty();
	KeyDragStarts.Empty();
	DragHasNonSwitchKeys.Reset();
	for (const TSharedRef<ISwitchBoundaryInterface>& Interface : Interfaces)
	{
		Interface->OnSwitchDragEnded();
	}
	bWasDraggingSwitchKeys = false;
}

void FSequencerSwitchBoundaryTracker::RebindAndResnapshot()
{
	// Undo/redo drops transient state and can leave stale signature bindings; rebuild everything and
	// re-baseline so the next Tick sees matching signatures and does not treat the undo as an edit.
	for (auto It = TrackedSections.CreateIterator(); It; ++It)
	{
		UMovieSceneSection* Section = It.Value().Section.Get();
		if (!Section)
		{
			It.RemoveCurrent();
			continue;
		}

		if (It.Value().SignatureHandle.IsValid())
		{
			Section->OnSignatureChanged().Remove(It.Value().SignatureHandle);
			It.Value().SignatureHandle.Reset();
		}

		TWeakObjectPtr<UMovieSceneSection> WeakSection(Section);
		It.Value().SignatureHandle = Section->OnSignatureChanged().AddRaw(
			this, &FSequencerSwitchBoundaryTracker::OnSectionSignatureChanged, WeakSection);

		SnapshotSection(It.Value());
	}
	PendingSections.Reset();

	// A stale switch-move claim would suppress the first post-undo companion edit (it gates Route B, and unlike the
	// snapshot baselines it does not self-heal on re-snapshot); drop it here rather than rely on a Tick to clear it.
	SwitchKeyMovedSections.Reset();

	// Undo/redo can't reconstruct how each boundary reached its frame; reset provenance so a post-undo drag never
	// treats a stale record as authored (the adapters' FrameHasAnyCompanionKey guard still covers the worst case).
	AuthoredBoundaryFrames.Empty();
	BoundaryPairValues.Empty();

	// Same reasoning for the per-key drag-start map + adapter keep-world scratch: a post-undo drag must not read a
	// drag-start frame captured before the undo.
	KeyDragStarts.Empty();
	DragHasNonSwitchKeys.Reset();
	for (const TSharedRef<ISwitchBoundaryInterface>& Interface : Interfaces)
	{
		Interface->OnSwitchDragEnded();
	}
	bWasDraggingSwitchKeys = false;
}

void FSequencerSwitchBoundaryTracker::OnSectionSignatureChanged(TWeakObjectPtr<UMovieSceneSection> InSection)
{
	// bReacting: our own compensation writes bump the section signature; don't re-enqueue the section for a redundant
	// deferred pass (and don't let a future mutating ProcessSection re-enter on our own edits).
	if (bHandlingEdit || bReacting || !InSection.IsValid())
	{
		return;
	}

	// Modify() broadcasts before the mutation is applied, so post-edit state isn't readable yet — defer to Tick.
	PendingSections.Add(FObjectKey(InSection.Get()));
}

void FSequencerSwitchBoundaryTracker::SnapshotBoundary(FBoundarySnapshot& InOutSnapshot)
{
	using namespace UE::MovieSceneTools::SwitchBoundaryTrackerPrivate;

	ISwitchBoundaryInterface* Owner = InOutSnapshot.Boundary.Owner;
	if (!Owner)
	{
		return;
	}

	InOutSnapshot.BoundaryFrames.Reset();
	InOutSnapshot.SwitchKeys.Reset();
	InOutSnapshot.CompanionKeys.Reset();

	Owner->GetBoundaryFrames(InOutSnapshot.Boundary, InOutSnapshot.BoundaryFrames);

	TArray<TPair<FKeyHandle, FFrameNumber>> SwitchKeys;
	Owner->GetSwitchKeys(InOutSnapshot.Boundary, SwitchKeys);
	for (const TPair<FKeyHandle, FFrameNumber>& SwitchKey : SwitchKeys)
	{
		InOutSnapshot.SwitchKeys.Add(SwitchKey.Key, SwitchKey.Value);
	}

	// Boundary-adjacent frames = every boundary T and its T-1 partner.
	TSet<FFrameNumber> BoundaryFrameSet;
	BoundaryFrameSet.Reserve(InOutSnapshot.BoundaryFrames.Num() * 2);
	for (const FFrameNumber& BoundaryTime : InOutSnapshot.BoundaryFrames)
	{
		BoundaryFrameSet.Add(BoundaryTime);
		BoundaryFrameSet.Add(BoundaryTime - 1);
	}

	TArray<FMovieSceneFloatChannel*> FloatChannels;
	TArray<FMovieSceneDoubleChannel*> DoubleChannels;
	Owner->GetCompanionChannels(InOutSnapshot.Boundary, FloatChannels, DoubleChannels);
	for (FMovieSceneFloatChannel* Channel : FloatChannels)
	{
		SnapshotChannelKeys(Channel, BoundaryFrameSet, InOutSnapshot.CompanionKeys);
	}
	for (FMovieSceneDoubleChannel* Channel : DoubleChannels)
	{
		SnapshotChannelKeys(Channel, BoundaryFrameSet, InOutSnapshot.CompanionKeys);
	}

	// Cache per-(frame, channel-position) values for the Req 1 value-diff (detecting which side a value edit changed).
	InOutSnapshot.CompanionValuesByFrame.Reset();
	for (const FFrameNumber& Frame : BoundaryFrameSet)
	{
		TArray<double> Values;
		BuildCompanionValuesAtFrame(FloatChannels, DoubleChannels, Frame, Values);
		InOutSnapshot.CompanionValuesByFrame.Add(Frame, MoveTemp(Values));
	}
}

void FSequencerSwitchBoundaryTracker::SnapshotSection(FTrackedSection& InOutTracked)
{
	UMovieSceneSection* Section = InOutTracked.Section.Get();
	if (!Section)
	{
		return;
	}

	InOutTracked.Boundaries.Reset();

	TArray<FSwitchBoundaryChannel> Discovered;
	for (const TSharedRef<ISwitchBoundaryInterface>& Interface : Interfaces)
	{
		Interface->GetSwitchChannels(Section, Discovered);
	}

	InOutTracked.Boundaries.Reserve(Discovered.Num());
	for (const FSwitchBoundaryChannel& Boundary : Discovered)
	{
		FBoundarySnapshot Snapshot;
		Snapshot.Boundary = Boundary;
		SnapshotBoundary(Snapshot);
		InOutTracked.Boundaries.Add(MoveTemp(Snapshot));
	}

	InOutTracked.LastSignature = Section->GetSignature();
}

void FSequencerSwitchBoundaryTracker::ProcessSection(FTrackedSection& InOutTracked)
{
	using namespace UE::MovieSceneTools::SwitchBoundaryTrackerPrivate;

	UMovieSceneSection* Section = InOutTracked.Section.Get();
	if (!Section)
	{
		return;
	}

	// Re-discover current boundaries so we never dereference a switch-channel pointer that a channel-proxy
	// rebuild may have invalidated. Match each freshly-discovered boundary to its snapshot by identity.
	TArray<FSwitchBoundaryChannel> Current;
	for (const TSharedRef<ISwitchBoundaryInterface>& Interface : Interfaces)
	{
		Interface->GetSwitchChannels(Section, Current);
	}

	// Re-baseline to the current state (reusing the discovery above) so the next signature bump — including
	// our own future reaction writes — is a no-op unless something genuinely changed.
	TArray<FBoundarySnapshot> OldBoundaries = MoveTemp(InOutTracked.Boundaries);

	TArray<FBoundarySnapshot> NewBoundaries;
	NewBoundaries.Reserve(Current.Num());
	for (const FSwitchBoundaryChannel& Boundary : Current)
	{
		FBoundarySnapshot Snapshot;
		Snapshot.Boundary = Boundary;
		SnapshotBoundary(Snapshot);

		// Carry the pre-edit baseline forward (only when boundary frames are unchanged) so CompensateSection diffs
		// against the last compensated pose, not a mid-drag one - differing frames mean the boundary moved.
		const FBoundarySnapshot* Old = OldBoundaries.FindByPredicate(
			[&Boundary](const FBoundarySnapshot& InOld)
			{
				return InOld.Boundary.Owner == Boundary.Owner
					&& InOld.Boundary.ControlName == Boundary.ControlName
					&& InOld.Boundary.ChildHash == Boundary.ChildHash;
			});
		if (Old && Old->BoundaryFrames == Snapshot.BoundaryFrames)
		{
			Snapshot.CompanionValuesByFrame = Old->CompanionValuesByFrame;
		}

		NewBoundaries.Add(MoveTemp(Snapshot));
	}
	InOutTracked.Boundaries = MoveTemp(NewBoundaries);
	InOutTracked.LastSignature = Section->GetSignature();
}

bool FSequencerSwitchBoundaryTracker::IsCompanionBoundaryEditOwnedBySwitchMove(UMovieSceneSection* InSection) const
{
	return SwitchKeyMovedSections.Contains(FObjectKey(InSection));
}

void FSequencerSwitchBoundaryTracker::EnqueueSectionForCompensation(UMovieSceneSection* InSection)
{
	// Our own compensation writes broadcast channel events; those must not re-queue as user edits.
	if (bReacting || !InSection || !TrackedSections.Contains(FObjectKey(InSection)))
	{
		return;
	}

	if (IsCompanionBoundaryEditOwnedBySwitchMove(InSection))
	{
		return;
	}

	PendingCompensations.Add(FObjectKey(InSection));
}

void FSequencerSwitchBoundaryTracker::FlushPendingCompensations()
{
	// Never react while undo/redo replays a transaction (EnqueueSectionForCompensation's callers already gate on
	// GIsTransacting; this is belt-and-braces for the Tick entry point).
	if (GIsTransacting || PendingCompensations.Num() == 0)
	{
		return;
	}

	// CompensateSection's writes can re-enter EnqueueSectionForCompensation, so drain into a local set first.
	TSet<FObjectKey> ToCompensate = MoveTemp(PendingCompensations);
	PendingCompensations.Reset();

	for (const FObjectKey& Key : ToCompensate)
	{
		const FTrackedSection* Tracked = TrackedSections.Find(Key);
		if (!Tracked)
		{
			continue;
		}

		if (UMovieSceneSection* Section = Tracked->Section.Get())
		{
			CompensateSection(Section);
		}
	}
}

void FSequencerSwitchBoundaryTracker::Tick()
{
	if (bHandlingEdit)
	{
		return;
	}

	// Repair sections queued by a direct curve-editor / keyframe edit here, not inline in the enqueue call: that
	// lands where Section->Modify() is disallowed, whereas by now the edit's transaction has closed.
	FlushPendingCompensations();

	// A switch-key drag has fully ended once no move happened this burst AND no transaction is open (the interactive drag
	// holds one across mouse moves and pauses, closing on release); drop the per-key drag-start map + adapter keep-world
	// scratch so the next drag starts fresh and neither map leaks across a session. The no-move check keeps a continuous
	// drag (a move every frame) from ever clearing mid-drag, independent of the transaction model.
	if (bWasDraggingSwitchKeys && SwitchKeyMovedSections.IsEmpty() && !(GEditor && GEditor->IsTransactionActive()))
	{
		KeyDragStarts.Reset();
		DragHasNonSwitchKeys.Reset();
		for (const TSharedRef<ISwitchBoundaryInterface>& Interface : Interfaces)
		{
			Interface->OnSwitchDragEnded();
		}
		bWasDraggingSwitchKeys = false;
	}

	// A switch-key move only owns Route B for the burst that produced it; that burst ends at this flush. Reset the
	// claim so a later standalone companion edit (no switch-key move) compensates as usual.
	SwitchKeyMovedSections.Reset();

	// Prune sections whose UObject has gone away. Drop every per-section map keyed by this section - a section GC'd
	// without an explicit UntrackSection would otherwise leak its frozen pair values under a stale FObjectKey.
	for (auto It = TrackedSections.CreateIterator(); It; ++It)
	{
		if (!It.Value().Section.Get())
		{
			PendingSections.Remove(It.Key());
			BoundaryPairValues.Remove(It.Key());
			KeyDragStarts.Remove(It.Key());
			It.RemoveCurrent();
		}
	}

	if (PendingSections.Num() == 0)
	{
		return;
	}

	TSet<FObjectKey> ToProcess = MoveTemp(PendingSections);
	PendingSections.Reset();

	TGuardValue<bool> ReentranceGuard(bHandlingEdit, true);

	for (const FObjectKey& Key : ToProcess)
	{
		FTrackedSection* Tracked = TrackedSections.Find(Key);
		if (!Tracked)
		{
			continue;
		}

		UMovieSceneSection* Section = Tracked->Section.Get();
		if (!Section)
		{
			continue;
		}

		// Undo/redo: never treat as an edit — just re-baseline (PostUndo already re-snapshots, this is belt-and-braces).
		if (GIsTransacting)
		{
			SnapshotSection(*Tracked);
			continue;
		}

		// Skip spurious re-broadcasts (outer-chain signature regen with no real change on this section).
		const FGuid CurrentSignature = Section->GetSignature();
		if (CurrentSignature == Tracked->LastSignature)
		{
			continue;
		}

		// ProcessSection diffs against the snapshot and re-baselines to current state before returning.
		ProcessSection(*Tracked);
	}
}

void FSequencerSwitchBoundaryTracker::DispatchSwitchKeyMoved(UMovieSceneSection* InSection, const FMovieSceneChannel* InChannel,
	TArrayView<const FKeyMoveEventItem> InMovedItems)
{
	using namespace UE::MovieSceneTools::SwitchBoundaryTrackerPrivate;

	if (bReacting || !InSection || !InChannel)
	{
		return;
	}

	// Resolve the live boundary for the channel that fired.
	TArray<FSwitchBoundaryChannel> Current;
	for (const TSharedRef<ISwitchBoundaryInterface>& Interface : Interfaces)
	{
		Interface->GetSwitchChannels(InSection, Current);
	}
	const FSwitchBoundaryChannel* CurrentBoundary = Current.FindByPredicate(
		[InChannel](const FSwitchBoundaryChannel& InBoundary)
		{
			return InBoundary.SwitchChannel == InChannel;
		});
	if (!CurrentBoundary)
	{
		return;
	}

	// This switch-key move (Route A) owns the boundary's companion pair for the rest of the burst, so Route B must not
	// also react: claim the section and drop any companion edit already queued this burst.
	if (!InMovedItems.IsEmpty())
	{
		SwitchKeyMovedSections.Add(FObjectKey(InSection));
		PendingCompensations.Remove(FObjectKey(InSection));
		bWasDraggingSwitchKeys = true;
	}

	// Fires inside the tool's key-move transaction, so the reconcile shares its undo and the rig re-evaluates with
	// the moved keys (a deferred Tick caused stale-eval + double-undo). The guard blocks our own writes re-entering.
	TGuardValue<bool> ReactGuard(bReacting, true);
	InSection->Modify();

	TArray<FMovieSceneFloatChannel*> FloatChannels;
	TArray<FMovieSceneDoubleChannel*> DoubleChannels;
	CurrentBoundary->Owner->GetCompanionChannels(*CurrentBoundary, FloatChannels, DoubleChannels);

	// Per-boundary state key: the switch channel (identity only) so two constraints on one child stay separate.
	const TTuple<const void*, FName, int32> IdKey(
		static_cast<const void*>(CurrentBoundary->SwitchChannel), CurrentBoundary->ControlName, CurrentBoundary->ChildHash);
	TSet<FFrameNumber>& AuthoredFrames = AuthoredBoundaryFrames.FindOrAdd(FObjectKey(InSection)).FindOrAdd(IdKey);

	// The switch's own pair values, carried across the drag so a transit over an authored frame does not make the next
	// event adopt the swept key's value. Resolved once for the same reason as AuthoredFrames; only its arrays mutate below.
	FSwitchBoundaryPairValues& CarriedPair = BoundaryPairValues.FindOrAdd(FObjectKey(InSection)).FindOrAdd(IdKey);

	// Per switch key on this channel: current frame -> its stable drag-start frame (re-keyed as each key moves below).
	TMap<FFrameNumber, FFrameNumber>& KeyStarts = KeyDragStarts.FindOrAdd(FObjectKey(InSection)).FindOrAdd(IdKey);

	// New-drag detection: a continuous drag re-broadcasts contiguous positions. If the incoming Frame doesn't continue the
	// recorded anchor, the user grabbed a different key (or this is the first grab).
	const bool bNewGrab = !InMovedItems.IsEmpty()
		&& (!CarriedPair.ContiguityAnchor.IsSet() || CarriedPair.ContiguityAnchor.GetValue() != InMovedItems[0].Frame);
	// A different key was grabbed: clear the stale pair + authored-frame set to re-freeze.
	if (bNewGrab && CarriedPair.ContiguityAnchor.IsSet())
	{
		CarriedPair = FSwitchBoundaryPairValues();
		AuthoredFrames.Reset();
	}

	// Snapshot the boundary's own pair (T at InFrame, T-1 at InFrame-1) into OutPair by GetCompanionChannels order.
	// Only meaningful while InFrame still holds the switch's own T (a non-authored old frame).
	auto ReadChannelValueAt = [](auto* InChannel, FFrameNumber InFrame, auto& OutOptional)
	{
		OutOptional.Reset();
		if (!InChannel)
		{
			return;
		}
		const TArrayView<const FFrameNumber> Times = InChannel->GetData().GetTimes();
		for (int32 Index = 0; Index < Times.Num(); ++Index)
		{
			if (Times[Index] == InFrame)
			{
				OutOptional = InChannel->GetData().GetValues()[Index];
				return;
			}
		}
	};
	auto SnapshotGenuinePair = [&FloatChannels, &DoubleChannels, &ReadChannelValueAt](FFrameNumber InFrame, FSwitchBoundaryPairValues& OutPair)
	{
		OutPair.FloatT.SetNum(FloatChannels.Num());
		OutPair.FloatT1.SetNum(FloatChannels.Num());
		OutPair.DoubleT.SetNum(DoubleChannels.Num());
		OutPair.DoubleT1.SetNum(DoubleChannels.Num());

		// First-write-wins: the drag opens on the switch's true local values, but our ForceEvaluate lets native
		// compensation poison later samples. The pair pose is fixed for the drag, so keep only the first clean sample.
		for (int32 Index = 0; Index < FloatChannels.Num(); ++Index)
		{
			TOptional<FMovieSceneFloatValue> SampledT, SampledT1;
			ReadChannelValueAt(FloatChannels[Index], InFrame,     SampledT);
			ReadChannelValueAt(FloatChannels[Index], InFrame - 1, SampledT1);
			if (SampledT.IsSet()  && !OutPair.FloatT[Index].IsSet())  { OutPair.FloatT[Index]  = SampledT; }
			if (SampledT1.IsSet() && !OutPair.FloatT1[Index].IsSet()) { OutPair.FloatT1[Index] = SampledT1; }
		}
		for (int32 Index = 0; Index < DoubleChannels.Num(); ++Index)
		{
			TOptional<FMovieSceneDoubleValue> SampledT, SampledT1;
			ReadChannelValueAt(DoubleChannels[Index], InFrame,     SampledT);
			ReadChannelValueAt(DoubleChannels[Index], InFrame - 1, SampledT1);
			if (SampledT.IsSet()  && !OutPair.DoubleT[Index].IsSet())  { OutPair.DoubleT[Index]  = SampledT; }
			if (SampledT1.IsSet() && !OutPair.DoubleT1[Index].IsSet()) { OutPair.DoubleT1[Index] = SampledT1; }
		}
	};

	// The Curve Editor whose boundary-key selection we preserve across this move; null (whole round-trip a no-op) when closed.
	const TSharedPtr<FCurveEditor> CurveEditor = ResolveCurveEditor();

	// The recompensating route re-keys the pair by delete+add, minting fresh handles that drop it from the handle-keyed
	// selection. Capture which pair keys are selected now (pre-move handles) and re-add them by frame after ForceEvaluate.
	TArray<bool> SelectedFloatT, SelectedFloatT1, SelectedDoubleT, SelectedDoubleT1;
	// Full pre-move selection, restored verbatim after a recompensate so keys the route sweeps over (selected by its
	// AddTransformKeys) don't stay selected. The moving pair is pruned here and re-added by frame afterwards.
	TMap<FCurveModelID, FKeyHandleSet> PreMoveSelectionSnapshot;
	if (CurveEditor && !InMovedItems.IsEmpty())
	{
		const FFrameNumber CaptureFrame = InMovedItems[0].Frame;
		PreMoveSelectionSnapshot = CurveEditor->GetSelection().GetAll();
		SelectedFloatT.SetNum(FloatChannels.Num());
		SelectedFloatT1.SetNum(FloatChannels.Num());
		SelectedDoubleT.SetNum(DoubleChannels.Num());
		SelectedDoubleT1.SetNum(DoubleChannels.Num());
		for (int32 Index = 0; Index < FloatChannels.Num(); ++Index)
		{
			SelectedFloatT[Index]  = IsChannelKeySelectedAtFrame(*CurveEditor, FloatChannels[Index], CaptureFrame);
			SelectedFloatT1[Index] = IsChannelKeySelectedAtFrame(*CurveEditor, FloatChannels[Index], CaptureFrame - 1);
			PruneChannelKeyFromSnapshot(*CurveEditor, FloatChannels[Index], CaptureFrame, PreMoveSelectionSnapshot);
			PruneChannelKeyFromSnapshot(*CurveEditor, FloatChannels[Index], CaptureFrame - 1, PreMoveSelectionSnapshot);
		}
		for (int32 Index = 0; Index < DoubleChannels.Num(); ++Index)
		{
			SelectedDoubleT[Index]  = IsChannelKeySelectedAtFrame(*CurveEditor, DoubleChannels[Index], CaptureFrame);
			SelectedDoubleT1[Index] = IsChannelKeySelectedAtFrame(*CurveEditor, DoubleChannels[Index], CaptureFrame - 1);
			PruneChannelKeyFromSnapshot(*CurveEditor, DoubleChannels[Index], CaptureFrame, PreMoveSelectionSnapshot);
			PruneChannelKeyFromSnapshot(*CurveEditor, DoubleChannels[Index], CaptureFrame - 1, PreMoveSelectionSnapshot);
		}
	}

	const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();

	// Once per drag: whether the moving keys include non-switch keys, read from the source of the move. In order: this Curve
	// Editor's move context, then the simplified view's moving set, Sequencer or Curve Editor selection holding the moved
	// switch key; otherwise only the switch key moved.
	if (Sequencer && !InMovedItems.IsEmpty() && !DragHasNonSwitchKeys.IsSet())
	{
		TArray<FKeyHandle> MovedKeyHandles;
		CurrentBoundary->SwitchChannel->GetKeys(TRange<FFrameNumber>(InMovedItems[0].Frame), nullptr, &MovedKeyHandles);
		CurrentBoundary->SwitchChannel->GetKeys(TRange<FFrameNumber>(InMovedItems[0].NewFrame), nullptr, &MovedKeyHandles);

		auto InSequencerSelection = [&Sequencer, &MovedKeyHandles]() -> TSharedPtr<UE::Sequencer::FSequencerSelection>
		{
			const TSharedPtr<UE::Sequencer::FSequencerEditorViewModel> ViewModel = Sequencer->GetViewModel();
			const TSharedPtr<UE::Sequencer::FSequencerSelection> Selection = ViewModel ? ViewModel->GetSelection() : nullptr;
			const bool bHoldsKey = Selection && MovedKeyHandles.ContainsByPredicate([&Selection](const FKeyHandle InHandle)
			{
				return Selection->KeySelection.IsSelected(InHandle);
			});
			return bHoldsKey ? Selection : nullptr;
		};
		auto InCurveEditorSelection = [&CurveEditor, &MovedKeyHandles, CurrentBoundary]() -> bool
		{
			const TOptional<FCurveModelID> SwitchModelId = CurveEditor ? FindCurveModelForChannel(*CurveEditor, CurrentBoundary->SwitchChannel) : TOptional<FCurveModelID>();
			return SwitchModelId.IsSet() && MovedKeyHandles.ContainsByPredicate([&CurveEditor, &SwitchModelId](const FKeyHandle InHandle)
			{
				return CurveEditor->GetSelection().Contains(*SwitchModelId, InHandle, ECurvePointType::Key);
			});
		};

		// Simplified view moving set: unset unless it holds the moved switch key, else whether it holds a non-switch key.
		auto SimpleViewMovingSetHasNonSwitchKey = [&Sequencer, &MovedKeyHandles, CurrentBoundary]() -> TOptional<bool>
		{
			bool bHoldsKey = false;
			bool bHasNonSwitchKey = false;
			Sequencer->ForEachSimpleViewMovingKey([&](UMovieSceneSection* InSection, FMovieSceneChannel* InChannel, FKeyHandle InKey)
			{
				bHoldsKey |= InChannel == CurrentBoundary->SwitchChannel && MovedKeyHandles.Contains(InKey);
				bHasNonSwitchKey |= !IsSectionSwitchChannel(InSection, InChannel);
			});
			return bHoldsKey ? TOptional<bool>(bHasNonSwitchKey) : TOptional<bool>();
		};

		// A Curve Editor move context counts only if it is this Sequencer's Curve Editor and it moves this switch key.
		auto OwnedCurveEditorMove = [&CurveEditor, &MovedKeyHandles, CurrentBoundary]() -> const UE::CurveEditor::FScopedKeyMoveContext*
		{
			const UE::CurveEditor::FScopedKeyMoveContext* Move = UE::CurveEditor::FScopedKeyMoveContext::GetActive();
			if (!Move || !CurveEditor || Move->GetCurveEditor() != CurveEditor.Get())
			{
				return nullptr;
			}
			const TOptional<FCurveModelID> SwitchModelId = FindCurveModelForChannel(*CurveEditor, CurrentBoundary->SwitchChannel);
			const bool bMovesSwitchKey = SwitchModelId.IsSet() && Move->GetDrivers().ContainsByPredicate([&SwitchModelId, &MovedKeyHandles](const UE::CurveEditor::FKeyMoveEntry& InDriver)
			{
				return InDriver.CurveID == *SwitchModelId && InDriver.Handles.ContainsByPredicate([&MovedKeyHandles](const FKeyHandle InHandle) { return MovedKeyHandles.Contains(InHandle); });
			});
			return bMovesSwitchKey ? Move : nullptr;
		};

		if (const UE::CurveEditor::FScopedKeyMoveContext* CurveEditorMove = OwnedCurveEditorMove())
		{
			DragHasNonSwitchKeys = CurveEditorMove->HasNonDriverKeys();
		}
		else if (const TOptional<bool> SimpleViewResult = SimpleViewMovingSetHasNonSwitchKey(); SimpleViewResult.IsSet())
		{
			DragHasNonSwitchKeys = SimpleViewResult.GetValue();
		}
		else if (const TSharedPtr<UE::Sequencer::FSequencerSelection> SequencerSelection = InSequencerSelection())
		{
			DragHasNonSwitchKeys = SequencerSelectionHasNonSwitchKey(*SequencerSelection);
		}
		else if (InCurveEditorSelection())
		{
			DragHasNonSwitchKeys = CurveEditorSelectionHasNonSwitchKey(*CurveEditor);
		}
		else
		{
			DragHasNonSwitchKeys = false;
		}
	}

	// Gates the verbatim selection restore below to the recompensate route only; the Reconcile route preserves handles
	// and never adds swept keys to the selection, so it needs no restore and stays byte-for-byte as before.
	bool bDidRecompensate = false;
	for (const FKeyMoveEventItem& MoveEventItem : InMovedItems)
	{
		// Freeze the genuine pair from the drag's first clean sample (runs ahead of the no-move skip so the opening
		// Frame == NewFrame burst captures it); skipped on foreign authored content, matching the routing guard below.
		if (!AuthoredFrames.Contains(MoveEventItem.Frame))
		{
			SnapshotGenuinePair(MoveEventItem.Frame, CarriedPair);
		}

		// A drag re-broadcasts the key's position every mouse move; Frame == NewFrame is a no-op that must be
		// skipped, not routed - routing it would treat the boundary's own companion key as a swept key every tick.
		if (MoveEventItem.Frame == MoveEventItem.NewFrame)
		{
			continue;
		}

		// Whether the destination frame already holds companion keys - used only to keep AuthoredFrames accurate below.
		const bool bOldFrameAuthored    = AuthoredFrames.Contains(MoveEventItem.Frame);
		const bool bDestinationOccupied = AnyCompanionChannelHasKeyAtFrame(FloatChannels, DoubleChannels, MoveEventItem.NewFrame);

		// This key's stable drag-start (missing = a fresh grab starting here); re-keyed to NewFrame after the move so the
		// next event continues it. Lets adapters keep keep-world scratch per switch key rather than per channel.
		const FFrameNumber* FoundStart = KeyStarts.Find(MoveEventItem.Frame);
		const FFrameNumber DragStartFrame = FoundStart ? *FoundStart : MoveEventItem.Frame;

		// Every switch-key move recompensates at the new boundary (constraint and space alike) - even a plain move, since the
		// now-active parent/offset can differ there. RecompensateTraversedFrames detects swept keys itself.
		if (Sequencer)
		{
			// The CVar mode only applies when only switch keys are moving; any non-switch key in the moving set behaves like mode 0.
			TGuardValue<bool> ForceImposeOffset(GSwitchBoundaryForceImposeOffset, DragHasNonSwitchKeys.Get(false));
			CurrentBoundary->Owner->RecompensateTraversedFrames(
				*CurrentBoundary, MoveEventItem.Frame, MoveEventItem.NewFrame, bOldFrameAuthored, DragStartFrame, CarriedPair, Sequencer);
			bDidRecompensate = true;
		}

		KeyStarts.Remove(MoveEventItem.Frame);
		KeyStarts.Add(MoveEventItem.NewFrame, DragStartFrame);

		// The boundary left the old frame; it now sits on authored content only when it landed on existing keys.
		AuthoredFrames.Remove(MoveEventItem.Frame);
		if (bDestinationOccupied)
		{
			AuthoredFrames.Add(MoveEventItem.NewFrame);
		}
	}

	// Record where this boundary's key ended up so the next call can tell a continuation from a fresh grab (checked above).
	if (!InMovedItems.IsEmpty())
	{
		CarriedPair.ContiguityAnchor = InMovedItems.Last().NewFrame;
	}

	if (Sequencer)
	{
		Sequencer->ForceEvaluate();
	}

	// Re-apply the captured selection at the pair's final position now ForceEvaluate has settled the final handles.
	// Additive only (Contains-before-Add): a no-op on the handle-preserving route, heals the recompensating one.
	if (CurveEditor && !InMovedItems.IsEmpty())
	{
		const FFrameNumber RestoreFrame = InMovedItems.Last().NewFrame;
		const FScopedSelectionChangedEventSuppressor SuppressSelectionEvents(CurveEditor->GetSelection());
		// Restore the pre-move selection verbatim so the keys the recompensate route swept over (selected by
		// AddTransformKeys) are dropped; the moving pair, pruned from this snapshot, is re-added by frame just below.
		if (bDidRecompensate)
		{
			CurveEditor->GetSelection().Replace(PreMoveSelectionSnapshot);
		}
		for (int32 Index = 0; Index < FloatChannels.Num(); ++Index)
		{
			if (SelectedFloatT[Index])
			{
				ReselectChannelKeyAtFrame(*CurveEditor, FloatChannels[Index], RestoreFrame);
			}
			if (SelectedFloatT1[Index])
			{
				ReselectChannelKeyAtFrame(*CurveEditor, FloatChannels[Index], RestoreFrame - 1);
			}
		}
		for (int32 Index = 0; Index < DoubleChannels.Num(); ++Index)
		{
			if (SelectedDoubleT[Index])
			{
				ReselectChannelKeyAtFrame(*CurveEditor, DoubleChannels[Index], RestoreFrame);
			}
			if (SelectedDoubleT1[Index])
			{
				ReselectChannelKeyAtFrame(*CurveEditor, DoubleChannels[Index], RestoreFrame - 1);
			}
		}
	}
}

void FSequencerSwitchBoundaryTracker::DispatchSwitchKeyDeleted(UMovieSceneSection* InSection, const FMovieSceneChannel* InChannel,
	TArrayView<const FKeyAddOrDeleteEventItem> InDeletedItems)
{
	TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	// bReacting: a delete broadcast while we are mid-compensation must not re-enter the compensation machinery,
	// matching the guard on DispatchSwitchKeyMoved and CompensateSection.
	if (bReacting || !InSection || !InChannel || !Sequencer)
	{
		return;
	}

	TArray<FSwitchBoundaryChannel> Current;
	for (const TSharedRef<ISwitchBoundaryInterface>& Interface : Interfaces)
	{
		Interface->GetSwitchChannels(InSection, Current);
	}
	for (const FSwitchBoundaryChannel& Boundary : Current)
	{
		if (Boundary.SwitchChannel == InChannel)
		{
			Boundary.Owner->OnSwitchKeyDeleted(Boundary, InDeletedItems, Sequencer);
			return;
		}
	}
}

void FSequencerSwitchBoundaryTracker::CompensateSection(UMovieSceneSection* InSection)
{
	using namespace UE::MovieSceneTools::SwitchBoundaryTrackerPrivate;

	if (bReacting || !InSection || !TrackedSections.Contains(FObjectKey(InSection)))
	{
		return;
	}
	TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
	if (!Sequencer)
	{
		return;
	}

	TArray<FSwitchBoundaryChannel> Current;
	for (const TSharedRef<ISwitchBoundaryInterface>& Interface : Interfaces)
	{
		Interface->GetSwitchChannels(InSection, Current);
	}
	if (Current.Num() == 0)
	{
		return;
	}

	// Guard against re-entrancy from the CompensateAtBoundary writes below (which bump the section signature /
	// broadcast channel events, and would otherwise re-queue this section).
	TGuardValue<bool> ReactGuard(bReacting, true);

	// One transaction + Modify on the first repair makes the whole compensation a single undo step. Opened lazily
	// (not via FScopedTransaction) so a section with nothing to repair transacts nothing - no phantom empty undo.
	bool bTransactionOpen = false;
	auto EnsureCompensationTransaction = [&bTransactionOpen, InSection]()
	{
		if (!bTransactionOpen && GEditor)
		{
			GEditor->BeginTransaction(LOCTEXT("CompensateSwitchBoundary", "Compensate Switch Boundary"));
			InSection->Modify();
			bTransactionOpen = true;
		}
	};

	bool bRepaired = false;
	for (const FSwitchBoundaryChannel& CurBoundary : Current)
	{
		TArray<FFrameNumber> BoundaryFrames;
		CurBoundary.Owner->GetBoundaryFrames(CurBoundary, BoundaryFrames);
		if (BoundaryFrames.Num() == 0)
		{
			continue;
		}

		TArray<FMovieSceneFloatChannel*> FloatChannels;
		TArray<FMovieSceneDoubleChannel*> DoubleChannels;
		CurBoundary.Owner->GetCompanionChannels(CurBoundary, FloatChannels, DoubleChannels);

		// No companion channels resolved (e.g. mid channel-proxy rebuild): skip this boundary until they resolve.
		if (FloatChannels.Num() == 0 && DoubleChannels.Num() == 0)
		{
			continue;
		}

		// Pre-edit value baseline for this boundary (used by the Req 1 value-diff below).
		const FBoundarySnapshot* Snapshot = nullptr;
		if (const FTrackedSection* Tracked = TrackedSections.Find(FObjectKey(InSection)))
		{
			Snapshot = Tracked->Boundaries.FindByPredicate(
				[&CurBoundary](const FBoundarySnapshot& InSnapshot)
				{
					return InSnapshot.Boundary.Owner == CurBoundary.Owner
						&& InSnapshot.Boundary.ControlName == CurBoundary.ControlName
						&& InSnapshot.Boundary.ChildHash == CurBoundary.ChildHash;
				});
		}

		for (const FFrameNumber& BoundaryTime : BoundaryFrames)
		{
			// A well-formed boundary has the full companion key set at both T and T-1. One side incomplete ->
			// regenerate it from the intact side; both intact but a value changed -> compensate the unedited side.
			const bool bTComplete = AllCompanionChannelsHaveKeyAtFrame(FloatChannels, DoubleChannels, BoundaryTime);
			const bool bTMinusOneComplete = AllCompanionChannelsHaveKeyAtFrame(FloatChannels, DoubleChannels, BoundaryTime - 1);

			if (bTComplete && !bTMinusOneComplete)
			{
				EnsureCompensationTransaction();
				CurBoundary.Owner->CompensateAtBoundary(CurBoundary, BoundaryTime, /*bCompPreviousTick*/ true, Sequencer);
				bRepaired = true;
			}
			else if (!bTComplete && bTMinusOneComplete)
			{
				EnsureCompensationTransaction();
				CurBoundary.Owner->CompensateAtBoundary(CurBoundary, BoundaryTime, /*bCompPreviousTick*/ false, Sequencer);
				bRepaired = true;
			}
			else if (bTComplete && bTMinusOneComplete && Snapshot)
			{
				// An edit at T (or both sides) compensates T-1; an edit at T-1 only compensates T.
				const TArray<double>* CachedAtT = Snapshot->CompanionValuesByFrame.Find(BoundaryTime);
				const TArray<double>* CachedAtTMinusOne = Snapshot->CompanionValuesByFrame.Find(BoundaryTime - 1);
				const bool bTChanged = CompanionValuesChangedAtFrame(FloatChannels, DoubleChannels, BoundaryTime, CachedAtT);
				const bool bTMinusOneChanged = CompanionValuesChangedAtFrame(FloatChannels, DoubleChannels, BoundaryTime - 1, CachedAtTMinusOne);

				if (bTChanged)
				{
					EnsureCompensationTransaction();
					CurBoundary.Owner->CompensateAtBoundary(CurBoundary, BoundaryTime, /*bCompPreviousTick*/ true, Sequencer);
					bRepaired = true;
				}
				else if (bTMinusOneChanged)
				{
					EnsureCompensationTransaction();
					CurBoundary.Owner->CompensateAtBoundary(CurBoundary, BoundaryTime, /*bCompPreviousTick*/ false, Sequencer);
					bRepaired = true;
				}
			}
			else if (!bTComplete && !bTMinusOneComplete)
			{
				// Both sides broken: a cross-channel edit split the pair, so there is no intact side to diff. Treat
				// T as authoritative and rebuild T-1 from it, else this quadrant falls through half-broken.
				EnsureCompensationTransaction();
				CurBoundary.Owner->CompensateAtBoundary(CurBoundary, BoundaryTime, /*bCompPreviousTick*/ true, Sequencer);
				bRepaired = true;
			}
		}
	}

	if (bRepaired)
	{
		if (FTrackedSection* Tracked = TrackedSections.Find(FObjectKey(InSection)))
		{
			SnapshotSection(*Tracked); // re-baseline after our own writes so the deferred Tick sees no phantom edit
		}
		// This compensation changed the genuine local values, so drop the frozen pre-edit pair; the next switch-key
		// drag re-captures. A switch move is rigid and preserves them, so only a real pose change invalidates it.
		BoundaryPairValues.Remove(FObjectKey(InSection));
	}

	if (bTransactionOpen)
	{
		GEditor->EndTransaction();
	}
}

#undef LOCTEXT_NAMESPACE
