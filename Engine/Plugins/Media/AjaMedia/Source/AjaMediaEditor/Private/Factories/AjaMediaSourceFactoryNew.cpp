// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AjaMediaSourceFactoryNew.h"

#include "AssetTypeCategories.h"
#include "AjaMediaSource.h"


/* UAjaMediaSourceFactoryNew structors
 *****************************************************************************/

UAjaMediaSourceFactoryNew::UAjaMediaSourceFactoryNew(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = UAjaMediaSource::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}


/* UFactory overrides
 *****************************************************************************/

UObject* UAjaMediaSourceFactoryNew::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UAjaMediaSource>(InParent, InClass, InName, Flags);
}


uint32 UAjaMediaSourceFactoryNew::GetMenuCategories() const
{
	return EAssetTypeCategories::Media;
}


bool UAjaMediaSourceFactoryNew::ShouldShowInNewMenu() const
{
	return true;
}
