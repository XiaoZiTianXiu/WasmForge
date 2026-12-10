// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::AssetProvenance
{
/** Why the sensitive data of an asset-level signing call could not be prepared. Each call maps it to its own error code. */
enum class ESensitiveSigningError : uint8
{
	/** No storage service is configured, and the settings do not allow dropping the data. */
	NotStorable,

	/** The project settings name a storage service that is not registered. */
	ServiceNotRegistered,

	/** The storage could not be created, or storing failed. */
	StoreFailed,

	/** A salt for a sensitive value could not be generated. */
	SaltUnavailable,

	Count
};
}
