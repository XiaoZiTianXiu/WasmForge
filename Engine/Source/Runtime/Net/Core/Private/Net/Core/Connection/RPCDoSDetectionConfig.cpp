// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Net/Core/Connection/RPCDoSDetectionConfig.h"
#include "UObject/Class.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RPCDoSDetectionConfig)


/**
 * URPCDoSDetectionConfig
 */
URPCDoSDetectionConfig::URPCDoSDetectionConfig(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void URPCDoSDetectionConfig::OverridePerObjectConfigSection(FString& SectionName)
{
	SectionName = GetName() + TEXT(" ") + GetConfigSectionName();
}

URPCDoSDetectionConfig* URPCDoSDetectionConfig::Get(FName NetDriverName)
{
	UClass* ClassRef = URPCDoSDetectionConfig::StaticClass();
	URPCDoSDetectionConfig* ReturnVal = FindObject<URPCDoSDetectionConfig>(ClassRef, *NetDriverName.ToString());

	if (ReturnVal == nullptr)
	{
		ReturnVal = NewObject<URPCDoSDetectionConfig>(ClassRef, NetDriverName);
	}

	return ReturnVal;
}

const TCHAR* URPCDoSDetectionConfig::GetConfigSectionName()
{
	return TEXT("RPCDoSDetection");
}

