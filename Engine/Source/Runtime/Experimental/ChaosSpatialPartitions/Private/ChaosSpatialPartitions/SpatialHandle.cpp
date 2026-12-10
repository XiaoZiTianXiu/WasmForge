// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosSpatialPartitions/SpatialHandle.h"

namespace Chaos::SpatialPartition
{
	int64 FSpatialHandle::GetValue() const
	{
		return Value;
	}

	void FSpatialHandle::SetValue(int64 InValue)
	{
		Value = InValue;
	}
} // namespace Chaos::SpatialPartition
