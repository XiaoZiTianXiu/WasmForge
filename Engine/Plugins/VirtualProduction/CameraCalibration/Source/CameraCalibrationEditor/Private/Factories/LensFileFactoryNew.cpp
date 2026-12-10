// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Factories/LensFileFactoryNew.h"

#include "AssetToolsModule.h"
#include "LensFile.h"


/* ULensFileFactoryNew structors
 *****************************************************************************/

ULensFileFactoryNew::ULensFileFactoryNew()
{
	SupportedClass = ULensFile::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
}


/* UFactory interface
 *****************************************************************************/

UObject* ULensFileFactoryNew::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	return NewObject<ULensFile>(InParent, InClass, InName, Flags);
}


uint32 ULensFileFactoryNew::GetMenuCategories() const
{
	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	return AssetTools.FindAdvancedAssetCategory("VirtualProduction");
}


bool ULensFileFactoryNew::ShouldShowInNewMenu() const
{
	return true;
}
