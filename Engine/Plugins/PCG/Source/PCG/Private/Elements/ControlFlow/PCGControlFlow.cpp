// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Elements/ControlFlow/PCGControlFlow.h"

#include "Internationalization/Text.h"
#include "UObject/Class.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGControlFlow)

FText FEnumSelector::GetDisplayName() const 
{
	return Class ? Class->GetDisplayNameTextByValue(Value) : FText{};
}

FString FEnumSelector::GetCultureInvariantDisplayName() const 
{
	return GetDisplayName().BuildSourceString();
}
