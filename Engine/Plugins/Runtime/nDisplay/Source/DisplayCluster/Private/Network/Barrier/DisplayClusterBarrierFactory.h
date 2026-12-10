// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Set.h"

class IDisplayClusterBarrier;


/**
 * Barrier factory
 */
class FDisplayClusterBarrierFactory
{
private:

	FDisplayClusterBarrierFactory();

public:

	/** Factory method to instantiate a barrier based on the user settings */
	static IDisplayClusterBarrier* CreateBarrier(const FString& BarrierId, const TSet<FString>& CallerIds, const uint32 Timeout);
};
