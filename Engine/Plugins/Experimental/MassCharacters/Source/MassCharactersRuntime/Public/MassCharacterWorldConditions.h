// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WorldConditionBase.h"
#include "MassCharacterWorldConditions.generated.h"

/**
 * Base struct for world conditions that require APawn data to work 
 */

USTRUCT(meta=(Hidden))
struct FWorldConditionMassPawnBase : public FWorldConditionBase
{
	GENERATED_BODY()

	virtual bool Initialize(const UWorldConditionSchema& Schema) override;

	UPROPERTY(EditAnywhere, Category = Character, meta = (BaseClass = "/Script/Engine.Pawn"))
	FWorldConditionContextDataRef PawnRef;
};


/**
 *  World condition that checks if a pawn is moving or not
 */
USTRUCT(DisplayName="Pawn Is Moving")
struct FMassWorldConditionIsMoving : public FWorldConditionMassPawnBase
{
	GENERATED_BODY()

#if WITH_EDITOR
	virtual FText GetDescription() const override;
#endif // WITH_EDITOR

	virtual bool Initialize(const UWorldConditionSchema& Schema) override;
	virtual FWorldConditionResult IsTrue(const FWorldConditionContext& Context) const override;

	/** Speed Threshold to check for. Values Greater than to this will return true */
	UPROPERTY(EditAnywhere, Category = Movement)
	float SpeedThreshold = 0.0f;
};