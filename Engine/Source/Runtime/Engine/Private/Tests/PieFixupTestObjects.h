// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"
#include "UObject/SoftObjectPtr.h"
#include "PieFixupTestObjects.generated.h"

USTRUCT()
struct FPieFixupStructWithSoftObjectPath
{
    GENERATED_BODY()

    UPROPERTY()
    FSoftObjectPath Path;

    UPROPERTY()
    TSoftObjectPtr<AActor> TypedPtr;
};

UCLASS()
class UPieFixupTestObject : public UObject
{
	GENERATED_BODY()

public:
    UPROPERTY()
    FSoftObjectPath Path;

    UPROPERTY()
    TSoftObjectPtr<AActor> TypedPtr;
    
    UPROPERTY()
    FPieFixupStructWithSoftObjectPath Struct;

    UPROPERTY()
    TArray<FPieFixupStructWithSoftObjectPath> Array;
};
