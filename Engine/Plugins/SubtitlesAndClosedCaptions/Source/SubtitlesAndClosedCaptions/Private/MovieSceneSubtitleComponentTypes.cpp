// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneSubtitleComponentTypes.h"

#include "EntitySystem/MovieSceneComponentRegistry.h"
#include "EntitySystem/MovieSceneEntityFactoryTemplates.h"
#include "EntitySystem/MovieSceneEntitySystemLinker.h"

bool FMovieSceneSubtitleComponentTypes::GMovieSceneSubtitlesComponentTypesDestroyed = false;
TUniquePtr<FMovieSceneSubtitleComponentTypes> FMovieSceneSubtitleComponentTypes::GMovieSceneSubtitlesComponentTypes;


FMovieSceneSubtitleComponentTypes* FMovieSceneSubtitleComponentTypes::Get()
{
	if (!GMovieSceneSubtitlesComponentTypes.IsValid())
	{
		check(!GMovieSceneSubtitlesComponentTypesDestroyed);
		GMovieSceneSubtitlesComponentTypes.Reset(new FMovieSceneSubtitleComponentTypes);
	}
	return GMovieSceneSubtitlesComponentTypes.Get();
}

void FMovieSceneSubtitleComponentTypes::Destroy()
{
	GMovieSceneSubtitlesComponentTypes.Reset();
	GMovieSceneSubtitlesComponentTypesDestroyed = true;
}

FMovieSceneSubtitleComponentTypes::FMovieSceneSubtitleComponentTypes()
{
	using namespace UE::MovieScene;
	FComponentRegistry* ComponentRegistry = UMovieSceneEntitySystemLinker::GetComponents();
	check(ComponentRegistry);
	
	ComponentRegistry->NewComponentType(&SubtitleData, TEXT("SubtitleData Component"));
}
