// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Containers/DisplayClusterWarpInitializer.h"

class IDisplayClusterRender_MeshComponent;
class FDisplayClusterWarpBlend;

/**
 * An auxiliary class for creating the WarpBlend interface from initializing structures associated with UE components.
 */
class FDisplayClusterWarpBlendLoader_MeshComponent
{
public:
	/** Create mesh component instance. */
	static TSharedPtr<IDisplayClusterRender_MeshComponent, ESPMode::ThreadSafe> CreateMeshComponent();

	/** Create WarpBlend interface from the StaticMesh component. */
	static TSharedPtr<FDisplayClusterWarpBlend, ESPMode::ThreadSafe> Create(const FDisplayClusterWarpInitializer_StaticMesh& InConstructParameters);

	/** Create WarpBlend interface from the ProceduralMesh component. */
	static TSharedPtr<FDisplayClusterWarpBlend, ESPMode::ThreadSafe> Create(const FDisplayClusterWarpInitializer_ProceduralMesh& InConstructParameters);
};
