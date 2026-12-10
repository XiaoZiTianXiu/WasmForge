// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MovieScene.h"
#include "MovieSceneSection.h"

namespace UE::MovieSceneTools::CurveHelpers
{
template <typename T>
concept CCurveValueTypeable = requires { typename T::CurveValueType; };

/** Shared implementation for evaluating a ChannelType. Useful helper for evaluating IBufferedCurveModel. */
template <CCurveValueTypeable ChannelType>
bool Evaluate(
	double InTime, double& OutValue, const ChannelType& Channel, const TWeakObjectPtr<UMovieSceneSection> WeakSection
	)
{
	if (UMovieSceneSection* Section = WeakSection.Get())
	{
		FFrameRate TickResolution = Section->GetTypedOuter<UMovieScene>()->GetTickResolution();

		using KeyType = typename ChannelType::CurveValueType;
		KeyType ThisValue = static_cast<KeyType>(0.0);
		if (Channel.Evaluate(InTime * TickResolution, ThisValue))
		{
			OutValue = ThisValue;
			return true;
		}
	}

	return false;
}
}
