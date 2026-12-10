// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Render/Presentation/DisplayClusterPresentationBase.h"


/**
 * Present stub to allow to synchronize a cluster with native rendering pipeline (no nDisplay stereo devices used)
 */
class FDisplayClusterPresentationNative : public FDisplayClusterPresentationBase
{
public:
	FDisplayClusterPresentationNative(FViewport* const Viewport, TSharedPtr<IDisplayClusterRenderSyncPolicy>& SyncPolicy)
		: FDisplayClusterPresentationBase(Viewport, SyncPolicy)
	{ }

	virtual ~FDisplayClusterPresentationNative() = default;
};
