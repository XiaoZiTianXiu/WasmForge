// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Render/IDisplayClusterRenderManager.h"
#include "IPDisplayClusterManager.h"


/**
 * Render manager interface
 */
class IPDisplayClusterRenderManager
	: public IDisplayClusterRenderManager
	, public IPDisplayClusterManager
{
public:
	virtual ~IPDisplayClusterRenderManager() = default;
};
