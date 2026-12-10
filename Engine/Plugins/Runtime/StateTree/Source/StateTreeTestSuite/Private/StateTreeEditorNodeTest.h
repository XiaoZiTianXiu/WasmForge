// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "StateTreeTaskBase.h"
#include "StateTreeEditorNodeTest.generated.h"

namespace UE::StateTree::Tests
{

// Empty object for testing
UCLASS()
class UTestConditionalUpdateObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Test", Instanced)
	TObjectPtr<UTestConditionalUpdateObject> InnerValue;
};

// Instance data type.
USTRUCT()
struct FTestConditionalUpdate_InstanceDataV1
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Test")
	int32 IntValue = 0;

	UPROPERTY(EditAnywhere, Category = "Test")
	float FloatValue = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Test")
	FString StringValue;

	UPROPERTY(EditAnywhere, Category = "Test")
	TObjectPtr<UTestConditionalUpdateObject> ObjectValue;
};

// Instance data type with matching properties.
USTRUCT()
struct FTestConditionalUpdate_InstanceDataV2
{
	GENERATED_BODY()

	// Same name and type as V1
	UPROPERTY(EditAnywhere, Category = "Test")
	int32 IntValue = 0;

	// Different name (was FloatValue)
	UPROPERTY(EditAnywhere, Category = "Test")
	float FloatValue_2 = 0.0f;

	// Same name and type as V1
	UPROPERTY(EditAnywhere, Category = "Test")
	FString StringValue;

	// New property not in V1
	UPROPERTY(EditAnywhere, Category = "Test")
	bool bBoolValue = false;

	UPROPERTY(EditAnywhere, Category = "Test")
	TObjectPtr<UTestConditionalUpdateObject> ObjectValue;
};

// Instance data type as a UObject.
UCLASS()
class UTestConditionalUpdate_InstanceDataV3 : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Test")
	int32 IntValue = 0;

	// Different name
	UPROPERTY(EditAnywhere, Category = "Test")
	float FloatValue_3 = -1.0f;

	UPROPERTY(EditAnywhere, Category = "Test")
	FString StringValue;

	UPROPERTY(EditAnywhere, Category = "Test")
	TObjectPtr<UTestConditionalUpdateObject> ObjectValue;
};

// Instance data type as a UObject with matching properties.
UCLASS()
class UTestConditionalUpdate_InstanceDataV4 : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Test")
	int32 IntValue = 0;

	UPROPERTY(EditAnywhere, Category = "Test")
	TObjectPtr<UTestConditionalUpdateObject> ObjectValue;
};

// Task that returns a dynamic instance data for testing.
USTRUCT()
struct FTestConditionalUpdate_TaskV1 : public FStateTreeTaskBase
{
	GENERATED_BODY()

	using FInstanceDataType = FTestConditionalUpdate_InstanceDataV1;

	FTestConditionalUpdate_TaskV1() = default;
	FTestConditionalUpdate_TaskV1(const FName InName) { Name = InName; }

	virtual const UStruct* GetInstanceDataType() const override
	{
		return InstanceDataType ? InstanceDataType : FInstanceDataType::StaticStruct();
	}

	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override
	{
		return EStateTreeRunStatus::Running;
	}

	UPROPERTY()
	TObjectPtr<const UStruct> InstanceDataType = FInstanceDataType::StaticStruct();
};

} // namespace UE::StateTree::Tests
