// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#define UE_API FAB_API

class FAssetUtils
{
public:
	static UE_API void SanitizeFolderName(FString& AssetID);
	static UE_API void SanitizePath(FString& Path);
	static UE_API bool Unzip(const FString& Path, const FString& TargetPath);
	static UE_API void ScanForAssets(const FString& FolderPath);
	static UE_API void SyncContentBrowserToFolder(const FString& FolderPath, const bool bFocusContentBrowser = true);
	static UE_API void SyncContentBrowserToFolders(const TArray<FString>& Folders, const bool bFocusContentBrowser = true);
};

#undef UE_API
