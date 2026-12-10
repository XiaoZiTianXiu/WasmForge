// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

namespace UE::AnimGenOffline
{
	// Height above the world ground plane every ground overlay draws at, so target markers, foot
	// outlines and path lines stay coplanar instead of z-fighting with the floor.
	constexpr float GroundOverlayLiftZCm = 0.5f;
}
