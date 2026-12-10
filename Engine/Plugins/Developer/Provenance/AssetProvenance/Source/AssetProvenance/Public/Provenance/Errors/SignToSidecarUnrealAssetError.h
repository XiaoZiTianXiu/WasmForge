// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::AssetProvenance
{
enum class ESignToSidecarUnrealAssetErrorCode : uint8
{
	/** The asset has recorded nothing and continues nothing, so there is no provenance to sign. */
	NoProvenance,

	/** The settings needed to sign are incomplete, or the credentials they point at could not be read. */
	SigningNotConfigured,

	/** One of the files could not be read or written. Says nothing about whether the manifest itself was signable. */
	IoError,

	/** The asset holds sensitive data, but the project settings name no storage service. */
	SensitiveDataNotStorable,

	/** The asset holds sensitive data, and the storage service the project settings name is not registered. Nothing was signed. */
	SensitiveDataServiceNotRegistered,

	/** The storage service could not store or commit the asset's sensitive data, so no sidecar was written. */
	SensitiveDataStoreFailed,

	/** The working manifest changed after its sensitive data was collected. */
	SensitiveDataStale,

	/** A sensitive value has no stored record. Nothing was signed, so nothing was published. */
	SensitiveDataRecordMissing,

	/** Some otherwise unspecified error happened while signing. */
	GenericError,

	/** An edit of this asset is open, so the work-in-progress manifest may hold only part of what the edit records. Close the edit and sign afterwards. */
	EditInProgress,

	Count
};

struct FSignToSidecarUnrealAssetError
{
	ESignToSidecarUnrealAssetErrorCode ErrorCode;

	FSignToSidecarUnrealAssetError(ESignToSidecarUnrealAssetErrorCode InErrorCode)
		: ErrorCode(InErrorCode)
	{}
};
}
