// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineGeneratorTrack.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "MovieScene.h"
#include "MovieSceneBindingReferences.h"
#include "MovieScenePossessable.h"
#include "MovieSceneSequence.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimGenOfflineGeneratorTrack)

#define LOCTEXT_NAMESPACE "AnimGenOfflineGeneratorTrack"

UAnimGenOfflineGeneratorTrack::UAnimGenOfflineGeneratorTrack(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
#if WITH_EDITORONLY_DATA
	TrackTint = FColor(124, 15, 124, 65);
	bSupportsDefaultSections = false;
#endif
	EvalOptions.bCanEvaluateNearestSection = true;
	EvalOptions.bEvalNearestSection = true;

	SupportedBlendTypes.Add(EMovieSceneBlendType::Absolute);
}

void UAnimGenOfflineGeneratorTrack::PostLoad()
{
	Super::PostLoad();
	if (!HasAnyFlags(RF_ClassDefaultObject))
	{
		InitializeAutoKeyChannelIds();
	}
}

const TArray<UMovieSceneSection*>& UAnimGenOfflineGeneratorTrack::GetAllSections() const
{
	return Sections;
}

bool UAnimGenOfflineGeneratorTrack::SupportsMultipleRows() const
{
	return true;
}

bool UAnimGenOfflineGeneratorTrack::SupportsType(TSubclassOf<UMovieSceneSection> SectionClass) const
{
	return SectionClass == UAnimGenOfflineGeneratorSection::StaticClass();
}

FMovieSceneObjectBindingID UAnimGenOfflineGeneratorTrack::ResolveMainMeshBinding() const
{
	UMovieScene* MovieScene = GetTypedOuter<UMovieScene>();
	UMovieSceneSequence* Sequence = MovieScene ? MovieScene->GetTypedOuter<UMovieSceneSequence>() : nullptr;
	const FMovieSceneBindingReferences* References = Sequence ? Sequence->GetBindingReferences() : nullptr;
	FGuid ActorBinding;
	if (MainMeshLocator.IsEmpty() || !MovieScene || !References || !MovieScene->FindTrackBinding(*this, ActorBinding))
	{
		return FMovieSceneObjectBindingID();
	}
	FUniversalObjectLocator ExpectedLocator;
	ExpectedLocator.AddFragment<FAnimGenOfflineComponentLocator>(MainMeshLocator);
	FGuid ComponentBinding;
	for (int32 PossessableIndex = 0; PossessableIndex < MovieScene->GetPossessableCount(); ++PossessableIndex)
	{
		const FMovieScenePossessable& Possessable = MovieScene->GetPossessable(PossessableIndex);
		if (Possessable.GetParent() != ActorBinding)
		{
			continue;
		}
		const TArrayView<const FMovieSceneBindingReference> ComponentReferences = References->GetReferences(Possessable.GetGuid());
		if (ComponentReferences.Num() != 1 || ComponentReferences[0].Locator != ExpectedLocator)
		{
			continue;
		}
		if (ComponentBinding.IsValid())
		{
			return FMovieSceneObjectBindingID();
		}
		ComponentBinding = Possessable.GetGuid();
	}
	return UE::MovieScene::FRelativeObjectBindingID(ComponentBinding);
}

UMovieSceneSection* UAnimGenOfflineGeneratorTrack::CreateNewSection()
{
	if (MainMeshLocator.IsEmpty())
	{
		const UMovieScene* MovieScene = GetTypedOuter<UMovieScene>();
		if (MovieScene)
		{
			for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
			{
				if (!Binding.GetTracks().Contains(this))
				{
					continue;
				}
				for (const UMovieSceneTrack* BoundTrack : Binding.GetTracks())
				{
					const UAnimGenOfflineGeneratorTrack* OtherTrack = Cast<UAnimGenOfflineGeneratorTrack>(BoundTrack);
					if (OtherTrack && OtherTrack != this && !OtherTrack->MainMeshLocator.IsEmpty())
					{
						Modify();
						MainMeshLocator = OtherTrack->MainMeshLocator;
						MainMeshBinding = OtherTrack->MainMeshBinding;
						MainMeshToActor = OtherTrack->MainMeshToActor;
						bOwnsCharacterActor = OtherTrack->bOwnsCharacterActor;
#if WITH_EDITORONLY_DATA
						CharacterSettings = OtherTrack->CharacterSettings;
#endif
						break;
					}
				}
				break;
			}
		}
	}
	UAnimGenOfflineGeneratorSection* Section = NewObject<UAnimGenOfflineGeneratorSection>(this, NAME_None, RF_Transactional);
	if (!MainMeshLocator.IsEmpty())
	{
		const FMovieSceneObjectBindingID ResolvedBinding = ResolveMainMeshBinding();
		Section->ConfigureMainMesh(ResolvedBinding.GetGuid(), MainMeshLocator, MainMeshToActor);
		Section->SetOwnsCharacterActor(bOwnsCharacterActor);
#if WITH_EDITORONLY_DATA
		Section->CharacterSettings = CharacterSettings;
#endif
	}
	else if (!bOwnsCharacterActor)
	{
		// A track that was added to an actor that was already there keeps every later section from owning that actor.
		Section->SetOwnsCharacterActor(false);
	}
	return Section;
}

bool UAnimGenOfflineGeneratorTrack::HasSection(const UMovieSceneSection& Section) const
{
	return Sections.Contains(&Section);
}

void UAnimGenOfflineGeneratorTrack::AddSection(UMovieSceneSection& Section)
{
	Sections.Add(&Section);
}

void UAnimGenOfflineGeneratorTrack::RemoveSection(UMovieSceneSection& Section)
{
	Sections.Remove(&Section);
}

UMovieSceneSection* UAnimGenOfflineGeneratorTrack::AddNewSectionOnRow(FFrameNumber KeyTime, int32 RowIndex)
{
	UAnimGenOfflineGeneratorSection* NewSection = Cast<UAnimGenOfflineGeneratorSection>(CreateNewSection());
	const UMovieScene* MovieScene = GetTypedOuter<UMovieScene>();
	if (NewSection && MovieScene)
	{
		// Default new sections to 2 seconds long, in tick resolution.
		constexpr double DefaultDurationSeconds = 2.0;
		const int32 FrameNumber = (DefaultDurationSeconds * MovieScene->GetTickResolution()).RoundToFrame().Value;
		NewSection->InitialPlacementOnRow(Sections, KeyTime, FrameNumber, RowIndex);
		UMovieSceneTrack::AddSection(*NewSection);
	}

	return NewSection;
}

void UAnimGenOfflineGeneratorTrack::InitializeAutoKeyChannelIds()
{
	if (bHasAutoKeyChannelIds)
	{
		return;
	}

	AutoKeyChannelIds.Reset();
	AutoKeyChannelIds.Reserve(1 + UE::AnimGenOffline::GetEffectorValues().Num());
	if (bAutoKeyFullBody)
	{
		AutoKeyChannelIds.Add(UE::AnimGenOffline::GetFullBodyTargetChannelId());
	}
	for (const EAnimGenOfflineEffector Effector : UE::AnimGenOffline::GetEffectorValues())
	{
		if (EnumHasAnyFlags(static_cast<EAnimGenOfflineEffector>(AutoKeyEffectors), Effector))
		{
			AutoKeyChannelIds.Add(UE::AnimGenOffline::GetEffectorTargetChannelId(Effector));
		}
	}
	bHasAutoKeyChannelIds = true;
}

bool UAnimGenOfflineGeneratorTrack::ShouldAutoKeyChannel(FName ChannelId) const
{
	if (ChannelId.IsNone())
	{
		return false;
	}
	if (bHasAutoKeyChannelIds)
	{
		return AutoKeyChannelIds.Contains(ChannelId);
	}
	if (ChannelId == UE::AnimGenOffline::GetFullBodyTargetChannelId())
	{
		return bAutoKeyFullBody;
	}
	for (const EAnimGenOfflineEffector Effector : UE::AnimGenOffline::GetEffectorValues())
	{
		if (ChannelId == UE::AnimGenOffline::GetEffectorTargetChannelId(Effector))
		{
			return EnumHasAnyFlags(static_cast<EAnimGenOfflineEffector>(AutoKeyEffectors), Effector);
		}
	}
	return false;
}

void UAnimGenOfflineGeneratorTrack::SetAutoKeyChannel(FName ChannelId, bool bEnabled)
{
	if (ChannelId.IsNone())
	{
		return;
	}
	InitializeAutoKeyChannelIds();
	if (bEnabled)
	{
		AutoKeyChannelIds.AddUnique(ChannelId);
	}
	else
	{
		AutoKeyChannelIds.Remove(ChannelId);
	}
}

bool UAnimGenOfflineGeneratorTrack::ShouldAutoKeyFullBody() const
{
	return ShouldAutoKeyChannel(UE::AnimGenOffline::GetFullBodyTargetChannelId());
}

void UAnimGenOfflineGeneratorTrack::SetAutoKeyFullBody(bool bEnabled)
{
	SetAutoKeyChannel(UE::AnimGenOffline::GetFullBodyTargetChannelId(), bEnabled);
}

bool UAnimGenOfflineGeneratorTrack::ShouldAutoKeyEffector(EAnimGenOfflineEffector Effector) const
{
	return ShouldAutoKeyChannel(UE::AnimGenOffline::GetEffectorTargetChannelId(Effector));
}

void UAnimGenOfflineGeneratorTrack::SetAutoKeyEffector(EAnimGenOfflineEffector Effector, bool bEnabled)
{
	SetAutoKeyChannel(UE::AnimGenOffline::GetEffectorTargetChannelId(Effector), bEnabled);
}

void UAnimGenOfflineGeneratorTrack::RemoveSectionAt(int32 SectionIndex)
{
	if (ensure(Sections.IsValidIndex(SectionIndex)))
	{
		Sections.RemoveAt(SectionIndex);
	}
}

bool UAnimGenOfflineGeneratorTrack::IsEmpty() const
{
	return Sections.IsEmpty();
}

#if WITH_EDITORONLY_DATA
FText UAnimGenOfflineGeneratorTrack::GetDefaultDisplayName() const
{
	return LOCTEXT("TrackName", "Generated Animation");
}
#endif

#undef LOCTEXT_NAMESPACE
