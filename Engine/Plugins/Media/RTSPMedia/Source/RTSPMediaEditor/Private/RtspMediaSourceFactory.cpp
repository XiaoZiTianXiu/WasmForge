// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RtspMediaSourceFactory.h"

#include "AssetTypeCategories.h"
#include "RtspMediaSource.h"

URtspMediaSourceFactory::URtspMediaSourceFactory(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = URtspMediaSource::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}

UObject* URtspMediaSourceFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags InFlags, UObject* InContext, FFeedbackContext* InWarn)
{
	return NewObject<URtspMediaSource>(InParent, InClass, InName, InFlags);
}

uint32 URtspMediaSourceFactory::GetMenuCategories() const
{
	return EAssetTypeCategories::Media;
}

bool URtspMediaSourceFactory::ShouldShowInNewMenu() const
{
	return true;
}