// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Channels/MovieSceneFloatChannel.h"
#include "MovieSceneSection.h"
#include "Tracks/MovieSceneSubTrack.h"

#include "MovieSceneTrackExtensionsTests.generated.h"

UCLASS(Hidden, Transient, HideDropdown, NotBlueprintType, NotBlueprintable)
class UMovieSceneFailingFactoryTrack : public UMovieSceneSubTrack
{
	GENERATED_BODY()

public:
	virtual UMovieSceneSection* CreateNewSection() override;
};

/** Section whose two float channels share one name, so name-based channel lookup is ambiguous. */
UCLASS(Hidden, Transient, HideDropdown, NotBlueprintType, NotBlueprintable)
class UMovieSceneDuplicateChannelNameSection : public UMovieSceneSection
{
	GENERATED_BODY()

public:
	virtual EMovieSceneChannelProxyType CacheChannelProxy() override;

	UPROPERTY()
	FMovieSceneFloatChannel First;

	UPROPERTY()
	FMovieSceneFloatChannel Second;
};

/** Section type that tests derive Blueprint section types from. */
UCLASS(Hidden, HideDropdown, Blueprintable)
class UMovieSceneBlueprintableTestSection : public UMovieSceneSection
{
	GENERATED_BODY()
};

/**
 * Track that supports a configurable list of section types and creates the first one by default, the way the
 * customizable Blueprint track offers its default and supported section types.
 */
UCLASS(Hidden, Transient, HideDropdown, NotBlueprintType, NotBlueprintable)
class UMovieSceneSectionTypeTestTrack : public UMovieSceneTrack
{
	GENERATED_BODY()

public:
	virtual bool SupportsType(TSubclassOf<UMovieSceneSection> SectionClass) const override;
	virtual UMovieSceneSection* CreateNewSection() override;
	virtual const TArray<UMovieSceneSection*>& GetAllSections() const override;
	virtual void AddSection(UMovieSceneSection& Section) override;
	virtual void RemoveSection(UMovieSceneSection& Section) override;
	virtual void RemoveSectionAt(int32 SectionIndex) override;
	virtual bool HasSection(const UMovieSceneSection& Section) const override;
	virtual bool IsEmpty() const override;
#if WITH_EDITORONLY_DATA
	virtual FText GetDisplayName() const override;
#endif

	UPROPERTY()
	TArray<TSubclassOf<UMovieSceneSection>> SupportedSections;

private:
	UPROPERTY()
	TArray<TObjectPtr<UMovieSceneSection>> Sections;
};
