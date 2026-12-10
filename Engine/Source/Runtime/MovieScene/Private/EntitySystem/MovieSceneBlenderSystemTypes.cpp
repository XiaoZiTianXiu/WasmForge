// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EntitySystem/MovieSceneBlenderSystemTypes.h"
#include "EntitySystem/MovieSceneBlenderSystem.h"
#include "EntitySystem/MovieSceneEntitySystemLinker.h"

FMovieSceneBlenderSystemID FMovieSceneBlenderSystemID::Invalid;

TSubclassOf<UMovieSceneBlenderSystem> FMovieSceneBlendChannelID::GetSystemClass() const
{
	return UMovieSceneBlenderSystem::GetBlenderSystemClass(SystemID);
}

UMovieSceneBlenderSystem* FMovieSceneBlendChannelID::FindSystem(const UMovieSceneEntitySystemLinker* Linker) const
{
	TSubclassOf<UMovieSceneBlenderSystem> SystemClass = GetSystemClass();
	return CastChecked<UMovieSceneBlenderSystem>(Linker->FindSystem(SystemClass));
}

