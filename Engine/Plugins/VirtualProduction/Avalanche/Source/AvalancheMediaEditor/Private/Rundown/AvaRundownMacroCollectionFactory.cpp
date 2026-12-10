// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Rundown/AvaRundownMacroCollectionFactory.h"

#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "Rundown/AvaRundownMacroCollection.h"

UAvaRundownMacroCollectionFactory::UAvaRundownMacroCollectionFactory()
{
	SupportedClass = UAvaRundownMacroCollection::StaticClass();
	bCreateNew = true;
	bEditAfterNew = true;
	bEditorImport = false;
}

uint32 UAvaRundownMacroCollectionFactory::GetMenuCategories() const
{
	const IAssetTools& AssetTools = FAssetToolsModule::GetModule().Get();
	return AssetTools.FindAdvancedAssetCategory("MotionDesignCategory");
}

UObject* UAvaRundownMacroCollectionFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags
	, UObject* Context, FFeedbackContext* Warn)
{
	if (ensure(SupportedClass == Class))
	{
		return NewObject<UAvaRundownMacroCollection>(InParent, Name, Flags);
	}
	return nullptr;
}

FString UAvaRundownMacroCollectionFactory::GetDefaultNewAssetName() const
{
	return TEXT("NewRundownMacros");
}
