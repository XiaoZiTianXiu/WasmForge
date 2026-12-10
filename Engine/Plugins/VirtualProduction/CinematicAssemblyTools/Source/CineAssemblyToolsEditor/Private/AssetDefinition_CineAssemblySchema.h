// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AssetDefinition.h"

#include "AssetDefinition_CineAssemblySchema.generated.h"

/** Asset definition for a UCineAssemblySchema asset */
UCLASS()
class UAssetDefinition_CineAssemblySchema : public UAssetDefinition
{
	GENERATED_BODY()

protected:
	// Begin UAssetDefinition Interface
	virtual TSoftClassPtr<UObject> GetAssetClass() const override;
	virtual FText GetAssetDisplayName() const override;
	virtual FLinearColor GetAssetColor() const override;
	virtual TConstArrayView<FAssetCategoryPath> GetAssetCategories() const override;
	virtual const FSlateBrush* GetThumbnailBrush(const FAssetData& InAssetData, const FName InClassName) const override;
	virtual EAssetCommandResult OpenAssets(const FAssetOpenArgs& OpenArgs) const override;
	virtual FAssetSupportResponse CanRename(const FAssetData& InAsset) const override;
	// End UAssetDefinition Interface
};
