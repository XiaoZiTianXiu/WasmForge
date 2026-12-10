// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Math/MathFwd.h"
#include "Misc/FrameNumber.h"
#include "Templates/SharedPointerFwd.h"

class ISequencer;
class UMovieSceneRootMotionSettingsDecoration;
class UMovieSceneSection;
enum class EMovieSceneRootMotionTransformMode : uint8;

namespace UE::Sequencer::AnimMixerRootMotion
{
	// Set the decoration's Root Transform Mode and mark its channel proxy for rebuilding, since the mode decides which
	// channels the decoration shows. The caller owns the transaction and notifies Sequencer of the structure change.
	MOVIESCENEANIMMIXEREDITOR_API void SetRootTransformMode(UMovieSceneRootMotionSettingsDecoration& Decoration, EMovieSceneRootMotionTransformMode Mode);

	// Move Section's root at KeyTime by a world-space translation, as dragging its root control gizmo in the viewport and
	// letting go does: set Decoration's location offset at KeyTime, keying a channel that already has keys and setting the
	// default of one that has none, and settle the keys so the root stays where the move left it. A decoration in the
	// Asset Root Transform Mode, which ignores the offset, is switched to Offset, as the drag does. Sequencer evaluates the
	// section and must have its sequence focused. The caller owns the transaction and notifies Sequencer of the change.
	MOVIESCENEANIMMIXEREDITOR_API void MoveRoot(
		const TSharedPtr<ISequencer>& Sequencer,
		UMovieSceneSection& Section,
		UMovieSceneRootMotionSettingsDecoration& Decoration,
		FFrameNumber KeyTime,
		const FVector& WorldTranslation);
}
