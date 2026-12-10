// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ScriptableToolBehavior.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ScriptableToolBehavior)

void UScriptableToolBehavior::SetDefaultPriority(const FInputCapturePriority& Priority)
{
	GetWrappedBehavior()->SetDefaultPriority(Priority);
}


