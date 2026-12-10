// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneBindingTagExtensions.h"
#include "MovieScene.h"
#include "MovieSceneBindingProxy.h"
#include "MovieSceneObjectBindingID.h"
#include "MovieSceneSequence.h"
#include "MovieSceneSequenceID.h"
#include "SequencerScriptingAccess.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneBindingTagExtensions)

namespace
{
	// Resolves the sequence's movie scene after applying the owning asset's editor access policy, raising when the
	// sequence is null, inaccessible, or has no movie scene.
	UMovieScene* GetAccessibleBindingTagMovieScene(UMovieSceneSequence* Sequence, bool bRequireWritable)
	{
		if (!Sequence)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot access binding tags on a null sequence"));
			return nullptr;
		}

		FString Error;
		if (!UE::SequencerScripting::IsObjectAccessibleForScripting(Sequence, bRequireWritable, Error))
		{
			UE::SequencerScripting::RaiseScriptingChannelError(Error);
			return nullptr;
		}

		UMovieScene* MovieScene = Sequence->GetMovieScene();
		if (!MovieScene)
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot access binding tags on a sequence without a movie scene"));
		}
		return MovieScene;
	}

	bool IsBindingTagProxyValid(const FMovieSceneBindingProxy& Binding)
	{
		if (!Binding.BindingID.IsValid())
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot access binding tags with an invalid binding GUID"));
			return false;
		}
		return true;
	}

	bool IsBindingTagNameValid(FName TagName)
	{
		if (TagName.IsNone())
		{
			UE::SequencerScripting::RaiseScriptingChannelError(TEXT("Cannot use an empty binding tag name"));
			return false;
		}
		return true;
	}
}

TArray<FName> UMovieSceneBindingTagExtensions::GetAllBindingTags(UMovieSceneSequence* Sequence)
{
	TArray<FName> Tags;
	UMovieScene* MovieScene = GetAccessibleBindingTagMovieScene(Sequence, false);
	if (!MovieScene)
	{
		return Tags;
	}
	MovieScene->AllTaggedBindings().GetKeys(Tags);
	return Tags;
}

TArray<FName> UMovieSceneBindingTagExtensions::GetBindingTags(const FMovieSceneBindingProxy& Binding)
{
	TArray<FName> Tags;
	UMovieScene* MovieScene = GetAccessibleBindingTagMovieScene(Binding.Sequence, false);
	if (!MovieScene || !IsBindingTagProxyValid(Binding))
	{
		return Tags;
	}
	const UE::MovieScene::FFixedObjectBindingID Target(
		Binding.BindingID, MovieSceneSequenceID::Root);

	for (const TPair<FName, FMovieSceneObjectBindingIDs>& Pair : MovieScene->AllTaggedBindings())
	{
		for (const FMovieSceneObjectBindingID& ID : Pair.Value.IDs)
		{
			if (ID.ReinterpretAsFixed() == Target)
			{
				Tags.Add(Pair.Key);
				break;
			}
		}
	}
	return Tags;
}

void UMovieSceneBindingTagExtensions::TagBinding(const FMovieSceneBindingProxy& Binding, FName TagName)
{
	UMovieScene* MovieScene = GetAccessibleBindingTagMovieScene(Binding.Sequence, true);
	if (!MovieScene || !IsBindingTagProxyValid(Binding) || !IsBindingTagNameValid(TagName))
	{
		return;
	}

	MovieScene->Modify();

	if (!MovieScene->AllTaggedBindings().Contains(TagName))
	{
		MovieScene->AddNewBindingTag(TagName);
	}

	MovieScene->TagBinding(TagName, UE::MovieScene::FFixedObjectBindingID(
		Binding.BindingID, MovieSceneSequenceID::Root));
}

void UMovieSceneBindingTagExtensions::UntagBinding(const FMovieSceneBindingProxy& Binding, FName TagName)
{
	UMovieScene* MovieScene = GetAccessibleBindingTagMovieScene(Binding.Sequence, true);
	if (!MovieScene || !IsBindingTagProxyValid(Binding) || !IsBindingTagNameValid(TagName))
	{
		return;
	}

	MovieScene->Modify();
	MovieScene->UntagBinding(TagName, UE::MovieScene::FFixedObjectBindingID(
		Binding.BindingID, MovieSceneSequenceID::Root));
}

void UMovieSceneBindingTagExtensions::RemoveBindingTag(UMovieSceneSequence* Sequence, FName TagName)
{
	UMovieScene* MovieScene = GetAccessibleBindingTagMovieScene(Sequence, true);
	if (!MovieScene || !IsBindingTagNameValid(TagName))
	{
		return;
	}

	MovieScene->Modify();
	MovieScene->RemoveTag(TagName);
}
