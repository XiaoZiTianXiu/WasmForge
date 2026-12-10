// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "UObject/Object.h"
#include "OnlinePIEConfig.generated.h"

struct FPropertyChangedEvent;

UCLASS(config=Editor)
class UOnlinePIEConfig : public UObject
{
	GENERATED_BODY()
public:
	UOnlinePIEConfig(const FObjectInitializer& ObjectInitializer);

	/** Type types of login credentials which allow duplicate entries. */
	UPROPERTY(config)
	TArray<FString> LoginTypesAllowingDuplicates;
};
