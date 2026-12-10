// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StalledIterationCounter.h"

namespace UE::Cook
{

	FStalledIterationCounter::FStalledIterationCounter()
		: Value(0)
		, StalledIterationCount(0)
	{}

	void FStalledIterationCounter::Update(int32 NewValue)
	{
		if (Value != NewValue)
		{
			Value = NewValue;
			StalledIterationCount = 0;
		}

		++StalledIterationCount;
	}
}
