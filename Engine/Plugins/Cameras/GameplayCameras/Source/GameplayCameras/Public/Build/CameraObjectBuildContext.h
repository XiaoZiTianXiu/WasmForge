// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Build/CameraBuildContext.h"
#include "Core/BaseCameraObject.h"

namespace UE::Cameras
{

/**
 * Camera object build context.
 */
struct FCameraObjectBuildContext : public FCameraBuildContext
{
	FCameraObjectBuildContext(const FCameraBuildContext& InParentContext)
		: FCameraBuildContext(InParentContext)
	{}

	/** The allocation information for the camera rig. */
	FCameraObjectAllocationInfo AllocationInfo;
};

}  // namespace UE::Cameras

