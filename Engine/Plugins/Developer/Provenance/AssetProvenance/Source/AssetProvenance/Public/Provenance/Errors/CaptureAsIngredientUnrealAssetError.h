// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::AssetProvenance
{
enum class ECaptureAsIngredientUnrealAssetErrorCode : uint8
{
	/** A new manifest must be generated first. For example, the working manifest has actions added to it that need to be reflected. */
	NeedsManifest,

	/** Capturing had to sign the asset first, and it holds sensitive data the project settings name no storage service for. */
	SensitiveDataNotStorable,

	/** Capturing had to sign the asset first, and the storage service the project settings name for its sensitive data is not registered. */
	SensitiveDataServiceNotRegistered,

	/** Capturing had to sign the asset first, and the storage service could not store or commit its sensitive data. */
	SensitiveDataStoreFailed,

	/** Capturing had to sign the asset first, and its working manifest changed after its sensitive data was collected. */
	SensitiveDataStale,

	/** Capturing had to sign the asset first, and a sensitive value had no stored record. */
	SensitiveDataRecordMissing,

	/** Some otherwise unspecified error happened while capturing. Says nothing about whether the asset was capturable. */
	GenericError,

	/**
	 * An edit of this asset is open, so there is no version of it that holds still long enough to be referenced.
	 *
	 * Close the edit and capture afterwards. Capturing mid-edit would hand out a version the very next recorded action
	 * invalidates.
	 */
	EditInProgress,

	Count
};

/** Explains why an asset cannot be used as an ingredient. */
struct FCaptureAsIngredientUnrealAssetError
{
	ECaptureAsIngredientUnrealAssetErrorCode ErrorCode;

	FCaptureAsIngredientUnrealAssetError(ECaptureAsIngredientUnrealAssetErrorCode InErrorCode)
		: ErrorCode(InErrorCode)
	{}
};
}
