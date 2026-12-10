// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"


struct FDMXProtocolSACNSequenceNumber
{
	FDMXProtocolSACNSequenceNumber()
		: Curr(0x00)
	{}

	uint8 Increment()
	{
		if (Curr == 0xFF)
		{
			Curr = 0x00;
		}

		return Curr++;
	}

private:
	uint8 Curr;
};
