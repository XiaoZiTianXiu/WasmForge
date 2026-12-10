// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Misc/EnumClassFlags.h"

namespace UE::AssetProvenance
{
/** Flags for signing a asset's manifest into a sidecar file. */
enum class EUnrealAssetSignToSidecarFlags : uint8
{
	None = 0,

	/** Records in the signed manifest that the content was converted into the sidecar's content format. */
	AddConvertedAction = 1 << 0
};
ENUM_CLASS_FLAGS(EUnrealAssetSignToSidecarFlags)
}
