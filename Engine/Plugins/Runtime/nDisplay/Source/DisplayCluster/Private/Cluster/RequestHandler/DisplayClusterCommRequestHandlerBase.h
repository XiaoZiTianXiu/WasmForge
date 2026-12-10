// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Network/Protocol/IDisplayClusterProtocolClusterSync.h"


/**
 * Base class for comm requests handling
 */
class FDisplayClusterCommRequestHandlerBase
	: public IDisplayClusterProtocolClusterSync
{
public:

	FDisplayClusterCommRequestHandlerBase() = default;
	virtual ~FDisplayClusterCommRequestHandlerBase() = default;
};
