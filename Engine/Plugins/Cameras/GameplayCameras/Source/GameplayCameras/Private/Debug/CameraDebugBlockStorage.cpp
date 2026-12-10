// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Debug/CameraDebugBlockStorage.h"

#if UE_GAMEPLAY_CAMERAS_DEBUG

namespace UE::Cameras
{

void FCameraDebugBlockStorage::DestroyDebugBlocks(bool bFreeAllocations)
{
	Super::DestroyObjects(bFreeAllocations);
}

}  // namespace UE::Cameras

#endif  // UE_GAMEPLAY_CAMERAS_DEBUG

