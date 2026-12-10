// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Sequencer/ControlRigSelectedKeys.h"

#include "ControlRig.h"
#include "ISequencer.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyElements.h"
#include "Sequencer/ControlRigSequencerHelpers.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"

#include "Channels/MovieSceneChannel.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Channels/MovieSceneBoolChannel.h"
#include "Channels/MovieSceneByteChannel.h"
#include "Channels/MovieSceneIntegerChannel.h"
#include "Curves/KeyHandle.h"

#include "CurveEditor.h"
#include "CurveEditorSelection.h"
#include "CurveDataAbstraction.h"
#include "CurveModel.h"

#include "MVVM/CurveEditorExtension.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "MVVM/Selection/Selection.h"
#include "MVVM/ViewModelPtr.h"

using namespace UE::Sequencer;

namespace UE::ControlRigEditor::SelectedKeys
{
	/** A control name plus the single channel bit a sequencer/curve-editor channel maps to. */
	struct FControlAndBit
	{
		FName ControlName = NAME_None;
		EControlRigContextChannelToKey Bit = EControlRigContextChannelToKey::AllTransform;
	};

	using FSectionChannelLookup = TMap<const void*, FControlAndBit>;
	using FRigSectionLookupCache = TMap<UControlRig*, TMap<const UMovieSceneControlRigParameterSection*, FSectionChannelLookup>>;

	/** Maps a control's float-channel index (in TX,TY,TZ,RX,RY,RZ,SX,SY,SZ order) to its channel bit. */
	static EControlRigContextChannelToKey FloatChannelBit(ERigControlType ControlType, int32 LocalChannelIndex)
	{
		switch (ControlType)
		{
		case ERigControlType::Position:
			return LocalChannelIndex == 0 ? EControlRigContextChannelToKey::TranslationX
				: LocalChannelIndex == 1 ? EControlRigContextChannelToKey::TranslationY
				: EControlRigContextChannelToKey::TranslationZ;
		case ERigControlType::Rotator:
			return LocalChannelIndex == 0 ? EControlRigContextChannelToKey::RotationX
				: LocalChannelIndex == 1 ? EControlRigContextChannelToKey::RotationY
				: EControlRigContextChannelToKey::RotationZ;
		case ERigControlType::Scale:
			return LocalChannelIndex == 0 ? EControlRigContextChannelToKey::ScaleX
				: LocalChannelIndex == 1 ? EControlRigContextChannelToKey::ScaleY
				: EControlRigContextChannelToKey::ScaleZ;
		case ERigControlType::Vector2D:
			return LocalChannelIndex == 0 ? EControlRigContextChannelToKey::TranslationX
				: EControlRigContextChannelToKey::TranslationY;
		case ERigControlType::Transform:
		case ERigControlType::EulerTransform:
		case ERigControlType::TransformNoScale:
			if (LocalChannelIndex <= 2)
			{
				return LocalChannelIndex == 0 ? EControlRigContextChannelToKey::TranslationX
					: LocalChannelIndex == 1 ? EControlRigContextChannelToKey::TranslationY
					: EControlRigContextChannelToKey::TranslationZ;
			}
			if (LocalChannelIndex <= 5)
			{
				return LocalChannelIndex == 3 ? EControlRigContextChannelToKey::RotationX
					: LocalChannelIndex == 4 ? EControlRigContextChannelToKey::RotationY
					: EControlRigContextChannelToKey::RotationZ;
			}
			return LocalChannelIndex == 6 ? EControlRigContextChannelToKey::ScaleX
				: LocalChannelIndex == 7 ? EControlRigContextChannelToKey::ScaleY
				: EControlRigContextChannelToKey::ScaleZ;
		case ERigControlType::Float:
		case ERigControlType::ScaleFloat:
		default:
			//single-channel controls don't use a channel mask, so key everything
			return EControlRigContextChannelToKey::AllTransform;
		}
	}

	/** Builds, for one section, a map from channel pointer to the owning control and its channel bit. */
	static void BuildChannelLookup(UControlRig* Rig, const UMovieSceneControlRigParameterSection* Section, FSectionChannelLookup& OutLookup)
	{
		if (!Rig || !Rig->GetHierarchy() || !Section)
		{
			return;
		}

		for (const TPair<FName, FChannelMapInfo>& Pair : Section->ControlChannelMap)
		{
			const FName ControlName = Pair.Key;
			const FRigControlElement* ControlElement = Rig->FindControl(ControlName);
			if (!ControlElement)
			{
				continue;
			}
			const ERigControlType ControlType = Rig->GetHierarchy()->GetControlSettingsTopology(ControlElement).ControlType;

			const TArrayView<FMovieSceneFloatChannel*> FloatChannels = FControlRigSequencerHelpers::GetFloatChannels(Rig, ControlName, Section);
			for (int32 ChannelIndex = 0; ChannelIndex < FloatChannels.Num(); ++ChannelIndex)
			{
				if (FloatChannels[ChannelIndex])
				{
					OutLookup.Add((const void*)FloatChannels[ChannelIndex], { ControlName, FloatChannelBit(ControlType, ChannelIndex) });
				}
			}
			//single-channel bool/byte/integer controls have no per-axis mask, so they key everything
			for (FMovieSceneBoolChannel* Channel : FControlRigSequencerHelpers::GetBoolChannels(Rig, ControlName, Section))
			{
				if (Channel)
				{
					OutLookup.Add((const void*)Channel, { ControlName, EControlRigContextChannelToKey::AllTransform });
				}
			}
			for (FMovieSceneByteChannel* Channel : FControlRigSequencerHelpers::GetByteChannels(Rig, ControlName, Section))
			{
				if (Channel)
				{
					OutLookup.Add((const void*)Channel, { ControlName, EControlRigContextChannelToKey::AllTransform });
				}
			}
			for (FMovieSceneIntegerChannel* Channel : FControlRigSequencerHelpers::GetIntegerChannels(Rig, ControlName, Section))
			{
				if (Channel)
				{
					OutLookup.Add((const void*)Channel, { ControlName, EControlRigContextChannelToKey::AllTransform });
				}
			}
		}
	}

	/** Resolves a channel pointer to its control/bit, building (and caching) the owning section's lookup as needed. */
	static const FControlAndBit* ResolveChannel(UControlRig* Rig, const UMovieSceneControlRigParameterSection* Section, const void* ChannelPtr, FRigSectionLookupCache& Cache)
	{
		FSectionChannelLookup& SectionLookup = Cache.FindOrAdd(Rig).FindOrAdd(Section);
		if (SectionLookup.Num() == 0)
		{
			BuildChannelLookup(Rig, Section, SectionLookup);
		}
		return SectionLookup.Find(ChannelPtr);
	}
}

EControlRigContextChannelToKey FControlRigSelectedKeys::ChannelBitForFloatIndex(ERigControlType ControlType, int32 LocalChannelIndex)
{
	return UE::ControlRigEditor::SelectedKeys::FloatChannelBit(ControlType, LocalChannelIndex);
}

bool FControlRigSelectedKeysResult::HasAnyKeys() const
{
	for (const TPair<UControlRig*, TMap<FFrameNumber, TMap<FName, EControlRigContextChannelToKey>>>& RigPair : RigToFrameToControlMask)
	{
		if (RigPair.Value.Num() > 0)
		{
			return true;
		}
	}
	return false;
}

bool FControlRigSelectedKeysResult::HasKeysForRig(UControlRig* InControlRig) const
{
	const TMap<FFrameNumber, TMap<FName, EControlRigContextChannelToKey>>* Frames = RigToFrameToControlMask.Find(InControlRig);
	return Frames != nullptr && Frames->Num() > 0;
}

FControlRigSelectedKeysResult FControlRigSelectedKeys::Gather(const TSharedPtr<ISequencer>& InSequencer, const TArray<UControlRig*>& InControlRigs)
{
	FControlRigSelectedKeysResult Result;
	if (GatherFromCurveEditor(InSequencer, InControlRigs, Result))
	{
		return Result;
	}
	GatherFromSequencer(InSequencer, InControlRigs, Result);
	return Result;
}

bool FControlRigSelectedKeys::GatherFromCurveEditor(const TSharedPtr<ISequencer>& InSequencer, const TArray<UControlRig*>& InControlRigs, FControlRigSelectedKeysResult& OutResult)
{
	using namespace UE::ControlRigEditor::SelectedKeys;

	if (!InSequencer)
	{
		return false;
	}
	TSharedPtr<FSequencerEditorViewModel> ViewModel = InSequencer->GetViewModel();
	if (!ViewModel)
	{
		return false;
	}
	FCurveEditorExtension* CurveEditorExtension = ViewModel->CastDynamic<FCurveEditorExtension>();
	if (!CurveEditorExtension)
	{
		return false;
	}
	TSharedPtr<FCurveEditor> CurveEditor = CurveEditorExtension->GetCurveEditor();
	if (!CurveEditor)
	{
		return false;
	}

	const TMap<FCurveModelID, FKeyHandleSet>& Selection = CurveEditor->GetSelection().GetAll();
	if (Selection.Num() == 0)
	{
		return false;
	}

	const FFrameRate TickResolution = InSequencer->GetFocusedTickResolution();
	FRigSectionLookupCache LookupCache;
	bool bAny = false;

	for (const TPair<FCurveModelID, FKeyHandleSet>& SelectionPair : Selection)
	{
		FCurveModel* Model = CurveEditor->FindCurve(SelectionPair.Key);
		if (!Model)
		{
			continue;
		}
		UMovieSceneControlRigParameterSection* Section = Cast<UMovieSceneControlRigParameterSection>(Model->GetOwningObject());
		if (!Section)
		{
			continue;
		}
		UControlRig* Rig = Section->GetControlRig();
		if (!Rig || !InControlRigs.Contains(Rig))
		{
			continue;
		}
		const void* ChannelPtr = Model->GetCurve();
		if (!ChannelPtr)
		{
			continue;
		}
		const FControlAndBit* Found = ResolveChannel(Rig, Section, ChannelPtr, LookupCache);
		if (!Found)
		{
			continue;
		}

		const TArrayView<const FKeyHandle> Handles = SelectionPair.Value.AsArray();
		if (Handles.Num() == 0)
		{
			continue;
		}
		TArray<FKeyPosition> Positions;
		Positions.SetNum(Handles.Num());
		Model->GetKeyPositions(Handles, Positions);
		for (const FKeyPosition& Position : Positions)
		{
			const FFrameNumber Frame = TickResolution.AsFrameTime(Position.InputValue).RoundToFrame();
			EControlRigContextChannelToKey& Mask = OutResult.RigToFrameToControlMask.FindOrAdd(Rig).FindOrAdd(Frame).FindOrAdd(Found->ControlName);
			Mask |= Found->Bit;
			bAny = true;
		}
	}

	if (bAny)
	{
		OutResult.bFromCurveEditor = true;
	}
	return bAny;
}

bool FControlRigSelectedKeys::GatherFromSequencer(const TSharedPtr<ISequencer>& InSequencer, const TArray<UControlRig*>& InControlRigs, FControlRigSelectedKeysResult& OutResult)
{
	using namespace UE::ControlRigEditor::SelectedKeys;

	if (!InSequencer)
	{
		return false;
	}
	TSharedPtr<FSequencerEditorViewModel> ViewModel = InSequencer->GetViewModel();
	if (!ViewModel)
	{
		return false;
	}
	TSharedPtr<FSequencerSelection> Selection = ViewModel->GetSelection();
	if (!Selection || Selection->KeySelection.Num() == 0)
	{
		return false;
	}

	FRigSectionLookupCache LookupCache;
	bool bAny = false;

	for (const FKeyHandle KeyHandle : Selection->KeySelection)
	{
		const TViewModelPtr<FChannelModel> ChannelModel = Selection->KeySelection.GetModelForKey(KeyHandle);
		if (!ChannelModel)
		{
			continue;
		}
		UMovieSceneControlRigParameterSection* Section = Cast<UMovieSceneControlRigParameterSection>(ChannelModel->GetSection());
		if (!Section)
		{
			continue;
		}
		UControlRig* Rig = Section->GetControlRig();
		if (!Rig || !InControlRigs.Contains(Rig))
		{
			continue;
		}
		FMovieSceneChannel* ChannelPtr = ChannelModel->GetChannel();
		if (!ChannelPtr)
		{
			continue;
		}
		const FControlAndBit* Found = ResolveChannel(Rig, Section, (const void*)ChannelPtr, LookupCache);
		if (!Found)
		{
			continue;
		}

		//guard against a stale/unresolved key handle: GetKeyTime leaves the frame untouched when the handle is no
		//longer on the channel, which would otherwise inject a spurious mirror key at frame 0
		FFrameNumber Frame;
		Frame.Value = TNumericLimits<int32>::Lowest();
		ChannelPtr->GetKeyTime(KeyHandle, Frame);
		if (Frame.Value == TNumericLimits<int32>::Lowest())
		{
			continue;
		}

		EControlRigContextChannelToKey& Mask = OutResult.RigToFrameToControlMask.FindOrAdd(Rig).FindOrAdd(Frame).FindOrAdd(Found->ControlName);
		Mask |= Found->Bit;
		bAny = true;
	}

	return bAny;
}
