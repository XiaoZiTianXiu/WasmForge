// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ConstraintsUtils.h"

#include "GameFramework/Actor.h"
#include "ISequencer.h"
#include "LevelEditorViewport.h"
#include "MovieScene.h"
#include "MovieSceneSequence.h"
#include "Sequencer/EditModeAnimationUtil.h"

namespace UE::ControlRigEditor::ConstraintsUtils
{
UWorld* GetCurrentWorld()
{
	return GCurrentLevelEditingViewportClient ? GCurrentLevelEditingViewportClient->GetWorld() : nullptr;
}

TArray<AActor*> GetCurrentSelection()
{
	const UWorld* World = GetCurrentWorld();
	const ULevel* CurrentLevel = IsValid(World) ? World->GetCurrentLevel() : nullptr;
	if (!CurrentLevel)
	{
		static const TArray<AActor*> DummyArray;
		return DummyArray;
	}

	return ObjectPtrDecay(CurrentLevel->Actors).FilterByPredicate([](const AActor* Actor)
	{
		return IsValid(Actor) && Actor->IsSelected();
	});
}

TWeakPtr<ISequencer> GetSequencerChecked()
{
	const TWeakPtr<ISequencer> WeakSequencer = AnimationEditMode::GetSequencer();
	if (!WeakSequencer.IsValid() || !WeakSequencer.Pin()->GetFocusedMovieSceneSequence())
	{
		return nullptr;
	}

	const UMovieScene* MovieScene = WeakSequencer.Pin()->GetFocusedMovieSceneSequence()->GetMovieScene();
	if (!MovieScene)
	{
		return nullptr;
	}

	return WeakSequencer;
}
}
