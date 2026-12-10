// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "ToolsetCore/ToolsetProvider.h"

#include "MovieSceneVectorTrackExtensions.generated.h"

class UMovieSceneDoubleVectorTrack;
class UMovieSceneFloatVectorTrack;

#define UE_API SEQUENCERSCRIPTING_API

/**
 * Function library containing methods that should be hoisted onto UMovieSceneFloatVectorTrack for scripting.
 * A float vector track created from script has no channel count; set it before adding a section.
 * Null inputs and inaccessible assets raise script errors.
 */
UCLASS()
class UMovieSceneFloatVectorTrackExtensions : public UBlueprintFunctionLibrary, public IToolsetProvider
{
	GENERATED_BODY()

public:

	/**
	 * Set the number of channels used for this track
	 *
	 * @param Track        The track to set
	 * @param InNumChannelsUsed The number of channels to use for this track: 2, 3 or 4
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Track", meta = (ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void SetNumChannelsUsed(UMovieSceneFloatVectorTrack* Track, int32 InNumChannelsUsed);

	/**
	 * Get the number of channels used for this track
	 *
	 * @param Track        The track to query for the number of channels used
	 * @return The number of channels used for this track
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Track", meta = (ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API int32 GetNumChannelsUsed(UMovieSceneFloatVectorTrack* Track);
};

/**
 * Function library containing methods that should be hoisted onto UMovieSceneDoubleVectorTrack for scripting.
 * A double vector track created from script has no channel count; set it before adding a section.
 * Null inputs and inaccessible assets raise script errors.
 */
UCLASS()
class UMovieSceneDoubleVectorTrackExtensions : public UBlueprintFunctionLibrary, public IToolsetProvider
{
	GENERATED_BODY()

public:

	/**
	 * Set the number of channels used for this track
	 *
	 * @param Track        The track to set
	 * @param InNumChannelsUsed The number of channels to use for this track: 2, 3 or 4
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Track", meta = (ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void SetNumChannelsUsed(UMovieSceneDoubleVectorTrack* Track, int32 InNumChannelsUsed);

	/**
	 * Get the number of channels used for this track
	 *
	 * @param Track        The track to query for the number of channels used
	 * @return The number of channels used for this track
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Track", meta = (ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API int32 GetNumChannelsUsed(UMovieSceneDoubleVectorTrack* Track);
};

#undef UE_API

