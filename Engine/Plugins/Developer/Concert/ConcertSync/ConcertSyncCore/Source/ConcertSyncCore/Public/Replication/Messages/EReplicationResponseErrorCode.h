// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EReplicationResponseErrorCode.generated.h"

/**
 * Added as field to all replication response data.
 * Used to detect timeouts or other delivery failures.
 * 
 * Custom requests and responses are considered failed if they are default constructed.
 * The default constructed responses should be EReplicationResponseErrorCode::Timout by default.
 */
UENUM()
enum class EReplicationResponseErrorCode : uint8
{
	/** Value to set when default constructed. Indicates responses not received. */
	Timeout,
	/** Set when request was handled and there is valid response data */
	Handled
};