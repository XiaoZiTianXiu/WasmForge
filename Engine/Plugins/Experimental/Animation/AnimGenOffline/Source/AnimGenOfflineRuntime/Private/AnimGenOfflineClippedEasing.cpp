// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineClippedEasing.h"
#include "MovieSceneSection.h"
#include "MovieSceneTimeHelpers.h"
#include "UObject/UObjectGlobals.h"

float UAnimGenOfflineClippedEasing::Evaluate(float Interp) const
{
	const float ShiftedInterp = Interp + InterpolationOffset;
	if (ShiftedInterp < 0.0f)
	{
		return 0.0f;
	}
	if (ShiftedInterp > 1.0f)
	{
		return 1.0f;
	}
	return Source.GetObject() ? IMovieSceneEasingFunction::EvaluateWith(Source, ShiftedInterp) : ShiftedInterp;
}

TScriptInterface<IMovieSceneEasingFunction> UAnimGenOfflineClippedEasing::MakeShifted(UObject* Outer,
	const TScriptInterface<IMovieSceneEasingFunction>& OriginalFunction, float Offset)
{
	if (!OriginalFunction.GetObject() || Offset == 0.0f)
	{
		return OriginalFunction;
	}
	TScriptInterface<IMovieSceneEasingFunction> UnwrappedSource = OriginalFunction;
	while (const UAnimGenOfflineClippedEasing* Existing = Cast<UAnimGenOfflineClippedEasing>(UnwrappedSource.GetObject()))
	{
		Offset += Existing->InterpolationOffset;
		UnwrappedSource = Existing->Source;
	}
	UAnimGenOfflineClippedEasing* Shifted = NewObject<UAnimGenOfflineClippedEasing>(Outer);
	Shifted->Source = UnwrappedSource;
	Shifted->InterpolationOffset = Offset;
	return TScriptInterface<IMovieSceneEasingFunction>(Shifted);
}

void UAnimGenOfflineClippedEasing::ApplyToSection(UMovieSceneSection& Section,
	const TRange<FFrameNumber>& OriginalRange, const FMovieSceneEasingSettings& OriginalSettings)
{
	Section.Modify();
	Section.Easing = OriginalSettings;
	Section.Easing.bManualEaseIn = true;
	Section.Easing.bManualEaseOut = true;
	Section.Easing.ManualEaseInDuration = OriginalRange.HasLowerBound() ? OriginalSettings.GetEaseInDuration() : 0;
	Section.Easing.ManualEaseOutDuration = OriginalRange.HasUpperBound() ? OriginalSettings.GetEaseOutDuration() : 0;
	if (OriginalRange.HasLowerBound() && Section.HasStartFrame() && Section.Easing.ManualEaseInDuration > 0)
	{
		const int64 StartDelta = static_cast<int64>(Section.GetInclusiveStartFrame().Value) -
			UE::MovieScene::DiscreteInclusiveLower(OriginalRange).Value;
		Section.Easing.EaseIn = MakeShifted(&Section, OriginalSettings.EaseIn,
			static_cast<float>(StartDelta) / Section.Easing.ManualEaseInDuration);
	}
	if (OriginalRange.HasUpperBound() && Section.HasEndFrame() && Section.Easing.ManualEaseOutDuration > 0)
	{
		const int64 EndDelta = static_cast<int64>(Section.GetExclusiveEndFrame().Value) -
			UE::MovieScene::DiscreteExclusiveUpper(OriginalRange).Value;
		Section.Easing.EaseOut = MakeShifted(&Section, OriginalSettings.EaseOut,
			static_cast<float>(EndDelta) / Section.Easing.ManualEaseOutDuration);
	}
}
