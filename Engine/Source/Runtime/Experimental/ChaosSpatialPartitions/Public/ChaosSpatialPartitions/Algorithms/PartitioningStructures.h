// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ChaosSpatialPartitions/Common.h"

UE_EXPERIMENTAL(5.8, "The new spatial partition module is experimental")
namespace Chaos::SpatialPartition::AabbTreeAlgorithm
{
	struct UE_INTERNAL FAabbBin
	{
		FAABB3 Aabb = FAABB3::EmptyAABB();
		int32 Count = 0;
	};

	struct UE_INTERNAL FBinSplitPlane
	{
		FAABB3 LeftAabb = FAABB3::EmptyAABB();
		FAABB3 RightAabb = FAABB3::EmptyAABB();
		int32 LeftCount = 0;
		int32 RightCount = 0;
	};
} // namespace Chaos::SpatialPartition::AabbTreeAlgorithm
