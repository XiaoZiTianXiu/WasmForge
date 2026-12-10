// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineCharacterContext.h"
#include "Containers/Map.h"
#include "EntitySystem/MovieSceneSharedPlaybackState.h"
#include "Evaluation/MovieSceneSequenceHierarchy.h"
#include "Evaluation/MovieSceneEvaluationState.h"
#include "MovieSceneSequence.h"

#include "AnimGenOfflineControlRigAuthoring.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "ControlRig.h"
#include "MovieScene.h"
#include "MovieSceneBinding.h"
#include "MovieSceneSection.h"
#include "MovieSceneTimeHelpers.h"
#include "MovieSceneTransformTypes.h"
#include "Tracks/MovieSceneSkeletalAnimationTrack.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "Sequencer/MovieSceneControlRigParameterTrack.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineFrameData.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Actor.h"
#include "ISequencer.h"

#define LOCTEXT_NAMESPACE "AnimGenOfflineCharacterContext"

namespace UE::AnimGenOffline
{
	namespace
	{
		using FCharacterDriverRanges = TArray<TRange<FFrameTime>, TInlineAllocator<4>>;

		struct FCharacterDriverSequence
		{
			UMovieSceneSequence* Sequence = nullptr;
			const UMovieScene* MovieScene = nullptr;
			FMovieSceneSequenceID SequenceID = MovieSceneSequenceID::Root;
			const FMovieSceneSequenceTransform* RootToSequence = nullptr;
			FCharacterDriverRanges ActiveRootRanges;
		};

		bool FindDriverRootRanges(const FCharacterDriverSequence& Sequence, const TRange<FFrameNumber>& SectionRange,
			FCharacterDriverRanges& OutRanges)
		{
			OutRanges.Reset();
			const TRange<FFrameTime> LocalRange = UE::MovieScene::ConvertToFrameTimeRange(SectionRange);
			if (LocalRange.IsEmpty())
			{
				return true;
			}
			const FMovieSceneSequenceTransform* Transform = Sequence.RootToSequence;
			if (!Transform || Transform->IsLinear())
			{
				const TRange<FFrameTime> RootRange = Transform
					? FMovieSceneSequenceTransform(Transform->AsLinear().Inverse()).ComputeTraversedHull(LocalRange)
					: LocalRange;
				for (const TRange<FFrameTime>& ActiveRange : Sequence.ActiveRootRanges)
				{
					const TRange<FFrameTime> Intersection = TRange<FFrameTime>::Intersection(RootRange, ActiveRange);
					if (!Intersection.IsEmpty())
					{
						OutRanges.Add(Intersection);
					}
				}
				return true;
			}
			for (const TRange<FFrameTime>& ActiveRange : Sequence.ActiveRootRanges)
			{
				if (!ActiveRange.HasLowerBound() || !ActiveRange.HasUpperBound())
				{
					return false;
				}
				const TRange<FFrameTime> BoundedLocalRange = TRange<FFrameTime>::Intersection(LocalRange, Transform->ComputeTraversedHull(ActiveRange));
				if (BoundedLocalRange.IsEmpty())
				{
					continue;
				}
				if (!BoundedLocalRange.HasLowerBound() || !BoundedLocalRange.HasUpperBound())
				{
					return false;
				}
				FMovieSceneTransformBreadcrumbs StartBreadcrumbs;
				FMovieSceneTransformBreadcrumbs EndBreadcrumbs;
				Transform->TransformTime(ActiveRange.GetLowerBoundValue(), UE::MovieScene::FTransformTimeParams().HarvestBreadcrumbs(StartBreadcrumbs));
				Transform->TransformTime(ActiveRange.GetUpperBoundValue(), UE::MovieScene::FTransformTimeParams().HarvestBreadcrumbs(EndBreadcrumbs));
				Transform->Inverse().TransformFiniteRangeWithinRange(BoundedLocalRange,
					[&ActiveRange, &OutRanges](TRange<FFrameTime> RootRange)
					{
						const TRange<FFrameTime> Intersection = TRange<FFrameTime>::Intersection(RootRange, ActiveRange);
						if (!Intersection.IsEmpty())
						{
							OutRanges.Add(Intersection);
						}
						return true;
					}, StartBreadcrumbs, EndBreadcrumbs);
			}
			return true;
		}
	}

	bool FAnimGenOfflineCharacterContext::GetIdentity(const UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer, FString& OutIdentity, FText& OutError)
	{
		OutIdentity.Reset();
		OutError = FText::GetEmpty();
		if (!Section.HasExplicitMainMesh())
		{
			return true;
		}
		FAnimGenOfflineCharacterContext Context;
		if (!Resolve(Section, Sequencer, Context, OutError))
		{
			return false;
		}
		OutIdentity = Context.Identity + TEXT(":");
		return true;
	}

	bool FAnimGenOfflineCharacterContext::MatchesIdentity(const UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer, const FString& Identity)
	{
		FString CurrentIdentity;
		FText Error;
		return GetIdentity(Section, Sequencer, CurrentIdentity, Error) && CurrentIdentity == Identity;
	}

	bool FAnimGenOfflineCharacterContext::ValidateAnimationDrivers(const UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer, FText& OutError, const UMovieSceneTrack* AllowedTrack)
	{
		OutError = FText::GetEmpty();
		if (!Section.HasExplicitMainMesh())
		{
			return true;
		}
		FAnimGenOfflineCharacterContext Context;
		if (!Resolve(Section, Sequencer, Context, OutError))
		{
			return false;
		}
		const TSharedPtr<UE::MovieScene::FSharedPlaybackState> Playback = Sequencer.GetSharedPlaybackState();
		const UMovieScene* MovieScene = Section.GetMovieScene();
		USkeletalMeshComponent* MainMesh = Context.MainMesh.Get();
		if (!Playback || !MovieScene || !MainMesh)
		{
			return false;
		}
		const FMovieSceneSequenceID FocusedID = Sequencer.GetFocusedTemplateID();
		const FMovieSceneSequenceHierarchy* Hierarchy = Playback->GetHierarchy();
		UMovieSceneSequence* RootSequence = Playback->GetRootSequence();
		const UMovieScene* RootMovieScene = RootSequence ? RootSequence->GetMovieScene() : nullptr;
		if (!RootMovieScene)
		{
			return false;
		}
		TArray<FCharacterDriverSequence> Sequences;
		Sequences.Reserve(Hierarchy ? Hierarchy->AllSubSequenceData().Num() + 1 : 1);
		FCharacterDriverSequence& Root = Sequences.AddDefaulted_GetRef();
		Root.Sequence = RootSequence;
		Root.MovieScene = RootMovieScene;
		Root.RootToSequence = Hierarchy ? &Hierarchy->GetRootTransform() : nullptr;
		Root.ActiveRootRanges.Add(Root.RootToSequence && !Root.RootToSequence->IsLinear()
			? UE::MovieScene::ConvertToFrameTimeRange(RootMovieScene->GetPlaybackRange()) : TRange<FFrameTime>::All());
		TMap<FMovieSceneSequenceID, int32> SequenceIndices;
		SequenceIndices.Reserve(Sequences.Max());
		SequenceIndices.Add(MovieSceneSequenceID::Root, 0);
		if (Hierarchy)
		{
			for (const TPair<FMovieSceneSequenceID, FMovieSceneSubSequenceData>& SubSequence : Hierarchy->AllSubSequenceData())
			{
				UMovieSceneSequence* Sequence = SubSequence.Value.GetSequence();
				const UMovieScene* ChildMovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
				if (!ChildMovieScene)
				{
					continue;
				}
				SequenceIndices.Add(SubSequence.Key, Sequences.Num());
				FCharacterDriverSequence& Child = Sequences.AddDefaulted_GetRef();
				Child.Sequence = Sequence;
				Child.MovieScene = ChildMovieScene;
				Child.SequenceID = SubSequence.Key;
				Child.RootToSequence = &SubSequence.Value.RootToSequenceTransform;
			}
			const TMovieSceneEvaluationTree<FMovieSceneSubSequenceTreeEntry>& Tree = Hierarchy->GetTree();
			for (FMovieSceneEvaluationTreeRangeIterator Iterator = Tree.IterateFromLowerBound(TRangeBound<FFrameNumber>::Open()); Iterator; ++Iterator)
			{
				for (const FMovieSceneSubSequenceTreeEntry& Entry : Tree.GetAllData(Iterator.Node()))
				{
					const int32* SequenceIndex = SequenceIndices.Find(Entry.SequenceID);
					if (SequenceIndex && Entry.Flags == ESectionEvaluationFlags::None)
					{
						Sequences[*SequenceIndex].ActiveRootRanges.Add(UE::MovieScene::ConvertToFrameTimeRange(Iterator.Range()));
					}
				}
			}
		}
		const int32* SourceIndex = SequenceIndices.Find(FocusedID);
		if (!SourceIndex || Sequences[*SourceIndex].MovieScene != MovieScene)
		{
			OutError = LOCTEXT("MissingDriverSequence", "The character sequence is unavailable in the current sequence hierarchy. Refresh Sequencer before generating animation.");
			return false;
		}
		FCharacterDriverRanges SourceRanges;
		if (!FindDriverRootRanges(Sequences[*SourceIndex], Section.GetRange(), SourceRanges))
		{
			OutError = LOCTEXT("UnboundedDriverTimeWarp", "Character driver validation requires a finite playback range when using nonlinear sequence time warps.");
			return false;
		}
		FMovieSceneEvaluationState* EvaluationState = Playback->FindCapability<FMovieSceneEvaluationState>();
		if (!EvaluationState)
		{
			OutError = LOCTEXT("MissingDriverEvaluationState", "Character driver validation requires a sequence evaluation context.");
			return false;
		}
		FCharacterDriverRanges DriverRanges;
		const UMovieSceneControlRigParameterTrack* ManagedRig = FAnimGenOfflineControlRigAuthoring::FindTrack(Sequencer, Section.GetBindingGuid());
		for (const FCharacterDriverSequence& Candidate : Sequences)
		{
			const UMovieScene* CandidateMovieScene = Candidate.MovieScene;
			UMovieSceneSequence* CandidateSequence = Candidate.Sequence;
			if (!CandidateMovieScene || !CandidateSequence || Candidate.ActiveRootRanges.IsEmpty())
			{
				continue;
			}
			if (EvaluationState->FindSequence(Candidate.SequenceID) != CandidateSequence)
			{
				EvaluationState->AssignSequence(Candidate.SequenceID, *CandidateSequence, Playback.ToSharedRef());
			}
			const bool bSameInstance = Candidate.SequenceID == FocusedID;
			for (const FMovieSceneBinding& Binding : CandidateMovieScene->GetBindings())
			{
				bool bTargetsMainMesh = false;
				for (const TWeakObjectPtr<UObject>& WeakObject : Playback->FindBoundObjects(Binding.GetObjectGuid(), Candidate.SequenceID))
				{
					UObject* Object = WeakObject.Get();
					bTargetsMainMesh |= Object && (Object == MainMesh || Object == Context.Actor.Get() || Object == MainMesh->GetOwner());
				}
				if (!bTargetsMainMesh)
				{
					continue;
				}
				for (const UMovieSceneTrack* Track : Binding.GetTracks())
				{
					if (!Track || Track->IsEvalDisabled() || (bSameInstance && (Track == ManagedRig || Track == AllowedTrack)))
					{
						continue;
					}
					const UAnimGenOfflineGeneratorTrack* GeneratorTrack = Cast<UAnimGenOfflineGeneratorTrack>(Track);
					if (GeneratorTrack && bSameInstance && Binding.GetObjectGuid() == Section.GetBindingGuid())
					{
						continue;
					}
					const UMovieSceneControlRigParameterTrack* RigTrack = Cast<UMovieSceneControlRigParameterTrack>(Track);
					const UControlRig* Rig = RigTrack ? RigTrack->GetControlRig() : nullptr;
					if (Rig && Rig->IsAdditive())
					{
						continue;
					}
					if (!RigTrack && !GeneratorTrack && !Track->IsA<UMovieSceneSkeletalAnimationTrack>() && !Track->IsA<UMovieSceneAnimationMixerTrack>())
					{
						continue;
					}
					for (const UMovieSceneSection* DriverSection : Track->GetAllSections())
					{
						if (!DriverSection || !DriverSection->IsActive() || Track->IsRowEvalDisabled(DriverSection->GetRowIndex()))
						{
							continue;
						}
						bool bOverlaps = bSameInstance && DriverSection->GetRange().Overlaps(Section.GetRange());
						if (!bSameInstance)
						{
							if (!FindDriverRootRanges(Candidate, DriverSection->GetRange(), DriverRanges))
							{
								OutError = LOCTEXT("UnboundedCompetingDriverTimeWarp", "A body driver uses an unbounded nonlinear sequence time warp. Set a finite playback range before generating animation.");
								return false;
							}
							for (const TRange<FFrameTime>& SourceRange : SourceRanges)
							{
								for (const TRange<FFrameTime>& DriverRange : DriverRanges)
								{
									bOverlaps |= SourceRange.Overlaps(DriverRange);
								}
							}
						}
						if (bOverlaps)
						{
							OutError = FText::Format(LOCTEXT("CompetingBodyDriver", "Main Mesh already has an active body driver on '{0}' in sequence '{1}'. Resolve that driver before generating or activating animation."),
								Track->GetDisplayName(), FText::FromString(CandidateMovieScene->GetPathName()));
							return false;
						}
					}
				}
			}
		}
		return true;
	}

	bool FAnimGenOfflineCharacterContext::ValidateFrameData(const UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer, const FAnimGenOfflineFrameData& FrameData, FText& OutError)
	{
		if (!ValidateAnimationDrivers(Section, Sequencer, OutError))
		{
			return false;
		}
		if (!Section.HasExplicitMainMesh() || MatchesIdentity(Section, Sequencer, FrameData.CharacterIdentity))
		{
			return true;
		}
		OutError = LOCTEXT("StaleCharacterData", "This animation belongs to a different Main Mesh or character configuration. Restore that configuration or generate new animation.");
		return false;
	}

	bool FAnimGenOfflineCharacterContext::Resolve(const UAnimGenOfflineGeneratorSection& Section, ISequencer& Sequencer, FAnimGenOfflineCharacterContext& OutContext, FText& OutError)
	{
		OutContext = FAnimGenOfflineCharacterContext();
		OutError = FText::GetEmpty();
		if (!Section.HasExplicitMainMesh())
		{
			USkeletalMeshComponent* Component = FAnimGenOfflineEditorHelpers::FindSkeletalMeshComponent(&Section, Sequencer);
			AActor* Owner = Component ? Component->GetOwner() : nullptr;
			USkeletalMesh* MeshAsset = Component ? Component->GetSkeletalMeshAsset() : nullptr;
			if (!Component || !Owner || !MeshAsset)
			{
				OutError = LOCTEXT("LegacyMissingMesh", "The character skeletal mesh could not be resolved.");
				return false;
			}
			OutContext.Actor = Owner;
			OutContext.MainMesh = Component;
			OutContext.Mesh = MeshAsset;
			OutContext.Skeleton = MeshAsset->GetSkeleton();
			OutContext.ComponentToActor = Component->GetComponentTransform().GetRelativeTransform(Owner->GetActorTransform());
			return true;
		}

		AActor* CharacterActor = nullptr;
		for (const TWeakObjectPtr<UObject>& BoundObject : Sequencer.FindBoundObjects(Section.GetBindingGuid(), Sequencer.GetFocusedTemplateID()))
		{
			if (AActor* BoundActor = Cast<AActor>(BoundObject.Get()))
			{
				if (CharacterActor)
				{
					OutError = LOCTEXT("MultipleActors", "The character binding resolves to more than one actor.");
					return false;
				}
				CharacterActor = BoundActor;
			}
		}
		if (!CharacterActor)
		{
			OutError = LOCTEXT("MissingActor", "The character actor is unavailable at this sequence time.");
			return false;
		}
		if (!Inspect(*CharacterActor, Section.GetMainMeshLocator(), OutContext, OutError))
		{
			return false;
		}
		if (!OutContext.ComponentToActor.Equals(Section.GetMainMeshToActor(), 0.001f))
		{
			OutError = LOCTEXT("ChangedFrame", "Main Mesh has moved relative to its character. Restore its fixed offset or add the character again.");
			return false;
		}
		USkeletalMeshComponent* BoundComponent = nullptr;
		for (const TWeakObjectPtr<UObject>& BoundObject : Section.GetMainMeshBinding().ResolveBoundObjects(Sequencer.GetFocusedTemplateID(), Sequencer))
		{
			USkeletalMeshComponent* Component = Cast<USkeletalMeshComponent>(BoundObject.Get());
			if (!Component || BoundComponent)
			{
				OutError = LOCTEXT("AmbiguousBinding", "Main Mesh binding is missing or ambiguous. Add the character again.");
				return false;
			}
			BoundComponent = Component;
		}
		if (!BoundComponent || BoundComponent != OutContext.MainMesh.Get())
		{
			OutError = LOCTEXT("WrongBinding", "Main Mesh binding no longer matches the configured component. Add the character again.");
			return false;
		}
		return true;
	}
}

#undef LOCTEXT_NAMESPACE
