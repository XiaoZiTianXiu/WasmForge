// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Chaos/Sequencer/MovieSceneChaosCacheSection.h"
#include "Chaos/CacheCollection.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneChaosCacheSection)

FMovieSceneChaosCacheParams::FMovieSceneChaosCacheParams() : FMovieSceneBaseCacheParams()
{
	CacheCollection = nullptr;
}

float FMovieSceneChaosCacheParams::GetSequenceLength() const
{
	if(CacheCollection)
	{
		return CacheCollection->GetMaxDuration();
	}
	return 0.f;
}

UMovieSceneChaosCacheSection::UMovieSceneChaosCacheSection(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	ParamsPtr = &Params;
#if WITH_EDITOR
	InitializePlayRate();
#endif
}




