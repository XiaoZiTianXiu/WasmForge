// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/ObjectMacros.h"
#include "Tracks/MovieScenePropertyTrack.h"
#include "Compilation/IMovieSceneTrackTemplateProducer.h"

#include "MovieSceneMediaPlayerPropertyTrack.generated.h"

UCLASS(MinimalAPI)
class UMovieSceneMediaPlayerPropertyTrack
	: public UMovieScenePropertyTrack
	, public IMovieSceneTrackTemplateProducer
{
public:

	GENERATED_BODY()

	UMovieSceneMediaPlayerPropertyTrack(const FObjectInitializer& ObjectInitializer);

public:

	virtual bool SupportsType(TSubclassOf<UMovieSceneSection> SectionClass) const override;
	virtual UMovieSceneSection* CreateNewSection() override;
	virtual FMovieSceneEvalTemplatePtr CreateTemplateForSection(const UMovieSceneSection& InSection) const override;
};
