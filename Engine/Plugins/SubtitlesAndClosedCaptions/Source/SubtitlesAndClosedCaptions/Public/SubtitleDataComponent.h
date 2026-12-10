// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EntitySystem/MovieSceneEntityIDs.h"
#include "MovieSceneFwd.h"
#include "UObject/ObjectPtr.h"

#include "SubtitleDataComponent.generated.h"

class UMovieSceneSubtitleSection;

/** Component data for subtitles tracks */
USTRUCT()
struct FSubtitleDataComponent
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<const UMovieSceneSubtitleSection> SubtitleSection;

	EMovieScenePlayerStatus::Type LastSequenceInstanceStatus = EMovieScenePlayerStatus::Type::Stopped;
};
