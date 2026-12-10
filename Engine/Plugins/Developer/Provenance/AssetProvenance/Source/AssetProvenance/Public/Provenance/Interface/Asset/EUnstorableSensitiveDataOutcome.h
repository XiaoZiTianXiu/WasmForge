// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::AssetProvenance
{
/** What an asset-level signing call did with sensitive data that had nowhere to be stored. */
enum class EUnstorableSensitiveDataOutcome : uint8
{
	/** Signed without the sensitive data. */
	Dropped,

	/** Not signed, because no storage service is configured. */
	NotSigned,

	/** Not signed, because the configured storage service is not registered. */
	ServiceNotRegistered,

	Count
};
}
