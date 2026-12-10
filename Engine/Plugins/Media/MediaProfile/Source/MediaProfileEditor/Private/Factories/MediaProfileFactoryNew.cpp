// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Factories/MediaProfileFactoryNew.h"
#include "AssetTypeCategories.h"
#include "Profile/MediaProfile.h"


/* UMediaProfileFactoryNew structors
 *****************************************************************************/

UMediaProfileFactoryNew::UMediaProfileFactoryNew(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = UMediaProfile::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}


/* UFactory interface
 *****************************************************************************/

UObject* UMediaProfileFactoryNew::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UMediaProfile>(InParent, InClass, InName, Flags);
}


uint32 UMediaProfileFactoryNew::GetMenuCategories() const
{
	return EAssetTypeCategories::Media;
}


bool UMediaProfileFactoryNew::ShouldShowInNewMenu() const
{
	return true;
}
