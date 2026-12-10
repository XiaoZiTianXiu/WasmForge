// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/MovieSceneFadeTrackTests.h"

#include "Camera/PlayerCameraManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneFadeTrackTests)

float UMovieSceneFadeTrackTestLibrary::GetManualFadeAmount(APlayerCameraManager* PlayerCameraManager)
{
	return PlayerCameraManager ? PlayerCameraManager->FadeAmount : 0.f;
}

