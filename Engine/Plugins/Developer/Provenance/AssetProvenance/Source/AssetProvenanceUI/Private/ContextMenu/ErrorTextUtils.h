// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Internationalization/Text.h"

struct FAssetData;

namespace UE::AssetProvenance
{
enum class EAddIngredientErrorCode : uint8;
enum class EAttachProvenanceErrorCode : uint8;
enum class ECaptureAsIngredientUnrealAssetErrorCode : uint8;
enum class EFindProvenanceErrorCode : uint8;
enum class ERecordThumbnailErrorCode : uint8;
enum class ESignAndEmbedUnrealAssetErrorCode : uint8;
enum class ESignToSidecarUnrealAssetErrorCode : uint8;
enum class ESignUnrealAssetErrorCode : uint8;
}

namespace UE::AssetProvenanceUI::ErrorTextUtils
{
FText GetAttachErrorText(AssetProvenance::EAttachProvenanceErrorCode InErrorCode, const FString& InAssetPath);
FText GetFindErrorText(AssetProvenance::EFindProvenanceErrorCode InErrorCode, const FString& InAssetPath);
FText GetSignAndEmbedErrorText(AssetProvenance::ESignAndEmbedUnrealAssetErrorCode InErrorCode, const FString& InDestinationPath);
FText GetSignToSidecarErrorText(AssetProvenance::ESignToSidecarUnrealAssetErrorCode InErrorCode, const FString& InSidecarPath);
FText GetSignUnrealAssetErrorText(AssetProvenance::ESignUnrealAssetErrorCode InErrorCode, const FString& InPackagePath);
FText GetRecordThumbnailErrorText(AssetProvenance::ERecordThumbnailErrorCode InErrorCode, const FString& InAssetPath);

/**
 * @param InIngredientName What to call the ingredient in the message. An FText rather than the asset it came from,
 * because an ingredient need not be an asset: a file has only a name on disk to be called by.
 */
FText GetAddIngredientErrorText(
	AssetProvenance::EAddIngredientErrorCode InErrorCode,
	const FString& InIngredientId,
	const FText& InIngredientName,
	const FAssetData& InTargetAsset
	);

FText GetCaptureAsIngredientErrorText(AssetProvenance::ECaptureAsIngredientUnrealAssetErrorCode InErrorCode, const FAssetData& InIngredientAsset);
}
