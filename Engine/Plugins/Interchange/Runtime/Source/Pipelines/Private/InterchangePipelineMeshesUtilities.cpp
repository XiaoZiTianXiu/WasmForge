// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InterchangePipelineMeshesUtilities.h"

#include "InterchangeMeshFactoryNode.h"
#include "InterchangeMeshLODContainerNode.h"
#include "InterchangeMeshBaseNode.h"
#include "InterchangeMeshNode.h"
#include "InterchangeSceneComponentNodes.h"
#include "InterchangeBoneNode.h"
#include "InterchangeJointNode.h"
#include "InterchangeSceneNode.h"
#include "Mesh/InterchangeMeshHelper.h"
#include "Nodes/InterchangeBaseNode.h"
#include "Nodes/InterchangeBaseNodeContainer.h"
#include "Nodes/InterchangeSourceNode.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Package.h"

DEFINE_LOG_CATEGORY(LogInterchangePipelineMeshesUtilities);

#include UE_INLINE_GENERATED_CPP_BY_NAME(InterchangePipelineMeshesUtilities)

namespace UE::Private::InterchangeMeshPipeline
{
	void FindNamedLodGroup(UInterchangeBaseNodeContainer* BaseNodeContainer)
	{
		//{ParentNodePtr, LODContainerName} => [{CandidateNode, CandidateLODIndex}..]
		TMap<TPair<const UInterchangeSceneNode*, FString>, TArray<TPair<UInterchangeSceneNode*, int32>>> LODContainerCandidates;
		const FString LodPrefix = TEXT("LOD");
		BaseNodeContainer->IterateNodesOfType<UInterchangeSceneNode>(
			[&BaseNodeContainer, &LodPrefix, &LODContainerCandidates](const FString& NodeUid, UInterchangeSceneNode* SceneNode)
			{
				if (!SceneNode->IsEnabled())
				{
					return;
				}

				FString AssetInstanceUid;
				if (!SceneNode->GetCustomAssetInstanceUid(AssetInstanceUid))
				{
					return;
				}

				FString SceneNodeName = SceneNode->GetDisplayLabel();

				int32 LODIndex;
				FString LODContainerName;
				FString Error;
				if (UInterchangeMeshLODContainerNode::CheckForLODPattern(SceneNodeName, LODIndex, LODContainerName, Error))
				{
					FString ParentUid = SceneNode->GetParentUid();
					const UInterchangeSceneNode* ConstParentSceneNode = Cast<UInterchangeSceneNode>(BaseNodeContainer->GetNode(ParentUid));

					LODContainerCandidates.FindOrAdd(TPair<const UInterchangeSceneNode*, FString>(ConstParentSceneNode, LODContainerName)).Add(TPair<UInterchangeSceneNode*, int32>(SceneNode, LODIndex));
				}
				else if (Error.Len())
				{
					if (UE::Interchange::Private::MeshHelper::GetMeshCollisionFromName(SceneNodeName) == EInterchangeMeshCollision::None)
					{
						//Do not warn for presumed Collision nodes: (for ep: UCX_SM_Test_LOD0)
						UE_LOGF(LogInterchangePipelineMeshesUtilities, Warning, "%ls", *Error);
					}
				}
			}
		);

		//{ParentNodePtr, LODContainerName} => {CandidateNode, CandidateLODIndex}
		for (const TPair<TPair<const UInterchangeSceneNode*, FString>, TArray<TPair<UInterchangeSceneNode*, int32>>>& LODContainerCandidate : LODContainerCandidates)
		{
			if (LODContainerCandidate.Value.Num() <= 1)
			{
				//#interchange_LODRefactor_Note: Do not create LODContainer if only 1 node is marked for LODs, as pre-refactor implementation.
				continue;
			}

			const UInterchangeSceneNode* ConstParentSceneNode = LODContainerCandidate.Key.Key;
			const FString LODContainerName = LODContainerCandidate.Key.Value;

			FString MeshLODContainerNodeUid = UInterchangeMeshLODContainerNode::MakeMeshLODContainerUid((ConstParentSceneNode ? ConstParentSceneNode->GetUniqueID() : TEXT("_RootSceneNode_")) + TEXT("_") + LODContainerName);

			if (const UInterchangeMeshLODContainerNode* ExistingLodContainerNode = Cast<UInterchangeMeshLODContainerNode>(BaseNodeContainer->GetNode(MeshLODContainerNodeUid)))
			{
				//If the LODContainerNode already exists, then we presume all LODs have been parsed already and we can skip to the next entry for processing.
				continue;
			}

			UInterchangeMeshLODContainerNode* LODContainerNode = NewObject<UInterchangeMeshLODContainerNode>(BaseNodeContainer);
			BaseNodeContainer->SetupNode(
				LODContainerNode,
				MeshLODContainerNodeUid,
				LODContainerName,
				EInterchangeNodeContainerType::TranslatedAsset
			);

			auto CreateInstantiation = [&](const FString& ParentUid, bool bSetParent = true) -> FString
				{
					FString NewSceneNodeUid = ParentUid + TEXT("\\MeshLODContainerInstance\\") + LODContainerName;

					if (Cast<UInterchangeSceneNode>(BaseNodeContainer->GetNode(NewSceneNodeUid)) == nullptr)
					{
						UInterchangeSceneNode* NewSceneNode = NewObject<UInterchangeSceneNode>(BaseNodeContainer);
						BaseNodeContainer->SetupNode(NewSceneNode, NewSceneNodeUid, LODContainerName, EInterchangeNodeContainerType::TranslatedScene, bSetParent ? ParentUid : TEXT(""));
						NewSceneNode->SetCustomAssetInstanceUid(MeshLODContainerNodeUid);
					}

					return NewSceneNodeUid;
				};

			FString LODContainerInstanceNodeUid;
			if (ConstParentSceneNode)
			{
				LODContainerInstanceNodeUid = CreateInstantiation(ConstParentSceneNode->GetUniqueID());
			}
			else
			{
				LODContainerInstanceNodeUid = CreateInstantiation(FString(TEXT("_RootSceneNode_")), false);
			}

			//Add LODs to new LODContainer
			for (const TPair<UInterchangeSceneNode*, int32>& LOD : LODContainerCandidate.Value)
			{
				if (!LOD.Key)
				{
					continue;
				}

				bool bDoNotInstantiateInLevel = false;
				LOD.Key->GetCustomDoNotInstantiateInLevel(bDoNotInstantiateInLevel);
				if (bDoNotInstantiateInLevel)
				{
					continue;
				}

				FString MeshUid;
				if (!LOD.Key->GetCustomAssetInstanceUid(MeshUid) || MeshUid.IsEmpty())
				{
					continue;
				}

				FTransform LocalTransfrom;
				LOD.Key->GetCustomLocalTransform(LocalTransfrom);
				LODContainerNode->AddMeshForLODIndex(LOD.Value, MeshUid, LocalTransfrom);

				LOD.Key->SetCustomDoNotInstantiateInLevel(true);
			}

			LODContainerNode->SetSkeletonDependencyUidFromContent(BaseNodeContainer);
		}
	}
}

static bool IsNodeASocket(const UInterchangeTransformNode* Node)
{
	// Generic pipeline determines where a scene node should be considered as a socket from its naming convention.
	// This is no longer decided by the translator.
	FString NodeDisplayName = Node->GetDisplayLabel();
	return NodeDisplayName.StartsWith(UInterchangeMeshFactoryNode::GetMeshSocketPrefix());
}

void FInterchangeMeshGeometry::SetupMeshGeometry(const UInterchangeBaseNodeContainer& BaseNodeContainer, const UInterchangeMeshBaseNode* InMeshBaseNode)
{
	MeshBaseNode = InMeshBaseNode;
	bIsMorphTarget = MeshBaseNode->IsMorphTarget();
	MeshSkinComposition = MeshBaseNode->GetMeshSkinComposition(&BaseNodeContainer);
	bHasMorphTargetDependencies = MeshBaseNode->HasMorphTargetDependencies(&BaseNodeContainer);
	bHasAssemblyPartDependencies = MeshBaseNode->HasAssemblyPartDependencies(&BaseNodeContainer);
	AssemblyPartDependenciesArray = MeshBaseNode->GetAssemblyPartDependencies(&BaseNodeContainer);
	SkeletonRootBoneUid = MeshBaseNode->GetSkeletonRootBoneUid(&BaseNodeContainer);
}

bool FInterchangeMeshInstance::DoNotInstantiateInLevel() const
{
	if (const UInterchangeSceneNode* SceneNode = Cast<UInterchangeSceneNode>(InstancingNode))
	{
		bool bDoNotInstantiateInLevel = false;
		if (SceneNode && SceneNode->GetCustomDoNotInstantiateInLevel(bDoNotInstantiateInLevel))
		{
			return bDoNotInstantiateInLevel;
		}
	}
	return false;
}

bool FInterchangePipelineMeshesUtilitiesContext::IsStaticMeshInstance(const FInterchangeMeshInstance& MeshInstance, UInterchangeBaseNodeContainer* BaseNodeContainer)
{
	if (MeshInstance.DoNotInstantiateInLevel())
	{
		return false;
	}
	if (MeshInstance.bIsGeometryCache)
	{
		return false;
	}

	if (ForceMeshType != EInterchangeForceMeshType::IFMT_SkeletalMesh &&
		!bConvertStaticsInBoneHierarchyToSkeletals &&
		MeshInstance.ReferenceMeshSkinComposition == EInterchangeMeshSkinCompositionType::SkinnedMixed)
	{
		return true;
	}

	return !IsSkeletalMeshInstance(MeshInstance, BaseNodeContainer);
}

bool FInterchangePipelineMeshesUtilitiesContext::IsSkeletalMeshInstance(const FInterchangeMeshInstance& MeshInstance, UInterchangeBaseNodeContainer* BaseNodeContainer)
{
	if (MeshInstance.DoNotInstantiateInLevel())
	{
		return false;
	}
	if (MeshInstance.bIsGeometryCache)
	{
		return false;
	}
	if (ForceMeshType == EInterchangeForceMeshType::IFMT_StaticMesh)
	{
		return false;
	}
	if (bConvertStaticsWithAnimatedTransformToSkeletals && MeshInstance.bHasTransformAnimationTrack)
	{
		return true;
	}
	if (!MeshInstance.bReferenceMorphTarget)
	{
		if (ForceMeshType == EInterchangeForceMeshType::IFMT_SkeletalMesh)
		{
			return true;
		}
		if (MeshInstance.ReferenceMeshSkinComposition != EInterchangeMeshSkinCompositionType::NotSkinned)
		{
			return bConvertStaticsInBoneHierarchyToSkeletals || MeshInstance.ReferenceMeshSkinComposition != EInterchangeMeshSkinCompositionType::SkinnedRigidOnly;
		}
		if (bConvertStaticsWithMorphTargetsToSkeletals && MeshInstance.bHasMorphTargets)
		{
			return true;
		}
	}
	return false;
}

bool FInterchangePipelineMeshesUtilitiesContext::IsGeometryCacheInstance(const FInterchangeMeshInstance& MeshInstance)
{
	if (bIgnoreGeometryCaches)
	{
		return false;
	}
	return MeshInstance.bIsGeometryCache;
}

bool FInterchangePipelineMeshesUtilitiesContext::IsStaticMeshGeometry(const FInterchangeMeshGeometry& MeshGeometry)
{
	if (bQueryGeometryOnlyIfNoInstance && MeshGeometry.UidsOfInstancingNodes.Num() > 0)
	{
		return false;
	}
	if (MeshGeometry.UidsOfConsumingAssetNodes.Num() > 0)
	{
		return false;
	}

	if (MeshGeometry.IsMorphTarget())
	{
		return false;
	}
	if (MeshGeometry.MeshBaseNode->IsA<UInterchangeGeometryCacheNode>())
	{
		return false;
	}
	if (ForceMeshType == EInterchangeForceMeshType::IFMT_StaticMesh)
	{
		return true;
	}

	if (!bConvertStaticsInBoneHierarchyToSkeletals && 
		(MeshGeometry.GetMeshSkinCompositionType() == EInterchangeMeshSkinCompositionType::SkinnedMixed || 
			MeshGeometry.GetMeshSkinCompositionType() == EInterchangeMeshSkinCompositionType::SkinnedRigidOnly))
	{
		return true;
	}
	return !IsSkeletalMeshGeometry(MeshGeometry);
}

bool FInterchangePipelineMeshesUtilitiesContext::IsSkeletalMeshGeometry(const FInterchangeMeshGeometry& MeshGeometry)
{
	if (ForceMeshType == EInterchangeForceMeshType::IFMT_StaticMesh)
	{
		return false;
	}
	
	if (bQueryGeometryOnlyIfNoInstance && MeshGeometry.UidsOfInstancingNodes.Num() > 0)
	{
		return false;
	}
	if (MeshGeometry.UidsOfConsumingAssetNodes.Num() > 0)
	{
		return false;
	}

	if (MeshGeometry.IsMorphTarget())
	{
		return false;
	}
	if (MeshGeometry.MeshBaseNode->IsA<UInterchangeGeometryCacheNode>())
	{
		return false;
	}
	if (ForceMeshType == EInterchangeForceMeshType::IFMT_SkeletalMesh)
	{
		return true;
	}
	if (MeshGeometry.GetMeshSkinCompositionType() != EInterchangeMeshSkinCompositionType::NotSkinned)
	{
		return bConvertStaticsInBoneHierarchyToSkeletals || MeshGeometry.GetMeshSkinCompositionType() != EInterchangeMeshSkinCompositionType::SkinnedRigidOnly;
	}
	if (bConvertStaticsWithMorphTargetsToSkeletals && MeshGeometry.HasMorphTargetDependencies())
	{
		return true;
	}
	if (bConvertStaticsWithAnimatedTransformToSkeletals && MeshGeometry.bHasTransformAnimationTrack)
	{
		return true;
	}
	return false;
}

bool FInterchangePipelineMeshesUtilitiesContext::IsGeometryCacheGeometry(const FInterchangeMeshGeometry& MeshGeometry)
{
	if (bIgnoreGeometryCaches)
	{
		return false;
	}
	if (bQueryGeometryOnlyIfNoInstance && MeshGeometry.UidsOfInstancingNodes.Num() > 0)
	{
		return false;
	}
	return MeshGeometry.MeshBaseNode->IsA<UInterchangeGeometryCacheNode>();
}

bool IsImpactingMeshRecursive(const UInterchangeSceneNode* AnimatedNode
	, const UInterchangeBaseNodeContainer* InBaseNodeContainer
	, const FString& StaticMeshNodeUid)
{
	FString AssetUid;
	if (AnimatedNode->GetCustomAssetInstanceUid(AssetUid))
	{
		if (StaticMeshNodeUid == AssetUid)
		{
			return true;
		}
	}

	TArray<FString> Children = InBaseNodeContainer->GetNodeChildrenUids(AnimatedNode->GetUniqueID());
	for (const FString& ChildUid : Children)
	{
		if (const UInterchangeSceneNode* ChildNode = Cast<UInterchangeSceneNode>(InBaseNodeContainer->GetNode(ChildUid)))
		{
			if (IsImpactingMeshRecursive(ChildNode, InBaseNodeContainer, StaticMeshNodeUid))
			{
				return true;
			}
		}
	}

	return false;
}


PRAGMA_DISABLE_DEPRECATION_WARNINGS
//Note0: the decided approach ended up being to keep the UInterchangeJointNode untouched, however deprecated.
//		Introduced UInterchangeBoneNode instead, which is now inherited from UInterchangeTransformNode correctly.
//Note1: Everything internally has been swapped to UInterchangeBoneNode.
//Note2: This means that will have to convert UInterchangeJointNodes to UInterchangeBoneNodes here in the compatibility conversion function.
//			For that we will use UInterchangeBaseNode::CopyStorage(...);
//			This works because Attributes are named and keyed identically between UInterchangeJointNode and UInterchangeBoneNode
//			Also means that for already imported assets we can take care of import serialization/reading/recreation by introducing a Redirector:
//					; Engine/Plugins/Interchange/Config/BaseInterchange.ini  (or your equivalent)
//					[CoreRedirects]
//					+ ClassRedirects = (OldName = "/Script/InterchangeNodes.InterchangeJointNode", NewName = "/Script/InterchangeNodes.InterchangeBoneNode")
//
//
void BackwardCompatibilitySKMInstantiationConversion(UInterchangeBaseNodeContainer* BaseNodeContainer)
{
	bool bRespectsSKMInstantiations = false;
	bool bAlignSkeletalMeshInScene = false;
	const UInterchangeSourceNode* SourceNode = UInterchangeSourceNode::GetUniqueInstance(BaseNodeContainer);
	if (SourceNode)
	{
		SourceNode->GetCustomRespectsSKMInstantiations(bRespectsSKMInstantiations);
		SourceNode->GetCustomAlignSkeletalMeshInScene(bAlignSkeletalMeshInScene);
	}
	if (bRespectsSKMInstantiations)
	{
		return;
	}

	//0. Update Skeleton DependencyUids for LODContainers
	BaseNodeContainer->IterateNodesOfType<UInterchangeMeshLODContainerNode>(
		[&BaseNodeContainer](const FString& NodeUid, const UInterchangeMeshLODContainerNode* LODContainerNode)
		{
			if (UInterchangeMeshLODContainerNode* ModifiableLODContainerNode = const_cast<UInterchangeMeshLODContainerNode*>(LODContainerNode))
			{
				ModifiableLODContainerNode->SetSkeletonDependencyUidFromContent(BaseNodeContainer);
			}
		}
	);

	TArray<UInterchangeJointNode*> JointNodes;
	struct FSKMInstantiatingNodesTracker
	{
		FSKMInstantiatingNodesTracker()
		{
		}
		TArray<UInterchangeJointNode*> JointNodes; //this is deprecated but for backward compatbility we need to handle
		TArray<UInterchangeSceneNode*> SceneNodes;
	};

	//1. - Gather Bones (Joints) and SceneNodes that are instantiating Meshes that are skinned.
	TMap<FString, FSKMInstantiatingNodesTracker> RootJointToInstantiatingNodesMap;
	{
		BaseNodeContainer->IterateNodesOfType<UInterchangeTransformNode>(
			[&BaseNodeContainer, &RootJointToInstantiatingNodesMap, &JointNodes](const FString& NodeUid, UInterchangeTransformNode* TransformNode)
			{
				if (UInterchangeJointNode* JointNode = Cast<UInterchangeJointNode>(TransformNode))
				{
					JointNodes.Add(JointNode);

					FString AssetInstanceUid;
					if (JointNode->GetCustomAssetInstanceUid(AssetInstanceUid))
					{
						if (const UInterchangeMeshBaseNode* MeshBaseNode = Cast<UInterchangeMeshBaseNode>(BaseNodeContainer->GetNode(AssetInstanceUid)))
						{
							FString SkeletonDependencyUid;
							if (!MeshBaseNode->GetSkeletonDependencyUid(SkeletonDependencyUid))
							{
								if (const UInterchangeMeshNode* MeshNode = Cast<UInterchangeMeshNode>(MeshBaseNode))
								{
									TArray<FString> JointDependencies;
									MeshNode->GetSkeletonDependencies(JointDependencies);

									SkeletonDependencyUid = JointDependencies.Num() ? JointDependencies.Last() : TEXT("");
								}
							}

							//Get RootJointNode:
							FString RootJointUid = SkeletonDependencyUid.IsEmpty() ? NodeUid : SkeletonDependencyUid;
							const UInterchangeBaseNode* CurrentNode = SkeletonDependencyUid.IsEmpty() ? JointNode : BaseNodeContainer->GetNode(SkeletonDependencyUid);
							CurrentNode = CurrentNode ? BaseNodeContainer->GetNode(CurrentNode->GetParentUid()) : nullptr;
							while (CurrentNode && CurrentNode->IsA<UInterchangeJointNode>())
							{
								RootJointUid = CurrentNode->GetUniqueID();

								CurrentNode = BaseNodeContainer->GetNode(CurrentNode->GetParentUid());
							}

							RootJointToInstantiatingNodesMap.FindOrAdd(RootJointUid).JointNodes.Add(JointNode);
						}
					}
				}
				else if (UInterchangeSceneNode* SceneNode = Cast<UInterchangeSceneNode>(TransformNode))
				{
					bool bDoNotInstantiateInLevel = false;
					SceneNode->GetCustomDoNotInstantiateInLevel(bDoNotInstantiateInLevel);
					if (bDoNotInstantiateInLevel)
					{
						return;
					}

					FString AssetInstanceUid;
					if (SceneNode->GetCustomAssetInstanceUid(AssetInstanceUid))
					{
						if (const UInterchangeMeshBaseNode* MeshBaseNode = Cast<UInterchangeMeshBaseNode>(BaseNodeContainer->GetNode(AssetInstanceUid)))
						{
							FString SkeletonDependencyUid;
							if (!MeshBaseNode->GetSkeletonDependencyUid(SkeletonDependencyUid))
							{
								if (const UInterchangeMeshNode* MeshNode = Cast<UInterchangeMeshNode>(MeshBaseNode))
								{
									TArray<FString> JointDependencies;
									MeshNode->GetSkeletonDependencies(JointDependencies);

									SkeletonDependencyUid = JointDependencies.Num() ? JointDependencies.Last() : TEXT("");
								}
							}

							if (!SkeletonDependencyUid.IsEmpty())
							{
								//Get RootJointNode:
								FString RootJointUid = SkeletonDependencyUid;
								const UInterchangeBaseNode* CurrentNode = BaseNodeContainer->GetNode(SkeletonDependencyUid);
								CurrentNode = CurrentNode ? BaseNodeContainer->GetNode(CurrentNode->GetParentUid()) : nullptr;
								while (CurrentNode && CurrentNode->IsA<UInterchangeJointNode>())
								{
									RootJointUid = CurrentNode->GetUniqueID();

									CurrentNode = BaseNodeContainer->GetNode(CurrentNode->GetParentUid());
								}

								RootJointToInstantiatingNodesMap.FindOrAdd(RootJointUid).SceneNodes.Add(SceneNode);
							}
						}
					}
				}
			}
		);
	}

	//2. - Process the gathered nodes according to bAlignSkeletalMeshInScene and the type of Nodes (Joint vs Scene Node) (per skeleton)
	for (const TPair<FString, FSKMInstantiatingNodesTracker>& RootJointToNodes : RootJointToInstantiatingNodesMap)
	{
		FString SkeletonUID = RootJointToNodes.Key;

		const UInterchangeBaseNode* RootBoneBaseNode = BaseNodeContainer->GetNode(SkeletonUID);
		if (!RootBoneBaseNode)
		{
			continue;
		}

		FString AnimationAssetUidToPlay = TEXT("");
		if (const UInterchangeJointNode* RootJointNode = Cast<UInterchangeJointNode>(RootBoneBaseNode))
		{
			//check for Animation UID in case the deprecated UInterchangeJointNode was used for the bones.:
			//We only check for RootNode, thats where this api made sense at all.
			RootJointNode->GetCustomAnimationAssetUidToPlay(AnimationAssetUidToPlay);
		}

		FTransform SkeletonInstantiatingNodeInverseGlobalTransform;
		FString SkeletonInstantiatingSceneNodeUid = RootBoneBaseNode->GetParentUid();
		if (const UInterchangeSceneNode* SkeletonInstantiatingSceneNode = Cast<UInterchangeSceneNode>(BaseNodeContainer->GetNode(SkeletonInstantiatingSceneNodeUid)))
		{
			FTransform GlobalTransform;
			SkeletonInstantiatingSceneNode->GetCustomGlobalTransform(BaseNodeContainer, FTransform::Identity, GlobalTransform);
			SkeletonInstantiatingNodeInverseGlobalTransform = GlobalTransform.Inverse();
		}

		//2.A - Process SceneNodes:
		{
			//SceneNode processing behavior depends on bAlignSkeletalMeshInScene.
			if (bAlignSkeletalMeshInScene)
			{
				//Typically FBX: SKM is aligned with Skeleton due to the Scene Composition.
				//					aka we have to push the SKM to Skeleton space
				//					we do this via:
				//					Of the RootJointNode's Parent Node.
				//					So that we can calculate the Relative Transform
				//					Mesh Local → [GlobalTransform] → World → [SkeletonInstantiatingNodeInverseGlobalTransform] → Skeleton-Relative
				//					[GlobalTransform] = FInterchangeLODMeshData.Transform (pure global, no Geo/Pivot baked in)
				//					GeometricTransform is passed forward.
				//				see example implementation in FFBXSkeletonParseHelper

				//Here we will have to push the Mesh's transform to Skeleton space
				// We do this via taking advantage of UInterchangeMeshLODContainerNode. as that provides functionality for Mesh Transforms.
				for (UInterchangeSceneNode* OriginalInstantiatingSceneNode : RootJointToNodes.Value.SceneNodes)
				{
					if (!OriginalInstantiatingSceneNode)
					{
						continue;
					}

					FString AssetNodeUid;
					if (!OriginalInstantiatingSceneNode->GetCustomAssetInstanceUid(AssetNodeUid))
					{
						continue;
					}
					const FString InstantiatingNodeUid = TEXT("\\SKMInstance\\") + OriginalInstantiatingSceneNode->GetUniqueID();
					if (BaseNodeContainer->GetNode(InstantiatingNodeUid))
					{
						continue;
					}

					//Create LODContainer to push the mesh to Skeleton Space:
					FString LODContainerUID = UInterchangeMeshLODContainerNode::MakeMeshLODContainerUid(SkeletonUID + TEXT("\\") + OriginalInstantiatingSceneNode->GetUniqueID());
					{
						UInterchangeMeshLODContainerNode* LODContainerNode = NewObject<UInterchangeMeshLODContainerNode>(BaseNodeContainer);
						if (!ensure(LODContainerNode))
						{
							continue;
						}
						BaseNodeContainer->SetupNode(
							LODContainerNode,
							LODContainerUID,
							OriginalInstantiatingSceneNode->GetDisplayLabel(),
							EInterchangeNodeContainerType::TranslatedAsset
						);
						LODContainerNode->SetSkeletonDependencyUid(SkeletonUID);

						//Generate transforms:
						FTransform OriginalInstantiatingNodeGlobalTransform;
						FTransform OriginalInstantiatingNodeGeometricTransform;
						FTransform OriginalInstantiatingNodePivotTransform;
						OriginalInstantiatingSceneNode->GetCustomGlobalTransform(BaseNodeContainer, FTransform::Identity, OriginalInstantiatingNodeGlobalTransform);
						OriginalInstantiatingSceneNode->GetCustomGeometricTransform(OriginalInstantiatingNodeGeometricTransform);
						OriginalInstantiatingSceneNode->GetCustomPivotNodeTransform(OriginalInstantiatingNodePivotTransform);

						FInterchangeLODMeshData SkeletonRelativeMeshData;
						SkeletonRelativeMeshData.MeshUid = AssetNodeUid;
						SkeletonRelativeMeshData.SceneNodeName = OriginalInstantiatingSceneNode->GetDisplayLabel();
						SkeletonRelativeMeshData.Transform = OriginalInstantiatingNodeGlobalTransform * SkeletonInstantiatingNodeInverseGlobalTransform; //Transform to push to Skeleton Space.
						SkeletonRelativeMeshData.GeometricTransform = OriginalInstantiatingNodeGeometricTransform;
						SkeletonRelativeMeshData.PivotTransform = OriginalInstantiatingNodePivotTransform;
						LODContainerNode->AddLODMeshDataForLODIndex(0, SkeletonRelativeMeshData);
					}

					//Create new instantiatingNode:
					FString InstantiatingNodeName = OriginalInstantiatingSceneNode->GetDisplayLabel(); //InstantiatingName should come from the Original intended SceneNode.

					UInterchangeSceneNode* InstantiatingNode = NewObject<UInterchangeSceneNode>(BaseNodeContainer);
					BaseNodeContainer->SetupNode(InstantiatingNode, InstantiatingNodeUid, InstantiatingNodeName, EInterchangeNodeContainerType::TranslatedScene, SkeletonInstantiatingSceneNodeUid);
					InstantiatingNode->SetAssetName(InstantiatingNodeName);

					//Set Asset Instance Uid to the new LODContainer. and set an Identity Local transform.
					InstantiatingNode->SetCustomAssetInstanceUid(LODContainerUID);
					InstantiatingNode->SetCustomLocalTransform(BaseNodeContainer, FTransform::Identity);

					UInterchangeSceneNode::CopySceneNodeProperties(OriginalInstantiatingSceneNode, InstantiatingNode, AnimationAssetUidToPlay);

					OriginalInstantiatingSceneNode->SetCustomAssetInstanceUid(TEXT(""));
					if (BaseNodeContainer->GetNodeChildrenCount(OriginalInstantiatingSceneNode->GetUniqueID()) == 0)
					{
						//If original scenenode does not have children then it is just a left over hanging scenenNode, do not instantiate:
						OriginalInstantiatingSceneNode->SetCustomDoNotInstantiateInLevel(true);
					}
				}
			}
			else
			{
				//USd/glTF: Assumption/working principle is that the SKM is already aligned with Skeleton.
				//				For these we just need to instantiate the right unde rthe skeleton instantiator with Identity and call it a day.
				for (UInterchangeSceneNode* OriginalInstantiatingSceneNode : RootJointToNodes.Value.SceneNodes)
				{
					if (!OriginalInstantiatingSceneNode)
					{
						continue;
					}

					FString AssetNodeUid;
					if (!OriginalInstantiatingSceneNode->GetCustomAssetInstanceUid(AssetNodeUid))
					{
						continue;
					}
					const FString InstantiatingNodeUid = TEXT("\\SKMInstance\\") + OriginalInstantiatingSceneNode->GetUniqueID();

					if (BaseNodeContainer->GetNode(InstantiatingNodeUid))
					{
						continue;
					}

					//Create new instantiatingNode:
					FString InstantiatingNodeName = OriginalInstantiatingSceneNode->GetDisplayLabel(); //InstantiatingName should come from the Original intended SceneNode.

					UInterchangeSceneNode* InstantiatingNode = NewObject<UInterchangeSceneNode>(BaseNodeContainer);
					BaseNodeContainer->SetupNode(InstantiatingNode, InstantiatingNodeUid, InstantiatingNodeName, EInterchangeNodeContainerType::TranslatedScene, SkeletonInstantiatingSceneNodeUid);
					InstantiatingNode->SetAssetName(InstantiatingNodeName);

					//Set Asset Instance Uid to the new LODContainer. and set an Identity Local transform.
					InstantiatingNode->SetCustomAssetInstanceUid(AssetNodeUid);
					InstantiatingNode->SetCustomLocalTransform(BaseNodeContainer, FTransform::Identity);

					UInterchangeSceneNode::CopySceneNodeProperties(OriginalInstantiatingSceneNode, InstantiatingNode, AnimationAssetUidToPlay);

					OriginalInstantiatingSceneNode->SetCustomAssetInstanceUid(TEXT(""));
					if (BaseNodeContainer->GetNodeChildrenCount(OriginalInstantiatingSceneNode->GetUniqueID()) == 0)
					{
						//If original scenenode does not have children then it is just a left over hanging scenenNode, do not instantiate:
						OriginalInstantiatingSceneNode->SetCustomDoNotInstantiateInLevel(true);
					}
				}
			}
		}

		//2.B - Process JointNodes, that is going to be very similar to SceneNode with bAlignSkeletalMeshInScene
		{
			//					Mesh Local → [GlobalTransform] → World → [SkeletonInstantiatingNodeInverseGlobalTransform] → Skeleton-Relative
			//					[GlobalTransform] = FInterchangeLODMeshData.Transform (pure global, no Geo/Pivot baked in)
			//					GeometricTransform is passed forward.
			//				see example implementation in FFBXSkeletonParseHelper

			for (UInterchangeJointNode* OriginalInstantiatingJointNode : RootJointToNodes.Value.JointNodes)
			{
				if (!OriginalInstantiatingJointNode)
				{
					continue;
				}

				FString AssetNodeUid;
				if (!OriginalInstantiatingJointNode->GetCustomAssetInstanceUid(AssetNodeUid))
				{
					continue;
				}
				const FString InstantiatingNodeUid = TEXT("\\SKMInstance\\") + OriginalInstantiatingJointNode->GetUniqueID();

				if (BaseNodeContainer->GetNode(InstantiatingNodeUid))
				{
					continue;
				}

				//Create LODContainer to push the mesh to Skeleton Space:
				FString LODContainerUID = UInterchangeMeshLODContainerNode::MakeMeshLODContainerUid(SkeletonUID + TEXT("\\") + OriginalInstantiatingJointNode->GetUniqueID());
				{
					UInterchangeMeshLODContainerNode* LODContainerNode = NewObject<UInterchangeMeshLODContainerNode>(BaseNodeContainer);
					if (!ensure(LODContainerNode))
					{
						continue;
					}
					BaseNodeContainer->SetupNode(
						LODContainerNode,
						LODContainerUID,
						OriginalInstantiatingJointNode->GetDisplayLabel(),
						EInterchangeNodeContainerType::TranslatedAsset
					);
					LODContainerNode->SetSkeletonDependencyUid(SkeletonUID);

					//Generate transforms:
					FTransform OriginalInstantiatingNodeGlobalTransform;
					FTransform OriginalInstantiatingNodeGeometricTransform;
					FTransform OriginalInstantiatingNodePivotTransform;
					OriginalInstantiatingJointNode->GetBindPoseGlobalTransform(BaseNodeContainer, FTransform::Identity, OriginalInstantiatingNodeGlobalTransform);
					OriginalInstantiatingJointNode->GetCustomGeometricTransform(OriginalInstantiatingNodeGeometricTransform);
					OriginalInstantiatingJointNode->GetCustomPivotNodeTransform(OriginalInstantiatingNodePivotTransform);

					FInterchangeLODMeshData SkeletonRelativeMeshData;
					SkeletonRelativeMeshData.MeshUid = AssetNodeUid;
					SkeletonRelativeMeshData.SceneNodeName = OriginalInstantiatingJointNode->GetDisplayLabel();
					SkeletonRelativeMeshData.Transform = OriginalInstantiatingNodeGlobalTransform * SkeletonInstantiatingNodeInverseGlobalTransform; //Transform to push to Skeleton Space.
					SkeletonRelativeMeshData.GeometricTransform = OriginalInstantiatingNodeGeometricTransform;
					SkeletonRelativeMeshData.PivotTransform = OriginalInstantiatingNodePivotTransform;
					LODContainerNode->AddLODMeshDataForLODIndex(0, SkeletonRelativeMeshData);
				}

				//Create new instantiatingNode:
				FString InstantiatingNodeName = OriginalInstantiatingJointNode->GetDisplayLabel(); //InstantiatingName should come from the Original intended SceneNode.

				UInterchangeSceneNode* InstantiatingNode = NewObject<UInterchangeSceneNode>(BaseNodeContainer);
				BaseNodeContainer->SetupNode(InstantiatingNode, InstantiatingNodeUid, InstantiatingNodeName, EInterchangeNodeContainerType::TranslatedScene, SkeletonInstantiatingSceneNodeUid);
				InstantiatingNode->SetAssetName(InstantiatingNodeName);

				//Set Asset Instance Uid to the new LODContainer. and set an Identity Local transform.
				InstantiatingNode->SetCustomAssetInstanceUid(LODContainerUID);
				InstantiatingNode->SetCustomLocalTransform(BaseNodeContainer, FTransform::Identity);

				// The JointNode is still a SceneNode at this point (step 3 replacement comes later),
				// so the implicit upcast to const UInterchangeSceneNode* is valid here.
				UInterchangeSceneNode::CopySceneNodeProperties(OriginalInstantiatingJointNode, InstantiatingNode, AnimationAssetUidToPlay);

				OriginalInstantiatingJointNode->SetCustomAssetInstanceUid(TEXT(""));
			}
		}
	}

	//3. - Replace any UInterchangeJointNode with UInterchangeBoneNode.
	for (UInterchangeJointNode* JointNode : JointNodes)
	{
		FString UniqueID = JointNode->GetUniqueID();
		JointNode->SetCustomAssetInstanceUid(TEXT(""));
		BaseNodeContainer->RemoveNode(UniqueID);

		UInterchangeBoneNode* BoneNode = NewObject<UInterchangeBoneNode>(BaseNodeContainer);
		if (!ensure(BoneNode))
		{
			continue;
		}
		BaseNodeContainer->SetupNode(BoneNode, UniqueID, JointNode->GetDisplayLabel(), EInterchangeNodeContainerType::TranslatedScene, JointNode->GetParentUid());

		UInterchangeBaseNode::CopyStorage(JointNode, BoneNode);
		BoneNode->RebuildMapCaches();

		// Evict the JointNode UObject from under BaseNodeContainer's outer scope
	   // and mark it for the next GC pass. Without this, the JointNode persists
	   // as an inner object of BaseNodeContainer (visible via ForEachObjectWithOuter
	   // and other outer-walking lookups) even though it's no longer in the
	   // Nodes map.
		JointNode->Rename(nullptr, GetTransientPackage(),
			REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
		JointNode->MarkAsGarbage();
	}

	//4. - Technically we could set the RootBoneNode's parent as empty, but this is optional as both systems are handled correctly, so we don't force this for now.
	//		(also helps indicating that the system came from the conversion)
}
PRAGMA_ENABLE_DEPRECATION_WARNINGS

UInterchangePipelineMeshesUtilities* UInterchangePipelineMeshesUtilities::CreateInterchangePipelineMeshesUtilities(UInterchangeBaseNodeContainer* BaseNodeContainer)
{
	if (!ensure(BaseNodeContainer))
	{
		return nullptr;
	}
	UInterchangePipelineMeshesUtilities* PipelineMeshesUtilities = NewObject<UInterchangePipelineMeshesUtilities>(GetTransientPackage(), NAME_None);
	
	//Set the container
	PipelineMeshesUtilities->BaseNodeContainer = BaseNodeContainer;

	UE::Private::InterchangeMeshPipeline::FindNamedLodGroup(BaseNodeContainer);
	
	//Note: We call FindNamedLodGroup before the BackwardCompatibilitySKMInstantiationConversion, so that we can avoid nested LOD Containers.
	//		Problem with nested LOD Containers in this specific scenario is that the Child LODContainer drives the final LOD Index.
	//		Meanwhile here with reversed order we would want the Parent LODContainer to drive the final LOD Index:
	//					For further context: if the BackwardCompatibilitySKMInstantiationConversion is called first. That would create LODContainers for SKM instances.
	//										And then the FindNamedLodGroup would encapsulate the newly created LODContainers (for the SKM instances).
	//										Thus generating a nested LODContainer setup. However the 'parent' LODContainer would be the one that actually drives the desired LOD Index usage.
	//										Quick example: via 'LodGroup_NameConv_SkeletalMesh.fbx' and the LOD Index compositions:
	//										NamedLODGroupContainer			Synthesized SKM Instances
	//											0						=>			0 (LODContainer with 1 entry on LOD Index 0, which overrides index 0)
	//											1						=>			0 (LODContainer with 1 entry on LOD Index 0, which overrides index 1)
	//											2						=>			0 (LODContainer with 1 entry on LOD Index 0, which overrides index 2)
	BackwardCompatibilitySKMInstantiationConversion(BaseNodeContainer);

	TArray<FString> SkeletonRootNodeUids;

	//Find all translated node we need for this pipeline
	BaseNodeContainer->IterateNodesOfType<UInterchangeMeshBaseNode>(
		[&PipelineMeshesUtilities, &BaseNodeContainer](const FString& NodeUid, UInterchangeMeshBaseNode* MeshBaseNode)
		{
			FInterchangeMeshGeometry& MeshGeometry = PipelineMeshesUtilities->MeshGeometriesPerMeshUid.FindOrAdd(NodeUid);
			MeshGeometry.SetupMeshGeometry(*BaseNodeContainer, MeshBaseNode);

			if (MeshGeometry.HasAssemblyPartDependencies())
			{
				PipelineMeshesUtilities->AssemblyMeshUids.Add(NodeUid);
				TArray<FString> AssemblyPartDependencies;
				MeshGeometry.GetAssemblyPartDependencies(AssemblyPartDependencies);
				PipelineMeshesUtilities->AssemblyMeshUids.Append(AssemblyPartDependencies);
			}
		});

	TSet<const UInterchangeSceneNode*> NodesWithTransformAnimationTrackNode;

	BaseNodeContainer->IterateNodesOfType<UInterchangeTransformAnimationTrackNode>(
		[&PipelineMeshesUtilities, &BaseNodeContainer, &NodesWithTransformAnimationTrackNode](const FString& NodeUid, UInterchangeTransformAnimationTrackNode* AnimationNode)
		{
			FString SceneNodeUid;
			if (AnimationNode->GetCustomActorDependencyUid(SceneNodeUid))
			{
				if (const UInterchangeSceneNode* Node = Cast<UInterchangeSceneNode>(BaseNodeContainer->GetNode(SceneNodeUid)))
				{
					NodesWithTransformAnimationTrackNode.Add(Node);
				}
			}
		});

	auto UpdateConsumingUids = [&PipelineMeshesUtilities](const UInterchangeMeshLODContainerNode* MeshLODContainerNode)
		{
			TSet<FString> ReferencedMeshUids;
			MeshLODContainerNode->GetAllReferencedMeshUids(ReferencedMeshUids);

			FString LODContainerNodeUid = MeshLODContainerNode->GetUniqueID();

			for (const FString& ReferencedMeshUid : ReferencedMeshUids)
			{
				FInterchangeMeshGeometry* MeshGeometry = PipelineMeshesUtilities->MeshGeometriesPerMeshUid.Find(ReferencedMeshUid);
				if (MeshGeometry)
				{
					MeshGeometry->UidsOfConsumingAssetNodes.Add(LODContainerNodeUid);
				}
				else
				{
					ensure(false);
				}
			}
		};

	//returns false if MeshUid is not a Mesh.
	auto ProcessMeshNode = [&PipelineMeshesUtilities, &BaseNodeContainer, &NodesWithTransformAnimationTrackNode, &UpdateConsumingUids](const FString& MeshInstanceUid, const UInterchangeBaseNode* BaseNode, const FString& AssetUid) -> bool
		{
			const UInterchangeBaseNode* AssetNode = BaseNodeContainer->GetNode(AssetUid);

			FInterchangeMeshInstance* MeshInstancePtr = nullptr;

			bool bIsVisible = true;
			if (const UInterchangeSceneNode* SceneNode = Cast<const UInterchangeSceneNode>(BaseNode))
			{
				SceneNode->GetCustomActorVisibility(bIsVisible);
			}

			if (AssetNode && AssetNode->IsA<UInterchangeMeshBaseNode>())
			{
				FInterchangeMeshGeometry& MeshGeometry = PipelineMeshesUtilities->MeshGeometriesPerMeshUid.FindChecked(AssetUid);
				MeshGeometry.UidsOfInstancingNodes.Add(MeshInstanceUid);

				FInterchangeMeshInstance& MeshInstance = PipelineMeshesUtilities->MeshInstancesPerMeshInstanceUid.FindOrAdd(MeshInstanceUid);
				MeshInstance.InstancingNode = BaseNode;
				MeshInstance.ReferencingMeshGeometryUID = AssetUid;
				MeshInstance.bIsVisible = bIsVisible;

				MeshInstance.ReferenceMeshSkinComposition = MeshGeometry.GetMeshSkinCompositionType();
				MeshInstance.bReferenceMorphTarget = MeshGeometry.IsMorphTarget();	//Note: bReferenceMorphTarget==true => 
																					// This shouldn't really be happening, why would a translator provide a SceneNode with instantiation targeting a MorphTarget Mesh Node?
				MeshInstance.bHasMorphTargets = MeshGeometry.HasMorphTargetDependencies();

				if (MeshGeometry.MeshBaseNode->IsA<UInterchangeGeometryCacheNode>())
				{
					MeshInstance.bIsGeometryCache = true;	
				}
				else if (const UInterchangeMeshLODContainerNode* MeshLODContainerNode = Cast<UInterchangeMeshLODContainerNode>(MeshGeometry.MeshBaseNode))
				{
					UpdateConsumingUids(MeshLODContainerNode);
				}

				MeshInstancePtr = &MeshInstance;
			}

			if (MeshInstancePtr == nullptr)
			{
				return false;
			}

			if (AssetNode && AssetNode->IsA<UInterchangeMeshBaseNode>())
			{
				const FString& StaticMeshNodeUid = AssetNode->GetUniqueID();
				FInterchangeMeshGeometry* MeshGeometry = PipelineMeshesUtilities->MeshGeometriesPerMeshUid.Find(StaticMeshNodeUid);

				for (const UInterchangeSceneNode* AnimatedNode : NodesWithTransformAnimationTrackNode)
				{
					if (IsImpactingMeshRecursive(AnimatedNode, BaseNodeContainer, StaticMeshNodeUid))
					{
						MeshInstancePtr->bHasTransformAnimationTrack = true;
						if (ensure(MeshGeometry)) //We could have used FindChecked above but the since the semantic is not clear let's avoid a crash.
						{
							MeshGeometry->bHasTransformAnimationTrack = true;
						}
						break;
					}
				}
			}

			return true;
		};

	BaseNodeContainer->BreakableIterateNodesOfType<UInterchangeInstancedStaticMeshComponentNode>([&PipelineMeshesUtilities, &BaseNodeContainer, &ProcessMeshNode](const FString& ISMComponentNodeUid, UInterchangeInstancedStaticMeshComponentNode* ISMComponentNode)
		{
			FString AssetInstanceUid;
			if (ISMComponentNode->GetCustomInstancedAssetUid(AssetInstanceUid))
			{
				ProcessMeshNode(ISMComponentNodeUid, ISMComponentNode, AssetInstanceUid);
			}

			return false;
		});

	//Find all translated scene node we need for this pipeline
	bool bHasSockets = false;
	BaseNodeContainer->IterateNodesOfType<UInterchangeSceneNode>(
		[&PipelineMeshesUtilities, &BaseNodeContainer, &bHasSockets, &ProcessMeshNode](const FString& NodeUid, const UInterchangeSceneNode* SceneNode)
		{
			FString AssetInstanceUid;
			if (SceneNode->GetCustomAssetInstanceUid(AssetInstanceUid))
			{
				ProcessMeshNode(NodeUid, SceneNode, AssetInstanceUid);
			}

			if (IsNodeASocket(SceneNode))
			{
				bHasSockets = true;
			}
		}
	);

	BaseNodeContainer->IterateNodesOfType<UInterchangeBoneNode>(
		[&BaseNodeContainer, &SkeletonRootNodeUids](const FString& NodeUid, const UInterchangeBoneNode* JointNode)
		{
			const UInterchangeTransformNode* ParentJointNode = Cast<UInterchangeTransformNode>(BaseNodeContainer->GetNode(JointNode->GetParentUid()));
			if (!ParentJointNode || !ParentJointNode->IsA(UInterchangeBoneNode::StaticClass()))
			{
				SkeletonRootNodeUids.Add(NodeUid);
			}
		});

	// Do a second pass to discover sockets
	if (bHasSockets)
	{
		if (PipelineMeshesUtilities->MeshGeometriesPerMeshUid.Num() == 1)
		{
			//Import of Global Sockets (only done, in case there are only 1 mesh in the source data) :
			TArray<FString> SocketUIDs;
			BaseNodeContainer->IterateNodesOfType<UInterchangeTransformNode>(
				[&SocketUIDs](const FString& NodeUid, const UInterchangeTransformNode* TransformNode)
				{
					if (IsNodeASocket(TransformNode))
					{
						SocketUIDs.Add(TransformNode->GetUniqueID());
					}
				});
			PipelineMeshesUtilities->MeshGeometriesPerMeshUid.FindArbitraryElement()->Value.AttachedSocketUids = SocketUIDs;
		}
		else
		{
			//Import of Local Sockets:
			BaseNodeContainer->IterateNodesOfType<UInterchangeTransformNode>(
				[&PipelineMeshesUtilities, &BaseNodeContainer](const FString& NodeUid, const UInterchangeTransformNode* TransformNode)
				{
					if (IsNodeASocket(TransformNode))
					{
						FString MeshUid;
						if (const UInterchangeSceneNode* SceneNode = Cast<UInterchangeSceneNode>(TransformNode); !SceneNode || !SceneNode->GetCustomAssetInstanceUid(MeshUid))
						{
							const UInterchangeTransformNode* ParentMeshTransformNode = Cast<UInterchangeTransformNode>(BaseNodeContainer->GetNode(TransformNode->GetParentUid()));
							while (ParentMeshTransformNode)
							{
								if (const UInterchangeSceneNode* ParentSceneNode = Cast<UInterchangeSceneNode>(ParentMeshTransformNode); ParentSceneNode && ParentSceneNode->GetCustomAssetInstanceUid(MeshUid))
								{
									break;
								}

								ParentMeshTransformNode = Cast<UInterchangeTransformNode>(BaseNodeContainer->GetNode(ParentMeshTransformNode->GetParentUid()));
							}
						}

						if (!MeshUid.IsEmpty())
						{
							FInterchangeMeshGeometry& MeshGeometry = PipelineMeshesUtilities->MeshGeometriesPerMeshUid.FindChecked(MeshUid);
							MeshGeometry.AttachedSocketUids.Add(TransformNode->GetUniqueID());
						}
					}
				}
			);
		}
	}


	//Fill the SkeletonRootUidPerMeshUid data
	for (const TPair<FString, FInterchangeMeshGeometry>& MeshGeometryUidAndMeshGeometry : PipelineMeshesUtilities->MeshGeometriesPerMeshUid)
	{
		const FInterchangeMeshGeometry& MeshGeometry = MeshGeometryUidAndMeshGeometry.Value;
		if (!ensure(MeshGeometry.MeshBaseNode))
		{
			continue;
		}
		if (!MeshGeometry.IsSkinned() || PipelineMeshesUtilities->SkeletonRootUidPerMeshUid.Contains(MeshGeometry.MeshBaseNode->GetUniqueID()))
		{
			continue;
		}
		const UInterchangeBaseNode* BaseNode = MeshGeometry.MeshBaseNode;
		if (!BaseNode || !MeshGeometry.IsSkinned())
		{
			continue;
		}
		//Find the root joint for this MeshGeometry
		FString SkeletonRootBoneUid = MeshGeometry.GetSkeletonRootBoneUid();
		if (SkeletonRootNodeUids.Contains(SkeletonRootBoneUid))
		{
			PipelineMeshesUtilities->SkeletonRootUidPerMeshUid.Add(MeshGeometry.MeshBaseNode->GetUniqueID(), SkeletonRootBoneUid);
		}
	}

	return PipelineMeshesUtilities;
}

void UInterchangePipelineMeshesUtilities::GetAllMeshInstanceUids(TArray<FString>& MeshInstanceUids) const
{
	MeshInstancesPerMeshInstanceUid.GetKeys(MeshInstanceUids);
}

void UInterchangePipelineMeshesUtilities::IterateAllMeshInstance(TFunctionRef<void(const FInterchangeMeshInstance&)> IterationLambda) const
{
	for (const TPair<FString, FInterchangeMeshInstance>& MeshInstanceUidAndMeshInstance : MeshInstancesPerMeshInstanceUid)
	{
		const FInterchangeMeshInstance& MeshInstance = MeshInstanceUidAndMeshInstance.Value;
		IterationLambda(MeshInstance);
	}
}

void UInterchangePipelineMeshesUtilities::GetAllSkinnedMeshInstance(TArray<FString>& MeshInstanceUids) const
{
	MeshInstanceUids.Empty(MeshInstancesPerMeshInstanceUid.Num());
	for (const TPair<FString, FInterchangeMeshInstance>& MeshInstanceUidAndMeshInstance : MeshInstancesPerMeshInstanceUid)
	{
		const FInterchangeMeshInstance& MeshInstance = MeshInstanceUidAndMeshInstance.Value;
		if (CurrentDataContext.IsSkeletalMeshInstance(MeshInstance, BaseNodeContainer))
		{
			MeshInstanceUids.Add(MeshInstanceUidAndMeshInstance.Key);
		}
	}
}

void UInterchangePipelineMeshesUtilities::IterateAllSkinnedMeshInstance(TFunctionRef<void(const FInterchangeMeshInstance&)> IterationLambda) const
{
	for (const TPair<FString, FInterchangeMeshInstance>& MeshInstanceUidAndMeshInstance : MeshInstancesPerMeshInstanceUid)
	{
		const FInterchangeMeshInstance& MeshInstance = MeshInstanceUidAndMeshInstance.Value;
		if (CurrentDataContext.IsSkeletalMeshInstance(MeshInstance, BaseNodeContainer))
		{
			IterationLambda(MeshInstance);
		}
	}
}

void UInterchangePipelineMeshesUtilities::GetAllStaticMeshInstance(TArray<FString>& MeshInstanceUids, const bool bAllowNotVisibles) const
{
	MeshInstanceUids.Reserve(MeshInstancesPerMeshInstanceUid.Num());
	for (const TPair<FString, FInterchangeMeshInstance>& MeshInstanceUidAndMeshInstance : MeshInstancesPerMeshInstanceUid)
	{
		const FInterchangeMeshInstance& MeshInstance = MeshInstanceUidAndMeshInstance.Value;

		if (bAllowNotVisibles || MeshInstance.bIsVisible)
		{
			if (CurrentDataContext.IsStaticMeshInstance(MeshInstance, BaseNodeContainer))
			{
				MeshInstanceUids.Add(MeshInstanceUidAndMeshInstance.Key);
			}
		}
	}
}

void UInterchangePipelineMeshesUtilities::IterateAllStaticMeshInstance(TFunctionRef<void(const FInterchangeMeshInstance&)> IterationLambda) const
{
	for (const TPair<FString, FInterchangeMeshInstance>& MeshInstanceUidAndMeshInstance : MeshInstancesPerMeshInstanceUid)
	{
		const FInterchangeMeshInstance& MeshInstance = MeshInstanceUidAndMeshInstance.Value;
		if (CurrentDataContext.IsStaticMeshInstance(MeshInstance, BaseNodeContainer))
		{
			IterationLambda(MeshInstance);
		}
	}
}

void UInterchangePipelineMeshesUtilities::GetAllGeometryCacheInstance(TArray<FString>& MeshInstanceUids) const
{
	MeshInstanceUids.Empty(MeshInstancesPerMeshInstanceUid.Num());
	for (const TPair<FString, FInterchangeMeshInstance>& MeshInstanceUidAndMeshInstance : MeshInstancesPerMeshInstanceUid)
	{
		const FInterchangeMeshInstance& MeshInstance = MeshInstanceUidAndMeshInstance.Value;
		if (CurrentDataContext.IsGeometryCacheInstance(MeshInstance))
		{
			MeshInstanceUids.Add(MeshInstanceUidAndMeshInstance.Key);
		}
	}
}

void UInterchangePipelineMeshesUtilities::IterateAllGeometryCacheInstance(TFunctionRef<void(const FInterchangeMeshInstance&)> IterationLambda) const
{
	for (const TPair<FString, FInterchangeMeshInstance>& MeshInstanceUidAndMeshInstance : MeshInstancesPerMeshInstanceUid)
	{
		const FInterchangeMeshInstance& MeshInstance = MeshInstanceUidAndMeshInstance.Value;
		if (CurrentDataContext.IsGeometryCacheInstance(MeshInstance))
		{
			IterationLambda(MeshInstance);
		}
	}
}

void UInterchangePipelineMeshesUtilities::GetAllMeshGeometry(TArray<FString>& MeshGeometryUids) const
{
	MeshGeometriesPerMeshUid.GetKeys(MeshGeometryUids);
}

void UInterchangePipelineMeshesUtilities::IterateAllMeshGeometry(TFunctionRef<void(const FInterchangeMeshGeometry&)> IterationLambda) const
{
	for (const TPair<FString, FInterchangeMeshGeometry>& MeshGeometryUidAndMeshGeometry : MeshGeometriesPerMeshUid)
	{
		const FInterchangeMeshGeometry& MeshGeometry = MeshGeometryUidAndMeshGeometry.Value;
		IterationLambda(MeshGeometry);
	}
}

void UInterchangePipelineMeshesUtilities::GetAllSkinnedMeshGeometry(TArray<FString>& MeshGeometryUids) const
{
	MeshGeometryUids.Empty(MeshGeometriesPerMeshUid.Num());
	for (const TPair<FString, FInterchangeMeshGeometry>& MeshGeometryUidAndMeshGeometry : MeshGeometriesPerMeshUid)
	{
		const FInterchangeMeshGeometry& MeshGeometry = MeshGeometryUidAndMeshGeometry.Value;
		if(CurrentDataContext.IsSkeletalMeshGeometry(MeshGeometry))
		{
			MeshGeometryUids.Add(MeshGeometry.MeshBaseNode->GetUniqueID());
		}
	}
}

void UInterchangePipelineMeshesUtilities::IterateAllSkinnedMeshGeometry(TFunctionRef<void(const FInterchangeMeshGeometry&)> IterationLambda) const
{
	for (const TPair<FString, FInterchangeMeshGeometry>& MeshGeometryUidAndMeshGeometry : MeshGeometriesPerMeshUid)
	{
		const FInterchangeMeshGeometry& MeshGeometry = MeshGeometryUidAndMeshGeometry.Value;
		if (CurrentDataContext.IsSkeletalMeshGeometry(MeshGeometry))
		{
			IterationLambda(MeshGeometry);
		}
	}
}

void UInterchangePipelineMeshesUtilities::GetAllStaticMeshGeometry(TArray<FString>& MeshGeometryUids) const
{
	MeshGeometryUids.Empty(MeshGeometriesPerMeshUid.Num());
	for (const TPair<FString, FInterchangeMeshGeometry>& MeshGeometryUidAndMeshGeometry : MeshGeometriesPerMeshUid)
	{
		const FInterchangeMeshGeometry& MeshGeometry = MeshGeometryUidAndMeshGeometry.Value;
		if (CurrentDataContext.IsStaticMeshGeometry(MeshGeometry))
		{
			MeshGeometryUids.Add(MeshGeometry.MeshBaseNode->GetUniqueID());
		}
	}
}

void UInterchangePipelineMeshesUtilities::IterateAllStaticMeshGeometry(TFunctionRef<void(const FInterchangeMeshGeometry&)> IterationLambda) const
{
	for (const TPair<FString, FInterchangeMeshGeometry>& MeshGeometryUidAndMeshGeometry : MeshGeometriesPerMeshUid)
	{
		const FInterchangeMeshGeometry& MeshGeometry = MeshGeometryUidAndMeshGeometry.Value;
		if (CurrentDataContext.IsStaticMeshGeometry(MeshGeometry))
		{
			IterationLambda(MeshGeometry);
		}
	}
}

void UInterchangePipelineMeshesUtilities::GetAllGeometryCacheGeometry(TArray<FString>& MeshGeometryUids) const
{
	MeshGeometryUids.Empty(MeshGeometriesPerMeshUid.Num());
	for (const TPair<FString, FInterchangeMeshGeometry>& MeshGeometryUidAndMeshGeometry : MeshGeometriesPerMeshUid)
	{
		const FInterchangeMeshGeometry& MeshGeometry = MeshGeometryUidAndMeshGeometry.Value;
		if (CurrentDataContext.IsGeometryCacheGeometry(MeshGeometry))
		{
			MeshGeometryUids.Add(MeshGeometry.MeshBaseNode->GetUniqueID());
		}
	}
}

void UInterchangePipelineMeshesUtilities::IterateAllGeometryCacheGeometry(TFunctionRef<void(const FInterchangeMeshGeometry&)> IterationLambda) const
{
	for (const TPair<FString, FInterchangeMeshGeometry>& MeshGeometryUidAndMeshGeometry : MeshGeometriesPerMeshUid)
	{
		const FInterchangeMeshGeometry& MeshGeometry = MeshGeometryUidAndMeshGeometry.Value;
		if (CurrentDataContext.IsGeometryCacheGeometry(MeshGeometry))
		{
			IterationLambda(MeshGeometry);
		}
	}
}

void UInterchangePipelineMeshesUtilities::GetAllMeshGeometryNotInstanced(TArray<FString>& MeshGeometryUids) const
{
	MeshGeometryUids.Empty(MeshGeometriesPerMeshUid.Num());
	for (const TPair<FString, FInterchangeMeshGeometry>& MeshGeometryUidAndMeshGeometry : MeshGeometriesPerMeshUid)
	{
		const FInterchangeMeshGeometry& MeshGeometry = MeshGeometryUidAndMeshGeometry.Value;
		if (MeshGeometry.UidsOfInstancingNodes.Num() == 0)
		{
			MeshGeometryUids.Add(MeshGeometry.MeshBaseNode->GetUniqueID());
		}
	}
}

void UInterchangePipelineMeshesUtilities::IterateAllMeshGeometryNotIntanced(TFunctionRef<void(const FInterchangeMeshGeometry&)> IterationLambda) const
{
	for (const TPair<FString, FInterchangeMeshGeometry>& MeshGeometryUidAndMeshGeometry : MeshGeometriesPerMeshUid)
	{
		const FInterchangeMeshGeometry& MeshGeometry = MeshGeometryUidAndMeshGeometry.Value;
		if (MeshGeometry.UidsOfInstancingNodes.Num() == 0)
		{
			IterationLambda(MeshGeometry);
		}
	}
}

bool UInterchangePipelineMeshesUtilities::IsValidMeshInstanceUid(const FString& MeshInstanceUid) const
{
	return MeshInstancesPerMeshInstanceUid.Contains(MeshInstanceUid);
}

const FInterchangeMeshInstance& UInterchangePipelineMeshesUtilities::GetMeshInstanceByUid(const FString& MeshInstanceUid) const
{
	return MeshInstancesPerMeshInstanceUid.FindChecked(MeshInstanceUid);
}

bool UInterchangePipelineMeshesUtilities::IsValidMeshGeometryUid(const FString& MeshGeometryUid) const
{
	return MeshGeometriesPerMeshUid.Contains(MeshGeometryUid);
}

const FInterchangeMeshGeometry& UInterchangePipelineMeshesUtilities::GetMeshGeometryByUid(const FString& MeshGeometryUid) const
{
	return MeshGeometriesPerMeshUid.FindChecked(MeshGeometryUid);
}

void UInterchangePipelineMeshesUtilities::GetAllMeshInstanceUidsUsingMeshGeometryUid(const FString& MeshGeometryUid, TArray<FString>& MeshInstanceUids) const
{
	const FInterchangeMeshGeometry& MeshGeometry = MeshGeometriesPerMeshUid.FindChecked(MeshGeometryUid);
	MeshInstanceUids = MeshGeometry.UidsOfInstancingNodes;
}

void UInterchangePipelineMeshesUtilities::IterateAllMeshInstanceUsingMeshGeometry(const FString& MeshGeometryUid, TFunctionRef<void(const FInterchangeMeshInstance&)> IterationLambda) const
{
	const FInterchangeMeshGeometry& MeshGeometry = MeshGeometriesPerMeshUid.FindChecked(MeshGeometryUid);
	for (const FString& MeshInstanceUid : MeshGeometry.UidsOfInstancingNodes)
	{
		const FInterchangeMeshInstance& MeshInstance = MeshInstancesPerMeshInstanceUid.FindChecked(MeshInstanceUid);
		IterationLambda(MeshInstance);
	}
}

void UInterchangePipelineMeshesUtilities::GetCombinedSkinnedMeshInstances(TMap<FString, TArray<FString>>& OutMeshInstanceUidsPerSkeletonRootUid,
	bool bUseSingleBoneForConvertedMeshes /*= false*/, bool bVisibleOnly /*= false*/) const
{
	if (!ensure(BaseNodeContainer))
	{
		return;
	}

	bool bAllowSceneRootAsJoint = true;
	if (const UInterchangeSourceNode* SourceNode = UInterchangeSourceNode::GetUniqueInstance(BaseNodeContainer))
	{
		SourceNode->GetCustomAllowSceneRootAsJoint(bAllowSceneRootAsJoint);
	}

	for (const TPair<FString, FInterchangeMeshInstance>& MeshInstanceUidAndMeshInstance : MeshInstancesPerMeshInstanceUid)
	{
		const FInterchangeMeshInstance& MeshInstance = MeshInstanceUidAndMeshInstance.Value;
		if (bVisibleOnly && !MeshInstance.bIsVisible)
		{
			//Skip invisible nodes
			continue;
		}

		if (!CurrentDataContext.IsSkeletalMeshInstance(MeshInstance, BaseNodeContainer))
		{
			continue;
		}

		bool bIsStaticMesh = MeshInstance.ReferenceMeshSkinComposition == EInterchangeMeshSkinCompositionType::NotSkinned;
		//Find the root skeleton for this MeshInstance
		FString SkeletonRootUid; // = CurrentDataContext.FindSkeletalMeshSkeletonRootFromMeshInstance(MeshInstance, BaseNodeContainer);
		const FString& MeshGeometryUid = MeshInstance.ReferencingMeshGeometryUID;
		{
			if (const FString* SkeletonRootUidPtr = SkeletonRootUidPerMeshUid.Find(MeshGeometryUid))
			{
				if (SkeletonRootUid.IsEmpty())
				{
					SkeletonRootUid = *SkeletonRootUidPtr;
				}
				else if (!SkeletonRootUid.Equals(*SkeletonRootUidPtr))
				{
					//Log an error, this FInterchangeMeshInstance use more then one skeleton root node, we will not add this instance to the combined
					SkeletonRootUid.Empty();
					break;
				}
			}
			else if (bIsStaticMesh)
			{
				//Create a joint from the instance node (the scene node pointing on the mesh).
				SkeletonRootUid = MeshInstanceUidAndMeshInstance.Key;

				if (!MeshInstance.bHasMorphTargets)
				{
					//Find the deepest joint node
					const UInterchangeTransformNode* TransformNode = Cast<UInterchangeTransformNode>(BaseNodeContainer->GetNode(MeshInstanceUidAndMeshInstance.Key));
					if (TransformNode)
					{
						FString ParentUid = TransformNode->GetParentUid();
						FString LastSceneNodeUid = SkeletonRootUid;

						const UInterchangeTransformNode* ParentTransformNode = Cast<UInterchangeTransformNode>(BaseNodeContainer->GetNode(ParentUid));
						while (ParentTransformNode)
						{
							if (!bAllowSceneRootAsJoint)
							{
								if (const UInterchangeSceneNode* ParentSceneNode = Cast<UInterchangeSceneNode>(ParentTransformNode))
								{
									bool bIsSceneRoot = false;
									ParentSceneNode->GetCustomIsSceneRoot(bIsSceneRoot);
									if (bIsSceneRoot)
									{
										//Do not include scene root node in Skeleton.
										break;
									}
								}
							}

							//if (ParentTransformNode->IsA(UInterchangeBoneNode::StaticClass()))
							//{
							//	SkeletonRootUid = ParentUid;
							//}
							LastSceneNodeUid = ParentUid;
							ParentUid = ParentTransformNode->GetParentUid();

							ParentTransformNode = Cast<UInterchangeTransformNode>(BaseNodeContainer->GetNode(ParentUid));
						}

						//If we did not find any joint because we have non nested mesh, get the deepest scene node
						if (SkeletonRootUid.Equals(MeshInstanceUidAndMeshInstance.Key))
						{
							SkeletonRootUid = LastSceneNodeUid;
						}

						//If we want to use a single bone skeleton for the static mesh, we need to create or reuse a dedicated scene node for that
						if (bUseSingleBoneForConvertedMeshes)
						{
							//Make sure to use the SkeletonRootUid found above so all meshes under the same root joint will use the same single bone skeleton too.
							const FString NodeUid = SkeletonRootUid + TEXT("_SingleBone_RootNode");

							const UInterchangeBaseNode* SingleBoneRootNode = BaseNodeContainer->GetNode(NodeUid);
							if (!SingleBoneRootNode)
							{
								UInterchangeBoneNode* SkeletonRootNode = NewObject<UInterchangeBoneNode>(BaseNodeContainer);
								BaseNodeContainer->SetupNode(SkeletonRootNode, NodeUid, TEXT("Root"), EInterchangeNodeContainerType::TranslatedScene);
								SkeletonRootNode->SetCustomLocalTransform(BaseNodeContainer, FTransform::Identity);
							}

							SkeletonRootUid = NodeUid;
						}
					}
				}
			}
			else
			{
				//every skinned geometry should have a skeleton root node ???
			}
		}
		
		if (SkeletonRootUid.IsEmpty())
		{
			//Skip this MeshInstance
			continue;
		}

		TArray<FString>& MeshInstanceUids = OutMeshInstanceUidsPerSkeletonRootUid.FindOrAdd(SkeletonRootUid);
		MeshInstanceUids.Add(MeshInstanceUidAndMeshInstance.Key);
	}
}

FString UInterchangePipelineMeshesUtilities::GetMeshInstanceSkeletonRootUid(const FString& MeshInstanceUid) const
{
	FString SkeletonRootUid;
	if (IsValidMeshInstanceUid(MeshInstanceUid))
	{
		SkeletonRootUid = GetMeshInstanceSkeletonRootUid(GetMeshInstanceByUid(MeshInstanceUid));
	}
	return SkeletonRootUid;
}

FString UInterchangePipelineMeshesUtilities::GetMeshInstanceSkeletonRootUid(const FInterchangeMeshInstance& MeshInstance) const
{
	FString SkeletonRootUid;
	const int32 BaseLodIndex = 0;
	const UInterchangeBaseNode* BaseNode = MeshInstance.InstancingNode;
	if (const UInterchangeSceneNode* SceneNode = Cast<const UInterchangeSceneNode>(BaseNode))
	{
		FString MeshNodeUid;
		if (SceneNode->GetCustomAssetInstanceUid(MeshNodeUid))
		{
			if (SkeletonRootUidPerMeshUid.Contains(MeshNodeUid))
			{
				SkeletonRootUid = SkeletonRootUidPerMeshUid.FindChecked(MeshNodeUid);
			}
		}
	}
	return SkeletonRootUid;
}

FString UInterchangePipelineMeshesUtilities::GetMeshGeometrySkeletonRootUid(const FString& MeshGeometryUid) const
{
	FString SkeletonRootUid;
	if (IsValidMeshGeometryUid(MeshGeometryUid))
	{
		const FInterchangeMeshGeometry& MeshGeometry = GetMeshGeometryByUid(MeshGeometryUid);
		SkeletonRootUid = GetMeshGeometrySkeletonRootUid(MeshGeometry);
	}
	return SkeletonRootUid;
}

FString UInterchangePipelineMeshesUtilities::GetMeshGeometrySkeletonRootUid(const FInterchangeMeshGeometry& MeshGeometry) const
{
	FString SkeletonRootUid;
	if (SkeletonRootUidPerMeshUid.Contains(MeshGeometry.MeshBaseNode->GetUniqueID()))
	{
		SkeletonRootUid = SkeletonRootUidPerMeshUid.FindChecked(MeshGeometry.MeshBaseNode->GetUniqueID());
	}
	return SkeletonRootUid;
}

bool UInterchangePipelineMeshesUtilities::HasAssemblyMeshDependencies() const
{
	return !AssemblyMeshUids.IsEmpty();
}

bool UInterchangePipelineMeshesUtilities::IsAssemblyMeshUid(const FString& MeshUid) const
{
	return AssemblyMeshUids.Contains(MeshUid);
}
