// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace LoreSourceControlMetadata
{

/// <summary>
/// Extracts the metadata Lore requires from the package to disk
/// </summary>
/// <param name="InPackagePath">Absolute file path to the package</param>
/// <param name="InMetadataPath">Path where to store the metadata. If this is an empty string, no metadata will be extracted</param>
/// <param name="InThumbnailPath">Path where to store the thumbnail. If this is an empty string, no thumbnail will be extracted</param>
/// <param name="OutAssetName">Asset name output.</param>
/// <param name="OutAssetClass">Asset class output.</param>
/// <returns></returns>
bool ExtractMetadata(
	const FString& InPackagePath,
	const FString& InMetadataPath,
	const FString& InThumbnailPath
);
bool ExtractMetadata(
	const FString& InPackagePath,
	const FString& InMetadataPath,
	const FString& InThumbnailPath,
	FString& OutAssetName,
	FString& OutAssetClass);

/// <summary>
/// Extracts the metadata Lore requires on a set of files
/// </summary>
void ExtractMetadata(
	const TArray<FString>& InFiles,
	TArray<FString>& OutMetaFiles,
	TArray<FString>& OutAssetNames,
	TArray<FString>& OutAssetClasses,
	TArray<FString>& OutMetaJsonPaths,
	TArray<FString>& OutThumbnailPaths,
	TArray<FString>& OutMessages,
	TArray<FString>& OutWarnings,
	TArray<FString>& OutErrors);

}