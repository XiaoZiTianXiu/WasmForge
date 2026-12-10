// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Channels/MovieSceneTimeWarpChannel.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneTimeWarpChannel)

void Dilate(FMovieSceneTimeWarpChannel* InChannel, FFrameNumber Origin, double DilationFactor)
{
	if (InChannel->Domain == UE::MovieScene::ETimeWarpChannelDomain::PlayRate)
	{
		// Inverse dilate the values if we are in the play-rate domain
		for (FMovieSceneDoubleValue& Value : InChannel->GetData().GetValues())
		{
			Value.Value /= DilationFactor;
		}
	}

	// The default implementation dilates the keytimes
	Dilate(static_cast<FMovieSceneDoubleChannel*>(InChannel), Origin, DilationFactor);
}
