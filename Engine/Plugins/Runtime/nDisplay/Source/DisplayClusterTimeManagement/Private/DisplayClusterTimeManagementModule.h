// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDisplayClusterTimeManagementModule.h"


/**
 * Display Cluster Time Management module implementation
 */
class FDisplayClusterTimeManagementModule :
	public IDisplayClusterTimeManagementModule
{
public:

	/** Default constructor */
	FDisplayClusterTimeManagementModule() = default;

	/** Default destructor */
	virtual ~FDisplayClusterTimeManagementModule() = default;
};
