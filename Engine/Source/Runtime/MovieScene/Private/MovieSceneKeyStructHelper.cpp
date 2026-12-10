// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneKeyStructHelper.h"


void FMovieSceneKeyStructHelper::Add(FMovieSceneChannelValueHelper&& InHelper)
{
	if (!UnifiedKeyTime.IsSet() && InHelper->KeyHandleAndTime.IsSet())
	{
		UnifiedKeyTime = InHelper->KeyHandleAndTime.GetValue().Get<1>();
	}

	Helpers.Add(MoveTemp(InHelper));
}

void FMovieSceneKeyStructHelper::SetStartingValues()
{
	if (UnifiedKeyTime.IsSet())
	{
		for (FMovieSceneChannelValueHelper& Helper : Helpers)
		{
			Helper->SetUserValueFromTime(UnifiedKeyTime.GetValue());
		}
	}
}

TOptional<FFrameNumber> FMovieSceneKeyStructHelper::GetUnifiedKeyTime() const
{
	return UnifiedKeyTime;
}

void FMovieSceneKeyStructHelper::Apply(FFrameNumber InUnifiedTime)
{
	for (FMovieSceneChannelValueHelper& Helper : Helpers)
	{
		Helper->SetKeyFromUserValue(InUnifiedTime);
	}
}