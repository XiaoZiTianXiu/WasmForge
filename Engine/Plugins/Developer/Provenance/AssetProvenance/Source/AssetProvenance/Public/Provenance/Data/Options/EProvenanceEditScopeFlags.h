// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Misc/EnumClassFlags.h"

namespace UE::AssetProvenance
{
/**
 * What opening an edit of an asset's provenance data asks of closing it.
 *
 * Deliberately has no Default enumerator: an edit only dirties unless asked otherwise. @see EProvenanceSaveFlags for
 * the write itself.
 */
enum class EProvenanceEditScopeFlags : uint8
{
	None = 0,

	/**
	 * Writes the asset's package to disk when the edit closes. Without it the package is only marked dirty.
	 *
	 * Signing writes the package itself, so a sign with nothing recorded after it closes without saving again - saving
	 * would write over the region the signature covers. Recording after the sign brings the save back, since that data
	 * is newer than what was signed.
	 */
	SavePackageOnClose = 1 << 0
};
ENUM_CLASS_FLAGS(EProvenanceEditScopeFlags)
}
