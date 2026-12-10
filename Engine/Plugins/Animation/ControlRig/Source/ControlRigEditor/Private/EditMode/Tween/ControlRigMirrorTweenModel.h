// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Channels/MovieSceneFloatChannel.h"
#include "Containers/Array.h"
#include "Curves/KeyHandle.h"
#include "Math/Models/TweenModel.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtr.h"

class UMovieSceneControlRigParameterSection;

namespace UE::ControlRigEditor
{

/** The id FControlRigMirrorTweenModel is registered under in TweeningUtilsEditor's FTweenModelRegistry. */
inline FName GetBlendToMirrorTweenModelId()
{
	return FName("ControlRigBlendToMirror");
}

/**
 * Blends Control Rig controls toward the pose they would have if they were mirrored.
 *
 * Target selection follows the usual Control Rig tween priority:
 *	1. If keys are selected, those keys are blended (Curve Editor selection first, Sequencer selection second).
 *	2. Otherwise the selected controls are blended at the current scrub time, adding a key where a channel has none.
 *
 * The selection is what moves, and it reads from its (usually unselected) mirror counterpart, which is left untouched.
 * Select one arm and the slider takes that arm to the mirror of the other one. Select both halves of a pair and the
 * mirror swaps them - it reads every value from one pre-paste snapshot - so the slider cross-fades the pair, passing
 * through the average at half strength and ending with the two poses exchanged.
 *
 * Mirroring is cross-control - a control reads its counterpart through the mirror table's matched-pair axis factors,
 * in local space, with space switching and additive rigs to account for - so unlike the "simple" tweens it cannot be
 * expressed as a TweenRange function. Instead the mirror is computed exactly once, when the drag starts, by running
 * the shipped mirror over the very same key set (FControlRigPoseController::MirrorControlsOnKeys). The keys it wrote
 * are captured, the pre-drag state is put back, and every later slider update just interpolates between the two
 * snapshots. Full slider is therefore identical to pressing "Mirror Selected Controls" - tangents included - while
 * the drag itself costs no rig evaluation at all.
 *
 * Only float channels take part: those are the transform channels mirroring is defined for. Controls with no float
 * channels are dropped from the key set, so the mirror never touches a bool / integer channel we could not blend.
 *
 * The rigs and the sequencer are resolved from the active Control Rig edit mode when the drag starts rather than
 * injected, so the Level Sequence curve editor's toolbar - which has no Control Rig context to hand in - can list this
 * model too. With no edit mode active there is nothing to mirror and the slider does nothing.
 */
class FControlRigMirrorTweenModel : public TweeningUtilsEditor::FTweenModel, public FNoncopyable
{
public:

	FControlRigMirrorTweenModel() = default;

	//~ Begin FTweenModel Interface
	virtual void StartBlendOperation() override;
	virtual void StopBlendOperation() override;
	virtual void BlendValues(float InNormalizedValue) override;
	//~ End FTweenModel Interface

	/** @return Whether StartBlendOperation found a mirror target to blend */
	bool HasBlendTarget() const;

private:

	/** One key that interpolates between the state the drag found it in and the state the mirror gave it. */
	struct FBlendedKey
	{
		/** Owned by one of AffectedSections, which is validated before every use. */
		FMovieSceneFloatChannel* Channel = nullptr;
		FKeyHandle Handle = FKeyHandle::Invalid();
		/** Value and tangents before the mirror ran. Every update blends from here, so the slider stays idempotent. */
		FMovieSceneFloatValue Base;
		/** Value and tangents the mirror wrote. Rotations are pre-unwound toward Base so the blend takes the short way round. */
		FMovieSceneFloatValue Mirrored;
	};

	/** Sections owning the blended keys. Marked as changed on every update so Sequencer re-evaluates during the drag. */
	TArray<TWeakObjectPtr<UMovieSceneControlRigParameterSection>> AffectedSections;
	/** The distinct channels the blended keys live on, so tangents are auto-recomputed once per channel per update. */
	TArray<FMovieSceneFloatChannel*> AffectedChannels;
	/** The keys to blend and the two states they blend between. Built in StartBlendOperation. */
	TArray<FBlendedKey> BlendedKeys;

	void ResetBlendState();
};

} // namespace UE::ControlRigEditor
