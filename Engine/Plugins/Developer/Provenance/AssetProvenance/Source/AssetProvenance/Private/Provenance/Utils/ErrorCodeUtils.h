// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Misc/Optional.h"
#include "Provenance/Interface/Asset/EUnstorableSensitiveDataOutcome.h"

namespace UE::AssetProvenance
{
enum class ECaptureAsIngredientErrorCode : uint8;
enum class ECaptureAsIngredientUnrealAssetErrorCode : uint8;
enum class ESignAndEmbedErrorCode : uint8;
enum class ESignAndEmbedUnrealAssetErrorCode : uint8;
enum class ESignToSidecarErrorCode : uint8;
enum class ESignToSidecarUnrealAssetErrorCode : uint8;
enum class ESignUnrealAssetErrorCode : uint8;
enum class ESensitiveSigningError : uint8;
enum class ESensitiveProvenanceRetrievalErrorCode : uint8;
}

namespace UE::AssetProvenance::Sensitivity
{
enum class ESensitiveDataRetrievalErrorCode : uint8;
}

namespace UE::AssetProvenance::ErrorCodeUtils
{
ECaptureAsIngredientUnrealAssetErrorCode ToCaptureAsIngredientUnrealAssetErrorCode(ECaptureAsIngredientErrorCode InErrorCode);

/** For a capture that had to sign first: passes on the sensitive-data codes, and reports every other failure as GenericError. */
ECaptureAsIngredientUnrealAssetErrorCode ToCaptureAsIngredientUnrealAssetErrorCode(ESignUnrealAssetErrorCode InErrorCode);

ESignAndEmbedUnrealAssetErrorCode ToSignAndEmbedUnrealAssetErrorCode(ESignAndEmbedErrorCode InErrorCode);
ESignToSidecarUnrealAssetErrorCode ToSignToSidecarUnrealAssetErrorCode(ESignToSidecarErrorCode InErrorCode);
ESignUnrealAssetErrorCode ToSignUnrealAssetErrorCode(ESignAndEmbedErrorCode InErrorCode);

ESignAndEmbedUnrealAssetErrorCode ToSignAndEmbedUnrealAssetErrorCode(ESensitiveSigningError InError);
ESignToSidecarUnrealAssetErrorCode ToSignToSidecarUnrealAssetErrorCode(ESensitiveSigningError InError);
ESignUnrealAssetErrorCode ToSignUnrealAssetErrorCode(ESensitiveSigningError InError);

/** @return What to report for an asset not signed because of InError, or unset when its sensitive data is not the reason. */
TOptional<EUnstorableSensitiveDataOutcome> ToUnstorableSensitiveDataOutcome(ESensitiveSigningError InError);

ESensitiveProvenanceRetrievalErrorCode ToSensitiveProvenanceRetrievalErrorCode(Sensitivity::ESensitiveDataRetrievalErrorCode InErrorCode);
}
