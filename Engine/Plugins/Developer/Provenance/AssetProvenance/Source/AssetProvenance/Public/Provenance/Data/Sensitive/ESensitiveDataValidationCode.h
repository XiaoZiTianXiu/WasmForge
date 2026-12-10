// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::AssetProvenance
{
/** Whether a value retrieved from a storage service is the one a signed manifest recorded. */
enum class ESensitiveDataValidationCode : uint8
{
	/** The value is the one the manifest recorded. */
	Valid,

	/** The manifest does not reference the URL, or references it as the other kind of value. */
	UnknownUrl,

	/** The value or the salt differs from what the manifest recorded. */
	HashMismatch,

	/** The manifest names a hash algorithm this build does not compute. */
	UnsupportedAlgorithm,

	Count
};
}
