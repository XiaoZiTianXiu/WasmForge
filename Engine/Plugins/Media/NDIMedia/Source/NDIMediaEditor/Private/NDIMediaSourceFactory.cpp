// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NDIMediaSourceFactory.h"

#include "AssetTypeCategories.h"
#include "NDIMediaSource.h"

UNDIMediaSourceFactory::UNDIMediaSourceFactory(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = UNDIMediaSource::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

UObject* UNDIMediaSourceFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags InFlags, UObject* InContext, FFeedbackContext* InWarn)
{
	return NewObject<UNDIMediaSource>(InParent, InClass, InName, InFlags);
}

uint32 UNDIMediaSourceFactory::GetMenuCategories() const
{
	return EAssetTypeCategories::Media;
}

bool UNDIMediaSourceFactory::ShouldShowInNewMenu() const
{
	return true;
}
