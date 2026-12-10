// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "LayeredMove.h"
#include "LayeredMoveBase.h"
#include "MoverTestLayeredMoves.generated.h"

struct FTestLayeredMoveCallLog
{
	int32 ActivationCallCount = 0;
	int32 DeactivationCallCount = 0;
	int32 GenerateMoveCallCount = 0;
	int32 LastActivationTimeMs = 0;
	double LastDeactivationTimeMs = 0.0;
	TArray<int32> GenerateServerFrames;
};

USTRUCT()
struct FTestContextAwareLayeredMove : public FLayeredMoveBase
{
	GENERATED_BODY()

	FTestContextAwareLayeredMove();

	virtual void OnActivated(const FLayeredMoveOnActivatedParams& Params) override;
	virtual void OnDeactivated(const FLayeredMoveOnDeactivatedParams& Params) override;
	virtual bool GenerateMove(const FLayeredMoveGenerateMoveParams& Params, FProposedMove& OutProposedMove) override;
	virtual FLayeredMoveBase* Clone() const override;
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }

	TSharedPtr<FTestLayeredMoveCallLog> CallLog;
};

USTRUCT()
struct FTestLegacyLayeredMove : public FLayeredMoveBase
{
	GENERATED_BODY()

	FTestLegacyLayeredMove();

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	virtual void OnStart(const UMoverComponent* MoverComp, UMoverBlackboard* SimBlackboard) override;
	virtual void OnEnd(const UMoverComponent* MoverComp, UMoverBlackboard* SimBlackboard, double CurrentSimTimeMs) override;
	virtual bool GenerateMove(const FMoverTickStartData& StartState, const FMoverTimeStep& TimeStep, const UMoverComponent* MoverComp, UMoverBlackboard* SimBlackboard, FProposedMove& OutProposedMove) override;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	virtual FLayeredMoveBase* Clone() const override;
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }

	TSharedPtr<FTestLayeredMoveCallLog> CallLog;
};

/** Layered move logic that counts its calls and proposes a fixed velocity, for testing logic registration. */
UCLASS()
class UTestLayeredMoveLogic : public ULayeredMoveLogic
{
	GENERATED_BODY()

public:
	/** Overrides this object's instanced data type, so it can differ from the class default object's. */
	void SetInstancedDataType(UScriptStruct* InInstancedDataType) { InstancedDataStructType = InInstancedDataType; }

	int32 StartCallCount = 0;
	int32 GenerateMoveCallCount = 0;

protected:
	virtual void OnStart_Implementation(const FMoverTimeStep& TimeStep, UMoverBlackboard* SimBlackboard) override;
	virtual bool GenerateMove_Implementation(const FMoverTimeStep& TimeStep, UMoverBlackboard* SimBlackboard, const FMoverTickStartData& StartState, FProposedMove& OutProposedMove) override;
};

/** Instanced data derived from the base type, for testing that logic is only bound to data of the type it expects. */
USTRUCT()
struct FTestTypedLayeredMoveData : public FLayeredMoveInstancedData
{
	GENERATED_BODY()

	virtual FLayeredMoveInstancedData* Clone() const override { return new FTestTypedLayeredMoveData(*this); }
	virtual UScriptStruct* GetScriptStruct() const override { return StaticStruct(); }

	UPROPERTY()
	FVector Velocity = FVector::ZeroVector;
};

/** Test logic whose instanced data type is FTestTypedLayeredMoveData. */
UCLASS()
class UTestTypedLayeredMoveLogic : public UTestLayeredMoveLogic
{
	GENERATED_BODY()

public:
	UTestTypedLayeredMoveLogic();
};
