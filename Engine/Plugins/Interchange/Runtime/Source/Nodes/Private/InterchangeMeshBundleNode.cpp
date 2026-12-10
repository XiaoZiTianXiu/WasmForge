// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InterchangeMeshBundleNode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(InterchangeMeshBundleNode)

bool UInterchangeMeshBundleNode::AddMeshNodeTransform(const FString& MeshUid, const FTransform& Transform)
{
	return AddMeshForLODIndex(0, MeshUid, Transform);
}

bool UInterchangeMeshBundleNode::AddMeshNodeTransforms(const FString& MeshUid, const TArray<FTransform>& Transforms)
{
	const int32 LODIndex = 0;

	return AddMeshesWithTransformsForLODIndex(LODIndex, {{MeshUid, Transforms}});
}

bool UInterchangeMeshBundleNode::GetMeshNodeUids(TArray<FString>& OutMeshNodeUids) const
{
	TSet<FString> ReferencedMeshNodeUids;
	GetAllReferencedMeshUids(ReferencedMeshNodeUids);
	OutMeshNodeUids = ReferencedMeshNodeUids.Array();

	return true;
}

bool UInterchangeMeshBundleNode::GetMeshNodeTransforms(const FString& MeshNodeUid, TArray<FTransform>& OutNodeTransforms) const
{
	const int32 LODIndex = 0;

	TMap<int32, TArray<FInterchangeLODMeshData>> LODMeshesPerLODIndices;
	GetLODMeshDataPerLODIndices(LODMeshesPerLODIndices);
	if (LODMeshesPerLODIndices.Contains(LODIndex))
	{
		for (const FInterchangeLODMeshData& LODMeshData : LODMeshesPerLODIndices[LODIndex])
		{
			if (LODMeshData.MeshUid == MeshNodeUid)
			{
				OutNodeTransforms.Add(LODMeshData.Transform);
			}
		}
	}
	return true;
}

bool UInterchangeMeshBundleNode::RemoveMeshNodeUid(const FString& MeshLODNodeUid) 
{ 
	return RemoveMeshLODNodeUid(MeshLODNodeUid); 
}

void UInterchangeMeshBundleNode::ResetMeshNodeUids() 
{ 
	ResetMeshLODNodeUids(); 
}

bool UInterchangeMeshBundleNode::GetCustomSkeletonDependencyUid(FString& AttributeValue) const 
{ 
	return GetSkeletonDependencyUid(AttributeValue); 
}

bool UInterchangeMeshBundleNode::SetCustomSkeletonDependencyUid(const FString& AttributeValue) 
{ 
	return SetSkeletonDependencyUid(AttributeValue); 
}

bool UInterchangeMeshBundleNode::IsSkinnedMeshBundle() const 
{ 
	return IsSkinned(); 
}

void UInterchangeMeshBundleNode::GetAllMeshNodesAndTransforms(TMap<FString, TArray<FTransform>>& OutMeshNodeToTransforms) const
{
	TMap<int32, TArray<FInterchangeLODMeshData>> LODMeshesPerLODIndices;
	GetLODMeshDataPerLODIndices(LODMeshesPerLODIndices);
	if (LODMeshesPerLODIndices.Contains(0))
	{
		for (const FInterchangeLODMeshData& LODMeshData : LODMeshesPerLODIndices[0])
		{
			OutMeshNodeToTransforms.FindOrAdd(LODMeshData.MeshUid).Add(LODMeshData.Transform);
		}
	}
}

void UInterchangeMeshBundleNode::SetAllMeshNodesAndTransforms(const TMap<FString, TArray<FTransform>>& InMeshNodeToTransforms)
{
	const int32 LODIndex = 0;
	AddMeshesWithTransformsForLODIndex(LODIndex, InMeshNodeToTransforms);
}