// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintMovementModifierLogic.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(BlueprintMovementModifierLogic)

void UBlueprintMovementModifierLogic::GetGameplayTags(const FMovementModifierInstancedData& InstanceData, FGameplayTagContainer& InOutTags) const
{
	InOutTags.AppendTags(GameplayTags);
}
