// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NDIMediaOutputFactory.h"

#include "NDIMediaOutput.h"
#include "AssetTypeCategories.h"

/* UNDIMediaOutputFactory structors
 *****************************************************************************/

UNDIMediaOutputFactory::UNDIMediaOutputFactory(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = UNDIMediaOutput::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}


/* UFactory overrides
 *****************************************************************************/

UObject* UNDIMediaOutputFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<UNDIMediaOutput>(InParent, InClass, InName, Flags);
}


uint32 UNDIMediaOutputFactory::GetMenuCategories() const
{
	return EAssetTypeCategories::Media;
}


bool UNDIMediaOutputFactory::ShouldShowInNewMenu() const
{
	return true;
}
