// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Object.h"
#include "PropertyColorSettings.generated.h"

USTRUCT()
struct FPropertyColorCustomProperty
{
	GENERATED_BODY()

	UPROPERTY(Config)
	FName Name;

	UPROPERTY(Config)
	FText Text;

	UPROPERTY(Config)
	FText TextToolTip;

	UPROPERTY(Config)
	FString PropertyChain;

	UPROPERTY(Config)
	FString PropertyValue;

	UPROPERTY(Config)
	FColor PropertyColor = FColor::Red;

	UPROPERTY(Config)
	FColor DefaultColor = FColor::White;
};

/**
* Implements the settings for Property Color.
*/
UCLASS(MinimalAPI, config = EditorSettings)
class UPropertyColorSettings : public UObject
{
	GENERATED_BODY()

public:
	UPropertyColorSettings()
	{}

	UPROPERTY(Config)
	TArray<FPropertyColorCustomProperty> CustomProperties;
};
