// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Evaluation/Blending/MovieSceneAccumulatedBlendState.h"
#include "IMovieScenePlayer.h"

void FMovieSceneAccumulatedBlendState::Consolidate(TMap<FMovieSceneBlendingKey, FActuatorTokenStackPtr>& InOutBlendState, FMovieSceneEvaluationOperand InOperand, IMovieScenePlayer& Player)
{
	if (TokensToBlend.Num() == 0)
	{
		return;
	}

	if (InOperand.ObjectBindingID.IsValid())
	{
		for (TWeakObjectPtr<> WeakObj : Player.FindBoundObjects(InOperand))
		{
			if (UObject* Obj = WeakObj.Get())
			{
				for (TInlineValue<FTokenEntry, 128>& Token : TokensToBlend)
				{
					FMovieSceneBlendingKey Key = { Obj, Token->GetActuatorID() };

					Token->Consolidate(InOutBlendState.FindOrAdd(Key));
				}
			}
		}
	}
	else
	{
		// Explicit nullptr means root tracks
		Consolidate(InOutBlendState);
	}
}

void FMovieSceneAccumulatedBlendState::Consolidate(TMap<FMovieSceneBlendingKey, FActuatorTokenStackPtr>& InOutBlendState)
{
	for (TInlineValue<FTokenEntry, 128>& Token : TokensToBlend)
	{
		FMovieSceneBlendingKey Key = { nullptr, Token->GetActuatorID() };

		Token->Consolidate(InOutBlendState.FindOrAdd(Key));
	}
}
