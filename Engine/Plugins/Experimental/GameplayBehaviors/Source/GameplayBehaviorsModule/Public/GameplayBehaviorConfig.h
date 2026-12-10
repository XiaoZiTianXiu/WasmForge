// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SubclassOf.h"
#include "GameplayBehaviorConfig.generated.h"

#define UE_API GAMEPLAYBEHAVIORSMODULE_API

class UGameplayBehavior;



UCLASS(MinimalAPI, Blueprintable, BlueprintType, EditInlineNew, CollapseCategories)
class UGameplayBehaviorConfig : public UObject
{
	GENERATED_BODY()
public:
	//UGameplayBehavior(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	/** Depending on the specific UGameplayBehavior class returns an instance or CDO of BehaviorClass. */
	UE_API virtual UGameplayBehavior* GetBehavior(UWorld& World) const;

protected:
	UPROPERTY(EditDefaultsOnly, Category = GameplayBehavior)
	TSubclassOf<UGameplayBehavior> BehaviorClass;
};

#undef UE_API
