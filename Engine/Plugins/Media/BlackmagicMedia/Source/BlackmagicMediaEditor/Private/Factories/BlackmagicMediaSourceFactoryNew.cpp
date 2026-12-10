// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlackmagicMediaSourceFactoryNew.h"

#include "AssetTypeCategories.h"
#include "BlackmagicMediaSource.h"


/* UBlackmagicMediaSourceFactoryNew structors
 *****************************************************************************/

UBlackmagicMediaSourceFactoryNew::UBlackmagicMediaSourceFactoryNew(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = UBlackmagicMediaSource::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}


/* UFactory overrides
 *****************************************************************************/

UObject* UBlackmagicMediaSourceFactoryNew::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	UBlackmagicMediaSource* Source = NewObject<UBlackmagicMediaSource>(InParent, InClass, InName, Flags);
	Source->AssignDefaultConfiguration();
	return Source;
}


uint32 UBlackmagicMediaSourceFactoryNew::GetMenuCategories() const
{
	return EAssetTypeCategories::Media;
}


bool UBlackmagicMediaSourceFactoryNew::ShouldShowInNewMenu() const
{
	return true;
}
