// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Module/AnimNextModuleContextData.h"
#include "Module/AnimNextModuleInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextModuleContextData)

FAnimNextModuleContextData::FAnimNextModuleContextData(FAnimNextModuleInstance& InInstance, FName InEventName, float InDeltaTime)
	: FUAFAssetContextData(InInstance, InEventName, InDeltaTime)
{
}

UObject* FAnimNextModuleContextData::GetObject() const
{
	return GetInstance().As<FAnimNextModuleInstance>().GetObject();
}

FAnimNextModuleInstance& FAnimNextModuleContextData::GetModuleInstance() const
{
	return GetInstance().As<FAnimNextModuleInstance>();
}