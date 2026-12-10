// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "MovieSceneBindingProxy.h"
#include "Templates/SubclassOf.h"
#include "ToolsetCore/ToolsetProvider.h"

#include "MovieSceneMixedControlRigEditorLibrary.generated.h"

class UControlRig;
class ULevelSequence;
class UMovieSceneAnimationMixerTrack;
class UMovieSceneAnimMixerTrackAsyncResult;
class UMovieSceneTrack;

#define UE_API MOVIESCENEMIXEDCONTROLRIGEDITOR_API

/**
 * Scripting entry points for the MixedControlRig integration - workflows that need both
 * Animation Mixer and Control Rig in scope. This module is the only correct place to add
 * APIs that bridge those two, because Animation Mixer is experimental and production
 * ControlRigEditor cannot depend on it; this module already depends on both.
 */
UCLASS(MinimalAPI, meta=(ScriptName="MovieSceneMixedControlRigLibrary"))
class UMovieSceneMixedControlRigEditorLibrary : public UBlueprintFunctionLibrary, public IToolsetProvider
{
	GENERATED_BODY()
public:
	/**
	 * Create a Control Rig track as a child of an Animation Mixer track on a specific layer.
	 *
	 * Like ControlRigSequencerEditorLibrary.FindOrCreateControlRigTrack, except the new
	 * UMovieSceneControlRigParameterTrack is added as a child of MixerTrack on LayerIndex
	 * rather than as a peer track on the binding. This is the supported entry point for the
	 * additive-CR-inside-a-mixer-layer workflow (e.g. layered polish on top of mixer-layer
	 * locomotion, with a LayerWeight decoration controlling the CR's weight).
	 *
	 * Editor-oriented, but callable headless: it routes through ControlRigEditor code
	 * that consults Slate, the active Sequencer and the global edit-mode manager. All
	 * three are guarded there, so this does not assert in a commandlet - the track is
	 * created and returned either way, and only the interactive side effects (menu
	 * dismissal, change notification, section selection, edit-mode activation) are
	 * skipped. See UControlRigSequencerEditorLibrary::AddControlRigToBinding.
	 *
	 * Find-or-create: an existing CR child track is reused only when its class, layer and
	 * binding all match the request. Anything else is left alone and a new track is made.
	 * If a match exists but its layered/additive state differs from bIsLayeredControlRig,
	 * the call fails rather than returning a track that contradicts the request - existing
	 * tracks are never re-flagged in place.
	 *
	 * There is no UWorld parameter - nothing on this path needs one.
	 *
	 * @param LevelSequence  The LevelSequence the mixer track lives in. Must be the same
	 *                       sequence as InBinding.Sequence; a mismatch is rejected.
	 * @param ControlRigClass  The Control Rig class to create. Must be a UControlRig subclass.
	 * @param InBinding  The binding (actor or component) to add the CR under. MixerTrack
	 *                   must belong to this binding; a mismatch is rejected.
	 * @param MixerTrack  The Animation Mixer track to add the CR track underneath
	 * @param LayerIndex  Zero-based mixer layer index. Must name an existing layer, or
	 *                    equal the current layer count to append one; anything higher
	 *                    is rejected rather than expanding the layer array to fit. If
	 *                    the target layer already holds other content - animation
	 *                    sections, or a different child track - the call is rejected
	 *                    rather than displacing it; clear the layer or pick another.
	 * @param bIsLayeredControlRig  When true, the CR is additive over the underlying pose.
	 *                              A rig that can't support additive is rejected rather
	 *                              than silently downgraded.
	 * @return The matching existing track, or a newly created one, or nullptr on failure.
	 *         nullptr is a normal result and must be checked. An existing track matches
	 *         only if its class, layer and binding all match the request. Rejections made
	 *         here are logged, but this delegates to
	 *         UControlRigSequencerEditorLibrary::AddControlRigToBinding, which has silent
	 *         failure paths - so a nullptr with an empty log means it failed there.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Mixed Control Rig")
	static UE_API UMovieSceneTrack* FindOrCreateControlRigTrackInMixerLayer(
		ULevelSequence* LevelSequence,
		const UClass* ControlRigClass,
		const FMovieSceneBindingProxy& InBinding,
		UMovieSceneAnimationMixerTrack* MixerTrack,
		int32 LayerIndex,
		bool bIsLayeredControlRig = true);

	/**
	 * Add a Control Rig of ControlRigClass as the child track of an animation mixer layer, as the layer's Control Rig menu
	 * does: the rig, its track and section are set up by FindOrCreateControlRigTrackInMixerLayer, with the sequence and
	 * binding taken from Track. The child track occupies the whole layer, so LayerIndex identifies an empty layer or equals
	 * the layer count to append one. Completes once the editor has ticked, so a Sequencer showing the track shows the rig;
	 * without a running editor UI it completes immediately.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API UMovieSceneAnimMixerTrackAsyncResult* AddControlRigToLayerAsync(
		UMovieSceneAnimationMixerTrack* Track,
		int32 LayerIndex,
		TSubclassOf<UControlRig> ControlRigClass,
		bool bIsLayeredControlRig);
};

#undef UE_API
