// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Channels/MovieSceneFloatChannel.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "ControlRigObjectSelection.h"
#include "ISequencer.h"
#include "Math/Abstraction/KeyBlendingAbstraction.h"
#include "Math/Abstraction/TweenRangeTemplates.h"
#include "Math/ContiguousKeyMapping.h"
#include "Math/CurveBlending.h"
#include "Math/Models/TweenModel.h"
#include "Misc/Attribute.h"
#include "Misc/SequencerUtils.h"
#include "Templates/SharedPointer.h"

namespace UE::ControlRigEditor
{
/**
 * Implements tweening in ControlRig
 *
 * Priority of tweening:
 *	1. If keys are selected in the curve editor, tween those keys. 
 *	2. Otherwise, if a control rig element is selected, insert a key at the current scrub position into the curves corresponding to the control rig
 *	and then interpolate those keys.
 */
template<TweeningUtilsEditor::EBlendFunction>
class TControlRigTweenModel : public TweeningUtilsEditor::FTweenModel
{
public:

	explicit TControlRigTweenModel(TAttribute<TWeakPtr<ISequencer>> InSequencerAttr, TWeakPtr<FControlRigEditMode> InControlRigMode)
		: SequencerAttr(MoveTemp(InSequencerAttr))
		, ControlRigMode(MoveTemp(InControlRigMode))
	{}
	explicit TControlRigTweenModel(TAttribute<TWeakPtr<ISequencer>> InSequencerAttr)
		: TControlRigTweenModel(MoveTemp(InSequencerAttr), nullptr)
	{}

	/** Does a blend and returns whether any values were actually blended. */
	bool BlendSingle(float InNormalizedValue);
	/** Does a blend on specified control rigs and returns whether any values were actually blended. */
	bool BlendSingleWithControlRigs(float InNormalizedValue, const TArray<UControlRig*>& InControlRigs);

	/** Inits this model with control rigs. */
	void StartBlendOperationWithControlRigs(const TArray<UControlRig*>& InControlRigs);

	//~ Begin FTweenModel Interface
	virtual void StartBlendOperation() override;
	virtual void BlendValues(float InNormalizedValue) override { DoBlend(InNormalizedValue); }
	virtual TweeningUtilsEditor::ETweenTangentFlattenSide GetTangentFlattenSide() const override;
	//~ End FTweenModel Interface

private:

	/** Gets the sequencer used by Control Rig. Can return nullptr (e.g. when user has closed the sequencer), in which case blending does nothing. */
	const TAttribute<TWeakPtr<ISequencer>> SequencerAttr;
	/** The control rig mode that owns this tweener. Can be nullptr, in which case only the curve editor key selection is blended. */
	const TWeakPtr<FControlRigEditMode> ControlRigMode;

	/** The key selection to blend. Created in StartBlendOperation and used for the entirety of the blend operation. */
	TweeningUtilsEditor::FContiguousKeyMapping KeySelection;
	/**
	 * The control rig selection to blend if ContiguousKeySelection is empty.
	 * Created in StartBlendOperation and used for the entirety of the blend operation.
	 */
	FControlRigObjectSelection ObjectSelection; // TODO: Extract this to UE::ControlRigEditor namespace and deprecate the global one.

	/** @return Whether any blended occured. */
	bool DoBlend(float InNormalizedValue);
	bool BlendObjectSelection(const TSharedPtr<ISequencer>& SequencerPin, float InScaledBlendValue);
	/** Variant of BlendObjectSelection for channels whose scrub frame lies outside their keyed range. Only used for blend functions that opt in via SupportsExtrapolation. */
	bool BlendObjectSelectionExtrapolation(const TSharedPtr<ISequencer>& SequencerPin, float InScaledBlendValue);
};
}

namespace UE::ControlRigEditor
{
namespace TweenModelDetail
{
/** @return Whether at least one contiguous range in InMapping has a defined trajectory slope (>=2 keys on one side). */
inline bool HasComputableTrajectory(const TweeningUtilsEditor::FContiguousKeyMapping& InMapping)
{
	for (const TPair<FCurveModelID, TweeningUtilsEditor::FContiguousKeyMapping::FContiguousKeysArray>& Pair : InMapping.KeyMap)
	{
		const TweeningUtilsEditor::FContiguousKeyMapping::FContiguousKeysArray& KeysArray = Pair.Value;
		for (const TweeningUtilsEditor::FContiguousKeys& Range : KeysArray.KeysArray)
		{
			if (Range.PreviousIndex != INDEX_NONE && KeysArray.AllKeyPositions.IsValidIndex(Range.PreviousIndex - 1))
			{
				return true;
			}
			if (Range.NextIndex != INDEX_NONE && KeysArray.AllKeyPositions.IsValidIndex(Range.NextIndex + 1))
			{
				return true;
			}
		}
	}
	return false;
}

/**
 * Insert a key at the scrub time into each curve currently in InOutMapping, then rebuild InOutMapping so the inserted
 * keys are the sole contiguous ranges. The formerly-selected keys are NOT modified but remain in AllKeyPositions, so
 * trajectory-style blends see them as PrevPrev / Prev / Next / NextNext.
 */
inline void ReplaceSelectionWithScrubInsertion(
	const TSharedPtr<FCurveEditor>& InCurveEditor, double InScrubTime, TweeningUtilsEditor::FContiguousKeyMapping& InOutMapping
	)
{
	TArray<FCurveModelID> AffectedCurves;
	AffectedCurves.Reserve(InOutMapping.KeyMap.Num());
	for (const TPair<FCurveModelID, TweeningUtilsEditor::FContiguousKeyMapping::FContiguousKeysArray>& Pair : InOutMapping.KeyMap)
	{
		AffectedCurves.Add(Pair.Key);
	}
	InOutMapping.KeyMap.Empty(InOutMapping.KeyMap.Num());

	for (const FCurveModelID& CurveID : AffectedCurves)
	{
		FCurveModel* CurveModel = InCurveEditor->FindCurve(CurveID);
		if (!CurveModel)
		{
			continue;
		}

		double ValueAtScrubTime;
		if (!CurveModel->Evaluate(InScrubTime, ValueAtScrubTime))
		{
			continue;
		}

		FKeyAttributes KeyAttributes;
		const TPair<ERichCurveInterpMode, ERichCurveTangentMode> Modes = CurveModel->GetInterpolationMode(InScrubTime, RCIM_Cubic, RCTM_SmartAuto);
		KeyAttributes.SetInterpMode(Modes.Key);
		KeyAttributes.SetTangentMode(Modes.Value);

		const TOptional<FKeyHandle> KeyHandle = CurveModel->AddKey({ InScrubTime, ValueAtScrubTime }, KeyAttributes);
		if (!KeyHandle)
		{
			continue;
		}

		InOutMapping.Append(*InCurveEditor, CurveID, { *KeyHandle });
	}
}
}

template <TweeningUtilsEditor::EBlendFunction BlendFunction>
bool TControlRigTweenModel<BlendFunction>::BlendSingle(float InNormalizedValue)
{
	StartBlendOperation();
	const bool bBlended = DoBlend(InNormalizedValue);
	StopBlendOperation(); // Technically unneeded but it's expected by the API so we do it in case base version changes in the future
	return bBlended;
}

template <TweeningUtilsEditor::EBlendFunction BlendFunction>
TweeningUtilsEditor::ETweenTangentFlattenSide TControlRigTweenModel<BlendFunction>::GetTangentFlattenSide() const
{
	return TweeningUtilsEditor::GetTangentFlattenSideForBlendFunction(BlendFunction);
}

template <TweeningUtilsEditor::EBlendFunction BlendFunction>
bool TControlRigTweenModel<BlendFunction>::BlendSingleWithControlRigs(float InNormalizedValue, const TArray<UControlRig*>& InControlRigs)
{
	StartBlendOperationWithControlRigs(InControlRigs);
	const bool bBlended = DoBlend(InNormalizedValue);
	StopBlendOperation(); // Technically unneeded but it's expected by the API so we do it in case base version changes in the future
	return bBlended;
}

template <TweeningUtilsEditor::EBlendFunction BlendFunction>
void TControlRigTweenModel<BlendFunction>::StartBlendOperationWithControlRigs(const TArray<UControlRig*>& InControlRigs)
{
	const TWeakPtr<ISequencer> Sequencer = SequencerAttr.Get();
	if (const TSharedPtr<ISequencer> SequencerPin = Sequencer.Pin())
	{
		ObjectSelection.Setup(InControlRigs, Sequencer);
	}
}

template <TweeningUtilsEditor::EBlendFunction BlendFunction>
void TControlRigTweenModel<BlendFunction>::StartBlendOperation()
{
	KeySelection.KeyMap.Empty(KeySelection.KeyMap.Num());
	ObjectSelection.ChannelsArray.Empty(ObjectSelection.ChannelsArray.Num());
	ObjectSelection.ExtrapolationChannelsArray.Empty(ObjectSelection.ExtrapolationChannelsArray.Num());

	const TWeakPtr<ISequencer> Sequencer = SequencerAttr.Get();
	const TSharedPtr<ISequencer> SequencerPin = Sequencer.Pin();
	const TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditorFromSequencer(SequencerPin);
	if (!CurveEditor)
	{
		return;
	}

	KeySelection = TweeningUtilsEditor::FContiguousKeyMapping(*CurveEditor);
	if (KeySelection.KeyMap.IsEmpty())
	{
		ObjectSelection.Setup(Sequencer, ControlRigMode);
		return;
	}

	// Case 1 fallback (extrapolation-capable blends only): the user has keys selected but their contiguous ranges
	// have no surrounding keys to define a slope. Insert a key at the scrub time and use the formerly-selected keys
	// as the trajectory reference. The selected keys themselves stay put.
	if constexpr (TweeningUtilsEditor::SupportsExtrapolation(BlendFunction))
	{
		if (SequencerPin && !TweenModelDetail::HasComputableTrajectory(KeySelection))
		{
			const double ScrubTime = SequencerPin->GetFocusedTickResolution().AsSeconds(SequencerPin->GetLocalTime().Time);
			TweenModelDetail::ReplaceSelectionWithScrubInsertion(CurveEditor, ScrubTime, KeySelection);
		}
	}
}

template <TweeningUtilsEditor::EBlendFunction BlendFunction>
bool TControlRigTweenModel<BlendFunction>::DoBlend(float InNormalizedValue)
{
	
	const TWeakPtr<ISequencer> Sequencer = SequencerAttr.Get();
	const TSharedPtr<ISequencer> SequencerPin = Sequencer.Pin();
	const TSharedPtr<FCurveEditor> CurveEditor = GetCurveEditorFromSequencer(SequencerPin);
	if (!CurveEditor)
	{
		return false;
	}

	const float ScaledBlendValue = ScaleBlendValue(InNormalizedValue);
	bool bBlended = false;
	if (!KeySelection.KeyMap.IsEmpty())
	{
		using namespace UE::TweeningUtilsEditor;
		bBlended = BlendCurves_BySingleKey(*CurveEditor, KeySelection,
			[this, ScaledBlendValue](
				const FCurveModelID&,
				const FContiguousKeyMapping::FContiguousKeysArray& AllBlendedKeys, const FContiguousKeys& CurrentBlendRange,
				int32 InCurrentKeyIndex
			)
		{
			return TweeningUtilsEditor::TweenRange<BlendFunction>(ScaledBlendValue, AllBlendedKeys, CurrentBlendRange, InCurrentKeyIndex);
		});
	}

	if (!ObjectSelection.ChannelsArray.IsEmpty())
	{
		bBlended |= BlendObjectSelection(SequencerPin, ScaledBlendValue);
	}

	// Extrapolation path: only runs when the active blend function opts in (e.g. BlendToTrajectory). For those, scrubbing
	// outside the keyed range inserts a key at the scrub time.
	if constexpr (TweeningUtilsEditor::SupportsExtrapolation(BlendFunction))
	{
		if (!ObjectSelection.ExtrapolationChannelsArray.IsEmpty())
		{
			bBlended |= BlendObjectSelectionExtrapolation(SequencerPin, ScaledBlendValue);
		}
	}

	return bBlended;
}

template <TweeningUtilsEditor::EBlendFunction BlendFunction>
bool TControlRigTweenModel<BlendFunction>::BlendObjectSelection(const TSharedPtr<ISequencer>& SequencerPin, float InScaledBlendValue)
{
	using namespace UE::TweeningUtilsEditor;
	
	const FFrameTime FrameTime = SequencerPin->GetLocalTime().Time;
	const FFrameRate TickResolution = SequencerPin->GetFocusedTickResolution();
	
	bool bDidBlend = false;
	for (const FControlRigObjectSelection::FObjectChannels& ObjectChannels : ObjectSelection.ChannelsArray)
	{
		if (ObjectChannels.Section)
		{
			ObjectChannels.Section->Modify();
		}
		for (int32 Index = 0; Index < ObjectChannels.KeyBounds.Num(); ++Index)
		{
			if (ObjectChannels.KeyBounds[Index].bValid)
			{
				const FChannelKeyBounds& KB = ObjectChannels.KeyBounds[Index];
				const double PreviousValue = KB.PreviousValue;
				const double PreviousTime = TickResolution.AsSeconds(FFrameTime(KB.PreviousFrame));
				const double NextValue = KB.NextValue;
				const double NextTime = TickResolution.AsSeconds(FFrameTime(KB.NextFrame));
				const double CurrentValue = KB.CurrentValue;
				const double CurrentTime = TickResolution.AsSeconds(FFrameTime(KB.CurrentFrame));

				const FVector2d BeforeBlendRange { PreviousTime, PreviousValue };
				const FVector2d AfterBlendRange { NextTime, NextValue };
				const FVector2d Current { CurrentTime, CurrentValue };

				// Optionally include the second-previous and second-next keys, so trajectory-style blends can compute a slope.
				TArray<FVector2d> Positions;
				int32 CurrentIndexInPositions = 0;
				if (KB.PrevPrevIndex != INDEX_NONE)
				{
					Positions.Add(FVector2d{ TickResolution.AsSeconds(FFrameTime(KB.PrevPrevFrame)), KB.PrevPrevValue });
				}
				Positions.Add(BeforeBlendRange);
				CurrentIndexInPositions = Positions.Num();
				Positions.Add(Current);
				Positions.Add(AfterBlendRange);
				if (KB.NextNextIndex != INDEX_NONE)
				{
					Positions.Add(FVector2d{ TickResolution.AsSeconds(FFrameTime(KB.NextNextFrame)), KB.NextNextValue });
				}

				FBlendRangesData AllKeys(Positions);
				AllKeys.AddBlendRange({ CurrentIndexInPositions });
				const double NewValue = TweenRange<BlendFunction>(InScaledBlendValue, AllKeys, AllKeys.KeysArray[0], 0);
				
				using namespace UE::MovieScene;
				if (ObjectChannels.KeyBounds[Index].FloatChannel)
				{
					const EMovieSceneKeyInterpolation KeyInterpolation = GetInterpolationMode(ObjectChannels.KeyBounds[Index].FloatChannel, FrameTime.GetFrame(), SequencerPin->GetKeyInterpolation());
					AddKeyToChannel(ObjectChannels.KeyBounds[Index].FloatChannel, FrameTime.GetFrame(), (float)NewValue, KeyInterpolation);
				}
				else if (ObjectChannels.KeyBounds[Index].DoubleChannel)
				{
					const EMovieSceneKeyInterpolation KeyInterpolation = GetInterpolationMode(ObjectChannels.KeyBounds[Index].DoubleChannel, FrameTime.GetFrame(), SequencerPin->GetKeyInterpolation());
					AddKeyToChannel(ObjectChannels.KeyBounds[Index].DoubleChannel, FrameTime.GetFrame(), NewValue, KeyInterpolation);
				}
				bDidBlend = true;
			}
		}
	}
	return bDidBlend;
}

template <TweeningUtilsEditor::EBlendFunction BlendFunction>
bool TControlRigTweenModel<BlendFunction>::BlendObjectSelectionExtrapolation(const TSharedPtr<ISequencer>& SequencerPin, float InScaledBlendValue)
{
	using namespace UE::TweeningUtilsEditor;

	const FFrameTime FrameTime = SequencerPin->GetLocalTime().Time;
	const FFrameRate TickResolution = SequencerPin->GetFocusedTickResolution();

	bool bDidBlend = false;
	for (const FControlRigObjectSelection::FObjectChannels& ObjectChannels : ObjectSelection.ExtrapolationChannelsArray)
	{
		if (ObjectChannels.Section)
		{
			ObjectChannels.Section->Modify();
		}
		for (int32 Index = 0; Index < ObjectChannels.KeyBounds.Num(); ++Index)
		{
			const FChannelKeyBounds& KB = ObjectChannels.KeyBounds[Index];
			if (!KB.bExtrapolatable)
			{
				continue;
			}

			const double CurrentTime = TickResolution.AsSeconds(FrameTime);
			const double CurrentValue = KB.CurrentValue;
			const FVector2d Current{ CurrentTime, CurrentValue };

			// Build a small synthetic FBlendRangesData containing exactly the keys the blend function needs.
			// PastEnd: [PrevPrev, Prev, Current] with Current at index 2 => PreviousIndex=1 (Prev), and AllKeyPositions[0]=PrevPrev.
			// BeforeStart: [Current, Next, NextNext] with Current at index 0 => NextIndex=1 (Next), and AllKeyPositions[2]=NextNext.
			TArray<FVector2d> Positions;
			int32 CurrentIndexInPositions = 0;
			const bool bPastEnd = (KB.PrevPrevIndex != INDEX_NONE && KB.PreviousIndex != INDEX_NONE && KB.NextIndex == INDEX_NONE);
			if (bPastEnd)
			{
				Positions.Add(FVector2d{ TickResolution.AsSeconds(FFrameTime(KB.PrevPrevFrame)), KB.PrevPrevValue });
				Positions.Add(FVector2d{ TickResolution.AsSeconds(FFrameTime(KB.PreviousFrame)), KB.PreviousValue });
				CurrentIndexInPositions = Positions.Num();
				Positions.Add(Current);
			}
			else
			{
				// BeforeStart: scrub before all keys; Next + NextNext supply the slope.
				CurrentIndexInPositions = Positions.Num();
				Positions.Add(Current);
				Positions.Add(FVector2d{ TickResolution.AsSeconds(FFrameTime(KB.NextFrame)), KB.NextValue });
				Positions.Add(FVector2d{ TickResolution.AsSeconds(FFrameTime(KB.NextNextFrame)), KB.NextNextValue });
			}

			FBlendRangesData AllKeys(Positions);
			AllKeys.AddBlendRange({ CurrentIndexInPositions });
			const double NewValue = TweenRange<BlendFunction>(InScaledBlendValue, AllKeys, AllKeys.KeysArray[0], 0);

			using namespace UE::MovieScene;
			if (KB.FloatChannel)
			{
				const EMovieSceneKeyInterpolation KeyInterpolation = GetInterpolationMode(KB.FloatChannel, FrameTime.GetFrame(), SequencerPin->GetKeyInterpolation());
				AddKeyToChannel(KB.FloatChannel, FrameTime.GetFrame(), (float)NewValue, KeyInterpolation);
			}
			else if (KB.DoubleChannel)
			{
				const EMovieSceneKeyInterpolation KeyInterpolation = GetInterpolationMode(KB.DoubleChannel, FrameTime.GetFrame(), SequencerPin->GetKeyInterpolation());
				AddKeyToChannel(KB.DoubleChannel, FrameTime.GetFrame(), NewValue, KeyInterpolation);
			}
			bDidBlend = true;
		}
	}
	return bDidBlend;
}
}

