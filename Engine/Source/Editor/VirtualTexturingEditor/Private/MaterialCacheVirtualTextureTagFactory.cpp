// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MaterialCacheVirtualTextureTagFactory.h"
#include "MaterialCache/MaterialCacheVirtualTextureTag.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MaterialCacheVirtualTextureTagFactory)

UMaterialCacheVirtualTextureTagFactory::UMaterialCacheVirtualTextureTagFactory(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SupportedClass = UMaterialCacheVirtualTextureTag::StaticClass();
	
	bCreateNew    = true;
	bEditAfterNew = true;
	bEditorImport = false;
}

UObject* UMaterialCacheVirtualTextureTagFactory::FactoryCreateNew(UClass* Class, UObject* InParent, FName Name, EObjectFlags Flags, UObject* Context, FFeedbackContext* Warn)
{
	UMaterialCacheVirtualTextureTag* Tag = NewObject<UMaterialCacheVirtualTextureTag>(InParent, Class, Name, Flags);
	check(Tag);
	return Tag;
}
