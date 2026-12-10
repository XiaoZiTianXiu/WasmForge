// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Sections/MovieSceneBaseCacheSection.h"
#include "MovieSceneChaosCacheSection.generated.h"

USTRUCT()
struct FMovieSceneChaosCacheParams : public FMovieSceneBaseCacheParams
{
	GENERATED_BODY()

	CHAOSCACHING_API FMovieSceneChaosCacheParams();
	virtual ~FMovieSceneChaosCacheParams() override = default;

	/** Gets the animation sequence length, not modified by play rate */
	CHAOSCACHING_API virtual float GetSequenceLength() const override;
	
	/** The animation this section plays */
	UPROPERTY(EditAnywhere, Category = "ChaosCache")
	TObjectPtr<class UChaosCacheCollection> CacheCollection;
};

/**
 * Movie scene section that control ChaosCache playback
 */
UCLASS(MinimalAPI)
class UMovieSceneChaosCacheSection : public UMovieSceneBaseCacheSection
{
	GENERATED_UCLASS_BODY()

public:

	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ShowOnlyInnerProperties))
	FMovieSceneChaosCacheParams Params;
};
