// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Decorations/MovieSceneScalingAnchors.h"
#include "Decorations/IMovieSceneSectionDecoration.h"
#include "Decorations/IMovieSceneLifetimeDecoration.h"
#include "UObject/Interface.h"
#include "MovieSceneSectionAnchorsDecoration.generated.h"


UCLASS(MinimalAPI)
class UMovieSceneSectionAnchorsDecoration
	: public UObject
	, public IMovieSceneSectionDecoration
	, public IMovieSceneLifetimeDecoration
	, public IMovieSceneScalingDriver
{
public:

	GENERATED_BODY()

	UPROPERTY()
	FGuid StartAnchor;

private:

	virtual void OnReconstruct(UMovieScene* MovieScene) override;
	virtual void OnDestroy(UMovieScene* MovieScene) override;

	virtual void PopulateInitialAnchors(TMap<FGuid, FMovieSceneScalingAnchor>& OutAnchors) override;
	virtual void PopulateAnchors(TMap<FGuid, FMovieSceneScalingAnchor>& OutAnchors) override;

	virtual void PostEditImport() override;
};