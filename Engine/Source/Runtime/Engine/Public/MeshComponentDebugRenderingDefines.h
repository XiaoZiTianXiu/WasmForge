// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DrawDebugHelpers.h" // UE_ENABLE_DEBUG_DRAWING

#ifndef ENABLE_MESH_COMPONENT_DEBUG_RENDERING
	#define ENABLE_MESH_COMPONENT_DEBUG_RENDERING UE_ENABLE_DEBUG_DRAWING
#endif

#if ENABLE_MESH_COMPONENT_DEBUG_RENDERING

#include "Templates/SharedPointer.h"

namespace UE::MeshComponentDebugRender
{
	struct FSkinnedMeshDebugCollisionData;

	using FSkinnedMeshDebugCollisionDataPtr = TSharedPtr<const FSkinnedMeshDebugCollisionData, ESPMode::ThreadSafe>;
}

#endif // ENABLE_MESH_COMPONENT_DEBUG_RENDERING
