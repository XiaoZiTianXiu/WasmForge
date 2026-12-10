// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EnvironmentQuery/EnvQueryInstanceBlueprintWrapper.h"
#include "SmartObjectSubsystem.h"
#include "WorldConditionSchema.h"
#include "SmartObjectTestTypes.generated.h"

/**
 * Query instance whose result a test sets directly, to read EQS results without running a query.
 */
UCLASS(HideDropdown, NotBlueprintType)
class USmartObjectTestQueryInstance : public UEnvQueryInstanceBlueprintWrapper
{
	GENERATED_BODY()

public:
	void SetResultForTesting(TSharedPtr<FEnvQueryResult> InResult, EEnvQueryRunMode::Type InRunMode)
	{
		QueryResult = MoveTemp(InResult);
		RunMode = InRunMode;
		QueryID = 1;
	}
};

/**
 * Concrete definition class for testing purposes
 */
UCLASS(MinimalAPI, HideDropdown, NotBlueprintType)
class USmartObjectTestBehaviorDefinition : public USmartObjectBehaviorDefinition
{
	GENERATED_BODY()
};

/**
 * Test-time SmartObjectSubsystem override, aimed at encapsulating test-time smart object instances and functionality
 */
UCLASS(HideDropdown, NotBlueprintType)
class USmartObjectTestSubsystem : public USmartObjectSubsystem
{
	GENERATED_BODY()

public:
	USmartObjectTestSubsystem(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	void RebuildAndInitializeForTesting();

protected:
#if WITH_EDITOR
#endif // WITH_EDITOR
	virtual bool ShouldCreateSubsystem(UObject* Outer) const { return false; }
};

/**
 * Test-time ASmartObjectPersistentCollection override, aimed at encapsulating test-time smart object instances and functionality
 */
UCLASS(HideDropdown, NotBlueprintType)
class ASmartObjectTestCollection : public ASmartObjectPersistentCollection
{
	GENERATED_BODY()

public:
	virtual bool RegisterWithSubsystem(const FString& Context) override;
	virtual bool UnregisterWithSubsystem(const FString& Context) override;
};

/**
 * Some user data to assign to a slot definition
 */
USTRUCT(meta=(Hidden))
struct FSmartObjectSlotTestDefinitionData: public FSmartObjectDefinitionData
{
	GENERATED_BODY()

	float SomeSharedFloat= 0.f;
};

/**
 * Some user runtime data to assign to a slot instance
 */
USTRUCT(meta=(Hidden))
struct FSmartObjectSlotTestRuntimeData : public FSmartObjectSlotStateData
{
	GENERATED_BODY()

	float SomePerInstanceSharedFloat = 0.0f;
};

/** A world condition schema outside the Smart Object schema hierarchy. */
UCLASS(HideDropdown, NotBlueprintType)
class USmartObjectTestUnrelatedSchema : public UWorldConditionSchema
{
	GENERATED_BODY()
};
