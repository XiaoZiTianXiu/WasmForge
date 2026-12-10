// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

//virtual FColor GetTypeColor() const override { return FColor(62, 140, 35); }
//virtual uint32 GetCategories() override { return EAssetTypeCategories::Misc; }
//virtual bool IsImportedAsset() const override { return true; }

namespace UE::AssetTools
{
	ASSETTOOLS_API void ExecuteFindSourceFileInExplorer(TArray<FString> Filenames, TArray<FString> OverrideExtensions);
	ASSETTOOLS_API bool CanExecuteFindSourceFileInExplorer(TArray<FString> Filenames, TArray<FString> OverrideExtensions);
}
