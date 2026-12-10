// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Sequencer/ControlRigKeyTangentTransfer.h"

#include "Sequencer/ControlRigSelectedKeys.h"
#include "Sequencer/ControlRigSequencerHelpers.h"
#include "Sequencer/MovieSceneControlRigParameterSection.h"
#include "Tools/ControlRigPose.h"

#include "ControlRig.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyElements.h"
#include "Channels/MovieSceneFloatChannel.h"

namespace UE::ControlRigEditor::TangentTransfer
{
	//transform-family controls are the ones the mirror spatially inverts; scalar/Vector2D values are copied, not mirrored
	static bool IsTransformFamilyControl(ERigControlType ControlType)
	{
		switch (ControlType)
		{
		case ERigControlType::Transform:
		case ERigControlType::EulerTransform:
		case ERigControlType::TransformNoScale:
		case ERigControlType::Position:
		case ERigControlType::Rotator:
		case ERigControlType::Scale:
			return true;
		default:
			return false;
		}
	}

	static double SignForBit(const FControlRigMirrorChannelSigns& Signs, EControlRigContextChannelToKey Bit)
	{
		switch (Bit)
		{
		case EControlRigContextChannelToKey::TranslationX: return Signs.Translation.X;
		case EControlRigContextChannelToKey::TranslationY: return Signs.Translation.Y;
		case EControlRigContextChannelToKey::TranslationZ: return Signs.Translation.Z;
		case EControlRigContextChannelToKey::RotationX: return Signs.Rotation.X;
		case EControlRigContextChannelToKey::RotationY: return Signs.Rotation.Y;
		case EControlRigContextChannelToKey::RotationZ: return Signs.Rotation.Z;
		case EControlRigContextChannelToKey::ScaleX: return Signs.Scale.X;
		case EControlRigContextChannelToKey::ScaleY: return Signs.Scale.Y;
		case EControlRigContextChannelToKey::ScaleZ: return Signs.Scale.Z;
		default: return 1.0;
		}
	}
}

void FControlRigKeyTangentTransfer::CaptureSource(UControlRig* InControlRig, const TArray<UMovieSceneControlRigParameterSection*>& InSections,
	const FName& InSourceControl, FFrameNumber InSourceFrame,
	const FName& InDestControl, FFrameNumber InDestFrame, EControlRigContextChannelToKey InChannels)
{
	if (!InControlRig || !InControlRig->GetHierarchy() || InSections.Num() == 0)
	{
		return;
	}
	const FRigControlElement* SourceElement = InControlRig->FindControl(InSourceControl);
	if (!SourceElement)
	{
		return;
	}
	const ERigControlType ControlType = InControlRig->GetHierarchy()->GetControlSettingsTopology(SourceElement).ControlType;

	//remember the rig's sections so the apply pass can search them for the destination keys
	TArray<TWeakObjectPtr<UMovieSceneControlRigParameterSection>>& StoredSections = RigSections.FindOrAdd(InControlRig);
	if (StoredSections.Num() == 0)
	{
		for (UMovieSceneControlRigParameterSection* Section : InSections)
		{
			if (Section)
			{
				StoredSections.Add(Section);
			}
		}
	}

	//a control's selected key can live in any section (layered/additive); capture each channel from the first section that has it
	TSet<int32> CapturedChannels;
	for (UMovieSceneControlRigParameterSection* Section : InSections)
	{
		if (!Section)
		{
			continue;
		}
		const TArrayView<FMovieSceneFloatChannel*> SourceChannels = FControlRigSequencerHelpers::GetFloatChannels(InControlRig, InSourceControl, Section);
		for (int32 ChannelIndex = 0; ChannelIndex < SourceChannels.Num(); ++ChannelIndex)
		{
			if (CapturedChannels.Contains(ChannelIndex))
			{
				continue;
			}
			FMovieSceneFloatChannel* Channel = SourceChannels[ChannelIndex];
			if (!Channel)
			{
				continue;
			}
			const EControlRigContextChannelToKey Bit = FControlRigSelectedKeys::ChannelBitForFloatIndex(ControlType, ChannelIndex);
			if (!EnumHasAnyFlags(InChannels, Bit))
			{
				continue;
			}
			TMovieSceneChannelData<FMovieSceneFloatValue> Data = Channel->GetData();
			const int32 KeyIndex = Data.FindKey(InSourceFrame);
			if (KeyIndex == INDEX_NONE)
			{
				continue;
			}
			FCapturedTangent Entry;
			Entry.ControlRig = InControlRig;
			Entry.DestControl = InDestControl;
			Entry.DestFrame = InDestFrame;
			Entry.ChannelIndex = ChannelIndex;
			Entry.ControlType = ControlType;
			Entry.SourceValue = Data.GetValues()[KeyIndex];
			Captured.Add(Entry);
			CapturedChannels.Add(ChannelIndex);
		}
	}
}

void FControlRigKeyTangentTransfer::ApplyToDest(bool bFlipMirroredTangents)
{
	using namespace UE::ControlRigEditor::TangentTransfer;

	//signs are per rig + control (frame independent); key by both since captures can span multiple rigs that
	//may share control names, and the signs are rig-specific
	TMap<const UControlRig*, TMap<FName, FControlRigMirrorChannelSigns>> SignsCache;

	for (const FCapturedTangent& Entry : Captured)
	{
		UControlRig* ControlRig = Entry.ControlRig.Get();
		if (!ControlRig)
		{
			continue;
		}
		const TArray<TWeakObjectPtr<UMovieSceneControlRigParameterSection>>* Sections = RigSections.Find(Entry.ControlRig);
		if (!Sections)
		{
			continue;
		}

		//the paste wrote the mirrored key into whichever section keys the rig; search the sections for that key
		for (const TWeakObjectPtr<UMovieSceneControlRigParameterSection>& WeakSection : *Sections)
		{
			UMovieSceneControlRigParameterSection* Section = WeakSection.Get();
			if (!Section)
			{
				continue;
			}
			const TArrayView<FMovieSceneFloatChannel*> DestChannels = FControlRigSequencerHelpers::GetFloatChannels(ControlRig, Entry.DestControl, Section);
			if (!DestChannels.IsValidIndex(Entry.ChannelIndex) || !DestChannels[Entry.ChannelIndex])
			{
				continue;
			}
			FMovieSceneFloatChannel* Channel = DestChannels[Entry.ChannelIndex];
			TMovieSceneChannelData<FMovieSceneFloatValue> Data = Channel->GetData();
			const int32 KeyIndex = Data.FindKey(Entry.DestFrame);
			if (KeyIndex == INDEX_NONE)
			{
				continue;
			}

			//start from the captured tangent, optionally flipping the slope for mirror-negated channels
			FMovieSceneTangentData Tangent = Entry.SourceValue.Tangent;
			if (bFlipMirroredTangents && IsTransformFamilyControl(Entry.ControlType))
			{
				TMap<FName, FControlRigMirrorChannelSigns>& RigSigns = SignsCache.FindOrAdd(ControlRig);
				const FControlRigMirrorChannelSigns* Signs = RigSigns.Find(Entry.DestControl);
				if (!Signs)
				{
					Signs = &RigSigns.Add(Entry.DestControl, GetControlRigMirrorChannelSigns(ControlRig, Entry.DestControl));
				}
				const EControlRigContextChannelToKey Bit = FControlRigSelectedKeys::ChannelBitForFloatIndex(Entry.ControlType, Entry.ChannelIndex);
				if (SignForBit(*Signs, Bit) < 0.0)
				{
					Tangent.ArriveTangent = -Tangent.ArriveTangent;
					Tangent.LeaveTangent = -Tangent.LeaveTangent;
				}
			}

			Section->Modify();
			//copy the tangent information only; keep the mirrored value that the paste already set
			FMovieSceneFloatValue& DestValue = Data.GetValues()[KeyIndex];
			DestValue.InterpMode = Entry.SourceValue.InterpMode;
			DestValue.TangentMode = Entry.SourceValue.TangentMode;
			DestValue.Tangent = Tangent;
			Section->MarkAsChanged();
			break; //applied to the section that held the destination key
		}
	}
}
