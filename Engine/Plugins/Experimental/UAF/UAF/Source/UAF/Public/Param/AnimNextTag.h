// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNextTag.generated.h"

// Empty struct to act as a named tag for parameters
USTRUCT(BlueprintType)
struct FAnimNextTag
{
	GENERATED_BODY()
};

// Empty struct to tag named scopes
USTRUCT(BlueprintType)
struct FAnimNextScope : public FAnimNextTag
{
	GENERATED_BODY()
};

// Empty struct to tag named entry points
USTRUCT(BlueprintType)
struct FAnimNextEntryPoint : public FAnimNextTag
{
	GENERATED_BODY()
};
