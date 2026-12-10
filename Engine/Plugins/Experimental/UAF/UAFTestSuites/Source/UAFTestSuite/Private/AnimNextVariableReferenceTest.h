// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Variables/AnimNextVariableReference.h"

#include "AnimNextVariableReferenceTest.generated.h"

USTRUCT()
struct FUAFVariableReferenceTestStruct
{
	GENERATED_BODY()
	
	UPROPERTY()
	bool Renamed_BoolVariable = false;
	
	UPROPERTY()
	float FloatVariable = 0.f;
};

UCLASS()
class UUAFVariableReferenceHolderTestObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	FAnimNextVariableReference Ref;
};
