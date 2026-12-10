// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FbxSkeletonParseHelper.h"
#include "InterchangeMeshLODContainerNode.h"
#include "InterchangeBoneNode.h"
#include "InterchangeSceneNode.h"
#include "Nodes/InterchangeBaseNodeContainer.h"

namespace UE::Interchange
{
	void FFbxSkeletonParseHelper::AddSkeleton(UInterchangeBoneNode* RootJointNode, const FTransform& SkeletonInverseGlobalTransform, UInterchangeSceneNode* SkeletonInstantiatingNode)
	{
		FString SkeletonUID = RootJointNode->GetUniqueID();
		FSkeletonHelper& SkeletonHelper = Skeletons.FindOrAdd(SkeletonUID);
		SkeletonHelper.SkeletonUid = SkeletonUID;
		SkeletonHelper.RootJointNode = RootJointNode;
		SkeletonHelper.InverseGlobalTransform = SkeletonInverseGlobalTransform;
		SkeletonHelper.SkeletonInstantiatingNode = SkeletonInstantiatingNode;
		SkeletonHelper.bIsSetup = true;
	}

	FFbxSkeletonParseHelper::FSkeletonHelper& FFbxSkeletonParseHelper::GetSkeletonForUID(const FString& SkeletonUID)
	{
		FSkeletonHelper& SkeletonHelper = Skeletons.FindOrAdd(SkeletonUID);
		SkeletonHelper.SkeletonUid = SkeletonUID;

		return SkeletonHelper;
	}

	void FFbxSkeletonParseHelper::ProcessSkeletons(UInterchangeBaseNodeContainer& NodeContainer)
	{
		//SkeletonUID and FSkeletonHelper pairs
		for (TPair<FString, FSkeletonHelper>& Skeleton : Skeletons)
		{
			const FString& SkeletonUID = Skeleton.Key;
			FSkeletonHelper& Helper = Skeleton.Value;

			if (Helper.LODMeshData.IsEmpty() && Helper.LODGroups.IsEmpty())
			{
				continue;
			}

			if (!ensure(SkeletonUID == Helper.SkeletonUid))
			{
				continue;
			}

			FString SkeletonInstantiatingNodeUid = Helper.SkeletonInstantiatingNode ? Helper.SkeletonInstantiatingNode->GetUniqueID() : TEXT("");

			// LODMeshData stores world-space transforms, needs InverseGlobalTransform applied
			// Mesh Local -> [Entry.Transform] -> World -> [InverseGlobalTransform] -> Skeleton-Relative
			for (const FInterchangeLODMeshDataExtended& LODMeshDataExtended : Helper.LODMeshData)
			{
				if (!LODMeshDataExtended.OriginalInstantiatingNode)
				{
					continue;
				}

				FString OriginalInstantiatingNodeUid = LODMeshDataExtended.OriginalInstantiatingNode->GetUniqueID();

				//Each entry gets its own LODContainerNode so that it can store a FInterchangeLODMeshData.
				FString UniqueId = SkeletonUID + TEXT("\\") + OriginalInstantiatingNodeUid;

				FString LODContainerUID = UInterchangeMeshLODContainerNode::MakeMeshLODContainerUid(UniqueId);
				UInterchangeMeshLODContainerNode* LODContainerNode = NewObject<UInterchangeMeshLODContainerNode>(&NodeContainer);
				if (!ensure(LODContainerNode))
				{
					continue;
				}
				NodeContainer.SetupNode(
					LODContainerNode,
					LODContainerUID,
					LODMeshDataExtended.OriginalInstantiatingNode->GetDisplayLabel(),
					EInterchangeNodeContainerType::TranslatedAsset
				);
				LODContainerNode->SetSkeletonDependencyUid(SkeletonUID);

				FInterchangeLODMeshData SkeletonRelativeEntry = LODMeshDataExtended;
				SkeletonRelativeEntry.Transform = LODMeshDataExtended.Transform * Helper.InverseGlobalTransform;
				LODContainerNode->AddLODMeshDataForLODIndex(0, SkeletonRelativeEntry);

				//Create SceneNode:
				FString MeshInstancingNodeUid = TEXT("\\SKMInstance\\") + LODContainerUID;
				UInterchangeSceneNode* MeshInstancingNode = NewObject<UInterchangeSceneNode>(&NodeContainer);
				if (!ensure(MeshInstancingNode))
				{
					continue;
				}

				NodeContainer.SetupNode(
					MeshInstancingNode,
					MeshInstancingNodeUid,
					LODMeshDataExtended.OriginalInstantiatingNode->GetDisplayLabel(),
					EInterchangeNodeContainerType::TranslatedScene,
					SkeletonInstantiatingNodeUid
				);

				MeshInstancingNode->SetAssetName(MeshInstancingNode->GetDisplayLabel());
				MeshInstancingNode->SetCustomLocalTransform(&NodeContainer, FTransform::Identity);
				MeshInstancingNode->SetCustomAssetInstanceUid(LODContainerUID);

				if (UInterchangeSceneNode* OriginalSceneNode = Cast<UInterchangeSceneNode>(LODMeshDataExtended.OriginalInstantiatingNode))
				{
					if (NodeContainer.GetNodeChildrenCount(OriginalSceneNode->GetUniqueID()) == 0)
					{
						//If original scenenode does not have children then it is just a left over hanging scenenNode, do not instantiate:
						OriginalSceneNode->SetCustomDoNotInstantiateInLevel(true);
					}

					//The instancing node sources its actor properties from the original it supersedes.
					UInterchangeSceneNode::CopySceneNodeProperties(OriginalSceneNode, MeshInstancingNode);
				}
				else if (!LODMeshDataExtended.bOriginalNodeVisible)
				{
					// BoneNode/JointNode originals don't expose ActorVisibility; use the captured flag.
					MeshInstancingNode->SetCustomActorVisibility(false);
				}
			}

			for (const TPair<UInterchangeTransformNode*, TMap<int32, TArray<FInterchangeLODMeshData>>>& LODGroup : Helper.LODGroups)
			{
				FString OriginalInstantiatingNodeUid = LODGroup.Key->GetUniqueID();

				//Each entry gets its own LODContainerNode so that it can store a FInterchangeLODMeshData.
				FString UniqueId = SkeletonUID + TEXT("\\") + OriginalInstantiatingNodeUid;

				FString LODContainerUID = UInterchangeMeshLODContainerNode::MakeMeshLODContainerUid(UniqueId);
				UInterchangeMeshLODContainerNode* LODContainerNode = NewObject<UInterchangeMeshLODContainerNode>(&NodeContainer);
				if (!ensure(LODContainerNode))
				{
					continue;
				}
				NodeContainer.SetupNode(
					LODContainerNode,
					LODContainerUID,
					LODGroup.Key->GetDisplayLabel(),
					EInterchangeNodeContainerType::TranslatedAsset
				);
				LODContainerNode->SetSkeletonDependencyUid(SkeletonUID);

				for (const TPair<int32, TArray<FInterchangeLODMeshData>>& LODMeshDataPerIndex : LODGroup.Value)
				{
					for (const FInterchangeLODMeshData& LODMeshData : LODMeshDataPerIndex.Value)
					{
						FInterchangeLODMeshData SkeletonRelativeEntry = LODMeshData;
						SkeletonRelativeEntry.Transform = LODMeshData.Transform * Helper.InverseGlobalTransform;
						LODContainerNode->AddLODMeshDataForLODIndex(LODMeshDataPerIndex.Key, SkeletonRelativeEntry);
					}
				}

				//Create SceneNode:
				FString MeshInstancingNodeUid = TEXT("\\SKMInstance\\") + LODContainerUID;
				UInterchangeSceneNode* MeshInstancingNode = NewObject<UInterchangeSceneNode>(&NodeContainer);
				if (!ensure(MeshInstancingNode))
				{
					continue;
				}

				NodeContainer.SetupNode(
					MeshInstancingNode,
					MeshInstancingNodeUid,
					LODGroup.Key->GetDisplayLabel(),
					EInterchangeNodeContainerType::TranslatedScene,
					SkeletonInstantiatingNodeUid
				);

				MeshInstancingNode->SetAssetName(MeshInstancingNode->GetDisplayLabel());
				MeshInstancingNode->SetCustomLocalTransform(&NodeContainer, FTransform::Identity);
				MeshInstancingNode->SetCustomAssetInstanceUid(LODContainerUID);

				if (UInterchangeSceneNode* OriginalSceneNode = Cast<UInterchangeSceneNode>(LODGroup.Key))
				{
					if (NodeContainer.GetNodeChildrenCount(OriginalSceneNode->GetUniqueID()) == 0)
					{
						//If original scenenode does not have children then it is just a left over hanging scenenNode, do not instantiate:
						OriginalSceneNode->SetCustomDoNotInstantiateInLevel(true);
					}

					UInterchangeSceneNode::CopySceneNodeProperties(OriginalSceneNode, MeshInstancingNode);
				}
			}
		}
	}
};//ns UE::Interchange::FBX