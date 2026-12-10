// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNextGraphEvaluatorExecuteDefinition.generated.h"

// Represents an argument to a FRigUnit_AnimNextGraphEvaluator entry point
USTRUCT()
struct FAnimNextGraphEvaluatorExecuteArgument
{
	GENERATED_BODY();

	UPROPERTY()
	FString Name;

	UPROPERTY()
	FString CPPType;
};

// Represents an entry point of FRigUnit_AnimNextGraphEvaluator
USTRUCT()
struct FAnimNextGraphEvaluatorExecuteDefinition
{
	GENERATED_BODY();

	UPROPERTY()
	uint32 Hash = 0;

	UPROPERTY()
	FString MethodName;

	UPROPERTY()
	TArray<FAnimNextGraphEvaluatorExecuteArgument> Arguments;
};