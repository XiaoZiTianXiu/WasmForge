// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::AssetProvenance
{
enum class ERemoveProvenanceErrorCode : uint8
{
	/** The asset's provenance has an open edit scope. Removing it would discard what that edit is about to write back. */
	EditInProgress,

	/** Another object in the same package holds this package's provenance data. @see EFindProvenanceErrorCode. */
	OwnedByAnotherObject,

	/** Some otherwise unspecified error happened while removing. The reason is already logged. */
	GenericError,

	Count
};

/** Explains why provenance data could not be removed from an asset. */
struct FRemoveProvenanceError
{
	ERemoveProvenanceErrorCode ErrorCode;

	FRemoveProvenanceError(ERemoveProvenanceErrorCode InErrorCode)
		: ErrorCode(InErrorCode)
	{}
};
}
