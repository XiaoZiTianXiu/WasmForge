// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AssetTypeActions_Base.h"

class UHeightfieldMinMaxTexture;

/** Asset actions setup for UHeightfieldMinMaxTexture */
class FAssetTypeActions_HeightfieldMinMaxTexture : public FAssetTypeActions_Base
{
public:
	FAssetTypeActions_HeightfieldMinMaxTexture() {}

protected:
	//~ Begin IAssetTypeActions Interface.
	virtual UClass* GetSupportedClass() const override;
	virtual FText GetName() const override;
	virtual FColor GetTypeColor() const override;
	virtual uint32 GetCategories() override;
	//~ End IAssetTypeActions Interface.
};
