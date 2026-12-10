// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EnvQueryItemType_SmartObject.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EnvQueryItemType_SmartObject)


UEnvQueryItemType_SmartObject::UEnvQueryItemType_SmartObject() 
{
	ValueSize = sizeof(FSmartObjectSlotEQSItem);
}

const FSmartObjectSlotEQSItem& UEnvQueryItemType_SmartObject::GetValue(const uint8* RawData)
{
	return GetValueFromMemory<FSmartObjectSlotEQSItem>(RawData);
}

void UEnvQueryItemType_SmartObject::SetValue(uint8* RawData, const FSmartObjectSlotEQSItem& Value)
{
	return SetValueInMemory<FSmartObjectSlotEQSItem>(RawData, Value);
}

FVector UEnvQueryItemType_SmartObject::GetItemLocation(const uint8* RawData) const
{
	return UEnvQueryItemType_SmartObject::GetValue(RawData).Location;
}

FString UEnvQueryItemType_SmartObject::GetDescription(const uint8* RawData) const
{
	const FSmartObjectSlotEQSItem& Item = GetValue(RawData);
	return FString::Printf(TEXT("%s %s"), *Super::GetDescription(RawData), *LexToString(Item.SlotHandle));
}
