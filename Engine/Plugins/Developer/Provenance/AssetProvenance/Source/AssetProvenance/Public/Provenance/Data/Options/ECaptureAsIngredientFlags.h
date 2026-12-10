// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Misc/EnumClassFlags.h"

namespace UE::AssetProvenance
{
/** What may be done to an asset to make it referenceable, when capturing it as an ingredient of another. */
enum class ECaptureAsIngredientFlags : uint8
{
	None = 0,

	/**
	 * Signs the asset into its own package first when it holds unsigned changes, rather than refusing to capture it.
	 *
	 * **Writes and saves that package.** The caller asked to reference the asset rather than to change it, so this is
	 * reported when it happens.
	 */
	SignUnsignedChanges = 1 << 0,

	/**
	 * Signs when it has to.
	 *
	 * On by default because the alternative is a dead end: a reference to an asset is a digest of one version of it, so an
	 * asset still holding unsigned changes has nothing that will hold still to point at. Refusing by default would fail
	 * the ordinary case and leave the caller to work out that signing is what fixes it.
	 */
	Default = SignUnsignedChanges
};
ENUM_CLASS_FLAGS(ECaptureAsIngredientFlags)
}
