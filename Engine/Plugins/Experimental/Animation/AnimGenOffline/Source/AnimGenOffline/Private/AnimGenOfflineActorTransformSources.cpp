// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineActorTransformSources.h"
#include "AnimGenOfflineCharacterCondition.h"
#include "AnimGenOfflineCharacterContext.h"

#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineFrameData.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineMovementSource.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "AnimGenOfflineHelpers.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Components/SceneComponent.h"
#include "GameFramework/Actor.h"
#include "ISequencer.h"
#include "MovieScene.h"
#include "MovieSceneBinding.h"
#include "MovieSceneSequence.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "UObject/UObjectGlobals.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineActorTransformSources"

namespace UE::AnimGenOffline
{
	// Location, rotation and scale doubles of a transform section, in that order.
	static constexpr int32 NumTransformSectionChannels = 9;

	UAnimGenOfflineGeneratorTrack* FindActorTransformSources(UMovieScene* MovieScene, const FGuid& Binding)
	{
		const FMovieSceneBinding* ObjectBinding = MovieScene ? MovieScene->FindBinding(Binding) : nullptr;
		if (!ObjectBinding)
		{
			return nullptr;
		}
		for (UMovieSceneTrack* Track : ObjectBinding->GetTracks())
		{
			UAnimGenOfflineGeneratorTrack* GeneratorTrack = Cast<UAnimGenOfflineGeneratorTrack>(Track);
			if (GeneratorTrack && GeneratorTrack->AuthoringTransformTrack && GeneratorTrack->GeneratedTransformTrack
				&& ObjectBinding->GetTracks().Contains(GeneratorTrack->AuthoringTransformTrack)
				&& ObjectBinding->GetTracks().Contains(GeneratorTrack->GeneratedTransformTrack))
			{
				return GeneratorTrack;
			}
		}
		return nullptr;
	}

	EShow3DTrajectory GetActorTransformTrajectoryVisibility(const UAnimGenOfflineGeneratorTrack& Sources,
		const UMovieScene3DTransformSection& Section)
	{
		if (Section.GetShow3DTrajectory() == EShow3DTrajectory::EST_Never)
		{
			for (const TPair<TObjectPtr<UMovieScene3DTransformSection>, EShow3DTrajectory>& Setting : Sources.SuppressedTrajectorySettings)
			{
				if (Setting.Key == &Section)
				{
					return Setting.Value;
				}
			}
		}
		return Section.GetShow3DTrajectory();
	}

	void UpdateActorTransformTrajectoryVisibility(UAnimGenOfflineGeneratorTrack& Sources, bool bRestore)
	{
		const UMovieScene* MovieScene = Sources.GetTypedOuter<UMovieScene>();
		FGuid Binding;
		const FMovieSceneBinding* ObjectBinding = MovieScene && MovieScene->FindTrackBinding(Sources, Binding)
			? MovieScene->FindBinding(Binding) : nullptr;
		bRestore |= !ObjectBinding || Sources.IsEmpty();
		UMovieScene3DTransformTrack* TransformTracks[] = {Sources.AuthoringTransformTrack, Sources.GeneratedTransformTrack};
		const auto IsSuppressed = [ObjectBinding, bRestore, &TransformTracks](const UMovieScene3DTransformSection* Section)
		{
			if (!bRestore && ObjectBinding && Section)
			{
				for (const UMovieScene3DTransformTrack* Track : TransformTracks)
				{
					if (Track && ObjectBinding->GetTracks().Contains(Track) && Track->IsEvalDisabled() && Track->HasSection(*Section))
					{
						return true;
					}
				}
			}
			return false;
		};

		for (auto Setting = Sources.SuppressedTrajectorySettings.CreateIterator(); Setting; ++Setting)
		{
			UMovieScene3DTransformSection* Section = Setting.Key();
			if (!IsSuppressed(Section))
			{
				Sources.Modify(false);
				if (Section && Section->GetShow3DTrajectory() == EShow3DTrajectory::EST_Never)
				{
					Section->Modify(false);
					Section->SetShow3DTrajectory(Setting.Value());
				}
				Setting.RemoveCurrent();
			}
		}
		if (bRestore || !ObjectBinding)
		{
			return;
		}
		for (UMovieScene3DTransformTrack* Track : TransformTracks)
		{
			if (!Track || !ObjectBinding->GetTracks().Contains(Track) || !Track->IsEvalDisabled())
			{
				continue;
			}
			for (UMovieSceneSection* TrackSection : Track->GetAllSections())
			{
				UMovieScene3DTransformSection* Section = Cast<UMovieScene3DTransformSection>(TrackSection);
				if (!Section || Section->GetShow3DTrajectory() == EShow3DTrajectory::EST_Never)
				{
					continue;
				}
				Sources.Modify(false);
				Sources.SuppressedTrajectorySettings.Add(Section, Section->GetShow3DTrajectory());
				Section->Modify(false);
				Section->SetShow3DTrajectory(EShow3DTrajectory::EST_Never);
			}
		}
	}

	void UpdateActorTransformSourcesForMovementSource(UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer)
	{
		const UAnimGenOfflinePoseGenerator* Generator = Section.GetPoseGenerator();
		if (!Generator || Generator->GetMovementSource() != EAnimGenOfflineMovementSource::Sequencer)
		{
			return;
		}
		Section.Modify();
		Section.GetFrameData().SetTrajectoryDrivesActor(false);
		UMovieScene* MovieScene = Section.GetMovieScene();
		UAnimGenOfflineGeneratorTrack* Sources = FindActorTransformSources(MovieScene, Section.GetBindingGuid());
		if (!MovieScene || !Sources)
		{
			return;
		}
		const bool bRebuilt = RebuildGeneratedActorTransforms(Section, nullptr, false, &Sequencer);
		if (!bRebuilt)
		{
			UE_LOGF(LogAnimGenOffline, Warning, "Generated trajectory could not be rebuilt after switching to Sequencer. Using the authored Transform track until regeneration.");
			FAnimGenOfflineEditorHelpers::ShowNotification(LOCTEXT("TrajectoryRebuildFailed", "Generated trajectory cleared"),
				LOCTEXT("TrajectoryRebuildFailedDetail", "Another section's trajectory could not be rebuilt. The character now uses its Transform track. Regenerate the remaining sections to restore their movement."),
				SNotificationItem::CS_Fail);
		}
		if (!bRebuilt || Sources->GeneratedTrajectorySectionOrder.IsEmpty())
		{
			UMovieScene3DTransformTrack* AuthoringTrack = Sources->AuthoringTransformTrack.Get();
			UMovieScene3DTransformTrack* GeneratedTrack = Sources->GeneratedTransformTrack.Get();
			if (!AuthoringTrack || !GeneratedTrack)
			{
				return;
			}
			Sources->Modify();
			AuthoringTrack->Modify();
			AuthoringTrack->SetEvalDisabled(Sources->bAuthoringTransformEvalDisabled);
			AuthoringTrack->MarkAsChanged();
			UpdateActorTransformTrajectoryVisibility(*Sources, true);
			MovieScene->Modify();
			MovieScene->RemoveTrack(*GeneratedTrack);
			// An owned authoring track stays associated, so a later Ensure and the final release still know it is owned.
			if (!Sources->bAuthoringTransformTrackOwned)
			{
				Sources->AuthoringTransformTrack = nullptr;
			}
			Sources->GeneratedTransformTrack = nullptr;
			Sources->GeneratedTrajectorySectionOrder.Reset();
			Sources->bAuthoringTransformEvalDisabled = false;
			Sources->MarkAsChanged();
		}
		if (!FAnimGenOfflineControlRigAuthoring::IsEditingGeneratedPose(Sequencer, Section.GetBindingGuid()))
		{
			FAnimGenOfflineControlRigAuthoring::SetEditing(Sequencer, Section.GetBindingGuid(),
				FAnimGenOfflineControlRigAuthoring::IsEditing(Sequencer, Section.GetBindingGuid()));
		}
		Sequencer.NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
		Sequencer.ForceEvaluate();
	}

	bool EnsureActorTransformSources(UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer,
		FActorTransformSourceChanges* OutChanges)
	{
		if (OutChanges)
		{
			*OutChanges = FActorTransformSourceChanges();
		}
		UMovieScene* MovieScene = Section.GetMovieScene();
		const FGuid Binding = Section.GetBindingGuid();
		if (FindActorTransformSources(MovieScene, Binding))
		{
			return true;
		}
		UAnimGenOfflineGeneratorTrack* GeneratorTrack = Cast<UAnimGenOfflineGeneratorTrack>(Section.GetOuter());
		AActor* Actor = FAnimGenOfflineEditorHelpers::FindActorForSection(Section, Sequencer);
		if (!MovieScene || !GeneratorTrack || !Actor || !Actor->GetRootComponent())
		{
			return false;
		}
		UMovieScene3DTransformTrack* AuthoringTrack =
			FAnimGenOfflineHelpers::FindTrackForBinding<UMovieScene3DTransformTrack>(MovieScene, Binding);
		if (AuthoringTrack && Section.HasExplicitMainMesh() && !Section.OwnsCharacterActor())
		{
			return false;
		}
		const bool bCreatedAuthoringTrack = AuthoringTrack == nullptr;
		if (!AuthoringTrack)
		{
			AuthoringTrack = FAnimGenOfflineHelpers::CreateTransformTrack(MovieScene, Binding);
			if (!AuthoringTrack)
			{
				return false;
			}
			if (OutChanges)
			{
				OutChanges->CreatedAuthoringTrack = AuthoringTrack;
			}
		}
		AuthoringTrack->Modify();
		if (AuthoringTrack->GetAllSections().IsEmpty())
		{
			UMovieScene3DTransformSection* AuthoringSection = CastChecked<UMovieScene3DTransformSection>(AuthoringTrack->CreateNewSection());
			AuthoringSection->SetRange(TRange<FFrameNumber>::All());
			const FTransform Transform = Actor->GetRootComponent()->GetRelativeTransform();
			const FVector Position = Transform.GetTranslation();
			const FRotator Rotation = Transform.Rotator();
			const FVector Scale = Transform.GetScale3D();
			const double Defaults[] = {Position.X, Position.Y, Position.Z, Rotation.Roll, Rotation.Pitch, Rotation.Yaw, Scale.X, Scale.Y, Scale.Z};
			const TArrayView<FMovieSceneDoubleChannel*> Channels = AuthoringSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
			if (Channels.Num() < NumTransformSectionChannels)
			{
				return false;
			}
			for (int32 ChannelIndex = 0; ChannelIndex < UE_ARRAY_COUNT(Defaults); ++ChannelIndex)
			{
				Channels[ChannelIndex]->SetDefault(Defaults[ChannelIndex]);
			}
			AuthoringTrack->UMovieSceneTrack::AddSection(*AuthoringSection);
			if (OutChanges)
			{
				OutChanges->CreatedAuthoringSection = AuthoringSection;
			}
		}
		UMovieScene3DTransformTrack* GeneratedTrack = DuplicateObject<UMovieScene3DTransformTrack>(AuthoringTrack, MovieScene);
		if (!MovieScene->AddGivenTrack(GeneratedTrack, Binding))
		{
			return false;
		}
		if (OutChanges)
		{
			OutChanges->CreatedGeneratedTrack = GeneratedTrack;
		}
		GeneratedTrack->SetDisplayName(LOCTEXT("GeneratedTrajectory", "Generated Trajectory"));
		GeneratedTrack->SetLocalEvalDisabled(false);
		GeneratedTrack->SetEvalDisabled(FAnimGenOfflineControlRigAuthoring::IsEditing(Sequencer, Binding) ||
			FAnimGenOfflineControlRigAuthoring::IsEditingGeneratedPose(Sequencer, Binding));
		const bool bKeepsOwnedAuthoringTrack = GeneratorTrack->bAuthoringTransformTrackOwned && GeneratorTrack->AuthoringTransformTrack == AuthoringTrack;
		GeneratorTrack->Modify();
		GeneratorTrack->AuthoringTransformTrack = AuthoringTrack;
		GeneratorTrack->bAuthoringTransformTrackOwned = bCreatedAuthoringTrack || bKeepsOwnedAuthoringTrack || Section.OwnsCharacterActor();
		GeneratorTrack->GeneratedTransformTrack = GeneratedTrack;
		GeneratorTrack->bAuthoringTransformEvalDisabled = AuthoringTrack->IsEvalDisabled(false);
		AuthoringTrack->SetEvalDisabled(!GeneratedTrack->IsEvalDisabled(false) || GeneratorTrack->bAuthoringTransformEvalDisabled);
		AuthoringTrack->MarkAsChanged();
		UpdateActorTransformTrajectoryVisibility(*GeneratorTrack);
		return true;
	}

	bool RebuildGeneratedActorTransforms(UAnimGenOfflineGeneratorSection& Section,
		const FAnimGenOfflineFrameData* FrameDataOverride, bool bRemoveSection, ISequencer* Sequencer)
	{
		UMovieScene* MovieScene = Section.GetMovieScene();
		UAnimGenOfflineGeneratorTrack* Sources = FindActorTransformSources(MovieScene, Section.GetBindingGuid());
		if (!Sources || !MovieScene)
		{
			return false;
		}
		TSharedPtr<ISequencer> ActiveSequencer;
		if (!Sequencer && Section.HasExplicitMainMesh())
		{
			ActiveSequencer = FAnimGenOfflineEditorHelpers::GetLevelEditorSequencer();
			UMovieSceneSequence* Sequence = ActiveSequencer ? ActiveSequencer->GetFocusedMovieSceneSequence() : nullptr;
			if (Sequence && Sequence->GetMovieScene() == MovieScene)
			{
				Sequencer = ActiveSequencer.Get();
			}
		}
		struct FTrajectoryRange
		{
			TRange<FFrameNumber> Range;
			const FAnimGenOfflineFrameData* Data;
			UMovieSceneSection* GeneratorSection;
			int32 PublicationOrder;
			TArray<FFrameNumber> Ticks;
			TArray<FTransform> ActorTransforms;
		};
		TArray<FTrajectoryRange> Trajectories;
		const FMovieSceneBinding* Binding = MovieScene->FindBinding(Section.GetBindingGuid());
		if (!Binding)
		{
			return false;
		}
		for (UMovieSceneTrack* Track : Binding->GetTracks())
		{
			const UAnimGenOfflineGeneratorTrack* GeneratorTrack = Cast<UAnimGenOfflineGeneratorTrack>(Track);
			if (!GeneratorTrack)
			{
				continue;
			}
			for (UMovieSceneSection* TrackSection : GeneratorTrack->GetAllSections())
			{
				const UAnimGenOfflineGeneratorSection* GeneratorSection = Cast<UAnimGenOfflineGeneratorSection>(TrackSection);
				if (!GeneratorSection || !GeneratorSection->IsActive() || (GeneratorSection == &Section && bRemoveSection))
				{
					continue;
				}
				const UAnimGenOfflinePoseGenerator* PoseGenerator = GeneratorSection->GetPoseGenerator();
				if (PoseGenerator && PoseGenerator->GetSupportsMovementSource() &&
					PoseGenerator->GetMovementSource() == EAnimGenOfflineMovementSource::Sequencer)
				{
					continue;
				}
				const FAnimGenOfflineFrameData& Data = GeneratorSection == &Section && FrameDataOverride
					? *FrameDataOverride : GeneratorSection->GetFrameData();
				if (!Data.IsValid() || !Data.ShouldTrajectoryDriveActor())
				{
					continue;
				}
				if (GeneratorSection != &Section && GeneratorSection->HasExplicitMainMesh())
				{
					if (!Sequencer)
					{
						return false;
					}
					if (!FAnimGenOfflineCharacterContext::MatchesIdentity(*GeneratorSection, *Sequencer, Data.CharacterIdentity))
					{
						continue;
					}
				}
				const TRange<FFrameNumber> Range = GeneratorSection->GetRange();
				if (!Range.HasLowerBound() || !Range.HasUpperBound() || Range.IsEmpty())
				{
					return false;
				}
				FTrajectoryRange& Trajectory = Trajectories.AddDefaulted_GetRef();
				Trajectory.Range = Range;
				Trajectory.Data = &Data;
				if (GeneratorSection->HasExplicitMainMesh())
				{
					FText Error;
					if (!Sequencer || !FAnimGenOfflineEditorHelpers::BuildCharacterActorTransforms(*GeneratorSection, *Sequencer, Data, Trajectory.ActorTransforms, Error))
					{
						return false;
					}
				}
				Trajectory.GeneratorSection = TrackSection;
				Trajectory.PublicationOrder = Sources->GeneratedTrajectorySectionOrder.IndexOfByKey(TrackSection);
				if (Trajectory.PublicationOrder == INDEX_NONE)
				{
					Trajectory.PublicationOrder = Sources->GeneratedTrajectorySectionOrder.Num() + Trajectories.Num();
				}
				FAnimGenOfflineHelpers::GenerateFrameNumbers(Range, Data.GetFrameRate(), MovieScene->GetTickResolution(), Trajectory.Ticks);
				if (Trajectory.Ticks.Num() != Data.GetTrajectoryTransforms().Num())
				{
					return false;
				}
			}
		}

		Trajectories.Sort([](const FTrajectoryRange& Left, const FTrajectoryRange& Right)
		{
			return Left.PublicationOrder < Right.PublicationOrder;
		});
		const int32 UpdatedTrajectoryIndex = Trajectories.IndexOfByPredicate([&Section](const FTrajectoryRange& Trajectory)
		{
			return Trajectory.GeneratorSection == &Section;
		});
		if (UpdatedTrajectoryIndex != INDEX_NONE && UpdatedTrajectoryIndex != Trajectories.Num() - 1)
		{
			FTrajectoryRange UpdatedTrajectory = MoveTemp(Trajectories[UpdatedTrajectoryIndex]);
			Trajectories.RemoveAt(UpdatedTrajectoryIndex);
			Trajectories.Add(MoveTemp(UpdatedTrajectory));
		}
		UMovieScene3DTransformTrack* GeneratedTrack = Sources->GeneratedTransformTrack;
		UMovieScene3DTransformTrack* AuthoringTrack = Sources->AuthoringTransformTrack;
		if (!GeneratedTrack || !AuthoringTrack)
		{
			return false;
		}
		TArray<UMovieSceneSection*> NewSections;
		TArray<TRange<FFrameNumber>> RemainingRanges;
		TArray<TRange<FFrameNumber>> NextRanges;
		RemainingRanges.Reserve(Trajectories.Num() + 1);
		NextRanges.Reserve(Trajectories.Num() + 1);
		for (UMovieSceneSection* AuthoringSection : AuthoringTrack->GetAllSections())
		{
			RemainingRanges.Reset();
			RemainingRanges.Add(AuthoringSection->GetRange());
			for (const FTrajectoryRange& Trajectory : Trajectories)
			{
				NextRanges.Reset();
				for (const TRange<FFrameNumber>& Range : RemainingRanges)
				{
					NextRanges.Append(TRange<FFrameNumber>::Difference(Range, Trajectory.Range));
				}
				Swap(RemainingRanges, NextRanges);
			}
			for (const TRange<FFrameNumber>& Range : RemainingRanges)
			{
				UMovieSceneSection* Copy = DuplicateObject<UMovieSceneSection>(AuthoringSection, GeneratedTrack);
				Copy->SetRange(Range);
				if (UMovieScene3DTransformSection* TransformCopy = Cast<UMovieScene3DTransformSection>(Copy))
				{
					TransformCopy->SetShow3DTrajectory(GetActorTransformTrajectoryVisibility(*Sources,
						*CastChecked<UMovieScene3DTransformSection>(AuthoringSection)));
				}
				NewSections.Add(Copy);
			}
		}
		for (int32 TrajectoryIndex = 0; TrajectoryIndex < Trajectories.Num(); ++TrajectoryIndex)
		{
			const FTrajectoryRange& Trajectory = Trajectories[TrajectoryIndex];
			RemainingRanges.Reset();
			RemainingRanges.Add(Trajectory.Range);
			for (int32 LaterIndex = TrajectoryIndex + 1; LaterIndex < Trajectories.Num(); ++LaterIndex)
			{
				NextRanges.Reset();
				for (const TRange<FFrameNumber>& Range : RemainingRanges)
				{
					NextRanges.Append(TRange<FFrameNumber>::Difference(Range, Trajectories[LaterIndex].Range));
				}
				Swap(RemainingRanges, NextRanges);
			}
			if (RemainingRanges.IsEmpty())
			{
				continue;
			}
			UMovieScene3DTransformSection* GeneratedSection = CastChecked<UMovieScene3DTransformSection>(GeneratedTrack->CreateNewSection());
			GeneratedSection->SetRange(Trajectory.Range);
			UAnimGenOfflineGeneratorSection* GeneratorSection = Cast<UAnimGenOfflineGeneratorSection>(Trajectory.GeneratorSection);
			if (GeneratorSection && GeneratorSection->HasExplicitMainMesh())
			{
				UAnimGenOfflineCharacterCondition::Install(*GeneratedSection, *GeneratorSection, Trajectory.Data->CharacterIdentity);
			}
			GeneratedSection->SetUseQuaternionInterpolation(true);
			const TArrayView<FMovieSceneDoubleChannel*> Channels = GeneratedSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
			if (Channels.Num() < NumTransformSectionChannels)
			{
				return false;
			}
			const UMovieScene3DTransformSection* AuthoringSection = Cast<UMovieScene3DTransformSection>(
				FAnimGenOfflineHelpers::FindActiveSectionAtFrame(AuthoringTrack, Trajectory.Range.GetLowerBoundValue()));
			if (AuthoringSection)
			{
				const TArrayView<FMovieSceneDoubleChannel*> AuthoringChannels = AuthoringSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
				if (AuthoringChannels.Num() >= NumTransformSectionChannels)
				{
					// Scale is authored only, the generated trajectory contributes location and rotation.
					for (int32 ChannelIndex = 6; ChannelIndex < NumTransformSectionChannels; ++ChannelIndex)
					{
						*Channels[ChannelIndex] = *AuthoringChannels[ChannelIndex];
					}
				}
			}
			const TArray<FTransform>& Transforms = Trajectory.ActorTransforms.IsEmpty()
				? Trajectory.Data->GetTrajectoryTransforms() : Trajectory.ActorTransforms;
			TArray<FMovieSceneDoubleValue> ChannelValues[6];
			for (TArray<FMovieSceneDoubleValue>& Values : ChannelValues)
			{
				Values.SetNum(Trajectory.Ticks.Num());
			}
			FRotator AccumulatedRotation = Transforms[0].Rotator();
			for (int32 FrameIndex = 0; FrameIndex < Trajectory.Ticks.Num(); ++FrameIndex)
			{
				const FVector Position = Transforms[FrameIndex].GetTranslation();
				const FRotator Rotation = Transforms[FrameIndex].Rotator();
				AccumulatedRotation.Roll += FRotator::NormalizeAxis(Rotation.Roll - AccumulatedRotation.Roll);
				AccumulatedRotation.Pitch += FRotator::NormalizeAxis(Rotation.Pitch - AccumulatedRotation.Pitch);
				AccumulatedRotation.Yaw += FRotator::NormalizeAxis(Rotation.Yaw - AccumulatedRotation.Yaw);
				const double Values[] = {Position.X, Position.Y, Position.Z, AccumulatedRotation.Roll, AccumulatedRotation.Pitch, AccumulatedRotation.Yaw};
				for (int32 ChannelIndex = 0; ChannelIndex < UE_ARRAY_COUNT(Values); ++ChannelIndex)
				{
					FMovieSceneDoubleValue& Value = ChannelValues[ChannelIndex][FrameIndex];
					Value.Value = Values[ChannelIndex];
					Value.InterpMode = RCIM_Linear;
				}
			}
			for (int32 ChannelIndex = 0; ChannelIndex < UE_ARRAY_COUNT(ChannelValues); ++ChannelIndex)
			{
				Channels[ChannelIndex]->Set(Trajectory.Ticks, MoveTemp(ChannelValues[ChannelIndex]));
			}
			GeneratedSection->SetRange(RemainingRanges[0]);
			NewSections.Add(GeneratedSection);
			for (int32 RangeIndex = 1; RangeIndex < RemainingRanges.Num(); ++RangeIndex)
			{
				UMovieScene3DTransformSection* Copy = DuplicateObject<UMovieScene3DTransformSection>(GeneratedSection, GeneratedTrack);
				Copy->SetRange(RemainingRanges[RangeIndex]);
				NewSections.Add(Copy);
			}
		}
		Sources->Modify();
		Sources->GeneratedTrajectorySectionOrder.Reset(Trajectories.Num());
		for (const FTrajectoryRange& Trajectory : Trajectories)
		{
			Sources->GeneratedTrajectorySectionOrder.Add(Trajectory.GeneratorSection);
		}
		GeneratedTrack->Modify();
		const TArray<UMovieSceneSection*> PreviousSections = GeneratedTrack->GetAllSections();
		for (UMovieSceneSection* PreviousSection : PreviousSections)
		{
			GeneratedTrack->UMovieSceneTrack::RemoveSection(*PreviousSection);
		}
		for (UMovieSceneSection* NewSection : NewSections)
		{
			GeneratedTrack->UMovieSceneTrack::AddSection(*NewSection);
		}
		GeneratedTrack->MarkAsChanged();
		UpdateActorTransformTrajectoryVisibility(*Sources);
		return true;
	}

	void ReleaseActorTransformSources(UAnimGenOfflineGeneratorTrack& Sources, UMovieScene& MovieScene)
	{
		UMovieScene3DTransformTrack* AuthoringTrack = Sources.AuthoringTransformTrack.Get();
		UMovieScene3DTransformTrack* GeneratedTrack = Sources.GeneratedTransformTrack.Get();
		if (!AuthoringTrack && !GeneratedTrack)
		{
			return;
		}
		Sources.Modify();
		UpdateActorTransformTrajectoryVisibility(Sources, true);
		MovieScene.Modify();
		if (AuthoringTrack && Sources.bAuthoringTransformTrackOwned)
		{
			MovieScene.RemoveTrack(*AuthoringTrack);
		}
		else if (AuthoringTrack)
		{
			AuthoringTrack->Modify();
			AuthoringTrack->SetEvalDisabled(Sources.bAuthoringTransformEvalDisabled);
			AuthoringTrack->MarkAsChanged();
		}
		if (GeneratedTrack)
		{
			MovieScene.RemoveTrack(*GeneratedTrack);
		}
		Sources.AuthoringTransformTrack = nullptr;
		Sources.GeneratedTransformTrack = nullptr;
		Sources.GeneratedTrajectorySectionOrder.Reset();
		Sources.bAuthoringTransformEvalDisabled = false;
	}
}

#undef LOCTEXT_NAMESPACE
