// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Render/Presentation/DisplayClusterPresentationBase.h"


/**
 * Helper class to encapsulate Vulkan frame presentation
 */
class FDisplayClusterPresentationVulkan : public FDisplayClusterPresentationBase
{
public:
	FDisplayClusterPresentationVulkan(FViewport* const InViewport, TSharedPtr<IDisplayClusterRenderSyncPolicy>& InSyncPolicy)
		: FDisplayClusterPresentationBase(InViewport, InSyncPolicy)
	{ }

	virtual ~FDisplayClusterPresentationVulkan() = default;
};
