// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ClothComponentEditorStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Interfaces/IPluginManager.h"

namespace UE::Chaos::ClothAsset
{
	TOptional<FClothComponentEditorStyle> FClothComponentEditorStyle::Singleton;

	FClothComponentEditorStyle::FClothComponentEditorStyle()
		: FSlateStyleSet("ClothComponentEditorStyle")
	{
		if (const TSharedPtr<IPlugin> ChaosClothAssetPlugin = IPluginManager::Get().GetModuleOwnerPlugin(UE_MODULE_NAME))
		{
			SetContentRoot(ChaosClothAssetPlugin->GetBaseDir() / TEXT("Resources"));

			Set("ClassIcon.ChaosClothComponent", new FSlateVectorImageBrush(RootToContentDir(TEXT("ClothAsset_16.svg")), FVector2D(16)));
			Set("ClassThumbnail.ChaosClothComponent", new FSlateVectorImageBrush(RootToContentDir(TEXT("ClothAsset_64.svg")), FVector2D(64)));

		}
		FSlateStyleRegistry::RegisterSlateStyle(*this);
	}

	FClothComponentEditorStyle::~FClothComponentEditorStyle()
	{
		FSlateStyleRegistry::UnRegisterSlateStyle(*this);
	}
}  // End namespace UE::Chaos::ClothAsset
