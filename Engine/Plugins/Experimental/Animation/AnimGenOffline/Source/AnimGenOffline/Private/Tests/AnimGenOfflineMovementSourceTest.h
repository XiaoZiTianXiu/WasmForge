// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Tests/AnimGenOfflineRegressionFixtures.h"
#include "AnimGenOfflineMovementSource.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "UObject/UObjectGlobals.h"
#include "AnimGenOfflineMovementSourceTest.generated.h"

UCLASS(Hidden, Transient, DisplayName="Movement Test")
class UAnimGenOfflineMovementSourceTestGenerator : public UAnimGenOfflineRegressionGenerator
{
	GENERATED_BODY()

public:
	virtual bool GetUsesTargetTransforms() const override
	{
		return GetMovementSource() == EAnimGenOfflineMovementSource::GeneratedAnimation;
	}

	virtual bool GetSupportsMovementSource() const override
	{
		return true;
	}

	virtual FMovieSceneAudioTriggerChannel* GetTargetTransformChannel() override
	{
		return &TargetTransformChannel;
	}

	virtual void RegisterChannels(FMovieSceneChannelProxyData& Channels) override
	{
		Super::RegisterChannels(Channels);
		FMovieSceneChannelMetaData Metadata("TargetTransformChannel", FText::FromString(TEXT("Target Transform")));
		Metadata.bEnabled = GetMovementSource() == EAnimGenOfflineMovementSource::GeneratedAnimation;
		Channels.Add(TargetTransformChannel, Metadata, TMovieSceneExternalValue<bool>());
	}

	UPROPERTY()
	FString AnimDescriptionOverride;

private:
	UPROPERTY()
	FMovieSceneAudioTriggerChannel TargetTransformChannel;
};

UCLASS(Hidden, Transient)
class UAnimGenOfflineMovementSourceTestEditor : public UAnimGenOfflineRegressionEditor
{
	GENERATED_BODY()

public:
	static UAnimGenOfflinePoseGeneratorEditor* MakeInstance(UObject* Outer)
	{
		return NewObject<UAnimGenOfflineMovementSourceTestEditor>(Outer);
	}

	virtual FText GetGeneratorSectionDescription() const override
	{
		const UAnimGenOfflineMovementSourceTestGenerator* Generator = Cast<UAnimGenOfflineMovementSourceTestGenerator>(GetPoseGenerator());
		if (!Generator)
		{
			return FText();
		}
		return FText::FromString(Generator->AnimDescriptionOverride);
	}
};

