// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::AssetProvenance
{
enum class EFindProvenanceErrorCode : uint8
{
	/** No provenance data exists. */
	NoProvenance,

	/**
	 * Another object in the same package already holds this package's provenance data.
	 *
	 * A package records the provenance of the thing it stores, and that is one thing. So the first object asked for
	 * becomes the one the data belongs to, and the rest are told to ask that one.
	 */
	OwnedByAnotherObject,

	/** Some otherwise unspecified error happened while trying to obtain the provenance data from the asset. */
	GenericError,

	Count
};

struct FFindProvenanceError
{
	EFindProvenanceErrorCode ErrorCode;

	FFindProvenanceError(EFindProvenanceErrorCode InErrorCode)
		: ErrorCode(InErrorCode)
	{}
};
}
