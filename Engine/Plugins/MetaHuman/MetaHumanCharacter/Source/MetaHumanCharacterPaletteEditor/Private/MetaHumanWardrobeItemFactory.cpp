// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanWardrobeItemFactory.h"

#include "MetaHumanWardrobeItem.h"

#define LOCTEXT_NAMESPACE "MetaHumanWardrobeItemFactory"

UMetaHumanWardrobeItemFactory::UMetaHumanWardrobeItemFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UMetaHumanWardrobeItem::StaticClass();
}

UObject* UMetaHumanWardrobeItemFactory::FactoryCreateNew(UClass* InClass, UObject* InParent, FName InName, EObjectFlags InFlags, UObject* Context, FFeedbackContext* Warn)
{
	UMetaHumanWardrobeItem* NewWardrobeItem = NewObject<UMetaHumanWardrobeItem>(InParent, InClass, InName, InFlags | RF_Transactional);

	return NewWardrobeItem;
}

FText UMetaHumanWardrobeItemFactory::GetToolTip() const
{
	return LOCTEXT("MetaHumanWardrobeItemFactory_ToolTip", "MetaHuman Wardrobe Item");
}

#undef LOCTEXT_NAMESPACE
