// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AttributeSet.h"

#include "AttributeSetToolsetTest.generated.h"

/// Minimal AttributeSet subclass used exclusively in automation tests.
/// Defines two FGameplayAttributeData properties to verify attribute enumeration.
UCLASS(Hidden, MinimalAPI)
class UGASToolsetsTestAttributeSet : public UAttributeSet
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = "Attribute")
	FGameplayAttributeData Health;

	UPROPERTY(BlueprintReadOnly, Category = "Attribute")
	FGameplayAttributeData MaxHealth;
};
