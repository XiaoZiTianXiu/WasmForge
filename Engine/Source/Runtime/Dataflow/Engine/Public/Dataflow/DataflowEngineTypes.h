// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Engine/EngineBaseTypes.h"

#include "DataflowEngineTypes.generated.h"

USTRUCT(BlueprintType)
struct FStringValuePair
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Data")
		FString Key;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Data")
		FString Value;

	bool operator ==(const FStringValuePair& Other) const {
		return Key.Equals(Other.Key) && Value.Equals(Other.Value);
	}
};
