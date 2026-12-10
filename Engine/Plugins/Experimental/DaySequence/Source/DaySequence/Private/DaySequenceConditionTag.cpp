// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DaySequenceConditionTag.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DaySequenceConditionTag)

void UDaySequenceConditionTag::Initialize()
{
	SetupOnConditionValueChanged();
}

bool UDaySequenceConditionTag::Evaluate_Implementation() const
{
	return true;
}

FString UDaySequenceConditionTag::GetConditionName() const
{
	return ConditionName.IsEmpty() ? GetClass()->GetName() : ConditionName;
}

EDaySequenceConditionTagInitializationPhase UDaySequenceConditionTag::GetInitializationPhase() const
{
	return InitializationPhase;
}

UWorld* UDaySequenceConditionTag::GetWorld() const
{
	if (IsTemplate())
	{
		return nullptr;
	}

	return GetOuter()->GetWorld();
}

void UDaySequenceConditionTag::SetupOnConditionValueChanged_Implementation() const
{
}

void UDaySequenceConditionTag::BroadcastOnConditionValueChanged() const
{
	const bool bResult = Evaluate();
	if (!bCachedEvalResult.IsSet() || bCachedEvalResult.GetValue() != bResult)
	{
		bCachedEvalResult = bResult;
		OnConditionValueChanged.Broadcast();
	}
}
