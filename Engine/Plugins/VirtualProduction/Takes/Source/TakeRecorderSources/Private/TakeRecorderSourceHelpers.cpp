// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TakeRecorderSourceHelpers.h"
#include "TakeRecorderSource.h"
#include "TakeRecorderActorSource.h"
#include "LevelSequenceActor.h"
#include "GameFramework/Actor.h"
#include "TakeRecorderLevelSequenceSource.h"
#include "TakeRecorderTimeProcessing.h"
#include "LevelSequence.h"

#if WITH_EDITOR
#include "Editor.h"
#include "ScopedTransaction.h"
#endif // WITH_EDITOR

#define LOCTEXT_NAMESPACE "TakeRecorderSourceHelpers"

namespace TakeRecorderSourceHelpers
{

void AddActorSources(
	UTakeRecorderSources* TakeRecorderSources,
	TArrayView<AActor* const> ActorsToRecord,
	bool                      bReduceKeys,
	bool                      bShowProgress)
{
	if (ActorsToRecord.Num() > 0)
	{
	#if WITH_EDITOR
		FScopedTransaction Transaction(FText::Format(
			LOCTEXT("AddSources", "Add Recording {0}|plural(one=Source, other=Sources)"), ActorsToRecord.Num()));
	#endif // WITH_EDITOR
		TakeRecorderSources->Modify();

		for (AActor* Actor : ActorsToRecord)
		{
			if (!Actor)
			{
				continue;
			}
			if (Actor->IsA<ALevelSequenceActor>())
			{
				ALevelSequenceActor* LevelSequenceActor = Cast<ALevelSequenceActor>(Actor);

				UTakeRecorderLevelSequenceSource* LevelSequenceSource = nullptr;

				for (UTakeRecorderSource* Source : TakeRecorderSources->GetSources())
				{
					if (Source->IsA<UTakeRecorderLevelSequenceSource>())
					{
						LevelSequenceSource = Cast<UTakeRecorderLevelSequenceSource>(Source);
						break;
					}
				}

				if (!LevelSequenceSource)
				{
					LevelSequenceSource = TakeRecorderSources->AddSource<UTakeRecorderLevelSequenceSource>();
				}

				ULevelSequence* Sequence = LevelSequenceActor->GetSequence();
				if (Sequence)
				{
					if (!LevelSequenceSource->LevelSequencesToTrigger.Contains(Sequence))
					{
						LevelSequenceSource->LevelSequencesToTrigger.Add(Sequence);
					}
				}
			}
			else
			{
				UTakeRecorderActorSource* NewSource = TakeRecorderSources->AddSource<UTakeRecorderActorSource>();
				AActor* TargetActor = Actor;

			#if WITH_EDITOR
				if (AActor* EditorActor = EditorUtilities::GetEditorWorldCounterpartActor(Actor))
				{
					TargetActor = EditorActor;
				}
			#endif // WITH_EDITOR
				
				NewSource->SetSourceActor(TargetActor);

				NewSource->bShowProgressDialog = bShowProgress;
				NewSource->bReduceKeys = bReduceKeys;
			}
		}
	}
}

void RemoveActorSources(UTakeRecorderSources* TakeRecorderSources, TArrayView<AActor* const> ActorsToRemove)
{
	if (TakeRecorderSources->GetSources().IsEmpty())
	{
		return;
	}

#if WITH_EDITOR
	FScopedTransaction Transaction(FText::Format(LOCTEXT(
			"RemoveActorSources", 
			"Remove Recording {0}|plural(one=Source, other=Sources)"), ActorsToRemove.Num()));
#endif // WITH_EDITOR
	TakeRecorderSources->Modify();

	for (UTakeRecorderSource* Source : TakeRecorderSources->GetSourcesCopy())
	{
		if (const UTakeRecorderActorSource* ActorSource = Cast<UTakeRecorderActorSource>(Source))
		{
			if (ActorsToRemove.Contains(ActorSource->Target))
			{
				TakeRecorderSources->RemoveSource(Source);
			}
		}
	}
}

void RemoveAllActorSources(UTakeRecorderSources* TakeRecorderSources)
{
	if (TakeRecorderSources->GetSources().IsEmpty())
	{
		return;
	}

#if WITH_EDITOR
	FScopedTransaction Transaction(FText::Format(LOCTEXT(
			"RemoveAllActorSources", 
			"Remove Recording {0}|plural(one=Source, other=Sources)"), TakeRecorderSources->GetSources().Num()));
#endif // WITH_EDITOR
	TakeRecorderSources->Modify();

	while (!TakeRecorderSources->GetSources().IsEmpty())
	{
		TakeRecorderSources->RemoveSource(TakeRecorderSources->GetSources()[0]);
	}
}
	
AActor* GetSourceActor(UTakeRecorderSource* Source)
{
	if (const UTakeRecorderActorSource* ActorSource = Cast<UTakeRecorderActorSource>(Source))
	{
		return ActorSource->Target.LoadSynchronous();
	}

	return nullptr;
}

void ProcessRecordedTimes(
	ULevelSequence* InSequence, UMovieSceneTakeTrack* TakeTrack,
	const TOptional<TRange<FFrameNumber>>& FrameRange, const TArray<TPair<FQualifiedFrameTime, FQualifiedFrameTime>>& RecordedTimes
	)
{
	return UE::TakesCore::ProcessRecordedTimes(InSequence, TakeTrack, FrameRange, RecordedTimes);
}

UTakeRecorderSource* FindMatchingSourceForActor(const UTakeRecorderSources* InSources, AActor* ForActor)
{
	if (InSources == nullptr || ForActor == nullptr)
	{
		return nullptr;
	}

#if WITH_EDITOR
	// Look through the sources and see if one actor matches the incoming one either from editor or PIE world.
	// Cache InputActor comparison data
	const bool bIsAlreadyPIEActor = ForActor->GetOutermost()->HasAnyPackageFlags(PKG_PlayInEditor);
	const AActor* InputActorEditor = EditorUtilities::GetEditorWorldCounterpartActor(ForActor);
	const AActor* InputActorPIE = EditorUtilities::GetSimWorldCounterpartActor(ForActor);
#endif // WITH_EDITOR

	TArray<UTakeRecorderSource*> SourceArray = InSources->GetSourcesCopy();
	for (UTakeRecorderSource* CurrentSource : SourceArray)
	{
		UTakeRecorderActorSource* CurrentActorSource = Cast<UTakeRecorderActorSource>(CurrentSource);
		if (CurrentActorSource != nullptr)
		{
			AActor* CurrentActor = CurrentActorSource->Target.Get();
			if (CurrentActor == nullptr)
			{
				continue;
			}

			if (ForActor == CurrentActor)
			{
				return CurrentActorSource;
			}
		#if WITH_EDITOR
			else
			{
				if (bIsAlreadyPIEActor)
				{
					// The input actor is from PIE -> Bring it into Editor world and compare.
					if (InputActorEditor == CurrentActor)
					{
						return CurrentActorSource;
					}
				}
				// The input actor is from Editor -> Bring it into PIE world and compare.
				else if (InputActorPIE == CurrentActor)
				{
					return CurrentActorSource;
				}
			}
		#endif // WITH_EDITOR
		}
	}

	return nullptr;
}

}

#undef LOCTEXT_NAMESPACE // "TakeRecorderSourceHelpers"
