// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMixerNodes/MovieSceneDeadBlendTransitionNode.h"
#include "AnimMixerDescReconcile.h"

#include "MovieScene.h"
#include "MovieSceneAnimInertialDeadBlendTransitionSection.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodes/UAFDeadBlendTransitionNode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneDeadBlendTransitionNode)

UE::UAF::FUAFAnimNodePtr FMovieSceneDeadBlendTransitionDesc::CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const
{
	using namespace UE::UAF;

	FUAFAnimNodePtr Source = Base.IsValid()
		? Base.Get<FUAFAnimNodeDesc>().CreateInstance(Context)
		: nullptr;
	FUAFAnimNodePtr Target = Layer.IsValid()
		? Layer.Get<FUAFAnimNodeDesc>().CreateInstance(Context)
		: nullptr;

	// With only one side, or no time to blend over, there is nothing to blend, and a dead blend node
	// built that way would contribute no pose at all.
	if (!Source || Duration <= 0.0f)
	{
		return Target ? Target : Source;
	}
	if (!Target)
	{
		return Source;
	}

	return MakeAnimNode<FUAFDeadBlendTransitionNode>(
		Context,
		MoveTemp(Source),
		MoveTemp(Target),
		Duration,
		BlendOption,
		EUAFTimedTransitionPhaseSync::None,
		ExtrapolationSettings);
}

bool FMovieSceneDeadBlendTransitionDesc::MixerShapeMatches(const FMovieSceneDeadBlendTransitionDesc& Other) const
{
	return Duration == Other.Duration
		&& BlendOption == Other.BlendOption
		&& ExtrapolationSettings.MinExtrapolationTime == Other.ExtrapolationSettings.MinExtrapolationTime
		&& ExtrapolationSettings.MaxExtrapolationTime == Other.ExtrapolationSettings.MaxExtrapolationTime
		&& ExtrapolationSettings.MaxTranslationVelocity == Other.ExtrapolationSettings.MaxTranslationVelocity
		&& ExtrapolationSettings.MaxRotationVelocity == Other.ExtrapolationSettings.MaxRotationVelocity
		&& ExtrapolationSettings.MaxScaleVelocity == Other.ExtrapolationSettings.MaxScaleVelocity;
}

namespace UE::MovieScene
{

FMovieSceneDeadBlendTransitionDesc MakeDeadBlendTransitionDesc(
	const UMovieSceneAnimInertialDeadBlendTransitionSection& Section)
{
	FMovieSceneDeadBlendTransitionDesc Desc;

	const TRange<FFrameNumber> Range = Section.GetRange();
	const UMovieScene* MovieScene = Section.GetTypedOuter<UMovieScene>();
	if (MovieScene && Range.HasLowerBound() && Range.HasUpperBound())
	{
		const FFrameNumber Span = Range.GetUpperBoundValue() - Range.GetLowerBoundValue();
		const FFrameRate TickResolution = MovieScene->GetTickResolution();
		Desc.Duration = static_cast<float>(Span.Value / TickResolution.AsDecimal());
	}

	Desc.BlendOption = Section.BlendMode;

	Desc.ExtrapolationSettings.MinExtrapolationTime = Section.ExtrapolationHalfLifeMin;
	Desc.ExtrapolationSettings.MaxExtrapolationTime = Section.ExtrapolationHalfLifeMax;
	Desc.ExtrapolationSettings.MaxTranslationVelocity = Section.MaximumTranslationVelocity;

	// Degrees at both ends, so this is carried across as authored.
	Desc.ExtrapolationSettings.MaxRotationVelocity = Section.MaximumRotationVelocity;
	Desc.ExtrapolationSettings.MaxScaleVelocity = Section.MaximumScaleVelocity;

	return Desc;
}

} // namespace UE::MovieScene

UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneDeadBlendTransitionDesc)
