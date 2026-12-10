// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ToolsetCore/ToolsetProvider.h"

#include "MovieSceneAnimMixerBakeExtensions.generated.h"

class UAnimSeqExportOption;
class UAnimSequence;
class UAsyncFunctionResultVoid;
class UMovieSceneAnimationMixerTrack;
class UMovieSceneTrack;

#define UE_API MOVIESCENEANIMMIXERSCRIPTING_API

/** Completes with the Control Rig track a bake created, once the editor has ticked and Sequencer shows it. */
UCLASS(MinimalAPI)
class UMovieSceneAnimMixerBakedTrackAsyncResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "Sequencer|AnimMixer")
	TObjectPtr<UMovieSceneTrack> Value;

	bool SetValue(TObjectPtr<UMovieSceneTrack> InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}
};

/**
 * Bakes what an animation mixer track, or a contiguous run of its layers, evaluates to, as the track's and layers'
 * Bake menus do but without dialogs. Pass FirstLayer and LastLayer as -1 to bake the whole track.
 *
 * The track's sequence must be the one focused in the active Sequencer, which evaluates the bake. The baked layers
 * are left as they are; deactivate them through LevelSequenceEditorSubsystem on their outliner nodes, as the menus
 * do after a bake.
 */
UCLASS()
class UMovieSceneAnimMixerBakeExtensions : public UBlueprintFunctionLibrary, public IToolsetProvider
{
	GENERATED_BODY()

public:

	/**
	 * Bake into an existing Anim Sequence, replacing its animation. ExportOptions sets the frame range and rate, what
	 * is recorded and how; null uses the defaults, the playback range at the display rate. The sequence's skeleton
	 * must be compatible with the bound mesh's.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API UAsyncFunctionResultVoid* BakeToAnimSequenceAsync(
		UMovieSceneAnimationMixerTrack* Track,
		UAnimSequence* AnimSequence,
		UAnimSeqExportOption* ExportOptions = nullptr,
		int32 FirstLayer = -1,
		int32 LastLayer = -1);

	/**
	 * Bake into a new Control Rig layer driven by ControlRig, a Control Rig asset or a native Control Rig class such
	 * as FKControlRig, using the default Bake to Control Rig options. The new layer goes right after LastLayer, or
	 * after the last layer for the whole track; the result is its child track.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API UMovieSceneAnimMixerBakedTrackAsyncResult* BakeToControlRigAsync(
		UMovieSceneAnimationMixerTrack* Track,
		UObject* ControlRig,
		int32 FirstLayer = -1,
		int32 LastLayer = -1);
};

#undef UE_API
