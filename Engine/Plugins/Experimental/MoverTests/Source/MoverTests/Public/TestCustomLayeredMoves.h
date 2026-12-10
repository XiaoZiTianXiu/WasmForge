// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LayeredMove.h"
#include "TestCustomLayeredMoves.generated.h"

/**
 * Custom Layered move for testing purposes - acts the same as the Launch layered move
 */
USTRUCT(BlueprintType)
struct MOVERTESTS_API FTestCustomLayeredMove : public FLayeredMoveBase
{
	GENERATED_USTRUCT_BODY()

	FTestCustomLayeredMove();
	virtual ~FTestCustomLayeredMove() override {}
	
	// Velocity to apply to the actor. Could be additive or overriding depending on MixMode setting.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Mover, meta=(ForceUnits="cm/s"))
	FVector LaunchVelocity = FVector::ZeroVector;

	// Optional movement mode name to force the actor into before applying the impulse velocity.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = Mover)
	FName ForceMovementMode = NAME_None;

	virtual void OnActivated(const FLayeredMoveOnActivatedParams& Params) override;
	
	virtual void OnDeactivated(const FLayeredMoveOnDeactivatedParams& Params) override;
	
	// Generate a movement 
	virtual bool GenerateMove(const FLayeredMoveGenerateMoveParams& Params, FProposedMove& OutProposedMove) override;

	virtual FLayeredMoveBase* Clone() const override;

	virtual void NetSerialize(FArchive& Ar) override;

	virtual UScriptStruct* GetScriptStruct() const override;

	virtual FString ToSimpleString() const override;

	virtual void AddReferencedObjects(class FReferenceCollector& Collector) override;
};