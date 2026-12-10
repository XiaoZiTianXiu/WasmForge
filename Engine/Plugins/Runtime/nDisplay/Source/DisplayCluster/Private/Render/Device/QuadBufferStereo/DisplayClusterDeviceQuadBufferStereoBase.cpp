// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Render/Device/QuadBufferStereo/DisplayClusterDeviceQuadBufferStereoBase.h"

#include "Misc/DisplayClusterLog.h"

#include "Render/Viewport/IDisplayClusterViewportManager.h"

#include <utility>


FDisplayClusterDeviceQuadBufferStereoBase::FDisplayClusterDeviceQuadBufferStereoBase()
	: FDisplayClusterDeviceBase(EDisplayClusterRenderFrameMode::Stereo)
{
}
