// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreTypes.h"
#include "Misc/Guid.h"

// Custom serialization version for changes made in Dev-Mobile stream
struct FMobileObjectVersion
{
	enum Type
	{
		// Before any version changes were made
		BeforeCustomVersionWasAdded = 0,

		// Removed LightmapUVBias, ShadowmapUVBias from per-instance data
		InstancedStaticMeshLightmapSerialization,

		// Added stationary point/spot light direct contribution to volumetric lightmaps. 
		LQVolumetricLightmapLayers,
		
		// Store Reflection Capture in compressed format for mobile
		StoreReflectionCaptureCompressedMobile,
		
		// -----<new versions can be added above this line>-------------------------------------------------
		VersionPlusOne,
		LatestVersion = VersionPlusOne - 1
	};

	// The GUID for this custom version number
	CORE_API const static FGuid GUID;

private:
	FMobileObjectVersion() {}
};
