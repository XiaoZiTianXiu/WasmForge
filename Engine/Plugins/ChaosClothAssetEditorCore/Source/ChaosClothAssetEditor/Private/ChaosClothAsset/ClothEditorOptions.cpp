// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosClothAsset/ClothEditorOptions.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ClothEditorOptions)

UChaosClothEditorOptions::UChaosClothEditorOptions(class FObjectInitializer const& ObjectInitializer)
{
	bClothAssetsOpenInDataflowEditor = false;
	ConstructionViewportMousePanButton = EConstructionViewportMousePanButton::Right;
}

FName UChaosClothEditorOptions::GetCategoryName() const
{
	return TEXT("Plugins");
}

#if WITH_EDITOR

FText UChaosClothEditorOptions::GetSectionText() const
{
	return NSLOCTEXT("ChaosClothEditorPlugin", "ChaosClothEditorSettingsSection", "Chaos Cloth Editor");
}

#endif
