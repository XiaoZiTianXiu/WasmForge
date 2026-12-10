// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Factories/ProxyMediaSourceFactoryNew.h"
#include "AssetTypeCategories.h"
#include "MediaAssets/ProxyMediaSource.h"


/* UProxyMediaSourceFactoryNew structors
 *****************************************************************************/

UProxyMediaSourceFactoryNew::UProxyMediaSourceFactoryNew(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = UProxyMediaSource::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}


/* UFactory interface
 *****************************************************************************/

UObject* UProxyMediaSourceFactoryNew::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UProxyMediaSource>(InParent, InClass, InName, Flags);
}


uint32 UProxyMediaSourceFactoryNew::GetMenuCategories() const
{
	return EAssetTypeCategories::Media;
}


bool UProxyMediaSourceFactoryNew::ShouldShowInNewMenu() const
{
	return true;
}
