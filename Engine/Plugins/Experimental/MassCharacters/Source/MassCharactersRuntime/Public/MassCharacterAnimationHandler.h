// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "WorldConditionQuery.h"
#include "WorldConditionSchema.h"

#include "MassCharacterAnimationHandler.generated.h"

class ACharacter;
class UWorldConditionSchema;
struct FMassBlendSpaceLayerData;
struct FMassManualLayerData;
struct FWorldConditionContextData;
struct FWorldConditionContextDataRef;
struct FWorldConditionQueryDefinition;

USTRUCT()
struct FMassCharacterAnimationCondition
{
	GENERATED_BODY()

public:

	FMassCharacterAnimationCondition();

	/** If set, will require these conditions to be valid to select this animation index*/
	UPROPERTY(EditAnywhere, Category = "Animation Conditions")
	FWorldConditionQueryDefinition Conditions;

	UPROPERTY(EditAnywhere, Category = "Animation Conditions")
	uint8 AnimationIndex = 0;
};

UCLASS(MinimalAPI)
class UMassCharacterAnimationHandler : public UObject
{
	GENERATED_BODY()

public:

	virtual uint8 GetAnimationForActor(const AActor* TargetActor) { return 0; }

	/**
	 * Override to provide blend space layers for an actor.
	 * Each entry's LayerIndex specifies which ISKM layer it drives. Leave empty for AutoPlay-only.
	 */
	virtual void GetBlendSpaceLayersForActor(const AActor* TargetActor, TArray<FMassBlendSpaceLayerData>& OutLayers)
	{
	}

	/**
	 * Override to provide manual layers for an actor.
	 * Each entry's LayerIndex specifies which ISKM layer it drives. Leave empty if unused.
	 */
	virtual void GetManualLayersForActor(const AActor* TargetActor, TArray<FMassManualLayerData>& OutLayers)
	{
	}
};

/**
 * World Condition schema used for Animation Selection
 */
UCLASS(MinimalAPI, DisplayName = "Mass Character Animation Condition Schema")
class UMassCharacterAnimationWorldConditionSchema : public UWorldConditionSchema
{
	GENERATED_BODY()
public:
	explicit UMassCharacterAnimationWorldConditionSchema();

	virtual bool IsStructAllowed(const UScriptStruct* InScriptStruct) const override;

	FWorldConditionContextDataRef PawnRef;
};


UCLASS(Blueprintable)
class UMassCharacterWorldConditionAnimationHandler : public UMassCharacterAnimationHandler
{
	GENERATED_BODY()

public:

	UPROPERTY(EditAnywhere, Category = Animation)
	TArray<FMassCharacterAnimationCondition> AnimationConditions;

	virtual uint8 GetAnimationForActor(const AActor* TargetActor) override;

	virtual void GetBlendSpaceLayersForActor(const AActor* TargetActor, TArray<FMassBlendSpaceLayerData>& OutLayers) override;
	virtual void GetManualLayersForActor(const AActor* TargetActor, TArray<FMassManualLayerData>& OutLayers) override;

	UFUNCTION(BlueprintImplementableEvent, Category = Animation)
	void BlueprintGetBlendSpaceLayersForActor(const AActor* TargetActor, TArray<FMassBlendSpaceLayerData>& OutLayers);

	UFUNCTION(BlueprintImplementableEvent, Category = Animation)
	void BlueprintGetManualLayersForActor(const AActor* TargetActor, TArray<FMassManualLayerData>& OutLayers);


};