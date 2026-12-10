// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Sequencer/ControlRigSequencerHelpers.h"
#include "ControlRig.h"
#include "Rigs/RigHierarchyElements.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "Channels/MovieSceneIntegerChannel.h"
#include "Channels/MovieSceneByteChannel.h"
#include "Channels/MovieSceneBoolChannel.h"
#include "MovieSceneSequence.h"
#include "MovieScene.h"

TPair<const FChannelMapInfo*, int32> FControlRigSequencerHelpers::GetInfoAndNumFloatChannels(
	const UControlRig* InControlRig,
	const FName& InControlName,
	const UMovieSceneControlRigParameterSection* InSection)
{
	const FRigControlElement* ControlElement = InControlRig ? InControlRig->FindControl(InControlName) : nullptr;

	// TransformNoScale shares the transform parameter array with Transform and EulerTransform, so the parameter's
	// name does not carry the count. The channel proxy holds the scale curves only when it was built for a control
	// type that keys scale.
	const auto GetNumTransformFloatChannelsInSection = [InSection, &InControlName]() -> int32
	{
		const FChannelMapInfo* ChannelInfo = InSection->ControlChannelMap.Find(InControlName);
		const FTransformParameterNameAndCurves* Parameter =
			InSection->GetTransformParameterNamesAndCurves().FindByPredicate(
				[&InControlName](const FTransformParameterNameAndCurves& InParameter)
				{
					return InParameter.ParameterName == InControlName;
				});

		if (!ChannelInfo || !Parameter)
		{
			return 0;
		}

		// The scale curves follow the three translation curves and the three rotation curves.
		constexpr int32 NumChannelsWithoutScale = 6;
		constexpr int32 NumChannelsWithScale = 9;

		const int32 FirstScaleChannelIndex = ChannelInfo->ChannelIndex + NumChannelsWithoutScale;
		const TArrayView<FMovieSceneFloatChannel*> FloatChannels =
			InSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
		const bool bProxyHoldsScaleChannels = FloatChannels.IsValidIndex(FirstScaleChannelIndex) &&
			FloatChannels[FirstScaleChannelIndex] == &Parameter->Scale[0];

		return bProxyHoldsScaleChannels ? NumChannelsWithScale : NumChannelsWithoutScale;
	};

	// A type change writes the new type into the hierarchy first and rebuilds the section later. In between,
	// the hierarchy's type and the section's float channels disagree. Count the channels the section holds,
	// so the count matches the array the caller slices.
	const auto GetNumFloatChannelsInSection =
		[InSection, &InControlName, &GetNumTransformFloatChannelsInSection](const ERigControlType InControlType) -> int32
	{
		switch (InControlType)
		{
		case ERigControlType::Position:
		case ERigControlType::Scale:
		case ERigControlType::Rotator:
			return InSection->HasVectorParameter(InControlName) ? 3 : 0;
		case ERigControlType::TransformNoScale:
		case ERigControlType::Transform:
		case ERigControlType::EulerTransform:
			return GetNumTransformFloatChannelsInSection();
		case ERigControlType::Vector2D:
			return InSection->HasVector2DParameter(InControlName) ? 2 : 0;
		case ERigControlType::Float:
		case ERigControlType::ScaleFloat:
			return InSection->HasScalarParameter(InControlName) ? 1 : 0;
		default:
			break;
		}
		return 0;
	};

	const bool bCanCountChannels = ControlElement && InSection;
	const int32 NumFloatChannels = bCanCountChannels
		? GetNumFloatChannelsInSection(InControlRig->GetHierarchy()->GetControlSettingsTopology(ControlElement).ControlType)
		: 0;

	const FChannelMapInfo* ChannelInfo = InSection ? InSection->ControlChannelMap.Find(InControlName) : nullptr;

	return { ChannelInfo, NumFloatChannels };
}


TArrayView<FMovieSceneFloatChannel*>  FControlRigSequencerHelpers::GetFloatChannels(const UControlRig* InControlRig,
	const FName& InControlName, const UMovieSceneSection* InSection)
{
	// no floats for transform sections
	static const TArrayView<FMovieSceneFloatChannel*> EmptyChannelsView;

	const FChannelMapInfo* ChannelInfo = nullptr;
	int32 NumChannels = 0;
	const UMovieSceneControlRigParameterSection* CRSection = Cast<UMovieSceneControlRigParameterSection>(InSection);
	if (CRSection == nullptr)
	{
		return EmptyChannelsView;
	}

	Tie(ChannelInfo, NumChannels) = FControlRigSequencerHelpers::GetInfoAndNumFloatChannels(InControlRig, InControlName, CRSection);

	if (ChannelInfo == nullptr || NumChannels == 0)
	{
		return EmptyChannelsView;
	}

	// return a sub view that just represents the control's channels
	const TArrayView<FMovieSceneFloatChannel*> FloatChannels = InSection->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>();
	const int32 ChannelStartIndex = ChannelInfo->ChannelIndex;
	return FloatChannels.Slice(ChannelStartIndex, NumChannels);
}


TArrayView<FMovieSceneBoolChannel*> FControlRigSequencerHelpers::GetBoolChannels(const UControlRig* InControlRig,
	const FName& InControlName, const UMovieSceneSection* InSection)
{
	static const TArrayView<FMovieSceneBoolChannel*> EmptyChannelsView;
	const UMovieSceneControlRigParameterSection* CRSection = Cast<UMovieSceneControlRigParameterSection>(InSection);
	if (CRSection == nullptr)
	{
		return EmptyChannelsView;
	}
	const FRigControlElement* ControlElement = InControlRig ? InControlRig->FindControl(InControlName) : nullptr;
	if (ControlElement == nullptr)
	{
		return EmptyChannelsView;
	}

	const FControlSettingsTopology& ControlSettings = InControlRig->GetHierarchy()->GetControlSettingsTopology(ControlElement);
	if (ControlSettings.ControlType == ERigControlType::Bool)
	{
		int32 NumChannels = 1;
		const FChannelMapInfo* ChannelInfo = CRSection ? CRSection->ControlChannelMap.Find(InControlName) : nullptr;
		if (ChannelInfo == nullptr || ChannelInfo->ChannelTypeName != FMovieSceneBoolChannel::StaticStruct()->GetFName())
		{
			return EmptyChannelsView;
		}
		const TArrayView<FMovieSceneBoolChannel*> Channels = CRSection->GetChannelProxy().GetChannels<FMovieSceneBoolChannel>();
		const int32 ChannelStartIndex = ChannelInfo->ChannelIndex;
		return Channels.Slice(ChannelStartIndex, NumChannels);

	}
	return EmptyChannelsView;
}



TArrayView<FMovieSceneByteChannel*> FControlRigSequencerHelpers::GetByteChannels(const UControlRig* InControlRig,
	const FName& InControlName, const UMovieSceneSection* InSection)
{
	static const TArrayView<FMovieSceneByteChannel*> EmptyChannelsView;
	const UMovieSceneControlRigParameterSection* CRSection = Cast<UMovieSceneControlRigParameterSection>(InSection);
	if (CRSection == nullptr)
	{
		return EmptyChannelsView;
	}
	const FRigControlElement* ControlElement = InControlRig ? InControlRig->FindControl(InControlName) : nullptr;
	if (ControlElement == nullptr)
	{
		return EmptyChannelsView;
	}
	const FControlSettingsTopology& ControlSettings = InControlRig->GetHierarchy()->GetControlSettingsTopology(ControlElement);
	if (ControlSettings.ControlType == ERigControlType::Integer && ControlSettings.ControlEnum)
	{
		int32 NumChannels = 1;
		const FChannelMapInfo* ChannelInfo = CRSection ? CRSection->ControlChannelMap.Find(InControlName) : nullptr;
		if (ChannelInfo == nullptr || ChannelInfo->ChannelTypeName != FMovieSceneByteChannel::StaticStruct()->GetFName())
		{
			return EmptyChannelsView;
		}
		const TArrayView<FMovieSceneByteChannel*> Channels = CRSection->GetChannelProxy().GetChannels<FMovieSceneByteChannel>();
		const int32 ChannelStartIndex = ChannelInfo->ChannelIndex;
		return Channels.Slice(ChannelStartIndex, NumChannels);

	}
	return EmptyChannelsView;
}

TArrayView<FMovieSceneIntegerChannel*> FControlRigSequencerHelpers::GetIntegerChannels(const UControlRig* InControlRig,
	const FName& InControlName, const UMovieSceneSection* InSection)
{
	static const TArrayView<FMovieSceneIntegerChannel*> EmptyChannelsView;
	const UMovieSceneControlRigParameterSection* CRSection = Cast<UMovieSceneControlRigParameterSection>(InSection);
	if (CRSection == nullptr)
	{
		return EmptyChannelsView;
	}
	const FRigControlElement* ControlElement = InControlRig ? InControlRig->FindControl(InControlName) : nullptr;
	if (ControlElement == nullptr)
	{
		return EmptyChannelsView;
	}
	const FControlSettingsTopology& ControlSettings = InControlRig->GetHierarchy()->GetControlSettingsTopology(ControlElement);
	if (ControlSettings.ControlType == ERigControlType::Integer && ControlSettings.ControlEnum == nullptr)
	{
		int32 NumChannels = 1;
		const FChannelMapInfo* ChannelInfo = CRSection ? CRSection->ControlChannelMap.Find(InControlName) : nullptr;
		if (ChannelInfo == nullptr || ChannelInfo->ChannelTypeName != FMovieSceneIntegerChannel::StaticStruct()->GetFName())
		{
			return EmptyChannelsView;
		}
		const TArrayView<FMovieSceneIntegerChannel*> Channels = CRSection->GetChannelProxy().GetChannels<FMovieSceneIntegerChannel>();
		const int32 ChannelStartIndex = ChannelInfo->ChannelIndex;
		return Channels.Slice(ChannelStartIndex, NumChannels);

	}
	return EmptyChannelsView;
}

UMovieSceneControlRigParameterTrack* FControlRigSequencerHelpers::FindControlRigTrack(UMovieSceneSequence* MovieSceneSequence, const UControlRig* ControlRig)
{
	if (const UMovieScene* MovieScene = (ControlRig && MovieSceneSequence) ? MovieSceneSequence->GetMovieScene() : nullptr)
	{
		for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
		{
			const TArray<UMovieSceneTrack*> Tracks = MovieScene->FindTracks(UMovieSceneControlRigParameterTrack::StaticClass(), Binding.GetObjectGuid());
			for (UMovieSceneTrack* Track : Tracks)
			{
				UMovieSceneControlRigParameterTrack* ControlRigTrack = Cast<UMovieSceneControlRigParameterTrack>(Track);
				if (ControlRigTrack && ControlRigTrack->GetControlRig() == ControlRig)
				{
					return ControlRigTrack;
				}
			}
		}
	}
	
	return nullptr;
}
