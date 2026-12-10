// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "StructUtils/InstancedStruct.h"

#include "SerializableEvaluationProgram.generated.h"

namespace UE::UAF
{
	struct FEvaluationProgram;
}

USTRUCT()
struct FSerializableEvaluationProgram
{
	GENERATED_BODY()
	
	FSerializableEvaluationProgram()
	{
	}
	
	FSerializableEvaluationProgram(const UE::UAF::FEvaluationProgram& Other);
	
	UPROPERTY(EditAnywhere, Category = "Tasks", meta = (ExpandByDefault))
	TArray<FInstancedStruct> Tasks;	
};
