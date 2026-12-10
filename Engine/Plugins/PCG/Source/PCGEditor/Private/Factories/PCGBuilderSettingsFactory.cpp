// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PCGBuilderSettingsFactory.h"
#include "WorldPartitionBuilder/PCGBuilderSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGBuilderSettingsFactory)

UPCGBuilderSettingsFactory::UPCGBuilderSettingsFactory()
{
	SupportedClass = UPCGBuilderSettings::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

UObject* UPCGBuilderSettingsFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UPCGBuilderSettings>(InParent, InClass, InName, Flags);
}

bool UPCGBuilderSettingsFactory::ShouldShowInNewMenu() const
{
	return true;
}
