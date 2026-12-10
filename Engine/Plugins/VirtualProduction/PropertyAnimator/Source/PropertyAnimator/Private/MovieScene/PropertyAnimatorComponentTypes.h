// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EntitySystem/MovieSceneEntityIDs.h"
#include "MovieScene/Easing/PropertyAnimatorEasingParameters.h"
#include "MovieScene/Wave/PropertyAnimatorWaveParameters.h"

class UMovieSceneSection;

struct FPropertyAnimatorComponentTypes
{
	static FPropertyAnimatorComponentTypes* Get();

	static void Destroy();

	UE::MovieScene::TComponentTypeID<FPropertyAnimatorWaveParameters> WaveParameters;

	UE::MovieScene::TComponentTypeID<FPropertyAnimatorEasingParameters> EasingParameters;

private:
	FPropertyAnimatorComponentTypes();
};
