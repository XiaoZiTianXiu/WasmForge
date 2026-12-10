// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HarmonixDsp/AudioUtility.h"

namespace HarmonixDsp
{
	float MapLinearToDecibelRange(float ValueLinear, float MaxDecibels, float RangeDecibels)
	{
		float ValueDb = -1000.0f;
		if (ValueLinear > 1.0e-9f)
		{
			ValueDb = 10 * log10f(ValueLinear);
		}

		float Output;
		
		if (ValueDb >= MaxDecibels)
		{
			Output = 1;
		}
		else if (ValueDb <= MaxDecibels - RangeDecibels)
		{
			Output = 0;
		}
		else
		{
			Output = 1 - ((MaxDecibels - ValueDb) / RangeDecibels);
		}
		
		return Output;
	}
}
