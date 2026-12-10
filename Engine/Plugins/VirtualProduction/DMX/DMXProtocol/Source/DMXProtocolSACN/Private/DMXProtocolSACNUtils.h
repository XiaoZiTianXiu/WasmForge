// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "DMXProtocolTypes.h"
#include "DMXProtocolSACNConstants.h"

#include "Serialization/ArrayReader.h"


class FDMXProtocolSACNUtils
{
public:
	/** Returns the SACN specific IP for a Universe ID */
	static uint32 GetIpForUniverseID(uint16 InUniverseID);

	// Can't instantiate this class
	FDMXProtocolSACNUtils() = delete;
};
