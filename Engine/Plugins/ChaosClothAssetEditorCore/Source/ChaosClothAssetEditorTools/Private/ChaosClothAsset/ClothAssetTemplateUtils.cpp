// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosClothAsset/ClothAssetTemplateUtils.h"

#include "Dataflow/DataflowTemplateRegistry.h"
#include "Textures/SlateIcon.h"
#include "UObject/SoftObjectPath.h"

#define LOCTEXT_NAMESPACE "ClothAssetTemplateUtils"

namespace UE::Chaos::ClothAsset
{
	void RegisterClothAssetTemplates(const UClass* AssetClass)
	{
		const FSlateIcon ChaosClothAssetIcon("ClothAssetEditorStyle", "ClassThumbnail.ChaosClothAsset");

		FDataflowTemplateRegistry::Get().RegisterTemplateAsset(
			AssetClass,
			{
				.AssetPath = FSoftObjectPath(TEXT("/ChaosClothAsset/DF_EmptyClothAssetTemplate.DF_EmptyClothAssetTemplate")),
				.DisplayName = LOCTEXT("SelectEmptyTemplate", "Empty Dataflow"),
				.Tooltip = LOCTEXT("SelectEmptyTemplateTooltip", "Add an empty Dataflow graph with a Cloth Asset Terminal node.\n(Requires the ChaosClothAssetDataflowNodes plug-in.)"),
				.Icon = ChaosClothAssetIcon
			});

		FDataflowTemplateRegistry::Get().RegisterTemplateAsset(
			AssetClass,
			{
				.AssetPath = FSoftObjectPath(TEXT("/ChaosClothAsset/DF_StaticMeshClothTemplate.DF_StaticMeshClothTemplate")),
				.DisplayName = LOCTEXT("SelectStaticMeshClothTemplate", "Static Mesh Cloth"),
				.Tooltip = LOCTEXT("SelectStaticMeshClothTemplateTooltip", "Add a Dataflow graph that builds a Cloth Asset from Static Meshes.\n(Requires the ChaosClothAssetDataflowNodes plug-in.)"),
				.Icon = ChaosClothAssetIcon
			});

		FDataflowTemplateRegistry::Get().RegisterTemplateAsset(
			AssetClass,
			{
				.AssetPath = FSoftObjectPath(TEXT("/ChaosClothAsset/DF_SkeletalMeshClothTemplate.DF_SkeletalMeshClothTemplate")),
				.DisplayName = LOCTEXT("SelectSkeletalMeshClothTemplate", "Skeletal Mesh Cloth"),
				.Tooltip = LOCTEXT("SelectSkeletalMeshClothTemplateTooltip", "Add a Dataflow graph that builds a Cloth Asset from Skeletal Meshes.\n(Requires the ChaosClothAssetDataflowNodes plug-in.)"),
				.Icon = ChaosClothAssetIcon
			});

		FDataflowTemplateRegistry::Get().RegisterTemplateAsset(
			AssetClass,
			{
				.AssetPath = FSoftObjectPath(TEXT("/ChaosClothAsset/ClothAssetTemplate.ClothAssetTemplate")),
				.DisplayName = LOCTEXT("SelectUsdClothTemplate", "USD Cloth"),
				.Tooltip = LOCTEXT("SelectUsdClothTemplateTooltip", "Add a Dataflow graph that builds a Cloth Asset from an imported USD Cloth.\n(Requires the ChaosClothAssetDataflowNodes and ChaosClothAssetUsdDataflowNodes plug-ins.)"),
				.Icon = ChaosClothAssetIcon
			});
	}
}

#undef LOCTEXT_NAMESPACE
