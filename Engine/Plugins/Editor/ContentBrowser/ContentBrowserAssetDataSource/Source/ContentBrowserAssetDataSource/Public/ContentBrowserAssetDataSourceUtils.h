// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "AssetRegistry/AssetData.h"

#define UE_API CONTENTBROWSERASSETDATASOURCE_API

namespace UE::Editor::ContentBrowserAssetDataSource
{
	UE_API int32 CaptureThumbnail(const TArray<FAssetData>& InAssets);
	UE_API bool CanCaptureThumbnail(const TArray<FAssetData>& InAssets);
}

#undef UE_API
