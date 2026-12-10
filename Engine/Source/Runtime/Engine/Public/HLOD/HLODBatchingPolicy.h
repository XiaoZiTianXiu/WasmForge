// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// HEADER_UNIT_SKIP - Included through other

#include "CoreTypes.h"

#include "HLODBatchingPolicy.generated.h"

/** Determines how the geometry of a component will be incorporated in proxy (simplified) HLODs. */
UENUM()
enum class EHLODBatchingPolicy : uint8
{
	/** No batching to be performed, geometry is to be simplified. */ 
	None,

	/** Batch this component geometry (using the lowest LOD) as a separate mesh section, grouping by material. */
	MeshSection,

	/** Batch this component geometry (using the lowest LOD) as a separate instanced static mesh component in the generated actor. */
	Instancing
};
