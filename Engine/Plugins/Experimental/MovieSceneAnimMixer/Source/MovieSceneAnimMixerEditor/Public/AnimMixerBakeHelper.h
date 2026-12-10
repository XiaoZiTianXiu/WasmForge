// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimMixerBakeEvaluation.h"
#include "Framework/Commands/UIAction.h"
#include "Internationalization/Text.h"
#include "Templates/SubclassOf.h"

class FMenuBuilder;
class ISequencer;
class UAnimSequence;
class UAnimSeqExportOption;
class UMovieSceneAnimationMixerTrack;
class USkeletalMeshComponent;
class USkeleton;
class UMovieScene;
class UMovieSceneTrack;

namespace UE::Sequencer::AnimMixerBake
{

/**
 * Fills a UAnimSequence from mixer EvaluateRange results.
 * Filter defaults to empty (evaluates entire track); populate IncludeOnlySections for per-layer bake.
 * Respects all UAnimSeqExportOption settings (transforms, curves, interpolation, name filters, etc.).
 */
MOVIESCENEANIMMIXEREDITOR_API bool ExportMixerToAnimSequence(
	const TSharedPtr<ISequencer>& Sequencer,
	UAnimSequence* AnimSequence,
	UAnimSeqExportOption* ExportOptions,
	USkeletalMeshComponent* SkelMeshComp,
	UMovieSceneAnimationMixerTrack* MixerTrack,
	const UE::MovieScene::AnimMixerBakeEvaluation::FBakeFilter& Filter = {});

/**
 * The bake filter for the mixer layers FirstLayer to LastLayer, or for the whole track when both are INDEX_NONE,
 * matching the track and layer Bake menus.
 */
MOVIESCENEANIMMIXEREDITOR_API UE::MovieScene::AnimMixerBakeEvaluation::FBakeFilter MakeLayerBakeFilter(int32 FirstLayer, int32 LastLayer);

/**
 * Bake the mixer track, or its layers FirstLayer to LastLayer, into a new Control Rig layer without any UI, as picking
 * ControlRigAsset in the track's or layers' "Bake to Control Rig" menu does with the bake provider's default
 * options. The new layer goes right after LastLayer, or after the last layer for the whole track. The baked layers
 * are left as they are. Returns the new child track, or null with OutError set, leaving the track as it was.
 */
MOVIESCENEANIMMIXEREDITOR_API UMovieSceneTrack* BakeToControlRig(
	const TSharedPtr<ISequencer>& Sequencer,
	UMovieSceneAnimationMixerTrack* MixerTrack,
	int32 FirstLayer,
	int32 LastLayer,
	UObject* ControlRigAsset,
	FText* OutError = nullptr);

/**
 * Builds the full "Bake" menu section into MenuBuilder:
 *   - "{EntryLabelVerb} to Anim Sequence" entry (with asset creation dialog + notification)
 *   - "{EntryLabelVerb} to Control Rig" submenu (via IMovieSceneAnimMixerBakeProvider, if registered)
 *
 * Works for both whole-track and per-layer contexts. Callers provide:
 *   - Filter: empty for whole track, populated with priority range for layer(s)
 *   - EntryLabelVerb: prefix used in leaf entry labels (e.g. "Bake", "Bake Layer", "Bake Selected Layers")
 *   - ChildTrackFactory: creates a child track in the mixer (the provider passes the track class)
 *   - OnComplete: post-bake actions (muting source layers/tracks, etc.)
 *   - CanExecuteOverride (optional): controls enable/disable state of the leaf entries.
 *     Defaults to always-enabled.
 *   - DisabledTooltipOverride (optional): tooltip shown when CanExecuteOverride returns false.
 *     Empty falls back to the normal enabled tooltip.
 */
MOVIESCENEANIMMIXEREDITOR_API void BuildBakeMenuSection(
	FMenuBuilder& MenuBuilder,
	const TSharedPtr<ISequencer>& Sequencer,
	UMovieSceneAnimationMixerTrack* MixerTrack,
	USkeletalMeshComponent* SkelMeshComp,
	USkeleton* Skeleton,
	FGuid ObjectBinding,
	UObject* BoundObject,
	const UE::MovieScene::AnimMixerBakeEvaluation::FBakeFilter& Filter,
	TFunction<UMovieSceneTrack*(UMovieScene*, TSubclassOf<UMovieSceneTrack>)> ChildTrackFactory,
	TFunction<void(UMovieSceneTrack*, UObject*, bool)> OnComplete,
	const FText& EntryLabelVerb = FText::GetEmpty(),
	FCanExecuteAction CanExecuteOverride = FCanExecuteAction(),
	const FText& DisabledTooltipOverride = FText::GetEmpty());

} // namespace UE::Sequencer::AnimMixerBake
