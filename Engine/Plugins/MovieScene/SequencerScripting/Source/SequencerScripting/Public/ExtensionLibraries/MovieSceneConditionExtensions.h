// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "ToolsetCore/ToolsetProvider.h"

#include "MovieSceneConditionExtensions.generated.h"

class UMovieSceneSection;
class UMovieSceneTrack;
class UMovieSceneCondition;

#define UE_API SEQUENCERSCRIPTING_API

/** Manages runtime evaluation conditions on movie scene sections, tracks, and track rows.
 * Conditions are returned as editable objects. Setters create a new instance and respect the editor's condition class restrictions.
 */
UCLASS()
class UMovieSceneConditionExtensions : public UBlueprintFunctionLibrary, public IToolsetProvider
{
	GENERATED_BODY()

public:

	// Get the condition on this section, or nullptr if none is set
	UFUNCTION(BlueprintPure, Category = "Sequencer|Section", meta=(ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API UMovieSceneCondition* GetSectionCondition(UMovieSceneSection* Section);

	// Set a condition on this section by creating a new instance of the given class.
	// Passing a null class clears the condition, like ClearSectionCondition.
	// Common condition classes:
	// - /Script/MovieSceneTracks.MovieScenePlatformCondition
	// - /Script/MovieSceneTracks.MovieSceneDirectorBlueprintCondition
	// - /Script/MovieScene.MovieSceneGroupCondition
	// Abstract, deprecated, superseded or editor-disallowed classes raise an error without changing the section.
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta=(ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void SetSectionCondition(UMovieSceneSection* Section, TSubclassOf<UMovieSceneCondition> ConditionClass);

	// Remove the condition from this section
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta=(ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void ClearSectionCondition(UMovieSceneSection* Section);

	// Get the track-level condition, or nullptr if none is set
	UFUNCTION(BlueprintPure, Category = "Sequencer|Track", meta=(ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API UMovieSceneCondition* GetTrackCondition(UMovieSceneTrack* Track);

	// Set a track-level condition by creating a new instance of the given class.
	// Passing a null class clears the condition, like ClearTrackCondition.
	// Common condition classes:
	// - /Script/MovieSceneTracks.MovieScenePlatformCondition
	// - /Script/MovieSceneTracks.MovieSceneDirectorBlueprintCondition
	// - /Script/MovieScene.MovieSceneGroupCondition
	// Abstract, deprecated, superseded or editor-disallowed classes raise an error without changing the track.
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Track", meta=(ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void SetTrackCondition(UMovieSceneTrack* Track, TSubclassOf<UMovieSceneCondition> ConditionClass);

	// Remove the track-level condition
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Track", meta=(ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void ClearTrackCondition(UMovieSceneTrack* Track);

	// Get the condition on a specific track row, or nullptr if none is set or the row has no metadata.
	UFUNCTION(BlueprintPure, Category = "Sequencer|Track", meta=(ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API UMovieSceneCondition* GetTrackRowCondition(UMovieSceneTrack* Track, int32 RowIndex);

	// Set a condition on a specific track row by creating a new instance of the given class.
	// Passing a null class clears the row condition, and creates the row metadata first when the row has none.
	// Common condition classes:
	// - /Script/MovieSceneTracks.MovieScenePlatformCondition
	// - /Script/MovieSceneTracks.MovieSceneDirectorBlueprintCondition
	// - /Script/MovieScene.MovieSceneGroupCondition
	// Abstract, deprecated, superseded or editor-disallowed classes raise an error without changing row metadata.
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Track", meta=(ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void SetTrackRowCondition(UMovieSceneTrack* Track, int32 RowIndex, TSubclassOf<UMovieSceneCondition> ConditionClass);

	// Remove the condition from a specific track row. A row without metadata is left unchanged.
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Track", meta=(ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void ClearTrackRowCondition(UMovieSceneTrack* Track, int32 RowIndex);
};

#undef UE_API
