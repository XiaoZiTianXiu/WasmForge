// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/FrameTime.h"

class UMovieScene;
class UMovieSceneSection;

struct PROPERTYANIMATOR_API FPropertyAnimatorMovieSceneUtils
{
	static FFrameTime GetBaseTime(const UMovieSceneSection& InSection, const UMovieScene& InMovieScene);

	static double GetBaseSeconds(const UMovieSceneSection& InSection);
};
