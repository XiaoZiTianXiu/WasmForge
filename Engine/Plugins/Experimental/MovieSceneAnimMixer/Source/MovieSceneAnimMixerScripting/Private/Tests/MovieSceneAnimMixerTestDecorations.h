// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Decorations/IMovieSceneSectionProviderDecoration.h"
#include "MovieSceneSection.h"
#include "MovieSceneSignedObject.h"
#include "Sections/MovieSceneFloatSection.h"
#include "UObject/ObjectPtr.h"

#include "MovieSceneAnimMixerTestDecorations.generated.h"

/** Section provider that creates a section but never registers it, as a provider overriding only CreateNewSection would. */
UCLASS(Hidden, Transient, HideDropdown, NotBlueprintType, NotBlueprintable)
class UMovieSceneUnregisteredSectionTestDecoration
	: public UMovieSceneSignedObject
	, public IMovieSceneSectionProviderDecoration
{
	GENERATED_BODY()

public:
	virtual TArrayView<TObjectPtr<UMovieSceneSection>> GetSections() override
	{
		return Sections;
	}

	virtual UMovieSceneSection* CreateNewSection() override
	{
		return NewObject<UMovieSceneFloatSection>(this, NAME_None, RF_Transactional);
	}

	UPROPERTY()
	TArray<TObjectPtr<UMovieSceneSection>> Sections;
};

/** Section provider that declines to create any section. */
UCLASS(Hidden, Transient, HideDropdown, NotBlueprintType, NotBlueprintable)
class UMovieSceneDecliningSectionTestDecoration
	: public UMovieSceneSignedObject
	, public IMovieSceneSectionProviderDecoration
{
	GENERATED_BODY()

public:
	virtual TArrayView<TObjectPtr<UMovieSceneSection>> GetSections() override
	{
		return Sections;
	}

	UPROPERTY()
	TArray<TObjectPtr<UMovieSceneSection>> Sections;
};
