// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::AssetProvenance::Sensitivity
{
/** Why the storage service the project settings name could not be used. */
enum class ESensitiveDataServiceLookupError : uint8
{
	/** The settings name no storage service. */
	NotConfigured,

	/** The settings name a storage service that is not registered, for example because its plugin is not loaded. */
	NotRegistered,

	Count
};
}
