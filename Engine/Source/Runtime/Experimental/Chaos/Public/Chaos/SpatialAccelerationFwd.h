// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Chaos/Real.h"

namespace Chaos
{
	class FAccelerationStructureHandle;
	template <typename TPayload, typename T, int d>
	class ISpatialAcceleration;

	using IDefaultChaosSpatialAcceleration = ISpatialAcceleration<FAccelerationStructureHandle, FReal, 3>;
}