// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneBindingExtensions.h"
#include "ExtensionLibraries/MovieSceneSequenceExtensions.h"
#include "MovieSceneBinding.h"
#include "MovieSceneBindingProxy.h"
#include "MovieScenePossessable.h"
#include "MovieSceneSequence.h"
#include "Containers/Set.h"
#include "MovieScene.h"
#include "MovieSceneFolder.h"
#include "MovieSceneObjectBindingID.h"
#include "MovieSceneSequenceID.h"
#include "MovieSceneSpawnable.h"
#include "Bindings/MovieSceneSpawnableBinding.h"
#include "MovieSceneBindingReferences.h"
#include "EntitySystem/MovieSceneSharedPlaybackState.h"
#include "Evaluation/MovieSceneEvaluationState.h"
#include "MovieSceneCommonHelpers.h"
#include "MovieSceneTrack.h"
#include "SequencerScriptingAccess.h"
#include "UObject/Stack.h"
#include "Engine/World.h"
#include "Engine/Engine.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneBindingExtensions)

namespace UE::MovieScene::Private
{
	void RemoveBindingFromFolders(TArrayView<UMovieSceneFolder* const> Folders, const FGuid& BindingID)
	{
		for (UMovieSceneFolder* Folder : Folders)
		{
			if (Folder)
			{
				if (Folder->GetChildObjectBindings().Contains(BindingID))
				{
					Folder->Modify();
					Folder->RemoveChildObjectBinding(BindingID);
				}
				RemoveBindingFromFolders(Folder->GetChildFolders(), BindingID);
			}
		}
	}

	/** Removes a binding together with its child possessables, its tags and its folder entries. Returns whether the binding itself was removed. */
	bool RemoveBindingAndDependents(UMovieSceneSequence* Sequence, UMovieScene* MovieScene, const FGuid& BindingID, TSet<FGuid>& VisitedBindings)
	{
		bool bAlreadyVisited = false;
		VisitedBindings.Add(BindingID, &bAlreadyVisited);
		if (bAlreadyVisited)
		{
			return true;
		}

		TArray<FGuid> ChildIDs;
		for (int32 Index = 0; Index < MovieScene->GetPossessableCount(); ++Index)
		{
			const FMovieScenePossessable& Possessable = MovieScene->GetPossessable(Index);
			if (Possessable.GetParent() == BindingID)
			{
				ChildIDs.Add(Possessable.GetGuid());
			}
		}
		for (const FGuid& ChildID : ChildIDs)
		{
			RemoveBindingAndDependents(Sequence, MovieScene, ChildID, VisitedBindings);
		}

		const UE::MovieScene::FFixedObjectBindingID FixedID(BindingID, MovieSceneSequenceID::Root);
		TArray<FName> TagNames;
		for (const TPair<FName, FMovieSceneObjectBindingIDs>& Pair : MovieScene->AllTaggedBindings())
		{
			for (const FMovieSceneObjectBindingID& ID : Pair.Value.IDs)
			{
				if (ID.ReinterpretAsFixed() == FixedID)
				{
					TagNames.Add(Pair.Key);
					break;
				}
			}
		}
		for (const FName& TagName : TagNames)
		{
			MovieScene->UntagBinding(TagName, FixedID);
		}

#if WITH_EDITORONLY_DATA
		RemoveBindingFromFolders(MovieScene->GetRootFolders(), BindingID);
#endif

		Sequence->UnbindPossessableObjects(BindingID);

		return MovieScene->RemovePossessable(BindingID) || MovieScene->RemoveSpawnable(BindingID);
	}
}

namespace
{
	// Resolves the movie scene of an existing binding after applying the owning asset's editor access policy.
	// Raises and returns null when the proxy is inaccessible or does not resolve to a binding in its sequence.
	UMovieScene* GetAccessibleBindingMovieScene(const FMovieSceneBindingProxy& InBinding, bool bRequireWritable)
	{
		if (!InBinding.Sequence || !InBinding.BindingID.IsValid())
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot find the requested movie scene binding"));
			return nullptr;
		}

		FString Error;
		if (!UE::SequencerScripting::IsObjectAccessibleForScripting(InBinding.Sequence.Get(), bRequireWritable, Error))
		{
			UE::SequencerScripting::RaiseScriptingChannelError(Error);
			return nullptr;
		}

		UMovieScene* MovieScene = InBinding.Sequence->GetMovieScene();
		if (!MovieScene || !MovieScene->FindBinding(InBinding.BindingID))
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot find the requested movie scene binding"));
			return nullptr;
		}
		return MovieScene;
	}

	// Applies the owning asset's editor access policy to a binding's sequence. A binding without a sequence
	// passes so the caller keeps its own handling of unresolved bindings.
	bool CheckBindingSequenceAccess(const FMovieSceneBindingProxy& InBinding, bool bRequireWritable)
	{
		FString Error;
		if (InBinding.Sequence && !UE::SequencerScripting::IsObjectAccessibleForScripting(InBinding.Sequence.Get(), bRequireWritable, Error))
		{
			UE::SequencerScripting::RaiseScriptingChannelError(Error);
			return false;
		}
		return true;
	}
}

bool UMovieSceneBindingExtensions::IsValid(const FMovieSceneBindingProxy& InBinding)
{
	if (!InBinding.Sequence || !InBinding.BindingID.IsValid())
	{
		return false;
	}

	FString Error;
	if (!UE::SequencerScripting::IsAssetAccessibleForScripting(InBinding.Sequence.Get(), false, Error))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(Error);
		return false;
	}
	const UMovieScene* MovieScene = InBinding.Sequence->GetMovieScene();
	return MovieScene && MovieScene->FindBinding(InBinding.BindingID) != nullptr;
}

bool UMovieSceneBindingExtensions::EqualEqual_MovieSceneBindingProxy(FMovieSceneBindingProxy A, FMovieSceneBindingProxy B)
{
	return A == B;
}

bool UMovieSceneBindingExtensions::NotEqual_MovieSceneBindingProxy(FMovieSceneBindingProxy A, FMovieSceneBindingProxy B)
{
	return A != B;
}

FGuid UMovieSceneBindingExtensions::GetId(const FMovieSceneBindingProxy& InBinding)
{
	return InBinding.BindingID;
}

FText UMovieSceneBindingExtensions::GetDisplayName(const FMovieSceneBindingProxy& InBinding)
{
	UMovieScene* MovieScene = GetAccessibleBindingMovieScene(InBinding, false);
	if (MovieScene)
	{
		return MovieScene->GetObjectDisplayName(InBinding.BindingID);
	}

	return FText();
}

void UMovieSceneBindingExtensions::SetDisplayName(const FMovieSceneBindingProxy& InBinding, const FText& InDisplayName)
{
	UMovieScene* MovieScene = GetAccessibleBindingMovieScene(InBinding, true);
	if (!MovieScene)
	{
		return;
	}

#if WITH_EDITORONLY_DATA
	MovieScene->Modify();
	MovieScene->SetObjectDisplayName(InBinding.BindingID, InDisplayName);
#else
	UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Binding display names require editor-only movie scene data"));
#endif
}

FString UMovieSceneBindingExtensions::GetName(const FMovieSceneBindingProxy& InBinding)
{
	if (!CheckBindingSequenceAccess(InBinding, false))
	{
		return FString();
	}

	UMovieScene* MovieScene = InBinding.Sequence ? InBinding.Sequence->GetMovieScene() : nullptr;
	if (MovieScene && InBinding.BindingID.IsValid())
	{
		FMovieSceneSpawnable* Spawnable = MovieScene->FindSpawnable(InBinding.BindingID);
		if (Spawnable)
		{
			return Spawnable->GetName();
		}

		FMovieScenePossessable* Possessable = MovieScene->FindPossessable(InBinding.BindingID);
		if (Possessable)
		{
			return Possessable->GetName();
		}
	}

	return FString();
}

void UMovieSceneBindingExtensions::SetName(const FMovieSceneBindingProxy& InBinding, const FString& InName)
{
	if (!CheckBindingSequenceAccess(InBinding, true))
	{
		return;
	}

	UMovieScene* MovieScene = InBinding.Sequence ? InBinding.Sequence->GetMovieScene() : nullptr;
	if (MovieScene && InBinding.BindingID.IsValid())
	{
		MovieScene->Modify();

		FMovieSceneSpawnable* Spawnable = MovieScene->FindSpawnable(InBinding.BindingID);
		if (Spawnable)
		{
			Spawnable->SetName(InName);
		}

		FMovieScenePossessable* Possessable = MovieScene->FindPossessable(InBinding.BindingID);
		if (Possessable)
		{
			Possessable->SetName(InName);
		}
	}
}

int32 UMovieSceneBindingExtensions::GetSortingOrder(const FMovieSceneBindingProxy& InBinding)
{
	if (!CheckBindingSequenceAccess(InBinding, false))
	{
		return 0;
	}

#if WITH_EDITORONLY_DATA
	UMovieScene* MovieScene = InBinding.GetMovieScene();
	if (MovieScene)
	{
		if (const FMovieSceneBinding* Binding = MovieScene->FindBinding(InBinding.BindingID))
		{
			return Binding->GetSortingOrder();
		}
	}
#endif

	FFrame::KismetExecutionMessage(TEXT("Cannot find requested binding"), ELogVerbosity::Error);
	return 0;
}

void UMovieSceneBindingExtensions::SetSortingOrder(const FMovieSceneBindingProxy& InBinding, int32 SortingOrder)
{
	if (!CheckBindingSequenceAccess(InBinding, true))
	{
		return;
	}

#if WITH_EDITORONLY_DATA
	UMovieScene* MovieScene = InBinding.GetMovieScene();
	if (MovieScene)
	{
		FMovieSceneBinding* Binding = MovieScene->FindBinding(InBinding.BindingID);
		if (Binding)
		{
			Binding->SetSortingOrder(SortingOrder);
			return;
		}
	}
#endif
	FFrame::KismetExecutionMessage(TEXT("Cannot find requested binding"), ELogVerbosity::Error);
}

TArray<UMovieSceneTrack*> UMovieSceneBindingExtensions::GetTracks(const FMovieSceneBindingProxy& InBinding)
{
	UMovieScene* MovieScene = GetAccessibleBindingMovieScene(InBinding, false);
	if (MovieScene)
	{
		if (const FMovieSceneBinding* Binding = MovieScene->FindBinding(InBinding.BindingID))
		{
			return Binding->GetTracks();
		}
	}
	return TArray<UMovieSceneTrack*>();
}

void UMovieSceneBindingExtensions::RemoveTrack(const FMovieSceneBindingProxy& InBinding, UMovieSceneTrack* TrackToRemove)
{
	if (!TrackToRemove)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot remove a null binding track"));
		return;
	}

	UMovieScene* MovieScene = GetAccessibleBindingMovieScene(InBinding, true);
	if (!MovieScene)
	{
		return;
	}
	const FMovieSceneBinding* Binding = MovieScene->FindBinding(InBinding.BindingID);
	if (!Binding->GetTracks().Contains(TrackToRemove))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Track is not attached to the requested binding"));
		return;
	}

	if (!MovieScene->RemoveTrack(*TrackToRemove))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Failed to remove the binding track"));
	}
}

void UMovieSceneBindingExtensions::Remove(const FMovieSceneBindingProxy& InBinding)
{
	UMovieScene* MovieScene = GetAccessibleBindingMovieScene(InBinding, true);
	if (MovieScene)
	{
		if (!MovieScene->FindPossessable(InBinding.BindingID) && !MovieScene->FindSpawnable(InBinding.BindingID))
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Failed to remove the movie scene binding"));
			return;
		}

		InBinding.Sequence->Modify();
		MovieScene->Modify();
		TSet<FGuid> VisitedBindings;
		UE::MovieScene::Private::RemoveBindingAndDependents(InBinding.Sequence, MovieScene, InBinding.BindingID, VisitedBindings);
	}
}

TArray<UMovieSceneTrack*> UMovieSceneBindingExtensions::FindTracksByType(const FMovieSceneBindingProxy& InBinding, TSubclassOf<UMovieSceneTrack> TrackType)
{
	UMovieScene* MovieScene = GetAccessibleBindingMovieScene(InBinding, false);
	if (!MovieScene)
	{
		return {};
	}
	UClass* DesiredClass = TrackType.Get();

	if (!DesiredClass || !DesiredClass->IsChildOf(UMovieSceneTrack::StaticClass()))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("FindTracksByType requires a movie scene track class"));
		return TArray<UMovieSceneTrack*>();
	}

	if (const FMovieSceneBinding* Binding = MovieScene->FindBinding(InBinding.BindingID))
	{
		bool bExactMatch = false;
		return UMovieSceneSequenceExtensions::FilterTracks(Binding->GetTracks(), DesiredClass, bExactMatch);
	}
	return TArray<UMovieSceneTrack*>();
}

TArray<UMovieSceneTrack*> UMovieSceneBindingExtensions::FindTracksByExactType(const FMovieSceneBindingProxy& InBinding, TSubclassOf<UMovieSceneTrack> TrackType)
{
	if (!CheckBindingSequenceAccess(InBinding, false))
	{
		return TArray<UMovieSceneTrack*>();
	}

	UMovieScene* MovieScene   = InBinding.GetMovieScene();
	UClass*      DesiredClass = TrackType.Get();

	if (MovieScene)
	{
		if (const FMovieSceneBinding* Binding = MovieScene->FindBinding(InBinding.BindingID))
		{
			bool bExactMatch = true;
			return UMovieSceneSequenceExtensions::FilterTracks(Binding->GetTracks(), DesiredClass, bExactMatch);
		}
	}
	return TArray<UMovieSceneTrack*>();
}

UMovieSceneTrack* UMovieSceneBindingExtensions::AddTrack(const FMovieSceneBindingProxy& InBinding, TSubclassOf<UMovieSceneTrack> TrackType)
{
	UMovieScene* MovieScene = GetAccessibleBindingMovieScene(InBinding, true);
	if (!MovieScene)
	{
		return nullptr;
	}
	UClass* TrackClass = TrackType.Get();
	if (!TrackClass || !TrackClass->IsChildOf(UMovieSceneTrack::StaticClass())
		|| TrackClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("AddTrack requires a concrete movie scene track class"));
		return nullptr;
	}

	UMovieSceneTrack* NewTrack = MovieScene->AddTrack(TrackType, InBinding.BindingID);
	if (!NewTrack)
	{
		UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Failed to add a track of this type to the binding"));
	}
	return NewTrack;
}

TArray<FMovieSceneBindingProxy> UMovieSceneBindingExtensions::GetChildPossessables(const FMovieSceneBindingProxy& InBinding)
{
	TArray<FMovieSceneBindingProxy> Result;

	UMovieScene* MovieScene = GetAccessibleBindingMovieScene(InBinding, false);
	if (MovieScene)
	{
		FMovieSceneSpawnable* Spawnable = MovieScene->FindSpawnable(InBinding.BindingID);
		if (Spawnable)
		{
			for (const FGuid& ChildGuid : Spawnable->GetChildPossessables())
			{
				Result.Emplace(ChildGuid, InBinding.Sequence);
			}
			return Result;
		}

		const int32 Count = MovieScene->GetPossessableCount();
		for (int32 i = 0; i < Count; ++i)
		{
			FMovieScenePossessable& PossessableChild = MovieScene->GetPossessable(i);
			if (PossessableChild.GetParent() == InBinding.BindingID)
			{
				Result.Emplace(PossessableChild.GetGuid(), InBinding.Sequence);
			}
		}
	}
	return Result;
}

UObject* UMovieSceneBindingExtensions::GetObjectTemplate(const FMovieSceneBindingProxy& InBinding)
{
	if (!CheckBindingSequenceAccess(InBinding, false))
	{
		return nullptr;
	}

	UMovieScene* MovieScene = InBinding.GetMovieScene();
	if (MovieScene)
	{
		UMovieSceneSequence* ThisSequence = MovieScene->GetTypedOuter<UMovieSceneSequence>();
		TSharedRef<UE::MovieScene::FSharedPlaybackState> TransientPlaybackState = MovieSceneHelpers::CreateTransientSharedPlaybackState(GWorld, ThisSequence);


		// TODO: Technically this assumes only one spawnable- do we need to upgrade script to handle multiple binding indices?
		return MovieSceneHelpers::GetObjectTemplate(MovieScene->GetTypedOuter<UMovieSceneSequence>(), InBinding.BindingID, TransientPlaybackState);
	}
	return nullptr;
}

UClass* UMovieSceneBindingExtensions::GetPossessedObjectClass(const FMovieSceneBindingProxy& InBinding)
{
	if (!CheckBindingSequenceAccess(InBinding, false))
	{
		return nullptr;
	}

	UMovieScene* MovieScene = InBinding.GetMovieScene();
	if (MovieScene)
	{
		FMovieScenePossessable* Possessable = MovieScene->FindPossessable(InBinding.BindingID);
		if (Possessable)
		{
#if WITH_EDITORONLY_DATA
			return const_cast<UClass*>(Possessable->GetPossessedObjectClass());
#endif
		}
	}
	return nullptr;
}

FMovieSceneBindingProxy UMovieSceneBindingExtensions::GetParent(const FMovieSceneBindingProxy& InBinding)
{
	if (!CheckBindingSequenceAccess(InBinding, false))
	{
		return FMovieSceneBindingProxy();
	}

	UMovieScene* MovieScene = InBinding.GetMovieScene();
	if (MovieScene)
	{
		FMovieScenePossessable* Possessable = MovieScene->FindPossessable(InBinding.BindingID);
		if (Possessable)
		{
			return FMovieSceneBindingProxy(Possessable->GetParent(), InBinding.Sequence);
		}
	}
	return FMovieSceneBindingProxy();
}


void UMovieSceneBindingExtensions::SetParent(const FMovieSceneBindingProxy& InBinding, const FMovieSceneBindingProxy& InParentBinding)
{
	if (!CheckBindingSequenceAccess(InBinding, true))
	{
		return;
	}

	UMovieScene* MovieScene = InBinding.GetMovieScene();
	if (MovieScene)
	{
		FMovieScenePossessable* Possessable = MovieScene->FindPossessable(InBinding.BindingID);
		if (Possessable)
		{
			MovieScene->Modify();
			Possessable->SetParent(InParentBinding.BindingID, MovieScene);
		}
	}
}

void UMovieSceneBindingExtensions::MoveBindingContents(const FMovieSceneBindingProxy& SourceBindingId, const FMovieSceneBindingProxy& DestinationBindingId)
{
	if (!CheckBindingSequenceAccess(SourceBindingId, true) || !CheckBindingSequenceAccess(DestinationBindingId, true))
	{
		return;
	}

	UMovieScene* MovieScene = SourceBindingId.GetMovieScene();
	if (MovieScene)
	{
		MovieScene->Modify();

		FMovieScenePossessable* SourcePossessable = MovieScene->FindPossessable(SourceBindingId.BindingID);
		FMovieSceneSpawnable* SourceSpawnable = MovieScene->FindSpawnable(SourceBindingId.BindingID);

		FMovieScenePossessable* DestinationPossessable = MovieScene->FindPossessable(DestinationBindingId.BindingID);
		FMovieSceneSpawnable* DestinationSpawnable = MovieScene->FindSpawnable(DestinationBindingId.BindingID);

		if (SourcePossessable && DestinationPossessable)
		{
			MovieScene->MoveBindingContents(SourcePossessable->GetGuid(), DestinationPossessable->GetGuid());
		}
		else if (SourcePossessable && DestinationSpawnable)
		{
			MovieScene->MoveBindingContents(SourcePossessable->GetGuid(), DestinationSpawnable->GetGuid());
		}
		else if (SourceSpawnable && DestinationPossessable)
		{
			MovieScene->MoveBindingContents(SourceSpawnable->GetGuid(), DestinationPossessable->GetGuid());
		}
		else if (SourceSpawnable && DestinationSpawnable)
		{
			MovieScene->MoveBindingContents(SourceSpawnable->GetGuid(), DestinationSpawnable->GetGuid());
		}
	}
}

void UMovieSceneBindingExtensions::SetSpawnableBindingID(const FMovieSceneBindingProxy& InBinding, const FMovieSceneObjectBindingID& SpawnableBindingID)
{
	if (!CheckBindingSequenceAccess(InBinding, true))
	{
		return;
	}

	if (!InBinding.Sequence)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetSpawnableBindingID with a binding with a null sequence"), ELogVerbosity::Error);
		return;
	}

	FMovieScenePossessable* Possessable = InBinding.Sequence->GetMovieScene()->FindPossessable(InBinding.BindingID);
	if (!Possessable)
	{
		FFrame::KismetExecutionMessage(TEXT("Cannot call SetSpawnableBindingID with a null possessable"), ELogVerbosity::Error);
		return;
	}
	
	Possessable->SetSpawnableObjectBindingID(SpawnableBindingID);
}
