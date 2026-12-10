// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/ObjectMacros.h"
#include "UObject/ScriptMacros.h"

#include "OptionalPropertyTestObject.generated.h"

#if WITH_TESTS

UCLASS()
class UOptionalPropertyTestObject : public UObject
{
    GENERATED_BODY()

public:
    UPROPERTY()
    TOptional<FString> OptionalString;

    UPROPERTY()
    TOptional<FText> OptionalText;

    UPROPERTY()
    TOptional<FName> OptionalName;

    UPROPERTY()
    TOptional<int32> OptionalInt;
};

#endif // WITH_TESTS
