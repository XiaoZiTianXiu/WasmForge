// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::AssetProvenance
{
enum class ESignAndEmbedUnrealAssetErrorCode : uint8
{
	/** There is no work-in-progress manifest to sign. Either nothing was ever imported, or the import failed to capture one. */
	NoProvenance,

	/** Nothing has been recorded into the work-in-progress manifest, so there is nothing a new manifest would say. */
	NothingToSign,

	/** The settings needed to sign are incomplete, or the credentials they point at could not be read. */
	SigningNotConfigured,

	/** One of the files could not be read or written. Says nothing about whether the manifest itself was signable. */
	IoError,

	/** Source control would not open the destination for edit, so signing into it was not attempted. */
	SourceControlRefused,

	/** The asset holds sensitive data, but the project settings name no storage service. */
	SensitiveDataNotStorable,

	/** The asset holds sensitive data, and the storage service the project settings name is not registered. Nothing was signed. */
	SensitiveDataServiceNotRegistered,

	/** The storage service could not store or commit the asset's sensitive data, so nothing was written. */
	SensitiveDataStoreFailed,

	/** The working manifest changed after its sensitive data was collected. */
	SensitiveDataStale,

	/** A sensitive value has no stored record. Nothing was signed, so nothing was published. */
	SensitiveDataRecordMissing,

	/** Some otherwise unspecified error happened while signing or embedding. */
	GenericError,

	Count
};

struct FSignAndEmbedUnrealAssetError
{
	ESignAndEmbedUnrealAssetErrorCode ErrorCode;

	FSignAndEmbedUnrealAssetError(ESignAndEmbedUnrealAssetErrorCode InErrorCode)
		: ErrorCode(InErrorCode)
	{}
};
}
