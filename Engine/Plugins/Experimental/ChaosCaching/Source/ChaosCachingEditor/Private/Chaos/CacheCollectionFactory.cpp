// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Chaos/CacheCollectionFactory.h"

#include "Chaos/CacheCollection.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CacheCollectionFactory)

UCacheCollectionFactory::UCacheCollectionFactory()
{
	SupportedClass = UChaosCacheCollection::StaticClass();
}

bool UCacheCollectionFactory::CanCreateNew() const
{
	return true;
}

bool UCacheCollectionFactory::FactoryCanImport(const FString& Filename)
{
	return false;
}

UObject* UCacheCollectionFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags,
												   UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UChaosCacheCollection>(InParent, InClass, InName, Flags);
}

bool UCacheCollectionFactory::ShouldShowInNewMenu() const
{
	return true;
}

bool UCacheCollectionFactory::ConfigureProperties()
{
	return true;
}
