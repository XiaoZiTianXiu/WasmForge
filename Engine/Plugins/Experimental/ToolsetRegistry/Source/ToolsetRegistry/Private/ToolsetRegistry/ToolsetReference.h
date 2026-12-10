// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "UObject/ObjectMacros.h"

#include "ToolsetReference.generated.h"

/// Represents a reference to a UObject or UClass.
USTRUCT(BlueprintType)
struct FToolsetReference
{
	GENERATED_BODY()
public:
	/// The reference stored as a soft path string.
	UPROPERTY(BlueprintReadWrite, Category = "Toolset")
	FString RefPath;
};
