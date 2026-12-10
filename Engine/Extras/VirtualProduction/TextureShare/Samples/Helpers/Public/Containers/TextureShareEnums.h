// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Containers/TextureShareSDKContainers.h"

/**
 * Resource operation state
 */
enum class EResourceState : uint8
{
	Success = 0,
	E_UnknownError,

	E_INVALID_ARGS,
	E_INVALID_ARGS_TYPECAST,
	E_INVALID_DEVICE_TYPE,

	E_FrameSyncLost,
	E_ResourceSyncError,
	E_UnsupportedDevice,

	E_SharedResourceOpenFailed,
	E_SharedResourceSizeFormatNotEqual,

	E_NOT_IMPLEMENTED,
};
