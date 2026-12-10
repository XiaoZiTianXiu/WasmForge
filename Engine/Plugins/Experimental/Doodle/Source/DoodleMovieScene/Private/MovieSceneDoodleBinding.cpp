// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneDoodleBinding.h"
#include "Algo/Find.h"
#include "DoodleScene.h"
#include "DoodleSceneProviderRegistry.h"
#include "Engine/World.h"
#include "EntitySystem/MovieSceneSharedPlaybackState.h"
#include "MovieScene.h"
#include "MovieSceneBindingReferences.h"
#include "MovieSceneSequence.h"

#if WITH_EDITOR
#include "Styling/SlateIconFinder.h"
#endif // WITH_EDITOR

#define LOCTEXT_NAMESPACE "MovieSceneDoodleBinding"

namespace UE::Doodle
{
namespace Private
{
namespace
{

void ConfigureScene(TNotNull<UDoodleSceneObject*> InSceneObject)
{
	InSceneObject->SetGlobalOpacity(0.f); // Default of an animated doodle should be 0 opacity.
}

} // Anonymous namespace
} // Private

void UMovieSceneDoodleBinding::SetDoodleScene(FDoodleScene&& InScene)
{
	if (SceneObject)
	{
		SceneObject->GetSceneMutable() = MoveTemp(InScene);
		SceneObject->GetSceneMutable().MarkDirty();
	}
}

FMovieSceneBindingResolveResult UMovieSceneDoodleBinding::ResolveBinding(const FMovieSceneBindingResolveParams& InResolveParams, int32 InBindingIndex, TSharedRef<const UE::MovieScene::FSharedPlaybackState> InSharedPlaybackState) const
{
	RegisterSceneProvider(InSharedPlaybackState);

	FMovieSceneBindingResolveResult Result;
	if (SceneObject)
	{
		Result.Objects.Add(SceneObject);
	}
	return Result;
}

bool UMovieSceneDoodleBinding::SupportsBindingCreationFromObject(const UObject* InSourceObject) const
{
	// Only allow if no source is specified
	return InSourceObject == nullptr;
}

UMovieSceneCustomBinding* UMovieSceneDoodleBinding::CreateNewCustomBinding(UObject* InSourceObject, UMovieScene& InOwnerMovieScene)
{
	const FName TemplateName = GetClass()->GetFName();

	UMovieSceneDoodleBinding* const NewBinding = NewObject<UMovieSceneDoodleBinding>(&InOwnerMovieScene, GetClass()
		, MakeUniqueObjectName(&InOwnerMovieScene, UObject::StaticClass(), *FString(TemplateName.ToString() + TEXT("_CustomBinding")))
		, RF_Transactional);

	NewBinding->SceneObject = NewObject<UDoodleSceneObject>(NewBinding, NAME_None, RF_Transactional);
	Private::ConfigureScene(NewBinding->SceneObject);

	return NewBinding;
}

FString UMovieSceneDoodleBinding::GetDesiredBindingName() const
{
	return TEXT("Doodle");
}

UClass* UMovieSceneDoodleBinding::GetBoundObjectClass() const
{
	return UDoodleSceneObject::StaticClass();
}

#if WITH_EDITOR
FSlateIcon UMovieSceneDoodleBinding::GetBindingTrackCustomIconOverlay() const
{
	return FSlateIconFinder::FindIconForClass(UDoodleSceneObject::StaticClass());
}

FText UMovieSceneDoodleBinding::GetBindingTrackIconTooltip() const
{
	return LOCTEXT("Tooltip", "The doodle scene is owned by sequencer via this binding.");
}

FText UMovieSceneDoodleBinding::GetBindingTypePrettyName() const
{
	return LOCTEXT("DisplayName", "Doodle");
}

bool UMovieSceneDoodleBinding::CanConvertToPossessable(const FGuid& InGuid, FMovieSceneSequenceIDRef InTemplateID, TSharedRef<const UE::MovieScene::FSharedPlaybackState> InSharedPlaybackState) const
{
	return false;
}

FText UMovieSceneDoodleBinding::GetSceneDisplayName() const
{
	const UMovieSceneSequence* const Sequence = GetTypedOuter<UMovieSceneSequence>();
	const UMovieScene* const MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;

	if (MovieScene)
	{
		if (const FMovieSceneBindingReference* const BindingReference = FindBindingReference())
		{
			return FText::Format(LOCTEXT("SceneDisplayNameFormat", "{0} ({1})")
				, MovieScene->GetObjectDisplayName(BindingReference->ID)
				, FText::FromString(Sequence->GetName()));
		}
	}

	return LOCTEXT("SceneDisplayName", "Doodle");
}
#endif // WITH_EDITOR

UDoodleSceneObject* UMovieSceneDoodleBinding::GetSceneObject() const
{
	return SceneObject;
}

bool UMovieSceneDoodleBinding::IsEditorOnly() const
{
	return true;
}

void UMovieSceneDoodleBinding::PostLoad()
{
	Super::PostLoad();

	// Workaround for properties like global opacity being saved against the current value in sequencer.
	// Sequencer does restore state on the items in the world not on the scene object this binding owns.
	if (SceneObject)
	{
		Private::ConfigureScene(SceneObject);
	}
}

void UMovieSceneDoodleBinding::RegisterSceneProvider(const TSharedRef<const UE::MovieScene::FSharedPlaybackState>& InSharedPlaybackState) const
{
	const UObject* const PlaybackContext = InSharedPlaybackState->GetPlaybackContext();
	if (!PlaybackContext)
	{
		return;
	}

	FSceneProviderRegistry::Get().RegisterProvider(PlaybackContext->GetWorld(), this,
		[PlaybackStateWeak=TWeakPtr<const UE::MovieScene::FSharedPlaybackState>(InSharedPlaybackState), BindingWeak=TWeakObjectPtr<const UMovieSceneDoodleBinding>(this)]
		{
			const UMovieSceneDoodleBinding* const Binding = BindingWeak.Get();
			return PlaybackStateWeak.IsValid() && Binding && Binding->FindBindingReference();
		});
}

const FMovieSceneBindingReference* UMovieSceneDoodleBinding::FindBindingReference() const
{
	if (const UMovieSceneSequence* const Sequence = GetTypedOuter<UMovieSceneSequence>())
	{
		if (const FMovieSceneBindingReferences* const BindingReferences = Sequence->GetBindingReferences())
		{
			return Algo::FindBy(BindingReferences->GetAllReferences(), this, &FMovieSceneBindingReference::CustomBinding);
		}
	}
	return nullptr;
}

} // UE::Doodle

#undef LOCTEXT_NAMESPACE
