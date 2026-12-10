// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameplayCameras.h"

namespace UE::Cameras
{

#if UE_GAMEPLAY_CAMERAS_DEBUG

struct FCameraDebugBlockBuilder;

/**
 * Structure for creating the node evaluator's debug blocks.
 */
struct FCameraDebugBlockBuildParams
{
	// Empty for now, but defined for later API changes.
};

#endif  // UE_GAMEPLAY_CAMERAS_DEBUG

}  // namespace UE::Cameras

