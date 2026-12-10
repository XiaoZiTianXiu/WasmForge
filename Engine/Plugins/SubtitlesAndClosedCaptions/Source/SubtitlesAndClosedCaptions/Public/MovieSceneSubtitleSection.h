// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EntitySystem/IMovieSceneEntityProvider.h"
#include "EntitySystem/MovieSceneEntityIDs.h"
#include "MovieSceneSection.h"
#include "UObject/ObjectMacros.h"

#include "MovieSceneSubtitleSection.generated.h"

class USubtitleAsset;
class USubtitleAssetUserData;
struct FMovieSceneEntityComponentFieldBuilder;
struct FMovieSceneEvaluationFieldEntityMetaData;

UCLASS(MinimalAPI)
class UMovieSceneSubtitleSection
	: public UMovieSceneSection
	, public IMovieSceneEntityProvider
{
	GENERATED_UCLASS_BODY()

public:

	TObjectPtr<const USubtitleAsset> GetSubtitle() const
	{
		return SubtitleAsset;
	}

	void SetSubtitle(const USubtitleAsset& InSubtitle)
	{
		SubtitleAsset = &InSubtitle;
	}

#if WITH_EDITOR
	// Migration support for the USubtitleAssetUserData -> USubtitleAsset reference retype. Before the retype this section
	// referenced a standalone USubtitleAssetUserData asset; that reference is preserved on load (via a CoreRedirect onto
	// LegacySubtitleUserData below) so it isn't nulled, then repointed by USubtitleMigrationUtility::FixSubtitleSequencerSections.
	const USubtitleAssetUserData* GetLegacySubtitleUserData() const
	{
		return LegacySubtitleUserData;
	}

	// Points this section at the migrated Subtitle asset and clears the preserved legacy reference.
	void ApplyMigratedSubtitle(const USubtitleAsset& InSubtitle)
	{
		SubtitleAsset = &InSubtitle;
		LegacySubtitleUserData = nullptr;
	}
#endif // WITH_EDITOR

	//~ UMovieSceneSection interface
	SUBTITLESANDCLOSEDCAPTIONS_API virtual TOptional<TRange<FFrameNumber> > GetAutoSizeRange() const override;

	//~ IMovieSceneEntityProvider interface
	SUBTITLESANDCLOSEDCAPTIONS_API virtual bool PopulateEvaluationFieldImpl(const TRange<FFrameNumber>& EffectiveRange, const FMovieSceneEvaluationFieldEntityMetaData& InMetaData, FMovieSceneEntityComponentFieldBuilder* OutFieldBuilder) override;
	SUBTITLESANDCLOSEDCAPTIONS_API virtual void ImportEntityImpl(UMovieSceneEntitySystemLinker* EntityLinker, const FEntityImportParams& Params, FImportedEntity* OutImportedEntity) override;

private:

	UPROPERTY(EditAnywhere, Category = "Subtitles")
	TObjectPtr<const USubtitleAsset> SubtitleAsset;

#if WITH_EDITORONLY_DATA
	// Holds the legacy standalone USubtitleAssetUserData reference this section carried before SubtitleAsset was retyped.
	// Populated only when loading pre-retype data (old "Subtitle" property is CoreRedirected here so the reference survives
	// load instead of being nulled by the class mismatch). Cleared once migrated to SubtitleAsset.
	UPROPERTY()
	TObjectPtr<const USubtitleAssetUserData> LegacySubtitleUserData;
#endif // WITH_EDITORONLY_DATA
};
