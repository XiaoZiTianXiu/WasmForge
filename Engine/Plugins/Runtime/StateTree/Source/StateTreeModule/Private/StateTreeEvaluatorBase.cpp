// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeEvaluatorBase.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(StateTreeEvaluatorBase)

#if WITH_GAMEPLAY_DEBUGGER
FString FStateTreeEvaluatorBase::GetDebugInfo(const FStateTreeReadOnlyExecutionContext& Context) const
{
	TStringBuilder<256> Builder;
	Builder << TEXT('[');
	Builder << Name;
	Builder << TEXT("]\n");
	return Builder.ToString();
}
#endif // WITH_GAMEPLAY_DEBUGGER

