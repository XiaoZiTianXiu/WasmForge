// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Kismet/BlueprintFunctionLibrary.h"

#include "MovieSceneFadeTrackTests.generated.h"

class APlayerCameraManager;

UCLASS()
class UMovieSceneFadeTrackTestLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:

	UFUNCTION(BlueprintCallable, Category="Sequencer Tests")
	static float GetManualFadeAmount(APlayerCameraManager* PlayerCameraManager);
};

