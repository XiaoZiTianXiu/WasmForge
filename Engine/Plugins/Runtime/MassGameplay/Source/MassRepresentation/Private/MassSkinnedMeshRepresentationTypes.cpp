// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassSkinnedMeshRepresentationTypes.h"
#include "Components/InstancedSkinnedMeshComponent.h"

//-----------------------------------------------------------------------------
// FMassSkinnedMeshInstanceVisualizationMeshDesc
//-----------------------------------------------------------------------------
FMassSkinnedMeshInstanceVisualizationMeshDesc::FMassSkinnedMeshInstanceVisualizationMeshDesc()
{
	InstancedSkinnedMeshComponentClass = UInstancedSkinnedMeshComponent::StaticClass();
}

//-----------------------------------------------------------------------------
// FSkinnedMeshInstanceVisualizationDesc
//-----------------------------------------------------------------------------
bool FSkinnedMeshInstanceVisualizationDesc::IsValid() const
{
	for (const FMassSkinnedMeshInstanceVisualizationMeshDesc& MeshDesc : Meshes)
	{
		if (MeshDesc.Asset != nullptr && MeshDesc.InstancedSkinnedMeshComponentClass)
		{
			return true;
		}
	}
	return false;
}

void FMassInstancedSkinnedMeshInfo::Reset()
{
	Desc.Reset();
	InstancedSkinnedMeshComponents.Reset();
	LODSignificanceRanges.Reset();
}
