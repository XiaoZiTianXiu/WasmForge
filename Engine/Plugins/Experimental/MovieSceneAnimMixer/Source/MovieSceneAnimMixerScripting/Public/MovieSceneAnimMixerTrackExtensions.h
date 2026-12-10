// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ToolsetCore/ToolsetProvider.h"

#include "MovieSceneAnimMixerTrackExtensions.generated.h"

class UAnimSequenceBase;
class UAsyncFunctionResultVoid;
class UControlRig;
class UMovieSceneAnimationMixerLayer;
class UMovieSceneAnimationMixerTrack;
class UMovieSceneAnimTransitionSectionBase;
class UMovieSceneSection;
class UMovieSceneTrack;
struct FFrameNumber;
struct FGuid;

#define UE_API MOVIESCENEANIMMIXERSCRIPTING_API

/** Completes with the section a call added, once the editor has ticked and Sequencer shows it. */
UCLASS(MinimalAPI)
class UMovieSceneAnimMixerSectionAsyncResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "Sequencer|AnimMixer")
	TObjectPtr<UMovieSceneSection> Value;

	bool SetValue(TObjectPtr<UMovieSceneSection> InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}
};

/** Completes with the child track a call added to a layer, once the editor has ticked and Sequencer shows it. */
UCLASS(MinimalAPI)
class UMovieSceneAnimMixerTrackAsyncResult : public UAsyncFunctionResult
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
 * Function library containing methods that extend UMovieSceneAnimationMixerTrack for scripting.
 *
 * To move a section to another layer, set its row index (MovieSceneSectionExtensions.SetSectionRowIndex): the
 * mixer track keeps its layers and transitions consistent. Layer mute, solo, deactivation, lock and expansion are
 * outliner state, set through LevelSequenceEditorSubsystem on the layer's outliner node.
 *
 * The *Async functions change the track straight away and complete once the editor has ticked, so a Sequencer
 * showing the track has rebuilt its outliner by then. Without a running editor UI they complete immediately.
 *
 * Each kind of item a layer holds is added by its own function, set up the way the layer's add menu sets it up. The
 * plugin that owns an item type provides its function: AddSkeletalAnimationSectionAsync and AddChildMixerTrackAsync here,
 * MovieSceneAnimMixerTargetExtensions.AddBusSectionAsync for bus sections, and functions in the Stitch, Generated
 * Animation and Control Rig plugins for theirs.
 */
UCLASS()
class UMovieSceneAnimMixerTrackExtensions : public UBlueprintFunctionLibrary, public IToolsetProvider
{
	GENERATED_BODY()

public:

	// Get all layers in this mixer track
	UFUNCTION(BlueprintPure, Category = "Sequencer|AnimMixer", meta=(ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API TArray<UMovieSceneAnimationMixerLayer*> GetLayers(UMovieSceneAnimationMixerTrack* Track);

	// Get the number of layers in this mixer track
	UFUNCTION(BlueprintPure, Category = "Sequencer|AnimMixer", meta=(ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API int32 GetLayerCount(UMovieSceneAnimationMixerTrack* Track);

	// Add a new empty layer at the end
	UFUNCTION(BlueprintCallable, Category = "Sequencer|AnimMixer", meta=(ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API UMovieSceneAnimationMixerLayer* AddLayer(UMovieSceneAnimationMixerTrack* Track);

	// Insert an empty layer, shifting existing layers down. An index above the layer count appends;
	// a negative index is rejected without changing the track.
	UFUNCTION(BlueprintCallable, Category = "Sequencer|AnimMixer", meta=(ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API UMovieSceneAnimationMixerLayer* InsertLayer(UMovieSceneAnimationMixerTrack* Track, int32 Index);

	/**
	 * Remove a layer and everything on it: its animation sections, the transitions between them and any child track.
	 * Layers above it move down one index. An index outside the existing layers is rejected without changes.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void RemoveLayer(UMovieSceneAnimationMixerTrack* Track, int32 LayerIndex);

	/**
	 * Move the layer at FromIndex to ToIndex with everything on it, shifting the layers in between, as dragging a
	 * layer in the Sequencer outliner does. Row names, conditions, mute and solo follow the layer.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API UAsyncFunctionResultVoid* MoveLayerAsync(UMovieSceneAnimationMixerTrack* Track, int32 FromIndex, int32 ToIndex);

	/**
	 * Add a skeletal animation section to a layer starting at a display-rate frame, as the layer's Animation menu does:
	 * the section plays the animation once. LayerIndex identifies an existing layer without a child track, or equals the
	 * layer count to append one. The section is created at its final position, so transitions are computed only against
	 * the sections it overlaps there. Other kinds of animation have their own add functions, such as
	 * MovieSceneStitchMixerExtensions.AddStitchSectionAsync and AnimGenOfflineMixerExtensions.AddGeneratedAnimationSectionAsync.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API UMovieSceneAnimMixerSectionAsyncResult* AddSkeletalAnimationSectionAsync(
		UMovieSceneAnimationMixerTrack* Track,
		int32 LayerIndex,
		int32 StartFrame,
		UAnimSequenceBase* AnimSequence);

	/**
	 * Add an empty animation mixer track as the child track of a layer, as the layer's add menu does. The child track
	 * occupies the whole layer, so LayerIndex identifies an empty layer or equals the layer count to append one.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API UMovieSceneAnimMixerTrackAsyncResult* AddChildMixerTrackAsync(UMovieSceneAnimationMixerTrack* Track, int32 LayerIndex);

	// Get all transition sections that reference the given section as either "from" or "to"
	UFUNCTION(BlueprintPure, Category = "Sequencer|AnimMixer", meta=(ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API TArray<UMovieSceneAnimTransitionSectionBase*> GetTransitionsForSection(UMovieSceneAnimationMixerTrack* Track, UMovieSceneSection* Section);

	// Get the transition between two specific sections, or nullptr if none exists
	UFUNCTION(BlueprintPure, Category = "Sequencer|AnimMixer", meta=(ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API UMovieSceneAnimTransitionSectionBase* GetTransitionBetween(UMovieSceneAnimationMixerTrack* Track, UMovieSceneSection* FromSection, UMovieSceneSection* ToSection);

};

#undef UE_API
