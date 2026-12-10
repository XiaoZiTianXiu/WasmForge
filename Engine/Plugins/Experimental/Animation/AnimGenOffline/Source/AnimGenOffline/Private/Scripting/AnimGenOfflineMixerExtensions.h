// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "Templates/SubclassOf.h"
#include "ToolsetCore/ToolsetProvider.h"

#include "AnimGenOfflineMixerExtensions.generated.h"

class UAnimGenOfflinePoseGenerator;
class UMovieSceneAnimationMixerTrack;
class UMovieSceneAnimMixerSectionAsyncResult;

/** Adds Generated Animation sections to the layers of an animation mixer track for scripting. */
UCLASS()
class UAnimGenOfflineMixerExtensions : public UBlueprintFunctionLibrary, public IToolsetProvider
{
	GENERATED_BODY()

public:

	/**
	 * Add a Generated Animation section to a layer starting at a display-rate frame, as the layer's add menu does: it
	 * lasts five seconds and has a pose generator of PoseGeneratorClass, or the default pose generator when
	 * PoseGeneratorClass is None. LayerIndex identifies an existing layer without a child track, or equals the layer
	 * count to append one. Completes once the editor has ticked, so a Sequencer showing the track shows the section;
	 * without a running editor UI it completes immediately.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UMovieSceneAnimMixerSectionAsyncResult* AddGeneratedAnimationSectionAsync(
		UMovieSceneAnimationMixerTrack* Track,
		int32 LayerIndex,
		int32 StartFrame,
		TSubclassOf<UAnimGenOfflinePoseGenerator> PoseGeneratorClass = nullptr);
};
