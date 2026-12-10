// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AlphaBlend.h"
#include "AnimMixerNodes/MovieSceneAnimMixerOpNode.h"
#include "CoreTypes.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimOps/UAFExtrapolateTowardsPoseAnimOp.h"

#include "MovieSceneDeadBlendTransitionNode.generated.h"

class UMovieSceneAnimInertialDeadBlendTransitionSection;

/**
 * A dead blend between the two sections a transition spans.
 *
 * Unlike a crossfade, the outgoing side stops being evaluated after the first two frames and is
 * extrapolated forward from two recorded snapshots instead. That makes it stateful: it captures the
 * outgoing pose and its velocity as the transition begins, so its result depends on having been
 * updated from the start of the blend rather than only on the time being evaluated.
 *
 * Carries its own duration rather than reading a weight from the mixer, because the blend is driven
 * by how long it has been running.
 */
USTRUCT(meta=(Hidden))
struct FMovieSceneDeadBlendTransitionDesc : public FMovieSceneAnimMixerCombineDesc
{
	GENERATED_BODY()

	/** How long the blend lasts, in seconds. A duration of zero leaves only the incoming side. */
	float Duration = 0.0f;

	EAlphaBlendOption BlendOption = EAlphaBlendOption::HermiteCubic;

	UE::UAF::FUAFExtrapolateTowardsSettings ExtrapolationSettings;

	/**
	 * The node takes its duration, curve and extrapolation limits in its constructor, so a change to
	 * any of them has to rebuild it. A new duration restarts the blend, which is what editing the
	 * transition while it plays would be expected to do.
	 */
	MOVIESCENEANIMMIXER_API bool MixerShapeMatches(const FMovieSceneDeadBlendTransitionDesc& Other) const;

	//~ Begin FUAFAnimNodeDesc interface
	MOVIESCENEANIMMIXER_API virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;
	//~ End FUAFAnimNodeDesc interface
};

namespace UE::MovieScene
{

/**
 * Fills in a dead blend description from the section that authored the transition.
 *
 * The section states its extrapolation limits as half-lives while the operation takes decay times
 * directly, so the two ends of that range are carried across and the average is left to be derived
 * from the poses. A custom blend curve is not carried across, as the operation selects its curve
 * from the blend option alone.
 */
MOVIESCENEANIMMIXER_API FMovieSceneDeadBlendTransitionDesc MakeDeadBlendTransitionDesc(
	const UMovieSceneAnimInertialDeadBlendTransitionSection& Section);

} // namespace UE::MovieScene
