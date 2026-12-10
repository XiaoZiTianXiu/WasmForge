// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AssetDefinitionDefault.h"

#include "AssetDefinition_ClassTypeBase.generated.h"

class IClassTypeActions;

/** Base class for "class type" assets (C++ classes and Blueprints */
UCLASS(Abstract, MinimalAPI)
class UAssetDefinition_ClassTypeBase : public UAssetDefinitionDefault
{
	GENERATED_BODY()

public:
	// UAssetDefinition Begin
	virtual FAssetSupportResponse CanLocalize(const FAssetData& InAsset) const override
	{
		return FAssetSupportResponse::NotSupported();
	}
	UE_DEPRECATED_OVERRIDE(5.5, "Please use the new GetThumbnailActionOverlay function")
	ENGINEASSETDEFINITIONS_API virtual TSharedPtr<class SWidget> GetThumbnailOverlay(const FAssetData& AssetData) const override;
	// UAssetDefinition End

	/** Get the class type actions for this asset */
	virtual TWeakPtr<IClassTypeActions> GetClassTypeActions(const FAssetData& AssetData) const
	{
		return TWeakPtr<IClassTypeActions>();
	}
};
