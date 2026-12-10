// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

namespace ElectraDecodersUtil
{
	struct FFractionalValue
	{
		FFractionalValue(int64 InNumerator=0, uint32 InDenominator=0)
			: Num(InNumerator), Denom(InDenominator)
		{ }
		int64 Num = 0;
		uint32 Denom = 0;
	};
}
