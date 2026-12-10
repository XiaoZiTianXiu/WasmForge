// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FbxLODGroupParseHelper.h"
#include "FbxSkeletonParseHelper.h"
#include "InterchangeMeshLODContainerNode.h"
#include "InterchangeBoneNode.h"
#include "InterchangeSceneNode.h"
#include "InterchangeMeshNode.h"
#include "Nodes/InterchangeBaseNodeContainer.h"

#include "Logging/LogMacros.h"

DEFINE_LOG_CATEGORY_STATIC(LogInterchangeFbxLODGroupParseHelper, Log, All);

namespace UE::Interchange
{
	void FFbxLODGroupParseHelper::ProcessLODGroup(UInterchangeBaseNodeContainer* NodeContainer, FFbxSkeletonParseHelper& SkeletonParseHelper, UInterchangeTransformNode* InstantiatingNode)
	{
		if (!NodeContainer || !InstantiatingNode)
		{
			return;
		}

		//get skeleton dependencyuid:
		bool bFoundMisMatch = false;
		FString SkeletonDependencyUidCandidate = TEXT("");
		for (const TPair<uint32, TArray<FInterchangeLODMeshData>> SubMeshesPerLodIndex : SubMeshesPerLodIndices)
		{
			for (const FInterchangeLODMeshData& LODMeshData : SubMeshesPerLodIndex.Value)
			{
				const UInterchangeMeshBaseNode* MeshNode = Cast<const UInterchangeMeshBaseNode>(NodeContainer->GetNode(LODMeshData.MeshUid));
				if (!MeshNode)
				{
					continue;
				}
				FString MeshSkeletonDependencyUid;
				if (MeshNode->GetSkeletonDependencyUid(MeshSkeletonDependencyUid))
				{
					if (SkeletonDependencyUidCandidate.IsEmpty())
					{
						SkeletonDependencyUidCandidate = MeshSkeletonDependencyUid;
					}
					else
					{
						if (!SkeletonDependencyUidCandidate.Equals(MeshSkeletonDependencyUid))
						{
							bFoundMisMatch = true;

							break;
						}
					}
				}
			}
		}

		if (bFoundMisMatch)
		{
			UE_LOG(LogInterchangeFbxLODGroupParseHelper, Warning, TEXT("Mismatching SkeletonDependencies in MeshLODContainerNode[%s]."), *InstantiatingNode->GetDisplayLabel());
			return;
		}

		if (SkeletonDependencyUidCandidate.IsEmpty())
		{
			//procoess as non skinned LOD ContainerNode:
			FString LODContainerUid = UInterchangeMeshLODContainerNode::MakeMeshLODContainerUid(InstantiatingNode->GetUniqueID());

			UInterchangeMeshLODContainerNode* LODContainerNode = NewObject<UInterchangeMeshLODContainerNode>(NodeContainer);
			if (!ensure(LODContainerNode))
			{
				return;
			}

			NodeContainer->SetupNode(
				LODContainerNode,
				LODContainerUid,
				InstantiatingNode->GetDisplayLabel(),
				EInterchangeNodeContainerType::TranslatedAsset
			);

			FTransform GlobalTransform;
			InstantiatingNode->GetCustomGlobalTransform(NodeContainer, FTransform::Identity, GlobalTransform);
			FTransform GlobalInverseTransform = GlobalTransform.Inverse();

			for (const TPair<uint32, TArray<FInterchangeLODMeshData>> SubMeshesPerLodIndex : SubMeshesPerLodIndices)
			{
				for (const FInterchangeLODMeshData& LODMeshData : SubMeshesPerLodIndex.Value)
				{
					FInterchangeLODMeshData RelativeLODMeshData = LODMeshData;
					RelativeLODMeshData.Transform = RelativeLODMeshData.Transform * GlobalInverseTransform;
					//Still need to apply the LODContainer's inverse matrix to get relative transforms:
					LODContainerNode->AddLODMeshDataForLODIndex(SubMeshesPerLodIndex.Key, RelativeLODMeshData);
				}
			}

			if (UInterchangeSceneNode* UnrealSceneNode = Cast<UInterchangeSceneNode>(InstantiatingNode))
			{
				UnrealSceneNode->SetCustomAssetInstanceUid(LODContainerUid);
			}
			else
			{
				ensure(false);
			}
		}
		else
		{
			//add to SkeletonParseHelper and process with the rest of the Skeletons.
			SkeletonParseHelper.GetSkeletonForUID(SkeletonDependencyUidCandidate).LODGroups.FindOrAdd(InstantiatingNode).Append(SubMeshesPerLodIndices);
		}
	}
};//ns UE::Interchange