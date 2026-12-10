// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BasicShallowWaterSubsystem.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(BasicShallowWaterSubsystem)

UBasicShallowWaterSubsystem::UBasicShallowWaterSubsystem()
{
}

bool UBasicShallowWaterSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	TObjectPtr<UShallowWaterSettings> TmpSettings = GetMutableDefault<UShallowWaterSettings>();
	if (TmpSettings && !TmpSettings->UseDefaultShallowWaterSubsystem)
	{
		return false;
	}
	else
	{
		return Super::ShouldCreateSubsystem(Outer);
	}	
}

bool UBasicShallowWaterSubsystem::IsShallowWaterAllowedToInitialize() const
{
	TObjectPtr<UShallowWaterSettings> TmpSettings = GetMutableDefault<UShallowWaterSettings>();
	if (TmpSettings)
	{
		return TmpSettings->UseDefaultShallowWaterSubsystem;
	}

	return false;
}
