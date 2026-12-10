// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "DisplayClusterViewport_Enums.h"
#include "Math/MarginSet.h"

/**
* Custom frustum settings of viewport
*/
struct FDisplayClusterViewport_CustomFrustumSettings
	: public FMarginSet
{
	// Enable custom frustum
	uint8 bEnabled : 1 = 0;

	// Enable adaptive resolution
	uint8 bAdaptResolution : 1 = 0;

	// Units type of values
	EDisplayClusterViewport_FrustumUnit Unit = EDisplayClusterViewport_FrustumUnit::Pixels;
};
