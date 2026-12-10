// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieScene/Wave/PropertyAnimatorWaveDoubleChannel.h"
#include "MovieScene.h"
#include "MovieSceneSection.h"
#include "PropertyAnimatorShared.h"

double FPropertyAnimatorWaveDoubleChannel::Evaluate(double InBaseSeconds, double InSeconds) const
{
	return Evaluate(Parameters, InSeconds);
}

bool FPropertyAnimatorWaveDoubleChannel::Evaluate(const UMovieSceneSection* InSection, FFrameTime InTime, double& OutValue) const
{
	if (ensure(InSection))
	{
		if (UMovieScene* MovieScene = InSection->GetTypedOuter<UMovieScene>())
		{
			const FFrameRate TickResolution = MovieScene->GetTickResolution();
			OutValue = Evaluate(Parameters, TickResolution.AsSeconds(InTime));
			return true;
		}
	}
	return false;
}

double FPropertyAnimatorWaveDoubleChannel::Evaluate(const FPropertyAnimatorWaveParameters& InParameters, double InSeconds)
{
	return InParameters.OffsetY + UE::PropertyAnimator::Wave::Wave(InSeconds
		, InParameters.Amplitude
		, InParameters.Frequency
		, InParameters.OffsetX
		, InParameters.WaveFunction);
}
