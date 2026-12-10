// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneStringChannel.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Internationalization/Text.h"
#include "Misc/FrameRate.h"
#include "Tests/AnimGenOfflineRegressionFixtures.h"
#include "Tests/AnimGenOfflineScriptingTestFixtures.h"
#include "AnimGenOfflineAnimDescriptionTestFixtures.generated.h"

class UAnimGenOfflineGeneratorSection;

/** A test generator with a description text and keys for it, on top of every kind of target the scripting test generator has. */
UCLASS(Hidden, Transient, DisplayName = "Keyed Description Test")
class UAnimGenOfflineKeyedDescriptionTestGenerator : public UAnimGenOfflineScriptingTestGenerator
{
	GENERATED_BODY()

public:
	virtual FString* GetAnimDescriptionText() override
	{
		return &AnimDescriptionOverride;
	}

	virtual FMovieSceneStringChannel* GetAnimDescriptionKeys() override
	{
		return &DescriptionKeys;
	}

	virtual const TCHAR* GetDefaultAnimDescription() const override
	{
		return TEXT("Test Default");
	}

	virtual int32 GetMaxAnimDescriptionSegmentFrames() const override
	{
		return TestMaxSegmentFrames;
	}

	// The longest description segment a test lets the generator take, zero for no limit.
	int32 TestMaxSegmentFrames = 0;

private:
	UPROPERTY()
	FMovieSceneStringChannel DescriptionKeys;
};

/** A test generator with a description text that cannot be keyed, full body targets only and a frame rate a test can change. */
UCLASS(Hidden, Transient, DisplayName = "Text Description Test")
class UAnimGenOfflineTextDescriptionTestGenerator : public UAnimGenOfflineRegressionGenerator
{
	GENERATED_BODY()

public:
	virtual FString* GetAnimDescriptionText() override
	{
		return &TestDescription;
	}

	virtual const TCHAR* GetDefaultAnimDescription() const override
	{
		return TEXT("Test Default");
	}

	virtual FFrameRate GetModelFrameRate() const override
	{
		return TestModelFrameRate;
	}

	// The model frame rate, which a test changes to switch between generators with different frame grids.
	FFrameRate TestModelFrameRate = FFrameRate(60, 1);

	// Stands in for a keys channel an older version saved, which AdoptAnimDescriptionFromKeys turns into the text.
	FMovieSceneStringChannel LegacyKeys;

	UPROPERTY(EditAnywhere, Category = "Test")
	FString TestDescription;
};

/** A test generator that takes no description and no target of any kind. */
UCLASS(Hidden, Transient, DisplayName = "Plain Test")
class UAnimGenOfflinePlainTestGenerator : public UAnimGenOfflinePoseGenerator
{
	GENERATED_BODY()
};

/** A test generator that keeps a description outside the shared functions: its own property, channel and resolver.
 * Their names and signatures are those of a generator plugin outside this plugin, so they must compile next to the base class. */
UCLASS(Hidden, Transient, DisplayName = "Own Description Test")
class UAnimGenOfflineOwnDescriptionTestGenerator : public UAnimGenOfflineRegressionGenerator
{
	GENERATED_BODY()

public:
	virtual void RegisterChannels(FMovieSceneChannelProxyData& Channels) override
	{
		Super::RegisterChannels(Channels);
		Channels.Add(AnimDescriptionChannel, FMovieSceneChannelMetaData("AnimDescriptionChannel", FText::FromString(TEXT("Anim Description"))),
			TMovieSceneExternalValue<FString>());
	}

	void GetAnimationDescriptions(const UAnimGenOfflineGeneratorSection& Section,
		int32 NumFrames, TArray<FString>& OutDescriptions, TArray<int32>& OutStartFrames) const
	{
		OutDescriptions.Reset();
		OutStartFrames.Reset();
		if (NumFrames > 0)
		{
			OutDescriptions.Add(AnimDescriptionOverride);
			OutStartFrames.Add(0);
		}
	}

	const FMovieSceneStringChannel& GetAnimDescriptionChannel() const
	{
		return AnimDescriptionChannel;
	}

	UPROPERTY(EditAnywhere, Category = "Test")
	FString AnimDescriptionOverride;

private:
	UPROPERTY()
	FMovieSceneStringChannel AnimDescriptionChannel;
};
