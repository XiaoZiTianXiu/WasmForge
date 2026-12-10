// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Compilation/MovieSceneTemplateInterrogation.h"
#include "Evaluation/Blending/MovieSceneBlendingAccumulator.h"

void FMovieSceneInterrogationData::Finalize(const FMovieSceneContext& Context, UObject* BindingOverride)
{
	if (Accumulator.IsValid())
	{
		Accumulator->Interrogate(Context, *this, BindingOverride);
	}
}

FMovieSceneBlendingAccumulator& FMovieSceneInterrogationData::GetAccumulator()
{
	if (!Accumulator.IsValid())
	{
		Accumulator = MakeShared<FMovieSceneBlendingAccumulator>();
	}

	return *Accumulator;
}

FMovieSceneInterrogationKey FMovieSceneInterrogationKey::GetTransformInterrogationKey()
{
	static FMovieSceneAnimTypeID TypeID = FMovieSceneAnimTypeID::Unique();
	return TypeID;
}
