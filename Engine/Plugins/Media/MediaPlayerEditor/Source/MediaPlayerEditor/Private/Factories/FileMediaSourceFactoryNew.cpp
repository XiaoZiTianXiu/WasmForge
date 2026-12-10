// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Factories/FileMediaSourceFactoryNew.h"
#include "AssetTypeCategories.h"
#include "FileMediaSource.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(FileMediaSourceFactoryNew)


/* UFileMediaSourceFactoryNew structors
 *****************************************************************************/

UFileMediaSourceFactoryNew::UFileMediaSourceFactoryNew(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = UFileMediaSource::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}


/* UFactory interface
 *****************************************************************************/

UObject* UFileMediaSourceFactoryNew::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UFileMediaSource>(InParent, InClass, InName, Flags);
}


uint32 UFileMediaSourceFactoryNew::GetMenuCategories() const
{
	return EAssetTypeCategories::Media;
}


bool UFileMediaSourceFactoryNew::ShouldShowInNewMenu() const
{
	return true;
}

