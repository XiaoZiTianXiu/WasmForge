// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dataflow/DataflowAssetFactory.h"

#include "Dataflow/DataflowObject.h"
#include "HAL/IConsoleManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DataflowAssetFactory)



UDataflowAssetFactory::UDataflowAssetFactory()
{
	SupportedClass = UDataflow::StaticClass();
}

bool UDataflowAssetFactory::CanCreateNew() const
{
	return true;
}

bool UDataflowAssetFactory::FactoryCanImport(const FString& Filename)
{
	return false;
}

UObject* UDataflowAssetFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags,
												   UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UDataflow>(InParent, InClass, InName, Flags);
}

bool UDataflowAssetFactory::ShouldShowInNewMenu() const
{
	return true;
}

bool UDataflowAssetFactory::ConfigureProperties()
{
	return true;
}

