// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNextExecuteContext.h"
#include "Graph/AnimNextAnimGraph.h"
#include "Graph/RigUnit_AnimNextBase.h"

#include "RigUnit_HasValidEvaluationModifier.generated.h"

// Used to determine whether an evaluation modifier is valid (indicates active injection)
USTRUCT(meta=(DisplayName="Has Valid Evaluation Modifier", Category="Animation Next Injection", NodeColor="0, 1, 1"))
struct FRigUnit_HasValidEvaluationModifier : public FRigUnit_AnimNextBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	void Execute();

	// The Injection Data instance to check
	UPROPERTY(EditAnywhere, Category = "Struct", meta = (Input))
	FAnimNextGraphInjectionData InjectionData;

	// Whether Evaluation Modifier is valid (indicates active injection)
	UPROPERTY(EditAnywhere, Category = "Struct", meta = (Output))
	bool bValue = false;
};
