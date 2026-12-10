// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "ToolsetCore/ToolsetProvider.h"

#include "MovieSceneStitchMixerExtensions.generated.h"

class UMovieSceneAnimationMixerTrack;
class UMovieSceneAnimMixerSectionAsyncResult;
class UPoseSearchDatabase;

/** Adds Stitch sections to the layers of an animation mixer track for scripting. */
UCLASS()
class UMovieSceneStitchMixerExtensions : public UBlueprintFunctionLibrary, public IToolsetProvider
{
	GENERATED_BODY()

public:

	/**
	 * Add a Stitch section to a layer starting at a display-rate frame, as the layer's Stitch Animation menu does: it
	 * stitches from Database, lasts three seconds and has a world-space Root Motion Settings decoration. LayerIndex
	 * identifies an existing layer without a child track, or equals the layer count to append one. Completes once the
	 * editor has ticked, so a Sequencer showing the track shows the section; without a running editor UI it completes
	 * immediately.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UMovieSceneAnimMixerSectionAsyncResult* AddStitchSectionAsync(
		UMovieSceneAnimationMixerTrack* Track,
		int32 LayerIndex,
		int32 StartFrame,
		UPoseSearchDatabase* Database);
};
