// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "TrackingAlignmentActors.generated.h"

/** Struct of Source and Origin actors from a single Tracking space used for Space alignment. */
USTRUCT(BlueprintType)
struct FTrackingAlignmentActors
{
	GENERATED_BODY()

	/** Tracked source actor in the tracking space. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Tracking Alignment")
	TSoftObjectPtr<AActor> SourceActor;

	/** Tracked origin actor in the tracking space. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Tracking Alignment")
	TSoftObjectPtr<AActor> OriginActor;
};
