// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasAnnotationSpawnableLocatorFragment.h"

#include "EngineUtils.h"
#include "EntitySystem/MovieSceneSharedPlaybackState.h"
#include "Evaluation/MovieSceneSequenceHierarchy.h"
#include "IMovieScenePlayer.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "Misc/Char.h"
#include "Misc/StringBuilder.h"
#include "MovieScene.h"
#include "MovieSceneBinding.h"
#include "MovieSceneBindingReferences.h"
#include "MovieSceneSequence.h"
#include "MovieSceneSequenceID.h"
#include "MovieSceneSpawnRegister.h"
#include "Templates/Function.h"
#include "UniversalObjectLocatorFragmentTypeHandle.h"
#include "UniversalObjectLocatorInitializeParams.h"
#include "UniversalObjectLocatorInitializeResult.h"
#include "UniversalObjectLocatorResolveParams.h"
#include "UniversalObjectLocatorStringParams.h"

#if WITH_EDITOR
#include "ISequencer.h"
#include "LevelEditorSequencerIntegration.h"
#endif

namespace
{
	/**
	 * Calls InFunc for each sequence that a sequence player in the world plays, root and subsequences, until it returns true.
	 * InFunc also gets the spawn register of the player.
	 */
	bool ForEachPlayedSequence(UWorld* World, TFunctionRef<bool(const FMovieSceneSpawnRegister&, FMovieSceneSequenceIDRef, UMovieSceneSequence&)> InFunc)
	{
		if (!World)
		{
			return false;
		}

		auto Visit = [World, &InFunc](const IMovieScenePlayer& Player)
		{
			const TSharedPtr<const UE::MovieScene::FSharedPlaybackState> State = Player.FindSharedPlaybackState();
			const UObject* const PlaybackContext = State ? State->GetPlaybackContext() : nullptr;
			const FMovieSceneSpawnRegister* const SpawnRegister = PlaybackContext && PlaybackContext->GetWorld() == World
				? State->FindCapability<FMovieSceneSpawnRegister>()
				: nullptr;
			if (!SpawnRegister)
			{
				return false;
			}

			UMovieSceneSequence* const RootSequence = State->GetRootSequence();
			if (RootSequence && InFunc(*SpawnRegister, MovieSceneSequenceID::Root, *RootSequence))
			{
				return true;
			}

			if (const FMovieSceneSequenceHierarchy* const Hierarchy = State->GetHierarchy())
			{
				for (const TPair<FMovieSceneSequenceID, FMovieSceneSubSequenceData>& Pair : Hierarchy->AllSubSequenceData())
				{
					UMovieSceneSequence* const SubSequence = Pair.Value.GetSequence();
					if (SubSequence && InFunc(*SpawnRegister, Pair.Key, *SubSequence))
					{
						return true;
					}
				}
			}

			return false;
		};

#if WITH_EDITOR
		for (const TWeakPtr<ISequencer>& WeakSequencer : FLevelEditorSequencerIntegration::Get().GetSequencers())
		{
			const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
			if (Sequencer && Visit(*Sequencer))
			{
				return true;
			}
		}
#endif

		for (const ALevelSequenceActor* LevelSequenceActor : TActorRange<ALevelSequenceActor>(World))
		{
			const ULevelSequencePlayer* const Player = LevelSequenceActor->GetSequencePlayer();
			if (Player && Visit(*Player))
			{
				return true;
			}
		}

		return false;
	}
}

UE::UniversalObjectLocator::TFragmentTypeHandle<FUnrealCanvasAnnotationSpawnableLocatorFragment> FUnrealCanvasAnnotationSpawnableLocatorFragment::FragmentType;

UE::UniversalObjectLocator::FResolveResult FUnrealCanvasAnnotationSpawnableLocatorFragment::Resolve(const UE::UniversalObjectLocator::FResolveParams& Params) const
{
	if (!Params.Context)
	{
		return UE::UniversalObjectLocator::FResolveResult();
	}

	UObject* Spawned = nullptr;

	if (const UMovieSceneSequence* const TargetSequence = Sequence.Get())
	{
		ForEachPlayedSequence(Params.Context->GetWorld(),
			[this, TargetSequence, &Spawned](const FMovieSceneSpawnRegister& SpawnRegister, FMovieSceneSequenceIDRef SequenceID, UMovieSceneSequence& InstanceSequence)
			{
				if (&InstanceSequence == TargetSequence)
				{
					Spawned = SpawnRegister.FindSpawnedObject(BindingID, SequenceID, BindingIndex).Get();
				}
				return Spawned != nullptr;
			});
	}

	return UE::UniversalObjectLocator::FResolveResultData(Spawned);
}

UE::UniversalObjectLocator::FInitializeResult FUnrealCanvasAnnotationSpawnableLocatorFragment::Initialize(const UE::UniversalObjectLocator::FInitializeParams& Params)
{
	// Sequences spawn their objects transient, so anything else needs no search.
	if (!Params.Object || !Params.Context || !Params.Object->HasAnyFlags(RF_Transient))
	{
		return UE::UniversalObjectLocator::FInitializeResult::Failure();
	}

	const bool bFound = ForEachPlayedSequence(Params.Context->GetWorld(),
		[this, &Params](const FMovieSceneSpawnRegister& SpawnRegister, FMovieSceneSequenceIDRef SequenceID, UMovieSceneSequence& InstanceSequence)
		{
			const UMovieScene* MovieScene = InstanceSequence.GetMovieScene();
			if (!MovieScene)
			{
				return false;
			}
			const FMovieSceneBindingReferences* References = InstanceSequence.GetBindingReferences();
			for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
			{
				const FGuid& Guid = Binding.GetObjectGuid();
				// A spawnable with no binding references spawns at index 0.
				const int32 NumReferences = FMath::Max(1, References ? References->GetReferences(Guid).Num() : 0);
				for (int32 Index = 0; Index < NumReferences; ++Index)
				{
					if (SpawnRegister.FindSpawnedObject(Guid, SequenceID, Index).Get() == Params.Object)
					{
						Sequence = &InstanceSequence;
						BindingID = Guid;
						BindingIndex = Index;
						return true;
					}
				}
			}
			return false;
		});

	return bFound ? UE::UniversalObjectLocator::FInitializeResult::Relative(Params.Context) : UE::UniversalObjectLocator::FInitializeResult::Failure();
}

void FUnrealCanvasAnnotationSpawnableLocatorFragment::ToString(FStringBuilderBase& OutStringBuilder) const
{
	BindingID.AppendString(OutStringBuilder, EGuidFormats::Digits);
	OutStringBuilder << TEXT(',') << BindingIndex << TEXT(',');
	Sequence.ToSoftObjectPath().AppendString(OutStringBuilder);
}

UE::UniversalObjectLocator::FParseStringResult FUnrealCanvasAnnotationSpawnableLocatorFragment::TryParseString(FStringView InString, const UE::UniversalObjectLocator::FParseStringParams& Params)
{
	// ToString writes the binding id, the binding index and the sequence path, separated by commas.
	int32 GuidEnd = INDEX_NONE;
	if (!InString.FindChar(TEXT(','), GuidEnd) || !FGuid::ParseExact(InString.Left(GuidEnd), EGuidFormats::Digits, BindingID))
	{
		return UE::UniversalObjectLocator::FParseStringResult();
	}

	const FStringView IndexAndPath = InString.RightChop(GuidEnd + 1);
	int32 IndexEnd = INDEX_NONE;
	// Nine digits at most keep the index within int32.
	if (!IndexAndPath.FindChar(TEXT(','), IndexEnd) || IndexEnd == 0 || IndexEnd > 9)
	{
		return UE::UniversalObjectLocator::FParseStringResult();
	}
	// UE::UniversalObjectLocator::ParseUnsignedInteger reads numbers such as 11 wrongly, so the digits are added up here.
	int32 Index = 0;
	for (const TCHAR Digit : IndexAndPath.Left(IndexEnd))
	{
		if (!FChar::IsDigit(Digit))
		{
			return UE::UniversalObjectLocator::FParseStringResult();
		}
		Index = Index * 10 + (Digit - TEXT('0'));
	}

	BindingIndex = Index;
	Sequence = FSoftObjectPath(IndexAndPath.RightChop(IndexEnd + 1));
	return UE::UniversalObjectLocator::FParseStringResult().Success(InString.Len());
}

uint32 FUnrealCanvasAnnotationSpawnableLocatorFragment::ComputePriority(const UObject* Object, const UObject* Context)
{
	return 0;
}
