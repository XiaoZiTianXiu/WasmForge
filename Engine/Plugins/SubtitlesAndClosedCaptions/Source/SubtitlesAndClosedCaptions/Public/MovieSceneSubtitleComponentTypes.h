// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EntitySystem/MovieSceneEntityIDs.h"
#include "MovieSceneFwd.h"
#include "SubtitleDataComponent.h"

struct FSubtitleDataComponent;

class UMovieSceneSection;

// Component data present on all Subtitle entities
struct FMovieSceneSubtitleComponentTypes
{
	UE::MovieScene::TComponentTypeID<FSubtitleDataComponent> SubtitleData;

	SUBTITLESANDCLOSEDCAPTIONS_API static FMovieSceneSubtitleComponentTypes* Get();
	static void Destroy();

private:
	FMovieSceneSubtitleComponentTypes();

	static bool GMovieSceneSubtitlesComponentTypesDestroyed;
	static TUniquePtr<FMovieSceneSubtitleComponentTypes> GMovieSceneSubtitlesComponentTypes;
};
