// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::AssetProvenance
{
enum class EAttachProvenanceErrorCode : uint8
{
	/**
	 * The asset already carries provenance data.
	 *
	 * An asset's provenance is its history, and starting a second one would discard the first. Reach for FindProvenance
	 * and record into what is already there.
	 */
	AlreadyHasProvenance,

	/** Another object in the same package already holds this package's provenance data. @see EFindProvenanceErrorCode. */
	OwnedByAnotherObject,

	/** The asset does not implement IInterface_AssetUserData, so there is nowhere on it for provenance data to live. */
	NotUserDataOwner,

	/** Some otherwise unspecified error happened while attaching. The reason is already logged. */
	GenericError,

	Count
};

/** Explains why provenance data could not be bound to an asset. */
struct FAttachProvenanceError
{
	EAttachProvenanceErrorCode ErrorCode;

	FAttachProvenanceError(EAttachProvenanceErrorCode InErrorCode)
		: ErrorCode(InErrorCode)
	{}
};
}
