// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GeometryInterface.h"
#include "MeshBatch.h"

namespace GPULightmass
{

TArray<FMeshBatch> FGeometryInstanceRenderStateRef::GetMeshBatchesForGBufferRendering(FTileVirtualCoordinates CoordsForCulling)
{
	return Collection.GetMeshBatchesForGBufferRendering(*this, CoordsForCulling);
}

FVector FGeometryInstanceRenderStateRef::GetOrigin() const
{
	return Collection.Get(GetElementIdChecked()).LocalToWorld.GetOrigin();
}

}