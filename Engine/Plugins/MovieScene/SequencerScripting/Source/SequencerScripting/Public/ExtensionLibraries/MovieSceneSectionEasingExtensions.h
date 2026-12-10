// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "ToolsetCore/ToolsetProvider.h"

#include "MovieSceneSectionEasingExtensions.generated.h"

class UMovieSceneSection;

#define UE_API SEQUENCERSCRIPTING_API

// Function library containing easing methods that should be hoisted onto UMovieSceneSections for scripting
UCLASS()
class UMovieSceneSectionEasingExtensions : public UBlueprintFunctionLibrary, public IToolsetProvider
{
	GENERATED_BODY()

public:

	// Get the effective ease-in duration in tick-resolution frames (not display-rate frames), considering manual override
	UFUNCTION(BlueprintPure, Category = "Sequencer|Section", meta=(ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API int32 GetEaseInDuration(UMovieSceneSection* Section);

	// Get the effective ease-out duration in tick-resolution frames (not display-rate frames), considering manual override
	UFUNCTION(BlueprintPure, Category = "Sequencer|Section", meta=(ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API int32 GetEaseOutDuration(UMovieSceneSection* Section);

	// Set manual ease-in duration in tick-resolution frames (not display-rate frames), enabling the manual override
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta=(ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void SetEaseInDuration(UMovieSceneSection* Section, int32 InDuration);

	// Set manual ease-out duration in tick-resolution frames (not display-rate frames), enabling the manual override
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta=(ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void SetEaseOutDuration(UMovieSceneSection* Section, int32 InDuration);
};

#undef UE_API
