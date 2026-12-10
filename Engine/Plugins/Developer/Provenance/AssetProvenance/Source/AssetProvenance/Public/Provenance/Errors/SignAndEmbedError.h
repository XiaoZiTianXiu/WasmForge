// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::AssetProvenance
{
enum class ESignAndEmbedErrorCode : uint8
{
	/** There is no work-in-progress manifest to sign. Either nothing was ever imported, or the import failed to capture one. */
	NoProvenance,

	/** Nothing has been recorded into the work-in-progress manifest, so there is nothing a new manifest would say. */
	NothingToSign,

	/** The settings needed to sign are incomplete, or the credentials they point at could not be read. */
	SigningNotConfigured,

	/** One of the files could not be read or written. Says nothing about whether the manifest itself was signable. */
	IoError,

	/**
	 * Source control would not open the asset's package for edit, so signing into it was not attempted.
	 *
	 * Only where source control refused. A read-only file with source control disabled is an IoError, so that a user
	 * who is not running source control is not sent to check it.
	 */
	SourceControlRefused,

	/** The working manifest holds sensitive data, and the policy was RequireNone. */
	SensitiveDataNotStorable,

	/** The working manifest changed after its sensitive data was collected. Collect and store again. */
	SensitiveDataStale,

	/** A sensitive value has no stored record, or its URL is empty or another value's. Nothing was signed, so nothing was published. */
	SensitiveDataRecordMissing,

	/** Some otherwise unspecified error happened while signing or embedding. */
	GenericError,

	Count
};

struct FSignAndEmbedError
{
	ESignAndEmbedErrorCode ErrorCode;

	FSignAndEmbedError(ESignAndEmbedErrorCode InErrorCode)
		: ErrorCode(InErrorCode)
	{}
};
}
