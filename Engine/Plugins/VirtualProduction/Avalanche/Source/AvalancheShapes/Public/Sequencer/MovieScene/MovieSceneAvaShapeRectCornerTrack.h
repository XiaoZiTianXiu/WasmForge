// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Compilation/IMovieSceneTrackTemplateProducer.h"
#include "Tracks/MovieScenePropertyTrack.h"
#include "MovieSceneAvaShapeRectCornerTrack.generated.h"

/**
* Track for animating FAvaShapeRectangleCornerSettings properties
*/
UCLASS(MinimalAPI)
class UMovieSceneAvaShapeRectCornerTrack
	: public UMovieScenePropertyTrack
	, public IMovieSceneTrackTemplateProducer
{
	GENERATED_BODY()

public:
	UMovieSceneAvaShapeRectCornerTrack(const FObjectInitializer& ObjectInitializer);

	// UMovieSceneTrack Interface
	virtual bool SupportsType(TSubclassOf<UMovieSceneSection> SectionClass) const override;
	virtual UMovieSceneSection* CreateNewSection() override;
	virtual FMovieSceneEvalTemplatePtr CreateTemplateForSection(const UMovieSceneSection& InSection) const override;
	//~UMovieSceneTrack Interface
};
