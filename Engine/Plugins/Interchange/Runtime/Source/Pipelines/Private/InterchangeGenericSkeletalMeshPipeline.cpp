// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "InterchangeGenericMeshPipeline.h"

#include "Animation/Skeleton.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Async/Async.h"
#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "InterchangeCommonPipelineDataFactoryNode.h"
#include "InterchangeGenericAssetsPipeline.h"
#include "InterchangeLODDataParser.h"
#include "InterchangeMaterialFactoryNode.h"
#include "InterchangeMeshLODContainerNode.h"
#include "InterchangeMeshNode.h"
#include "InterchangePhysicsAssetFactoryNode.h"
#include "InterchangePipelineLog.h"
#include "InterchangePipelineMeshesUtilities.h"
#include "InterchangeSceneComponentNodes.h"
#include "InterchangeSceneNode.h"
#include "InterchangeSkeletalMeshFactoryNode.h"
#include "InterchangeSkeletalMeshLodDataNode.h"
#include "InterchangeSkeletonFactoryNode.h"
#include "InterchangeSkeletonHelper.h"
#include "InterchangeSourceData.h"
#include "Mesh/InterchangeMeshHelper.h"
#include "Misc/Paths.h"
#include "Nodes/InterchangeBaseNode.h"
#include "Nodes/InterchangeBaseNodeContainer.h"
#include "Nodes/InterchangeUserDefinedAttribute.h"
#include "Nodes/InterchangeSourceNode.h"
#if WITH_EDITOR
#include "PhysicsAssetUtils.h"
#endif //WITH_EDITOR
#include "PhysicsEngine/PhysicsAsset.h"
#include "ReferenceSkeleton.h"
#include "Tasks/Task.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"
#include "InterchangeManager.h"

namespace UE::Interchange::SkeletalMeshGenericPipeline
{
	bool RecursiveFindChildUid(const UInterchangeBaseNodeContainer* BaseNodeContainer, const FString& ParentUid, const FString& SearchUid)
	{
		if (ParentUid == SearchUid)
		{
			return true;
		}
		const int32 ChildCount = BaseNodeContainer->GetNodeChildrenCount(ParentUid);
		TArray<FString> Childrens = BaseNodeContainer->GetNodeChildrenUids(ParentUid);
		for (int32 ChildIndex = 0; ChildIndex < ChildCount; ++ChildIndex)
		{
			if (RecursiveFindChildUid(BaseNodeContainer, Childrens[ChildIndex], SearchUid))
			{
				return true;
			}
		}
		return false;
	}

	void RemoveNestedMeshNodes(const UInterchangeBaseNodeContainer* BaseNodeContainer, const UInterchangeSkeletonFactoryNode* SkeletonFactoryNode, TArray<FString>& NodeUids)
	{
		if (!SkeletonFactoryNode)
		{
			return;
		}
		FString SkeletonRootJointUid;
		SkeletonFactoryNode->GetCustomRootJointUid(SkeletonRootJointUid);
		for (int32 NodeIndex = NodeUids.Num()-1; NodeIndex >= 0; NodeIndex--)
		{
			const FString& NodeUid = NodeUids[NodeIndex];
			if (RecursiveFindChildUid(BaseNodeContainer, SkeletonRootJointUid, NodeUid))
			{
				NodeUids.RemoveAt(NodeIndex);
			}
		}
	}

	namespace Private
	{
		void UpdateRecomputeTangents(UInterchangeBaseNodeContainer* BaseNodeContainer, TObjectPtr<UInterchangePipelineMeshesUtilities> PipelineMeshesUtilities, 
			UInterchangeSkeletalMeshFactoryNode* SkeletalMeshFactoryNode, 
			bool bRecomputeTangents, const TSet<FString>& UniqueMeshUids)
		{
			if (!BaseNodeContainer || !SkeletalMeshFactoryNode || !PipelineMeshesUtilities)
			{
				return;
			}

			// When Nanite is enabled, recomputed tangents are unused. Nanite generates its own tangents
			// unless explicit tangent data is provided, so we can safely skip recomputation here.
			bool bHasNaniteAssemblyDependencies = false;
			if (PipelineMeshesUtilities->HasAssemblyMeshDependencies())
			{
				for (const FString& MeshUid : UniqueMeshUids)
				{
					if (const UInterchangeMeshNode* MeshNode = Cast<const UInterchangeMeshNode>(BaseNodeContainer->GetNode(MeshUid)))
					{
						if (MeshNode->GetAssemblyPartDependenciesCount() > 0)
						{
							bHasNaniteAssemblyDependencies = true;
							break;
						}
					}
				}
			}

			if (bRecomputeTangents && bHasNaniteAssemblyDependencies)
			{
				UE_LOGF(LogInterchangePipeline, Log, "UInterchangeGenericMeshPipeline: Disabling unnecessary tangent recomputation on Nanite skeletalmesh %ls", *SkeletalMeshFactoryNode->GetDisplayLabel());
				bRecomputeTangents = false;

				SkeletalMeshFactoryNode->SetCustomRecomputeTangents(bRecomputeTangents);
			}
		}
	}
}

void UInterchangeGenericMeshPipeline::ExecutePreImportPipelineSkeletalMesh()
{
	LLM_SCOPE_BYNAME(TEXT("Interchange"));
	check(CommonMeshesProperties.IsValid());
	if (!bImportSkeletalMeshes)
	{
		//Nothing to import
		return;
	}

	if (CommonMeshesProperties->ForceAllMeshAsType != EInterchangeForceMeshType::IFMT_None && CommonMeshesProperties->ForceAllMeshAsType != EInterchangeForceMeshType::IFMT_SkeletalMesh)
	{
		//Nothing to import
		return;
	}

#if WITH_EDITOR
	//Make sure the generic pipeline we cover all skeletal mesh build settings by asserting when we import
	Async(EAsyncExecution::TaskGraphMainThread, []()
		{
			static bool bVerifyBuildProperties = false;
			if (!bVerifyBuildProperties)
			{
				bVerifyBuildProperties = true;
				TArray<const UClass*> Classes;
				Classes.Add(UInterchangeGenericCommonMeshesProperties::StaticClass());
				Classes.Add(UInterchangeGenericMeshPipeline::StaticClass());
				if (!DoClassesIncludeAllEditableStructProperties(Classes, FSkeletalMeshBuildSettings::StaticStruct()))
				{
					UE_LOGF(LogInterchangePipeline, Log, "UInterchangeGenericMeshPipeline: The generic pipeline does not cover all skeletal mesh build options.");
				}
			}
		});
#endif

	TMap<FString, TArray<FString>> SkeletalMeshFactoryDependencyOrderPerSkeletonRootNodeUid;

	auto CreateSkeletalMeshFactoryForSkeletonRootUid = [this, &SkeletalMeshFactoryDependencyOrderPerSkeletonRootNodeUid](const FString& RootJointUid, const TArray<FString>& NodeUids)
		{
			UInterchangeSkeletalMeshFactoryNode* SkeletalMeshFactoryNode = CreateSkeletalMeshFactoryNode(RootJointUid, NodeUids);
			if (SkeletalMeshFactoryNode != nullptr)
			{
				TArray<FString>& SkeletalMeshFactoryDependencyOrder = SkeletalMeshFactoryDependencyOrderPerSkeletonRootNodeUid.FindOrAdd(RootJointUid);
				//Skeletal Mesh Factory are responsible of populating the USkeleton, and updating the skeleton is not multi thread safe, so we add dependency between skeletal mesh altering the same skeleton
				//TODO make the skeletalMesh ReferenceSkeleton thread safe to allow multiple parallel skeletal mesh factory on the same skeleton asset.
				int32 DependencyIndex = SkeletalMeshFactoryDependencyOrder.AddUnique(SkeletalMeshFactoryNode->GetUniqueID());
				if (DependencyIndex > 0)
				{
					const FString SkeletalMeshFactoryNodeDependencyUid = SkeletalMeshFactoryDependencyOrder[DependencyIndex - 1];
					SkeletalMeshFactoryNode->AddFactoryDependencyUid(SkeletalMeshFactoryNodeDependencyUid);
				}
			}
		};

	auto CreateSkeletalMeshFactoryNodeForSkeletonRootUid = [this, &SkeletalMeshFactoryDependencyOrderPerSkeletonRootNodeUid](const FString& RootJointUid, const TArray<FString>& InstanceUids, const bool bDifferentiateByInstance)
		{
			UInterchangeSkeletalMeshFactoryNode* SkeletalMeshFactoryNode = CreateSkeletalMeshFactoryNode(RootJointUid, InstanceUids, bDifferentiateByInstance);

			if (SkeletalMeshFactoryNode)
			{
				TArray<FString>& SkeletalMeshFactoryDependencyOrder = SkeletalMeshFactoryDependencyOrderPerSkeletonRootNodeUid.FindOrAdd(RootJointUid);
				//Skeletal Mesh Factory are responsible of populating the USkeleton, and updating the skeleton is not multi thread safe, so we add dependency between skeletal mesh altering the same skeleton
				//TODO make the skeletalMesh ReferenceSkeleton thread safe to allow multiple parallel skeletal mesh factory on the same skeleton asset.
				int32 DependencyIndex = SkeletalMeshFactoryDependencyOrder.AddUnique(SkeletalMeshFactoryNode->GetUniqueID());
				if (DependencyIndex > 0)
				{
					const FString SkeletalMeshFactoryNodeDependencyUid = SkeletalMeshFactoryDependencyOrder[DependencyIndex - 1];
					SkeletalMeshFactoryNode->AddFactoryDependencyUid(SkeletalMeshFactoryNodeDependencyUid);
				}
			}
		};

	TMap<FString, TArray<FString>> SceneNodeUidsPerSkeletonRootUid;
	const bool bUseSingleBoneForConvertedMeshes = CommonMeshesProperties->ForceAllMeshAsType == EInterchangeForceMeshType::IFMT_SkeletalMesh && CommonMeshesProperties->bSingleBoneSkeleton;
	const bool bVisibleOnly = CombineSkeletalMeshesBehavior == EInterchangeCombineSkeletalMeshesBehavior::BySkeletonVisibleOnly;
	PipelineMeshesUtilities->GetCombinedSkinnedMeshInstances(SceneNodeUidsPerSkeletonRootUid, bUseSingleBoneForConvertedMeshes, bVisibleOnly);

	if (SceneNodeUidsPerSkeletonRootUid.Num() > 0)
	{
#if !WITH_EDITOR || !WITH_EDITORONLY_DATA
		UE_LOGF(LogInterchangePipeline, Warning, "Cannot import skeletalMesh asset in runtime, this is an editor only feature.");
#else
		const FString SourceFileName = SourceDatas.Num() ? SourceDatas[0]->GetFilename() : TEXT("No Source File Specified");

		for (const TPair<FString, TArray<FString>>& SkeletonRootUidAndMeshUids : SceneNodeUidsPerSkeletonRootUid)
		{
			const FString& SkeletonRootUid = SkeletonRootUidAndMeshUids.Key;

			const TArray<FString>& SceneNodeUids = SkeletonRootUidAndMeshUids.Value;

			TMap<FString, TArray<FString>> InstanceUidsPerRigidGeometryUids;
			TMap<FString, TArray<FString>> InstanceUidsPerSkinnedGeometryUids;
			for (const FString& SceneNodeUid : SceneNodeUids)
			{
				const FInterchangeMeshInstance& MeshInstance = PipelineMeshesUtilities->GetMeshInstanceByUid(SceneNodeUid);
				if (MeshInstance.IsSkinned())
				{
					InstanceUidsPerSkinnedGeometryUids.FindOrAdd(MeshInstance.ReferencingMeshGeometryUID).Add(SceneNodeUid);
				}
				else
				{
					InstanceUidsPerRigidGeometryUids.FindOrAdd(MeshInstance.ReferencingMeshGeometryUID).Add(SceneNodeUid);
				}
			}

			//Given that the SceneNodeUids are grouped Per Skeleton
			//+
			//A non skinned (staticMesh) can only end up here (being used for SkeletalMesh) if the Force SKM is turned on.
			//==============
			//Which means that we are either processing Skinned or Rigid (Non-Skinned, StaticMeshes)
			ensure(InstanceUidsPerRigidGeometryUids.IsEmpty() || InstanceUidsPerSkinnedGeometryUids.IsEmpty());

			//	Further more we also know that processing Rigid/Static meshes can only be done via the same Skeleton 
			// (no need for multiple Skeletons based on InstancingNode as the SkeletonTransform is Identity and the Skeleton is also identical for static meshes).
			bool bProcessingStaticMeshes = !InstanceUidsPerRigidGeometryUids.IsEmpty() && InstanceUidsPerSkinnedGeometryUids.IsEmpty();

			//Make sure that InstanceUids are sorted by lexical order, for better deterministic behavior.
			auto OrderGroupings = [](TMap<FString, TArray<FString>>& InstanceUidsPerGeometryUids)
				{
					for (TPair<FString, TArray<FString>>& InstanceUidsPerGeometryUid : InstanceUidsPerGeometryUids)
					{
						InstanceUidsPerGeometryUid.Value.Sort();
					}
				};
			OrderGroupings(InstanceUidsPerRigidGeometryUids);
			OrderGroupings(InstanceUidsPerSkinnedGeometryUids);

			/**
			* The one thing that we know is that if we have bCombine && bBakeMeshes AND multipleInstances,
			*	then the combination is ambiguous.
			* What can we do in this hypothehical scenario?
			*	- Combine all Gometries apart from the ones that were instanced.
			*	- Instances should be their own assets.
			*	- except for Static mesh instances!!!
			*	- Then the questions becomes do we even need the new mechanism? (we do for splitting)
			* So what are the rulesets?
			*	- We always group instances by geometry.
			*	- We deny the combination of any Skinned Geometries that has more than 1 instances.(regardless of bUsesExplicitSkeletalMeshGrouping, so we actually don't need this.)
			*			. (as those cannot be combined) (that includes MeshNodes/LODContainers/MeshBundles, so MeshBundles cannot be combined)
			*	- we prepare the scenarios for bCombine like this.
			*		- bCombine false => all instances separate (and LODContainer gets split as well)
			*		- bCombine true => we group based on the above (everything grouped except for Skinned geometries that are instanced more than once.)
			*/

			bool bCombine = CombineSkeletalMeshesBehavior != EInterchangeCombineSkeletalMeshesBehavior::DoNotCombine;
			bool bBakeMeshes = CommonMeshesProperties->bBakeMeshes;

			TArray<TArray<FString>> GroupedInstanceUids;
			
			
			//Pre decision matrix:
			//Group instances based on combinability.
			TArray<FString> NoCombinationAllowed;
			TArray<FString> CombinationAllowed;
			if (!bBakeMeshes)
			{
				//If we are not baking meshes, then we only want the first instance of Rigid and Skinned geometries.

				for (const TPair<FString, TArray<FString>>& InstanceUidsPerGeometryUid : InstanceUidsPerSkinnedGeometryUids)
				{
					if (InstanceUidsPerGeometryUid.Value.Num() > 1)
					{
						NoCombinationAllowed.Add(InstanceUidsPerGeometryUid.Value[0]);
					}
					else if (InstanceUidsPerGeometryUid.Value.Num() == 1)
					{
						CombinationAllowed.Add(InstanceUidsPerGeometryUid.Value[0]);
					}
				}

				for (const TPair<FString, TArray<FString>>& InstanceUidsPerGeometryUid : InstanceUidsPerRigidGeometryUids)
				{
					if (InstanceUidsPerGeometryUid.Value.Num())
					{
						CombinationAllowed.Add(InstanceUidsPerGeometryUid.Value[0]);
					}
				}
			}
			else
			{
				//If we are baking meshes, then we want all the instances of Rigid and Skinned geometries.

				for (const TPair<FString, TArray<FString>>& InstanceUidsPerGeometryUid : InstanceUidsPerSkinnedGeometryUids)
				{
					if (InstanceUidsPerGeometryUid.Value.Num() > 1)
					{
						NoCombinationAllowed.Append(InstanceUidsPerGeometryUid.Value);
					}
					else if (InstanceUidsPerGeometryUid.Value.Num() == 1)
					{
						CombinationAllowed.Append(InstanceUidsPerGeometryUid.Value);
					}
				}

				for (const TPair<FString, TArray<FString>>& InstanceUidsPerGeometryUid : InstanceUidsPerRigidGeometryUids)
				{
					if (InstanceUidsPerGeometryUid.Value.Num())
					{
						CombinationAllowed.Append(InstanceUidsPerGeometryUid.Value);
					}
				}
			}
			CombinationAllowed.Sort();
			NoCombinationAllowed.Sort();
			
			if (!CombinationAllowed.IsEmpty())
			{
				GroupedInstanceUids.Add(CombinationAllowed);
			}
			GroupedInstanceUids.Reserve(GroupedInstanceUids.Num() + NoCombinationAllowed.Num());
			for (const FString& InstanceUid : NoCombinationAllowed)
			{
				GroupedInstanceUids.Add({ InstanceUid });
			}

			//Now that we have the GroupedInstanceUids we can start building the Skeleton(s) and SkeletalMesh factory nodes.

			//!bBakeMeshes: if we are not baking then we don't need multiple skeletons to represent the data ever.
			//bProcessingStaticMeshes: StaticMeshes, non-skinned, rigid meshes always have the same Skeleton, and do not require SkeletonTransform 
			//							(because the Skeleton in that case is effectively the import Scene's hierarchy (or a single node, depending on the configuration))
			//!JointNodeHierarchySeparated: if the JointNodeHierarchy is not separated yet then we cannot have Skeletal/Skeleton instantiated in multiple locations, (legacy path).
			const UInterchangeBaseNode* RootJointNode = BaseNodeContainer->GetNode(SkeletonRootUid);
			bool JointNodeHierarchySeparated = RootJointNode && RootJointNode->GetParentUid().IsEmpty();
			bool bHaveOneSharedSkeleton = !bBakeMeshes || bProcessingStaticMeshes || !JointNodeHierarchySeparated;

			auto CreateSkeletalMeshFactoryNodes = [&bCombine, bDifferentiateByInstance=bBakeMeshes, &CreateSkeletalMeshFactoryNodeForSkeletonRootUid](UInterchangeSkeletonFactoryNode* SkeletonFactoryNode, const TArray<FString> InstanceUids)
				{
					if (bCombine)
					{
						CreateSkeletalMeshFactoryNodeForSkeletonRootUid(SkeletonFactoryNode->GetUniqueID(), InstanceUids, bDifferentiateByInstance);
					}
					else
					{
						for (const FString& InstanceUid : InstanceUids)
						{
							CreateSkeletalMeshFactoryNodeForSkeletonRootUid(SkeletonFactoryNode->GetUniqueID(), { InstanceUid }, bDifferentiateByInstance);
						}
					}
				};

			if (bHaveOneSharedSkeleton)
			{
				//In this case we only need 1 Skeleton for Imported SkeletalMeshes.
				bool bIsFirstInstance = true;
				UInterchangeSkeletonFactoryNode* SkeletonFactoryNode = CommonSkeletalMeshesAndAnimationsProperties->CreateSkeletonFactoryNode(BaseNodeContainer, SkeletonRootUid, SourceFileName, TEXT(""), bIsFirstInstance);

				for (const TArray<FString>& InstanceUids : GroupedInstanceUids) //GroupInstanceUids:= InstanceUids to combine. Albeit given that bBakeMeshes==false the number of elements should be 1.
				{
					CreateSkeletalMeshFactoryNodes(SkeletonFactoryNode, InstanceUids);
				}
			}
			else
			{
				//In this case we want 1 Skeleton per combination group.
				bool bIsFirstInstance = true;
				for (const TArray<FString>& InstanceUids : GroupedInstanceUids) //GroupInstanceUids:= InstanceUids to combine.
				{
					UInterchangeSkeletonFactoryNode* SkeletonFactoryNode = CommonSkeletalMeshesAndAnimationsProperties->CreateSkeletonFactoryNode(BaseNodeContainer, SkeletonRootUid, SourceFileName, InstanceUids[0], bIsFirstInstance);

					CreateSkeletalMeshFactoryNodes(SkeletonFactoryNode, InstanceUids);

					bIsFirstInstance = false;
				}
			}
		}
#endif
	}

	CreateAssemblyPartDependencies();
}

//#interchange_SceneRefactor_NOTE: bDifferentiateByInstance might not be the right approach, we need this because we built the SkeletalMeshFactoryNode creation system based on InstanceUids,
//									however, when we are not baking we are effectively using the Assets not the SceneNode(Instances).
//									So perhaps we should be querying the Skinned MeshGeometries and group them by the SkeletonDependencyUid...
//									This would be more in line with the StaticMesh pipeline behavior as well.
UInterchangeSkeletalMeshFactoryNode* UInterchangeGenericMeshPipeline::CreateSkeletalMeshFactoryNode(const FString& SkeletonFactoryNodeUid, const TArray<FString>& InstanceUids, const bool bDifferentiateByInstance)
{
	TArray<UInterchangeSkeletalMeshFactoryNode*> SkeletalMeshFactoryNodes;
	
	if (InstanceUids.Num() == 0)
	{
		return nullptr;
	}

	//Check if its an Instance:
	//(Current implementation is SceneNode instancing based (not asset orientated), so this at the moment is expected be an SceneNode.)
	const UInterchangeSceneNode* InstancingSceneNode = Cast<UInterchangeSceneNode>(BaseNodeContainer->GetNode(InstanceUids[0]));
	if (!InstancingSceneNode)
	{
		return nullptr;
	}

	FString AssetNodeUid = TEXT("");
	InstancingSceneNode->GetCustomAssetInstanceUid(AssetNodeUid);
	if (!ensure(!AssetNodeUid.IsEmpty()))
	{
		return nullptr;
	}

	const UInterchangeBaseNode* BaseAssetNode = BaseNodeContainer->GetNode(AssetNodeUid);

	UInterchangeSkeletalMeshFactoryNode* SkeletalMeshFactoryNode = CreateSkeletalMeshFactoryNodeCommon(SkeletonFactoryNodeUid, bDifferentiateByInstance ? InstancingSceneNode : nullptr, AssetNodeUid);

	if (!SkeletalMeshFactoryNode)
	{
		return nullptr;
	}

	FInterchangeMeshLODDataParser MeshLODDataParser(*BaseNodeContainer, SkeletalMeshFactoryNode, PipelineMeshesUtilities, this, SourceDatas.Num() ? SourceDatas[0]->GetFilename() : TEXT("No Source File Specified"), SkeletonFactoryNodeUid);
	MeshLODDataParser.ProcessNodeUids(InstanceUids);

	UE::Interchange::SkeletalMeshGenericPipeline::Private::UpdateRecomputeTangents(BaseNodeContainer, PipelineMeshesUtilities, SkeletalMeshFactoryNode, CommonMeshesProperties->bRecomputeTangents, MeshLODDataParser.GetUniqueMeshUids());

	return SkeletalMeshFactoryNode;
}

UInterchangeSkeletalMeshFactoryNode* UInterchangeGenericMeshPipeline::CreateSkeletalMeshFactoryNodeCommon(const FString& SkeletonFactoryNodeUid, const UInterchangeSceneNode* InstantiatingSceneNode/*if any*/, const FString& AssetNodeUid)
{
	if (!ensure(CommonMeshesProperties.IsValid()) ||
		!ensure(CommonSkeletalMeshesAndAnimationsProperties.IsValid()))
	{
		return nullptr;
	}
	
	//Get the skeleton factory node
	UInterchangeSkeletonFactoryNode* SkeletonFactoryNode = Cast<UInterchangeSkeletonFactoryNode>(BaseNodeContainer->GetFactoryNode(SkeletonFactoryNodeUid));
	if (!ensure(SkeletonFactoryNode))
	{
		//Log an error
		return nullptr;
	}

	const UInterchangeBaseNode* AssetNode/*Mesh or LODContainer or MeshBundle etc*/ = BaseNodeContainer->GetNode(AssetNodeUid);

	if (!AssetNode)
	{
		//TODO: Log an error
		return nullptr;
	}

	//Create the skeletal mesh factory node
	FString DisplayLabel = AssetNode->GetDisplayLabel();
	FString SkeletalMeshUid_MeshUidPart = AssetNodeUid;
	if (InstantiatingSceneNode)
	{
		//use the scene node to name the skeletal mesh
		DisplayLabel = InstantiatingSceneNode->GetDisplayLabel();
		//Use the first scene node uid this skeletalmesh reference, add backslash since this uid is not asset typed (\\Mesh\\) like FirstMeshNodeUid
		SkeletalMeshUid_MeshUidPart = TEXT("\\") + InstantiatingSceneNode->GetUniqueID();
	}
	
	const FString SkeletalMeshUid = SkeletalMeshUid_MeshUidPart + SkeletonFactoryNodeUid;
	const FString SkeletalMeshFactoryUid = UInterchangeFactoryBaseNode::BuildFactoryNodeUid(SkeletalMeshUid);
	UInterchangeSkeletalMeshFactoryNode* SkeletalMeshFactoryNode = NewObject<UInterchangeSkeletalMeshFactoryNode>(BaseNodeContainer, NAME_None);
	if (!ensure(SkeletalMeshFactoryNode))
	{
		return nullptr;
	}
	SkeletalMeshFactoryNode->InitializeSkeletalMeshNode(SkeletalMeshFactoryUid, DisplayLabel, USkeletalMesh::StaticClass()->GetName(), BaseNodeContainer);
	SkeletalMeshFactoryNode->AddFactoryDependencyUid(SkeletonFactoryNodeUid);

	if (CommonMeshesProperties->bKeepSectionsSeparate)
	{
		SkeletalMeshFactoryNode->SetCustomKeepSectionsSeparate(CommonMeshesProperties->bKeepSectionsSeparate);
	}

	SkeletonFactoryNode->AddCustomSkeletalMeshFactoryNodeUid(SkeletalMeshFactoryNode->GetUniqueID());

	SkeletalMeshFactoryNode->SetCustomImportMorphTarget(bImportMorphTargets);
	SkeletalMeshFactoryNode->SetCustomImportVertexAttributes(bImportVertexAttributes);

	SkeletalMeshFactoryNode->SetCustomImportContentType(SkeletalMeshImportContentType);
	SkeletalMeshFactoryNode->SetCustomImportSockets(CommonMeshesProperties->bImportSockets);

	SkeletalMeshFactoryNode->SetCustomAddCurveMetadataToSkeleton(CommonSkeletalMeshesAndAnimationsProperties->bAddCurveMetadataToSkeleton);
	//If we have a specified skeleton
	if (CommonSkeletalMeshesAndAnimationsProperties->IsSkeletonValid())
	{
		if (USkeleton* Skeleton = CommonSkeletalMeshesAndAnimationsProperties->Skeleton.LoadSynchronous())
		{
			bool bSkeletonCompatible = false;

			FString RootJointUid = TEXT("");
			SkeletonFactoryNode->GetCustomRootJointUid(RootJointUid);

			//TODO: support skeleton helper in runtime
#if WITH_EDITOR
			bSkeletonCompatible = UE::Interchange::Private::FSkeletonHelper::IsCompatibleSkeleton(Skeleton
				, RootJointUid
				, BaseNodeContainer
				, CommonMeshesProperties->bConvertStaticsWithMorphTargetsToSkeletals || CommonMeshesProperties->ForceAllMeshAsType == EInterchangeForceMeshType::IFMT_SkeletalMesh
				, false /*bCheckForIdenticalSkeleton*/
				, CommonMeshesProperties->bImportSockets
			);
#endif
			if (bSkeletonCompatible)
			{
				SkeletalMeshFactoryNode->SetCustomSkeletonSoftObjectPath(CommonSkeletalMeshesAndAnimationsProperties->Skeleton.ToSoftObjectPath());
			}
			else
			{
				UInterchangeResultDisplay_Generic* Message = AddMessage<UInterchangeResultDisplay_Generic>();
				Message->Text = FText::Format(NSLOCTEXT("UInterchangeGenericMeshPipeline", "IncompatibleSkeleton", "Incompatible skeleton {0} when importing skeletalmesh {1}."),
					FText::FromString(Skeleton->GetName()),
					FText::FromString(DisplayLabel));
			}
		}
		else
		{
			UInterchangeResultWarning_Generic* Warning = AddMessage<UInterchangeResultWarning_Generic>();
			Warning->Text = FText::Format(NSLOCTEXT("UInterchangeGenericMeshPipeline", "InvalidSkeleton", "Failed to load skeleton at path {0} to test compatibility when importing skeletalmesh {1}."),
				FText::FromString(CommonSkeletalMeshesAndAnimationsProperties->Skeleton.ToString()),
				FText::FromString(DisplayLabel));
		}
	}

	//Physic asset dependency, if we must create or use a specialize physic asset let create
	//a PhysicsAsset factory node, so the asset will exist when we will setup the skeletalmesh
	if (bCreatePhysicsAsset)
	{
		UInterchangePhysicsAssetFactoryNode* PhysicsAssetFactoryNode = NewObject<UInterchangePhysicsAssetFactoryNode>(BaseNodeContainer, NAME_None);
		if (ensure(SkeletalMeshFactoryNode))
		{
			const FString PhysicsAssetUid = UInterchangeFactoryBaseNode::BuildFactoryNodeUid(SkeletalMeshUid + TEXT("_PhysicsAsset"));
			const FString PhysicsAssetDisplayLabel = DisplayLabel + TEXT("_PhysicsAsset");
			PhysicsAssetFactoryNode->InitializePhysicsAssetNode(PhysicsAssetUid, PhysicsAssetDisplayLabel, UPhysicsAsset::StaticClass()->GetName(), BaseNodeContainer);
			PhysicsAssetFactoryNode->SetCustomSkeletalMeshUid(SkeletalMeshFactoryUid);
			PhysicsAssetFactoryNode->AddFactoryDependencyUid(SkeletalMeshFactoryUid);
		}
	}
	SkeletalMeshFactoryNode->SetCustomCreatePhysicsAsset(bCreatePhysicsAsset);
	if (!bCreatePhysicsAsset && PhysicsAsset.IsValid())
	{
		FSoftObjectPath PhysicSoftObjectPath(PhysicsAsset.Get());
		SkeletalMeshFactoryNode->SetCustomPhysicAssetSoftObjectPath(PhysicSoftObjectPath);
	}

	const bool bTrueValue = true;
	switch (CommonMeshesProperties->VertexColorImportOption)
	{
	case EInterchangeVertexColorImportOption::IVCIO_Replace:
	{
		SkeletalMeshFactoryNode->SetCustomVertexColorReplace(bTrueValue);
	}
	break;
	case EInterchangeVertexColorImportOption::IVCIO_Ignore:
	{
		SkeletalMeshFactoryNode->SetCustomVertexColorIgnore(bTrueValue);
	}
	break;
	case EInterchangeVertexColorImportOption::IVCIO_Override:
	{
		SkeletalMeshFactoryNode->SetCustomVertexColorOverride(CommonMeshesProperties->VertexOverrideColor);
	}
	break;
	}

	//Avoid importing skeletalmesh if we want to only import animation
	if (CommonSkeletalMeshesAndAnimationsProperties->bImportOnlyAnimations)
	{
		SkeletonFactoryNode->SetEnabled(false);
		SkeletalMeshFactoryNode->SetEnabled(false);
	}

	//Common meshes build options
	SkeletalMeshFactoryNode->SetCustomRecomputeNormals(CommonMeshesProperties->bRecomputeNormals);
	SkeletalMeshFactoryNode->SetCustomRecomputeTangents(CommonMeshesProperties->bRecomputeTangents);
	SkeletalMeshFactoryNode->SetCustomUseMikkTSpace(CommonMeshesProperties->bUseMikkTSpace);
	SkeletalMeshFactoryNode->SetCustomComputeWeightedNormals(CommonMeshesProperties->bComputeWeightedNormals);
	SkeletalMeshFactoryNode->SetCustomUseHighPrecisionTangentBasis(CommonMeshesProperties->bUseHighPrecisionTangentBasis);
	SkeletalMeshFactoryNode->SetCustomUseFullPrecisionUVs(CommonMeshesProperties->bUseFullPrecisionUVs);
	SkeletalMeshFactoryNode->SetCustomUseBackwardsCompatibleF16TruncUVs(CommonMeshesProperties->bUseBackwardsCompatibleF16TruncUVs);
	SkeletalMeshFactoryNode->SetCustomRemoveDegenerates(CommonMeshesProperties->bRemoveDegenerates);
	SkeletalMeshFactoryNode->SetCustomRetainPolygons(CommonMeshesProperties->bRetainPolygons);
	
	//Skeletal meshes build options
	SkeletalMeshFactoryNode->SetCustomUseHighPrecisionSkinWeights(bUseHighPrecisionSkinWeights);
	SkeletalMeshFactoryNode->SetCustomThresholdPosition(ThresholdPosition);
	SkeletalMeshFactoryNode->SetCustomThresholdTangentNormal(ThresholdTangentNormal);
	SkeletalMeshFactoryNode->SetCustomThresholdUV(ThresholdUV);
	SkeletalMeshFactoryNode->SetCustomMorphThresholdPosition(MorphThresholdPosition);
	SkeletalMeshFactoryNode->SetCustomBoneInfluenceLimit(BoneInfluenceLimit);
	SkeletalMeshFactoryNode->SetCustomMergeMorphTargetShapeWithSameName(bMergeMorphTargetsWithSameName);

	return SkeletalMeshFactoryNode;
}

void UInterchangeGenericMeshPipeline::PostImportSkeletalMesh(UObject* CreatedAsset, const UInterchangeFactoryBaseNode* FactoryNode)
{
	check(CommonSkeletalMeshesAndAnimationsProperties.IsValid());

	if (!BaseNodeContainer)
	{
		return;
	}

	USkeletalMesh* SkeletalMesh = Cast<USkeletalMesh>(CreatedAsset);
	if (!SkeletalMesh)
	{
		return;
	}

	//If we import only the geometry we do not want to update the skeleton reference pose.
	const bool bImportGeometryOnlyContent = SkeletalMeshImportContentType == EInterchangeSkeletalMeshContentType::Geometry;
	USkeleton* Skeleton = CommonSkeletalMeshesAndAnimationsProperties->IsSkeletonValid() 
							? CommonSkeletalMeshesAndAnimationsProperties->Skeleton.LoadSynchronous() 
							: nullptr;

	if (!bImportGeometryOnlyContent && bUpdateSkeletonReferencePose && Skeleton && SkeletalMesh->GetSkeleton() == Skeleton)
	{
		SkeletalMesh->GetSkeleton()->UpdateReferencePoseFromMesh(SkeletalMesh);
		//TODO: notify editor the skeleton has change
	}
}

void UInterchangeGenericMeshPipeline::PostImportPhysicsAssetImport(UObject* CreatedAsset, const UInterchangeFactoryBaseNode* FactoryNode)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UInterchangeGenericMeshPipeline::PostImportPhysicsAssetImport);
	LLM_SCOPE_BYNAME(TEXT("Interchange"));
#if WITH_EDITOR
	if (!bCreatePhysicsAsset || !BaseNodeContainer)
	{
		return;
	}

	UPhysicsAsset* CreatedPhysicsAsset = Cast<UPhysicsAsset>(CreatedAsset);
	if (!CreatedPhysicsAsset)
	{
		return;
	}
	if (const UInterchangePhysicsAssetFactoryNode* PhysicsAssetFactoryNode = Cast<const UInterchangePhysicsAssetFactoryNode>(FactoryNode))
	{
		FString SkeletalMeshFactoryNodeUid;
		if (PhysicsAssetFactoryNode->GetCustomSkeletalMeshUid(SkeletalMeshFactoryNodeUid))
		{
			if (const UInterchangeSkeletalMeshFactoryNode* SkeletalMeshFactoryNode = Cast<const UInterchangeSkeletalMeshFactoryNode>(BaseNodeContainer->GetFactoryNode(SkeletalMeshFactoryNodeUid)))
			{
				FSoftObjectPath ReferenceObject;
				SkeletalMeshFactoryNode->GetCustomReferenceObject(ReferenceObject);
				if (ReferenceObject.IsValid())
				{
					if (USkeletalMesh* SkeletalMesh = Cast<USkeletalMesh>(ReferenceObject.TryLoad()))
					{
						auto CreateFromSkeletalMeshLambda = [CreatedPhysicsAsset, SkeletalMesh]()
						{
							TRACE_CPUPROFILER_EVENT_SCOPE(UInterchangeGenericMeshPipeline::PostImportPhysicsAssetImport::CreateFromSkeletalMeshLambda);
							FPhysAssetCreateParams NewBodyData;
							FText CreationErrorMessage;
							constexpr bool bSetToMesh = true;
							constexpr bool bShowProgress = false;
							if (!FPhysicsAssetUtils::CreateFromSkeletalMesh(CreatedPhysicsAsset, SkeletalMesh, NewBodyData, CreationErrorMessage, bSetToMesh, bShowProgress))
							{
								//TODO: Log an error
							}
						};

						if (!IsInGameThread() && SkeletalMesh->IsCompiling())
						{
							//If the skeletalmesh is compiling we have to stall on the main thread
							Async(EAsyncExecution::TaskGraphMainThread, [CreateFromSkeletalMeshLambda]()
							{
								CreateFromSkeletalMeshLambda();
							});
						}
						else
						{
							CreateFromSkeletalMeshLambda();
						}
					}
				}
			}
		}
	}
#endif //WITH_EDITOR
}

void UInterchangeGenericMeshPipeline::ImplementUseSourceNameForAssetOptionSkeletalMesh(const int32 MeshesImportedNodeCount, const bool bUseSourceNameForAsset, const FString& AssetName)
{
	check(CommonSkeletalMeshesAndAnimationsProperties.IsValid());

	const UClass* SkeletalMeshFactoryNodeClass = UInterchangeSkeletalMeshFactoryNode::StaticClass();
	TArray<FString> SkeletalMeshNodeUids;
	BaseNodeContainer->GetNodes(SkeletalMeshFactoryNodeClass, SkeletalMeshNodeUids);
	if (SkeletalMeshNodeUids.Num() == 0)
	{
		return;
	}
	//If we import only one asset, and bUseSourceNameForAsset is true, we want to rename the asset using the file name.
	const bool bShouldChangeAssetName = ((bUseSourceNameForAsset || !AssetName.IsEmpty()) && MeshesImportedNodeCount == 1);
	const FString SkeletalMeshUid = SkeletalMeshNodeUids[0];
	UInterchangeSkeletalMeshFactoryNode* SkeletalMeshNode = Cast<UInterchangeSkeletalMeshFactoryNode>(BaseNodeContainer->GetFactoryNode(SkeletalMeshUid));
	if (!SkeletalMeshNode)
	{
		return;
	}

	FString DisplayLabelName = SkeletalMeshNode->GetDisplayLabel();
		
	if (bShouldChangeAssetName)
	{
		DisplayLabelName = AssetName.IsEmpty() ? FPaths::GetBaseFilename(SourceDatas.Num() ? SourceDatas[0]->GetFilename() : TEXT("No Source File Specified")) : AssetName;
		SkeletalMeshNode->SetDisplayLabel(DisplayLabelName);

		//Also set the skeleton factory node name
		TArray<FString> LodDataUids;
		SkeletalMeshNode->GetLodDataUniqueIds(LodDataUids);
		if (LodDataUids.Num() > 0)
		{
			//Get the skeleton from the base LOD, skeleton is shared with all LODs
			if (const UInterchangeSkeletalMeshLodDataNode* SkeletalMeshLodDataNode = Cast<const UInterchangeSkeletalMeshLodDataNode>(BaseNodeContainer->GetFactoryNode(LodDataUids[0])))
			{
				//If the user did not specify any skeleton
				if (!CommonSkeletalMeshesAndAnimationsProperties->IsSkeletonValid())
				{
					FString SkeletalMeshSkeletonUid;
					SkeletalMeshLodDataNode->GetCustomSkeletonUid(SkeletalMeshSkeletonUid);
					UInterchangeSkeletonFactoryNode* SkeletonFactoryNode = Cast<UInterchangeSkeletonFactoryNode>(BaseNodeContainer->GetFactoryNode(SkeletalMeshSkeletonUid));
					if (SkeletonFactoryNode)
					{
						const FString SkeletonName = DisplayLabelName + TEXT("_Skeleton");
						SkeletonFactoryNode->SetDisplayLabel(SkeletonName);
					}
				}
			}
		}
		const UClass* PhysicsAssetFactoryNodeClass = UInterchangePhysicsAssetFactoryNode::StaticClass();
		TArray<FString> PhysicsAssetNodeUids;
		BaseNodeContainer->GetNodes(PhysicsAssetFactoryNodeClass, PhysicsAssetNodeUids);
		for (const FString& PhysicsAssetNodeUid : PhysicsAssetNodeUids)
		{
			UInterchangePhysicsAssetFactoryNode* PhysicsAssetFactoryNode = Cast<UInterchangePhysicsAssetFactoryNode>(BaseNodeContainer->GetFactoryNode(PhysicsAssetNodeUid));
			if (!ensure(PhysicsAssetFactoryNode))
			{
				continue;
			}
			FString PhysicsAssetSkeletalMeshUid;
			if (PhysicsAssetFactoryNode->GetCustomSkeletalMeshUid(PhysicsAssetSkeletalMeshUid) && PhysicsAssetSkeletalMeshUid.Equals(SkeletalMeshUid))
			{
				//Rename this asset
				const FString PhysicsAssetName = DisplayLabelName + TEXT("_PhysicsAsset");
				PhysicsAssetFactoryNode->SetDisplayLabel(PhysicsAssetName);
			}
		}
	}
}

/*
* Deprecated functions
*/

UInterchangeSkeletalMeshFactoryNode* UInterchangeGenericMeshPipeline::CreateSkeletalMeshFactoryNode(const FString& RootJointUid, const TMap<int32, TArray<FString>>& MeshUidsPerLodIndex)
{
	return nullptr;
}

UInterchangeSkeletalMeshLodDataNode* UInterchangeGenericMeshPipeline::CreateSkeletalMeshLodDataNode(const FString& NodeName, const FString& NodeUniqueID, const FString& ParentNodeUniqueID)
{
	return nullptr;
}

void UInterchangeGenericMeshPipeline::AddLodDataToSkeletalMesh(const UInterchangeSkeletonFactoryNode* SkeletonFactoryNode, UInterchangeSkeletalMeshFactoryNode* SkeletalMeshFactoryNode, const TMap<int32, TArray<FString>>& NodeUidsPerLodIndex)
{
}

bool UInterchangeGenericMeshPipeline::MakeMeshFactoryNodeUidAndDisplayLabel(const TMap<int32, TArray<FString>>& MeshUidsPerLodIndex, int32 LodIndex, FString& NewMeshUid, FString& DisplayLabel, const FString& BaseMeshUid)
{
	return false;
}