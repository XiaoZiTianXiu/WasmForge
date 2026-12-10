// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::AssetProvenance
{
enum class ESignToSidecarErrorCode : uint8
{
	/** The asset has recorded nothing and continues nothing, so there is no provenance to sign. */
	NoProvenance,

	/** The settings needed to sign are incomplete, or the credentials they point at could not be read. */
	SigningNotConfigured,

	/** One of the files could not be read or written. Says nothing about whether the manifest itself was signable. */
	IoError,

	/** The working manifest holds sensitive data, and the policy was RequireNone. */
	SensitiveDataNotStorable,

	/** The working manifest changed after its sensitive data was collected. Collect and store again. */
	SensitiveDataStale,

	/** A sensitive value has no stored record, or its URL is empty or another value's. Nothing was signed, so nothing was published. */
	SensitiveDataRecordMissing,

	/** Some otherwise unspecified error happened while signing. */
	GenericError,

	Count
};

struct FSignToSidecarError
{
	ESignToSidecarErrorCode ErrorCode;

	FSignToSidecarError(ESignToSidecarErrorCode InErrorCode)
		: ErrorCode(InErrorCode)
	{}
};
}
