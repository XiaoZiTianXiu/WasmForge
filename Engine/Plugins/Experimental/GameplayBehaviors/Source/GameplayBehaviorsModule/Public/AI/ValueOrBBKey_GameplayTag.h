// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BehaviorTree/ValueOrBBKey.h"
#include "Kismet/BlueprintFunctionLibrary.h"

#include "ValueOrBBKey_GameplayTag.generated.h"

USTRUCT(BlueprintType)
struct FValueOrBBKey_GameplayTagContainer : public FValueOrBlackboardKeyBase
{
	GENERATED_BODY()

	FValueOrBBKey_GameplayTagContainer(FGameplayTagContainer Default = FGameplayTagContainer())
		: DefaultValue(MoveTemp(Default)) {}
	GAMEPLAYBEHAVIORSMODULE_API FGameplayTagContainer GetValue(const UBehaviorTreeComponent& BehaviorComp) const;
	GAMEPLAYBEHAVIORSMODULE_API FGameplayTagContainer GetValue(const UBehaviorTreeComponent* BehaviorComp) const;
	GAMEPLAYBEHAVIORSMODULE_API FGameplayTagContainer GetValue(const UBlackboardComponent& Blackboard) const;
	GAMEPLAYBEHAVIORSMODULE_API FGameplayTagContainer GetValue(const UBlackboardComponent* Blackboard) const;

	bool SerializeFromMismatchedTag(const FPropertyTag& Tag, FStructuredArchive::FSlot Slot);

#if WITH_EDITOR
	GAMEPLAYBEHAVIORSMODULE_API virtual bool IsCompatibleType(const UBlackboardKeyType* KeyType) const override;
#endif // WITH_EDITOR

	GAMEPLAYBEHAVIORSMODULE_API virtual FString ToString() const override;

protected:
	UPROPERTY(EditAnywhere, Category = "Value")
	FGameplayTagContainer DefaultValue;
};

UCLASS()
class UValueOrBBKey_GameplayTagBlueprintUtility : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintPure, Category = Blackboard)
	static FGameplayTagContainer GetTagContainer(const FValueOrBBKey_GameplayTagContainer& Value, const UBehaviorTreeComponent* BehaviorTreeComp);
};

template<>
struct TStructOpsTypeTraits<FValueOrBBKey_GameplayTagContainer> : public TStructOpsTypeTraitsBase2<FValueOrBBKey_GameplayTagContainer>
{
	enum
	{
		WithStructuredSerializeFromMismatchedTag = true,
	};
};
