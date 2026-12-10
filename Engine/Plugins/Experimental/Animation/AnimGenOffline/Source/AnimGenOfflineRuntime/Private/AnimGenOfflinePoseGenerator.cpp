// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineAnimDescription.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineMovementSource.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneStringChannel.h"
#include "Math/NumericLimits.h"
#include "Math/Range.h"
#include "Misc/FrameTime.h"
#include "MovieScene.h"
#include "AnimGenOfflineVersion.h"
#include "Serialization/Archive.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflinePoseGenerator"

void UAnimGenOfflinePoseGenerator::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(UE::AnimGenOffline::FAnimGenOfflineVersion::GUID);
	Super::Serialize(Ar);
}

#if WITH_EDITOR
void UAnimGenOfflinePoseGenerator::AnalyzeWarnings(const UAnimGenOfflineGeneratorSection& Section, TArray<FAnimGenOfflineGenerationWarning>& OutWarnings) const
{
}

void UAnimGenOfflinePoseGenerator::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	if (PropertyChangedEvent.GetPropertyName() == GetMovementSourcePropertyName())
	{
		if (UAnimGenOfflineGeneratorSection* Section = GetTypedOuter<UAnimGenOfflineGeneratorSection>())
		{
			Section->InvalidateChannelProxy();
			Section->SetNeedsRegenerate(true);
			Section->OnPostEditChangeProperty().Broadcast(PropertyChangedEvent);
		}
	}
	Super::PostEditChangeProperty(PropertyChangedEvent);
	if (UAnimGenOfflineGeneratorSection* Section = GetTypedOuter<UAnimGenOfflineGeneratorSection>())
	{
		Section->UpdateGenerationWarnings();
	}
}

void UAnimGenOfflinePoseGenerator::PostEditUndo()
{
	if (UAnimGenOfflineGeneratorSection* Section = GetTypedOuter<UAnimGenOfflineGeneratorSection>())
	{
		Section->InvalidateChannelProxy();
	}
	Super::PostEditUndo();
	if (UAnimGenOfflineGeneratorSection* Section = GetTypedOuter<UAnimGenOfflineGeneratorSection>())
	{
		Section->UpdateGenerationWarnings();
	}
}
#endif

void UAnimGenOfflinePoseGenerator::Init()
{
	CreateSequencerTracks();
}

void UAnimGenOfflinePoseGenerator::RegisterChannels(FMovieSceneChannelProxyData& Channels)
{
}

bool UAnimGenOfflinePoseGenerator::GetAnimateInPlace() const
{
	return bAnimateInPlace;
}

const FBox& UAnimGenOfflinePoseGenerator::GetBounds() const
{
	return Bounds;
}

int32 UAnimGenOfflinePoseGenerator::GetPriority() const
{
	return 0;
}

void UAnimGenOfflinePoseGenerator::CreateSequencerTracks()
{
}

void UAnimGenOfflinePoseGenerator::OnAnimationCleared()
{
}

bool UAnimGenOfflinePoseGenerator::GetSupportsFootContacts() const
{
	return true;
}

bool UAnimGenOfflinePoseGenerator::GetSupportsTargetPoses() const
{
	return false;
}

bool UAnimGenOfflinePoseGenerator::GetSupportsQualityLevels() const
{
	return false;
}

FSoftObjectPath UAnimGenOfflinePoseGenerator::GetControlRigAssetPath() const
{
	return FSoftObjectPath();
}

FSoftObjectPath UAnimGenOfflinePoseGenerator::GetGenerationSkeletalMeshPath() const
{
	return FSoftObjectPath();
}

FMovieSceneAudioTriggerChannel* UAnimGenOfflinePoseGenerator::GetTargetPoseChannel()
{
	return nullptr;
}

void UAnimGenOfflinePoseGenerator::GetPoseTargetChannels(TArray<FAnimGenOfflinePoseTargetChannel>& OutChannels)
{
	OutChannels.Reset();
	if (!GetSupportsTargetPoses())
	{
		return;
	}

	OutChannels.Reserve(1 + UE::AnimGenOffline::GetEffectorValues().Num());
	if (FMovieSceneAudioTriggerChannel* Channel = GetTargetPoseChannel())
	{
		OutChannels.Add({UE::AnimGenOffline::GetFullBodyTargetChannelId(), Channel});
	}
	if (GetSupportsEndEffectorTargets())
	{
		for (const EAnimGenOfflineEffector Effector : UE::AnimGenOffline::GetEffectorValues())
		{
			if (FMovieSceneAudioTriggerChannel* Channel = GetEffectorTargetChannel(Effector))
			{
				OutChannels.Add({UE::AnimGenOffline::GetEffectorTargetChannelId(Effector), Channel});
			}
		}
	}
}

FMovieSceneAudioTriggerChannel* UAnimGenOfflinePoseGenerator::GetTargetTransformChannel()
{
	return nullptr;
}

bool UAnimGenOfflinePoseGenerator::GetUsesTargetTransforms() const
{
	return true;
}

bool UAnimGenOfflinePoseGenerator::GetSupportsMovementSource() const
{
	return false;
}

bool UAnimGenOfflinePoseGenerator::CanSelectMovementSource() const
{
	return GetSupportsMovementSource() && GetTypedOuter<UAnimGenOfflineGeneratorSection>() != nullptr;
}

EAnimGenOfflineMovementSource UAnimGenOfflinePoseGenerator::GetMovementSource() const
{
	return MovementSource;
}

void UAnimGenOfflinePoseGenerator::SetMovementSource(EAnimGenOfflineMovementSource NewMovementSource)
{
	if (MovementSource == NewMovementSource)
	{
		return;
	}
	MovementSource = NewMovementSource;
#if WITH_EDITOR
	if (UAnimGenOfflineGeneratorSection* Section = GetTypedOuter<UAnimGenOfflineGeneratorSection>())
	{
		Section->InvalidateChannelProxy();
		Section->SetNeedsRegenerate(true);
		FPropertyChangedEvent PropertyChangedEvent(FindFProperty<FProperty>(StaticClass(), GetMovementSourcePropertyName()));
		Section->OnPostEditChangeProperty().Broadcast(PropertyChangedEvent);
	}
#endif
}

FName UAnimGenOfflinePoseGenerator::GetMovementSourcePropertyName()
{
	return GET_MEMBER_NAME_CHECKED(UAnimGenOfflinePoseGenerator, MovementSource);
}

FText UAnimGenOfflinePoseGenerator::GetPoseTargetsGroupText()
{
	return LOCTEXT("PoseTargetsGroup", "Pose Targets");
}

bool UAnimGenOfflinePoseGenerator::GetSupportsTrajectoryDrivenActor() const
{
	return false;
}

bool UAnimGenOfflinePoseGenerator::GetSupportsEndEffectorTargets() const
{
	return false;
}

FMovieSceneAudioTriggerChannel* UAnimGenOfflinePoseGenerator::GetEffectorTargetChannel(EAnimGenOfflineEffector Effector)
{
	return nullptr;
}

FName UAnimGenOfflinePoseGenerator::GetEffectorBoneName(EAnimGenOfflineEffector Effector) const
{
	return NAME_None;
}

TConstArrayView<FAnimGenOfflineRetargetChainPatch> UAnimGenOfflinePoseGenerator::GetRetargetChainPatches() const
{
	return {};
}

FFrameRate UAnimGenOfflinePoseGenerator::GetModelFrameRate() const
{
	return FFrameRate(30, 1);
}

FVector UAnimGenOfflinePoseGenerator::GetModelFacingAxis() const
{
	return FVector::ForwardVector;
}

void UAnimGenOfflinePoseGenerator::SetBounds(const FBox& NewBounds)
{
	Bounds = NewBounds;
}

UMovieScene* UAnimGenOfflinePoseGenerator::GetMovieScene() const
{
	return GetTypedOuter<UMovieScene>();
}

FGuid UAnimGenOfflinePoseGenerator::GetBindingGuid() const
{
	const UAnimGenOfflineGeneratorSection* Section = GetTypedOuter<UAnimGenOfflineGeneratorSection>();
	if (Section)
	{
		return Section->GetBindingGuid();
	}

	return FGuid();
}

FString* UAnimGenOfflinePoseGenerator::GetAnimDescriptionText()
{
	return nullptr;
}

FMovieSceneStringChannel* UAnimGenOfflinePoseGenerator::GetAnimDescriptionKeys()
{
	return nullptr;
}

const TCHAR* UAnimGenOfflinePoseGenerator::GetDefaultAnimDescription() const
{
	return TEXT("");
}

int32 UAnimGenOfflinePoseGenerator::GetMaxAnimDescriptionSegmentFrames() const
{
	return 0;
}

bool UAnimGenOfflinePoseGenerator::GetSupportsAnimDescription() const
{
	return FindAnimDescriptionText() != nullptr;
}

bool UAnimGenOfflinePoseGenerator::GetSupportsAnimDescriptionKeys() const
{
	return FindAnimDescriptionKeys() != nullptr;
}

const FString& UAnimGenOfflinePoseGenerator::GetAnimDescription() const
{
	static const FString EmptyDescription;
	const FString* Text = FindAnimDescriptionText();
	return Text != nullptr ? *Text : EmptyDescription;
}

bool UAnimGenOfflinePoseGenerator::SetAnimDescription(const FString& InDescription)
{
	FString* Text = GetAnimDescriptionText();
	if (Text == nullptr)
	{
		return false;
	}
	*Text = InDescription;
	return true;
}

FString UAnimGenOfflinePoseGenerator::GetAnimDescriptionOrDefault() const
{
	const FString& Description = GetAnimDescription();
	return Description.IsEmpty() ? FString(GetDefaultAnimDescription()) : Description;
}

EAnimGenOfflineAnimDescriptionSource UAnimGenOfflinePoseGenerator::GetAnimDescriptionSegments(
	const UAnimGenOfflineGeneratorSection& Section, TArray<FString>& OutDescriptions, TArray<int32>& OutNumFrames,
	TArray<FAnimGenOfflineAnimDescriptionSegmentSource>* OutSources) const
{
	OutDescriptions.Reset();
	OutNumFrames.Reset();
	if (OutSources)
	{
		OutSources->Reset();
	}
	const FString* Text = FindAnimDescriptionText();
	const UMovieScene* MovieScene = Section.GetTypedOuter<UMovieScene>();
	const TRange<FFrameNumber> Range = Section.GetRange();
	if (Text == nullptr || MovieScene == nullptr || !Range.HasLowerBound() || !Range.HasUpperBound() || Range.IsEmpty())
	{
		return EAnimGenOfflineAnimDescriptionSource::None;
	}
	const FFrameRate ModelFrameRate = GetModelFrameRate();
	const int32 NumFrames = UE::AnimGenOffline::FAnimGenOfflineHelpers::CalcNumFramesForRange(MovieScene, Range, ModelFrameRate);
	if (NumFrames <= 0)
	{
		return EAnimGenOfflineAnimDescriptionSource::None;
	}
	// Whatever gives the segments, a segment longer than the generator takes is split into equal parts afterwards.
	TArray<FAnimGenOfflineAnimDescriptionSegmentSource> LocalSources;
	TArray<FAnimGenOfflineAnimDescriptionSegmentSource>& Sources = OutSources ? *OutSources : LocalSources;
	const int32 MaxSegmentFrames = GetMaxAnimDescriptionSegmentFrames();
	if (!Text->IsEmpty())
	{
		OutDescriptions.Add(*Text);
		OutNumFrames.Add(NumFrames);
		UE::AnimGenOffline::SplitLongAnimDescriptionSegments(MaxSegmentFrames, OutDescriptions, OutNumFrames, {}, Sources);
		return EAnimGenOfflineAnimDescriptionSource::Text;
	}
	if (const FMovieSceneStringChannel* Keys = FindAnimDescriptionKeys())
	{
		TArray<int32> KeyIndices;
		UE::AnimGenOffline::BuildAnimDescriptionSegments(*Keys, MovieScene->GetTickResolution(), Range.GetLowerBoundValue(),
			ModelFrameRate, NumFrames, OutDescriptions, OutNumFrames, &KeyIndices);
		if (!OutDescriptions.IsEmpty())
		{
			UE::AnimGenOffline::SplitLongAnimDescriptionSegments(MaxSegmentFrames, OutDescriptions, OutNumFrames, KeyIndices, Sources);
			return EAnimGenOfflineAnimDescriptionSource::Keys;
		}
	}
	OutDescriptions.Add(GetDefaultAnimDescription());
	OutNumFrames.Add(NumFrames);
	UE::AnimGenOffline::SplitLongAnimDescriptionSegments(MaxSegmentFrames, OutDescriptions, OutNumFrames, {}, Sources);
	return EAnimGenOfflineAnimDescriptionSource::Default;
}

void UAnimGenOfflinePoseGenerator::RegisterAnimDescriptionChannel(FMovieSceneChannelProxyData& Channels)
{
	FMovieSceneStringChannel* Keys = GetSupportsAnimDescriptionKeys() ? GetAnimDescriptionKeys() : nullptr;
	if (Keys == nullptr)
	{
		return;
	}
#if WITH_EDITOR
	static const FMovieSceneChannelMetaData MetaData = []()
		{
			FMovieSceneChannelMetaData Data(GetAnimDescriptionChannelName(), LOCTEXT("AnimDescriptionChannelName", "Anim Description"));
			Data.bCanCollapseToTrack = false;
			return Data;
		}();
	Channels.Add(*Keys, MetaData, TMovieSceneExternalValue<FString>());
#else
	Channels.Add(*Keys);
#endif
}

FName UAnimGenOfflinePoseGenerator::GetAnimDescriptionChannelName()
{
	return FName("AnimDescriptionChannel");
}

bool UAnimGenOfflinePoseGenerator::AdoptAnimDescriptionFromKeys(FMovieSceneStringChannel& InOutKeys)
{
	const bool bHadKeys = InOutKeys.GetNumKeys() > 0 || InOutKeys.GetDefault().IsSet();
	FString* Text = GetAnimDescriptionText();
	if (bHadKeys && Text != nullptr && Text->IsEmpty())
	{
		// Without a section start the first key applies, which Evaluate returns for any time before it.
		const UAnimGenOfflineGeneratorSection* Section = GetTypedOuter<UAnimGenOfflineGeneratorSection>();
		const FFrameNumber StartTick = Section != nullptr && Section->HasStartFrame()
			? Section->GetInclusiveStartFrame() : FFrameNumber(TNumericLimits<int32>::Lowest());
		const FString* KeyText = InOutKeys.Evaluate(FFrameTime(StartTick));
		if (KeyText != nullptr && !KeyText->IsEmpty())
		{
			*Text = *KeyText;
		}
	}
	InOutKeys = FMovieSceneStringChannel();
	return bHadKeys;
}

#undef LOCTEXT_NAMESPACE
