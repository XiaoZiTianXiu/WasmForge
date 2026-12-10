// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMixerRootTransformMode.h"

#include "AnimationMixerTrackEditMode.h"
#include "ISequencer.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "MovieSceneSection.h"
#include "Systems/MovieSceneRootMotionSystem.h"

namespace UE::Sequencer::AnimMixerRootMotion
{
	void SetRootTransformMode(UMovieSceneRootMotionSettingsDecoration& Decoration, EMovieSceneRootMotionTransformMode Mode)
	{
		// Invalidated before Modify() so listeners see the dirty flag.
		Decoration.InvalidateDecorationChannelProxy();
		Decoration.Modify();
		Decoration.TransformMode.SetDefault((uint8)Mode);
	}

	void MoveRoot(
		const TSharedPtr<ISequencer>& Sequencer,
		UMovieSceneSection& Section,
		UMovieSceneRootMotionSettingsDecoration& Decoration,
		FFrameNumber KeyTime,
		const FVector& WorldTranslation)
	{
		// One step of the gizmo drag, then what letting go of it does (see UAnimationMixerTrackEditMode::ApplyRootDrag
		// and EndDragInternal), with the drag's auto-key setting.
		FOffsetDragState DragState;
		DragState.SnapshotFromDecoration(&Decoration, FFrameTime(KeyTime));
		UAnimationMixerTrackEditMode::ApplyOffsetDragStep(Sequencer, &Section, &Decoration, KeyTime, DragState, WorldTranslation,
			FRotator::ZeroRotator, /*bShouldAutoKey*/ true);
		UAnimationMixerTrackEditMode::SettleOffsetKeys(Sequencer, &Section, &Decoration, KeyTime, /*bShouldAutoKey*/ true);
	}
}
