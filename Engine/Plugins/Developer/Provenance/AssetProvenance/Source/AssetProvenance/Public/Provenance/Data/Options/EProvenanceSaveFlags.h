// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Misc/EnumClassFlags.h"

namespace UE::AssetProvenance
{
/**
 * What happens to the asset's package once provenance data has been written onto it.
 *
 * Deliberately has no Default enumerator: attaching data saves by default, so each function states its own at its
 * signature. @see EProvenanceEditScopeFlags for what an edit asks of closing.
 */
enum class EProvenanceSaveFlags : uint8
{
	None = 0,

	/** Writes the asset's package to disk, checking it out from source control if needed. Without it the package is only marked dirty. */
	SavePackage = 1 << 0
};
ENUM_CLASS_FLAGS(EProvenanceSaveFlags)
}
