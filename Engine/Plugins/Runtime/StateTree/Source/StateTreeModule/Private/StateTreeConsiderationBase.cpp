// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeConsiderationBase.h"
#include "StateTreeTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(StateTreeConsiderationBase)

FStateTreeConsiderationBase::FStateTreeConsiderationBase()
	: Operand(EStateTreeExpressionOperand::And)
	, DeltaIndent(0)
{
}

float FStateTreeConsiderationBase::GetNormalizedScore(FStateTreeExecutionContext& Context) const
{
	return FMath::Clamp(GetScore(Context), 0.f, 1.f);
}
