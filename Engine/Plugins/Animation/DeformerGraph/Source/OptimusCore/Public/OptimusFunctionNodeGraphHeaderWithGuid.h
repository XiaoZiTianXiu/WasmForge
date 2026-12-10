// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "OptimusFunctionNodeGraphHeaderWithGuid.generated.h"

class UOptimusNode_FunctionReference;

USTRUCT()
struct FOptimusFunctionNodeGraphHeaderWithGuid
{
	GENERATED_BODY()

	UPROPERTY()
	FGuid FunctionGraphGuid;

	UPROPERTY()
	FName FunctionName;

	UPROPERTY()
	FName Category;
};

USTRUCT()
struct FOptimusFunctionNodeGraphHeaderWithGuidArray
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FOptimusFunctionNodeGraphHeaderWithGuid> Headers;
};

