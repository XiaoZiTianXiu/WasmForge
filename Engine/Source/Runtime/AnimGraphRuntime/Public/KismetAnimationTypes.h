// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "CommonAnimationTypes.h"
#include "KismetAnimationTypes.generated.h"

/**
 *	An easing type defining how to ease float values.
 *	The FPositionHistory is a container to record position changes
 *	over time. This is used to calculate velocity of a bone, for example.
 *	The FPositionArray also tracks the last index used to allow for 
 *	reuse of entries (instead of appending to the array all the time).
 */
USTRUCT(BlueprintType, meta = (DocumentationPolicy = "Strict"))
struct FPositionHistory
{
	GENERATED_BODY()

public:

	/** Default constructor */
	FPositionHistory()
		: Positions(TArray<FVector>())
		, Range(0.f)
		, Velocities(TArray<float>())
		, LastIndex(0)
	{}

	/** The recorded positions */
	UPROPERTY(EditAnywhere, Category = "FPositionHistory")
	TArray<FVector> Positions;

	/** The range for this particular history */
	UPROPERTY(EditAnywhere, Category = "FPositionHistory", meta = (UIMin = "0.0", UIMax = "1.0"))
	float Range;

	TArray<float> Velocities;
	uint32 LastIndex; /// The last index used to store a position
};
