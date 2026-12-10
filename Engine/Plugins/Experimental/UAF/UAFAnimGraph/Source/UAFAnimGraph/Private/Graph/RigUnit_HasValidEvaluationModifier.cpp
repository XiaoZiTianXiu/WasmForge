// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RigUnit_HasValidEvaluationModifier.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_HasValidEvaluationModifier)

FRigUnit_HasValidEvaluationModifier_Execute()
{
	bValue = InjectionData.HasValidEvaluationModifier();
}
