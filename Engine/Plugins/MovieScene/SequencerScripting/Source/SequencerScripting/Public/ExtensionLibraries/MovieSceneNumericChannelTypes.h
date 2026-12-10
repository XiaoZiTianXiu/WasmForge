// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ObjectPtr.h"
#include "MovieSceneNumericChannelTypes.generated.h"

class UMovieSceneSection;

/** The precision of a numeric channel. */
UENUM(BlueprintType)
enum class EMovieSceneNumericChannelType : uint8
{
	Float,
	Double
};

/** Names a live float or double channel on a section. */
USTRUCT(BlueprintType, MinimalAPI)
struct FMovieSceneNumericChannelDescriptor
{
	GENERATED_BODY()

	/** Section that owns the channel. */
	UPROPERTY(BlueprintReadOnly, Category="Sequencer|Numeric Channel")
	TObjectPtr<UMovieSceneSection> Section = nullptr;

	/** Float or double precision of the channel. */
	UPROPERTY(BlueprintReadOnly, Category="Sequencer|Numeric Channel")
	EMovieSceneNumericChannelType ChannelType = EMovieSceneNumericChannelType::Float;

	/** Physical index within the section's channel entry for ChannelType. */
	UPROPERTY(BlueprintReadOnly, Category="Sequencer|Numeric Channel")
	int32 ChannelIndex = INDEX_NONE;

	/** Channel metadata name; the name and index must still match when used. */
	UPROPERTY(BlueprintReadOnly, Category="Sequencer|Numeric Channel")
	FName ChannelName;
};

/** Identifies one live key in its owning numeric channel. Reacquire after reload or undo that changes the key map. */
USTRUCT(BlueprintType, MinimalAPI)
struct FMovieSceneNumericKeyDescriptor
{
	GENERATED_BODY()

	/** Complete identity of the owning channel. */
	UPROPERTY(BlueprintReadOnly, Category="Sequencer|Numeric Channel")
	FMovieSceneNumericChannelDescriptor Channel;

	/** Opaque key identity, valid while this key remains in the live channel. */
	UPROPERTY()
	uint32 KeyHandleId = 0;
};
