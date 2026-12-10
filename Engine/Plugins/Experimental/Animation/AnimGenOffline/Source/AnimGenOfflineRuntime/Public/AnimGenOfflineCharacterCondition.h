// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Conditions/MovieSceneCondition.h"
#include "AnimGenOfflineCharacterCondition.generated.h"

class AActor;
class UMovieSceneSection;
class UAnimGenOfflineGeneratorSection;

/** Suppresses generated motion when its captured character configuration no longer matches. */
UCLASS(MinimalAPI)
class UAnimGenOfflineCharacterCondition : public UMovieSceneCondition
{
	GENERATED_BODY()

public:
	ANIMGENOFFLINERUNTIME_API static void Install(UMovieSceneSection& Owner, UAnimGenOfflineGeneratorSection& Source, const FString& Identity, bool bRequireGeneratedAnimation = true);
	ANIMGENOFFLINERUNTIME_API bool MatchesActor(AActor& Actor) const;
	bool IsForSource(const UAnimGenOfflineGeneratorSection& Source) const
	{
		return SourceSection == &Source;
	}
	const UAnimGenOfflineGeneratorSection* GetSourceSection() const
	{
		return SourceSection;
	}
	const FString& GetExpectedIdentity() const
	{
		return ExpectedIdentity;
	}
	bool RequiresGeneratedAnimation() const
	{
		return bRequireGeneratedAnimation;
	}

protected:
	virtual bool EvaluateConditionInternal(FGuid BindingGuid, FMovieSceneSequenceID SequenceID, TSharedRef<const UE::MovieScene::FSharedPlaybackState> SharedPlaybackState) const override;
	virtual EMovieSceneConditionScope GetScopeInternal() const override;
	virtual EMovieSceneConditionCheckFrequency GetCheckFrequencyInternal() const override;

private:
	UPROPERTY()
	TObjectPtr<UAnimGenOfflineGeneratorSection> SourceSection;

	UPROPERTY()
	FString ExpectedIdentity;

	UPROPERTY()
	bool bRequireGeneratedAnimation = true;

	UPROPERTY(Instanced)
	TObjectPtr<UMovieSceneCondition> AdditionalCondition;
};
