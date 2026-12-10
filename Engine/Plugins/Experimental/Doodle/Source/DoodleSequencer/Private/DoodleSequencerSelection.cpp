// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleSequencerSelection.h"
#include "DoodleScene.h"
#include "DoodleSceneProvider.h"
#include "DoodleSceneProviderRegistry.h"
#include "Engine/World.h"
#include "ISequencer.h"
#include "MovieSceneBindingReferences.h"
#include "MovieSceneDoodleBinding.h"
#include "MovieSceneSequence.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::Doodle
{

FSequencerSelection::FSequencerSelection(const TSharedRef<ISequencer>& InSequencer)
	: SequencerWeak(InSequencer)
{
	ObjectPropertyChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddRaw(this, &FSequencerSelection::OnObjectPropertyChanged);
	SelectionChangedHandle = InSequencer->GetSelectionChangedObjectGuids().AddRaw(this, &FSequencerSelection::OnSelectionChangedObjectGuids);
	GlobalTimeChangedHandle = InSequencer->OnGlobalTimeChanged().AddRaw(this, &FSequencerSelection::OnGlobalTimeChanged);
	CloseHandle = InSequencer->OnCloseEvent().AddRaw(this, &FSequencerSelection::OnSequencerClosed);
}

FSequencerSelection::~FSequencerSelection()
{
	FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(ObjectPropertyChangedHandle);

	if (const TSharedPtr<ISequencer> Sequencer = SequencerWeak.Pin())
	{
		Sequencer->GetSelectionChangedObjectGuids().Remove(SelectionChangedHandle);
		Sequencer->OnGlobalTimeChanged().Remove(GlobalTimeChangedHandle);
		Sequencer->OnCloseEvent().Remove(CloseHandle);
	}

	ClearActiveProviders();
}

bool FSequencerSelection::IsValid() const
{
	return SequencerWeak.IsValid();
}

TSharedPtr<ISequencer> FSequencerSelection::GetSequencer() const
{
	return SequencerWeak.Pin();
}

void FSequencerSelection::OnSelectionChangedObjectGuids(TArray<FGuid> InSelectedGuids)
{
	const TSharedPtr<ISequencer> Sequencer = SequencerWeak.Pin();
	if (!Sequencer.IsValid())
	{
		return;
	}

	SelectedBindings.Reset();

	if (const UMovieSceneSequence* const Sequence = Sequencer->GetFocusedMovieSceneSequence())
	{
		if (const FMovieSceneBindingReferences* const BindingReferences = Sequence->GetBindingReferences())
		{
			for (const FGuid& SelectedGuid : InSelectedGuids)
			{
				for (const FMovieSceneBindingReference& BindingReference : BindingReferences->GetReferences(SelectedGuid))
				{
					if (const UMovieSceneDoodleBinding* const DoodleBinding = Cast<UMovieSceneDoodleBinding>(BindingReference.CustomBinding))
					{
						SelectedBindings.AddUnique(DoodleBinding);
					}
				}
			}
		}
	}

	UpdateActiveProviders();
}

void FSequencerSelection::OnGlobalTimeChanged()
{
	if (!SelectedBindings.IsEmpty())
	{
		UpdateActiveProviders();
	}
}

void FSequencerSelection::OnObjectPropertyChanged(UObject* InObject, FPropertyChangedEvent& InPropertyChangedEvent)
{
	if (!InObject || SelectedBindings.IsEmpty())
	{
		return;
	}

	if (InObject->IsA<UDoodleSceneObject>() && InPropertyChangedEvent.GetMemberPropertyName() == UDoodleSceneObject::GetGlobalOpacityPropertyName())
	{
		UpdateActiveProviders();
	}
}

void FSequencerSelection::OnSequencerClosed(TSharedRef<ISequencer> InSequencer)
{
	SelectedBindings.Reset();
	ClearActiveProviders();
}

void FSequencerSelection::UpdateActiveProviders()
{
	TArray<TWeakInterfacePtr<const IDoodleSceneObjectProvider>> ActiveProviders;
	ActiveProviders.Reserve(SelectedBindings.Num());

	for (const TWeakObjectPtr<const UMovieSceneDoodleBinding>& BindingWeak : SelectedBindings)
	{
		// Only allow editing scenes that are visible
		const UMovieSceneDoodleBinding* const DoodleBinding = BindingWeak.Get();
		const UDoodleSceneObject* const SceneObject = DoodleBinding ? DoodleBinding->GetSceneObject() : nullptr;
		if (SceneObject && SceneObject->GetGlobalOpacity() > 0.f)
		{
			ActiveProviders.Add(DoodleBinding);
		}
	}

	UObject* const Scope = GetProviderScope();
	if (LastScopeWeak != Scope)
	{
		ClearActiveProviders();
	}

	// Replace the existing providers for the given scope with these new ones.
	FSceneProviderRegistry::Get().SetActiveProviders(Scope, ActiveProviders);
	LastScopeWeak = Scope;
}

void FSequencerSelection::ClearActiveProviders()
{
	if (UObject* const LastScope = LastScopeWeak.Get())
	{
		FSceneProviderRegistry::Get().SetActiveProviders(LastScope, {});
	}
	LastScopeWeak.Reset();
}

UObject* FSequencerSelection::GetProviderScope() const
{
	const TSharedPtr<ISequencer> Sequencer = SequencerWeak.Pin();
	UObject* const PlaybackContext = Sequencer.IsValid() ? Sequencer->GetPlaybackContext() : nullptr;
	return PlaybackContext ? PlaybackContext->GetWorld() : nullptr;
}

} // UE::Doodle
