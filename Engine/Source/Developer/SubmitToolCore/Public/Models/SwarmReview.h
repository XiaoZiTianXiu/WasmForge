// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "SwarmReview.generated.h"

USTRUCT()
struct FSwarmReviewVote
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Value;

	UPROPERTY()
	int32 Version;

	UPROPERTY()
	bool IsStale;
};

USTRUCT()
struct FSwarmReviewParticipant
{
	GENERATED_BODY()

	UPROPERTY()
	FSwarmReviewVote Vote;
};

USTRUCT()
struct FSwarmReview
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Id;

	UPROPERTY()
	FString State;

	UPROPERTY()
	FString Author;

	UPROPERTY()
	TMap<FString, FSwarmReviewParticipant> Participants;
};

USTRUCT()
struct FSwarmReviewCollection
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FSwarmReview> Reviews;
};