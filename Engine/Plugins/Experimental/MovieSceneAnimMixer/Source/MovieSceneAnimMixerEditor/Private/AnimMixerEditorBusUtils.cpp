// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMixerEditorBusUtils.h"

#include "AnimMixerBusUtils.h"
#include "Components/SkeletalMeshComponent.h"
#include "EntitySystem/MovieSceneEntitySystemLinker.h"
#include "GameFramework/Actor.h"
#include "ISequencer.h"
#include "Internationalization/Text.h"
#include "MovieSceneAnimBusSection.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MovieSceneBinding.h"
#include "Systems/MovieSceneAnimMixerSystem.h"
#include "Compilation/MovieSceneCompiledDataManager.h"
#include "Evaluation/MovieSceneEvaluationTemplateInstance.h"
#include "Evaluation/MovieSceneSequenceHierarchy.h"
#include "MovieScene.h"
#include "MovieSceneSequence.h"

#define LOCTEXT_NAMESPACE "AnimMixerEditorBusUtils"

namespace AnimMixerEditorBusUtils
{

// Collect mixer tracks from a movie scene whose binding resolves to TargetObject.
static void GatherFromMovieScene(
	UMovieScene* MovieScene,
	FMovieSceneSequenceID SequenceID,
	UObject* TargetObject,
	ISequencer& Sequencer,
	TArray<UMovieSceneAnimationMixerTrack*>& OutTracks)
{
	if (!MovieScene)
	{
		return;
	}

	const UMovieScene* ConstMovieScene = MovieScene;
	for (const FMovieSceneBinding& Binding : ConstMovieScene->GetBindings())
	{
		bool bMatchesTarget = false;
		TArrayView<TWeakObjectPtr<>> BoundObjects = Sequencer.FindBoundObjects(Binding.GetObjectGuid(), SequenceID);
		for (TWeakObjectPtr<> WeakObj : BoundObjects)
		{
			if (WeakObj.Get() == TargetObject)
			{
				bMatchesTarget = true;
				break;
			}
		}

		if (!bMatchesTarget)
		{
			continue;
		}

		for (UMovieSceneTrack* Track : Binding.GetTracks())
		{
			if (UMovieSceneAnimationMixerTrack* MixerTrack = Cast<UMovieSceneAnimationMixerTrack>(Track))
			{
				OutTracks.AddUnique(MixerTrack);
			}
		}
	}
}

// Find the SequenceID for a movie scene in the compiled hierarchy.
// Returns MovieSceneSequenceID::Invalid if not found.
static FMovieSceneSequenceID FindSequenceIDForMovieScene(
	UMovieScene* TargetMovieScene,
	ISequencer& Sequencer)
{
	UMovieSceneSequence* RootSequence = Sequencer.GetRootMovieSceneSequence();
	if (RootSequence && RootSequence->GetMovieScene() == TargetMovieScene)
	{
		return MovieSceneSequenceID::Root;
	}

	FMovieSceneRootEvaluationTemplateInstance& RootInstance = Sequencer.GetEvaluationTemplate();
	UMovieSceneCompiledDataManager* CompiledDataManager = RootInstance.GetCompiledDataManager();
	if (!CompiledDataManager)
	{
		return MovieSceneSequenceID::Invalid;
	}

	const FMovieSceneSequenceHierarchy* Hierarchy = CompiledDataManager->FindHierarchy(RootInstance.GetCompiledDataID());
	if (!Hierarchy)
	{
		return MovieSceneSequenceID::Invalid;
	}

	for (const auto& Pair : Hierarchy->AllSubSequenceData())
	{
		UMovieSceneSequence* SubSequence = Pair.Value.GetSequence();
		if (SubSequence && SubSequence->GetMovieScene() == TargetMovieScene)
		{
			return Pair.Key;
		}
	}

	return MovieSceneSequenceID::Invalid;
}

TArray<UMovieSceneAnimationMixerTrack*> GatherMixerTracksForSameObject(
	UMovieSceneAnimationMixerTrack* Track, ISequencer& Sequencer)
{
	if (!Track)
	{
		return {};
	}

	UMovieScene* TrackMovieScene = Track->GetTypedOuter<UMovieScene>();
	if (!TrackMovieScene)
	{
		return {};
	}

	// Find the track's binding GUID
	FGuid BindingGuid;
	const UMovieScene* ConstMovieScene = TrackMovieScene;
	for (const FMovieSceneBinding& Binding : ConstMovieScene->GetBindings())
	{
		bool bFound = false;
		for (UMovieSceneTrack* BoundTrack : Binding.GetTracks())
		{
			if (BoundTrack == Track)
			{
				BindingGuid = Binding.GetObjectGuid();
				bFound = true;
				break;
			}
		}
		if (bFound)
		{
			break;
		}
	}

	if (!BindingGuid.IsValid())
	{
		return {};
	}

	// Find the SequenceID for the track's movie scene so we resolve
	// the binding in the correct sub-sequence context
	FMovieSceneSequenceID TrackSequenceID = FindSequenceIDForMovieScene(TrackMovieScene, Sequencer);
	if (TrackSequenceID == MovieSceneSequenceID::Invalid)
	{
		return {};
	}

	// Resolve the binding to the actual bound object
	TArrayView<TWeakObjectPtr<>> BoundObjects = Sequencer.FindBoundObjects(BindingGuid, TrackSequenceID);
	UObject* BoundObject = nullptr;
	for (TWeakObjectPtr<> WeakObj : BoundObjects)
	{
		BoundObject = WeakObj.Get();
		if (BoundObject)
		{
			break;
		}
	}

	if (!BoundObject)
	{
		return {};
	}

	return GatherMixerTracksForBoundObject(BoundObject, Sequencer);
}

TArray<UMovieSceneAnimationMixerTrack*> GatherMixerTracksForBoundObject(
	UObject* BoundObject, ISequencer& Sequencer)
{
	if (!BoundObject)
	{
		return {};
	}

	// Gather all mixer tracks across the full hierarchy that resolve to the
	// given bound object
	TArray<UMovieSceneAnimationMixerTrack*> Result;

	UMovieSceneSequence* RootSequence = Sequencer.GetRootMovieSceneSequence();
	if (RootSequence)
	{
		GatherFromMovieScene(RootSequence->GetMovieScene(), MovieSceneSequenceID::Root, BoundObject, Sequencer, Result);
	}

	FMovieSceneRootEvaluationTemplateInstance& RootInstance = Sequencer.GetEvaluationTemplate();
	UMovieSceneCompiledDataManager* CompiledDataManager = RootInstance.GetCompiledDataManager();
	if (CompiledDataManager)
	{
		const FMovieSceneSequenceHierarchy* Hierarchy = CompiledDataManager->FindHierarchy(RootInstance.GetCompiledDataID());
		if (Hierarchy)
		{
			for (const auto& Pair : Hierarchy->AllSubSequenceData())
			{
				UMovieSceneSequence* SubSequence = Pair.Value.GetSequence();
				if (SubSequence)
				{
					GatherFromMovieScene(SubSequence->GetMovieScene(), Pair.Key, BoundObject, Sequencer, Result);
				}
			}
		}
	}

	return Result;
}

TArray<FName> GatherBusNamesFromTracks(TArrayView<UMovieSceneAnimationMixerTrack* const> MixerTracks)
{
	TSet<FName> BusNames;

	for (UMovieSceneAnimationMixerTrack* Track : MixerTracks)
	{
		if (!Track)
		{
			continue;
		}

		if (const FMovieSceneAnimBusTarget* BusTarget = Track->MixedAnimationTarget.GetPtr<FMovieSceneAnimBusTarget>())
		{
			if (!BusTarget->BusName.IsNone())
			{
				BusNames.Add(BusTarget->BusName);
			}
		}

		for (UMovieSceneSection* Section : Track->GetAllSections())
		{
			if (UMovieSceneAnimBusSection* BusSection = Cast<UMovieSceneAnimBusSection>(Section))
			{
				if (!BusSection->BusName.IsNone())
				{
					BusNames.Add(BusSection->BusName);
				}
			}
		}
	}

	TArray<FName> Result = BusNames.Array();
	Result.Sort(FNameLexicalLess());
	return Result;
}

TArray<UMovieSceneAnimationMixerTrack*> GatherMixerTracksForSameObject(
	UMovieSceneAnimationMixerTrack* Track, ISequencer* Sequencer)
{
	if (!Track)
	{
		return {};
	}

	TArray<UMovieSceneAnimationMixerTrack*> Result;
	if (const UMovieScene* MovieScene = Track->GetTypedOuter<UMovieScene>())
	{
		for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
		{
			if (!Binding.GetTracks().Contains(Track))
			{
				continue;
			}
			for (UMovieSceneTrack* BoundTrack : Binding.GetTracks())
			{
				if (UMovieSceneAnimationMixerTrack* MixerTrack = Cast<UMovieSceneAnimationMixerTrack>(BoundTrack))
				{
					Result.AddUnique(MixerTrack);
				}
			}
			break;
		}
	}
	Result.AddUnique(Track);

	if (Sequencer)
	{
		for (UMovieSceneAnimationMixerTrack* MixerTrack : GatherMixerTracksForSameObject(Track, *Sequencer))
		{
			Result.AddUnique(MixerTrack);
		}
	}
	return Result;
}

UMovieSceneAnimBusSection* AddBusSection(
	UMovieSceneAnimationMixerTrack* Track,
	int32 RowIndex,
	FName BusName,
	ISequencer* Sequencer,
	FText* OutError)
{
	if (!Track || BusName.IsNone())
	{
		return nullptr;
	}

	if (FAnimMixerBusUtils::WouldBusSectionCreateCycle(BusName, Track, GatherMixerTracksForSameObject(Track, Sequencer)))
	{
		if (OutError)
		{
			*OutError = FText::Format(LOCTEXT("BusSectionCycle", "Cannot read from bus '{0}': it would create a dependency cycle."), FText::FromName(BusName));
		}
		return nullptr;
	}

	Track->Modify();
	UMovieSceneAnimBusSection* NewSection = NewObject<UMovieSceneAnimBusSection>(Track, NAME_None, RF_Transactional);
	NewSection->BusName = BusName;

	int32 NewRowIndex = RowIndex;
	if (NewRowIndex == INDEX_NONE)
	{
		int32 MaxRowIndex = -1;
		for (UMovieSceneSection* Section : Track->GetAllSections())
		{
			MaxRowIndex = FMath::Max(MaxRowIndex, Section->GetRowIndex());
		}
		NewRowIndex = FMath::Max(MaxRowIndex + 1, Track->GetNextChildTrackRowIndex());
	}
	NewSection->SetRowIndex(NewRowIndex);
	Track->UMovieSceneTrack::AddSection(*NewSection);

	// Bus root motion is baked back to the root bone in world space, so a bus that carries it is read in world space.
	const TSharedPtr<UE::MovieScene::FSharedPlaybackState> PlaybackState = Sequencer ? Sequencer->FindSharedPlaybackState() : nullptr;
	UMovieSceneEntitySystemLinker* Linker = PlaybackState ? PlaybackState->GetLinker() : nullptr;
	UMovieSceneAnimMixerSystem* MixerSystem = Linker ? Linker->FindSystem<UMovieSceneAnimMixerSystem>() : nullptr;
	if (Sequencer && MixerSystem)
	{
		// Resolve the binding in the track's own sequence, which need not be the focused one when a script adds the section.
		UMovieScene* TrackMovieScene = Track->GetTypedOuter<UMovieScene>();
		const UMovieSceneSequence* FocusedSequence = Sequencer->GetFocusedMovieSceneSequence();
		const FMovieSceneSequenceID TrackSequenceID = FocusedSequence && FocusedSequence->GetMovieScene() == TrackMovieScene
			? Sequencer->GetFocusedTemplateID()
			: FindSequenceIDForMovieScene(TrackMovieScene, *Sequencer);
		TArrayView<TWeakObjectPtr<>> BoundObjects;
		if (TrackSequenceID != MovieSceneSequenceID::Invalid)
		{
			BoundObjects = Sequencer->FindBoundObjects(Track->FindObjectBindingGuid(), TrackSequenceID);
		}
		for (const TWeakObjectPtr<>& WeakObject : BoundObjects)
		{
			UObject* BoundObject = WeakObject.Get();
			if (!BoundObject)
			{
				continue;
			}
			// The mixer system keys bus storage by skeletal mesh component.
			UObject* StorageKey = BoundObject;
			if (const AActor* Actor = Cast<AActor>(BoundObject))
			{
				if (USkeletalMeshComponent* SkeletalMesh = Actor->FindComponentByClass<USkeletalMeshComponent>())
				{
					StorageKey = SkeletalMesh;
				}
			}
			const TSharedPtr<FMovieSceneAnimBusData> BusData = MixerSystem->ReadBusData(FObjectKey(StorageKey), BusName);
			if (BusData && BusData->bHasRootMotion)
			{
				UMovieSceneRootMotionSettingsDecoration* RootMotionSettings = NewObject<UMovieSceneRootMotionSettingsDecoration>(
					NewSection, UMovieSceneRootMotionSettingsDecoration::StaticClass(), NAME_None, RF_Transactional);
				RootMotionSettings->RootMotionSpace.SetDefault((uint8)EMovieSceneRootMotionSpace::WorldSpace);
				NewSection->AddDecoration(RootMotionSettings);
				break;
			}
		}
	}
	return NewSection;
}

bool SetBusSectionBus(UMovieSceneAnimBusSection& Section, FName BusName, ISequencer* Sequencer, FText* OutError)
{
	UMovieSceneAnimationMixerTrack* Track = Section.GetTypedOuter<UMovieSceneAnimationMixerTrack>();
	if (Track && FAnimMixerBusUtils::WouldBusSectionCreateCycle(BusName, Track, GatherMixerTracksForSameObject(Track, Sequencer)))
	{
		if (OutError)
		{
			*OutError = FText::Format(LOCTEXT("ChangeBusCycle", "Cannot read from bus '{0}': it would create a dependency cycle."), FText::FromName(BusName));
		}
		return false;
	}
	Section.Modify();
	Section.BusName = BusName;
	return true;
}

bool SetMixedAnimationTarget(
	UMovieSceneAnimationMixerTrack& Track,
	TInstancedStruct<FMovieSceneMixedAnimationTarget> Target,
	ISequencer* Sequencer,
	FText* OutError)
{
	Track.Modify();
	TInstancedStruct<FMovieSceneMixedAnimationTarget> PreviousTarget = Track.MixedAnimationTarget;
	Track.MixedAnimationTarget = MoveTemp(Target);

	const FAnimMixerBusValidationResult Result = FAnimMixerBusUtils::ValidateBusTopology(GatherMixerTracksForSameObject(&Track, Sequencer));
	if (Result.HasErrors())
	{
		Track.MixedAnimationTarget = MoveTemp(PreviousTarget);
		if (OutError)
		{
			*OutError = FText::FromString(Result.Errors[0]);
		}
		return false;
	}
	return true;
}

} // namespace AnimMixerEditorBusUtils

#undef LOCTEXT_NAMESPACE
