// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "InterchangeMeshDefinitions.h"

class FString;
class UInterchangeBaseNode;
class UInterchangeBaseNodeContainer;
class UInterchangeGenericMeshPipeline;
class UInterchangePipelineMeshesUtilities;
class UInterchangeTransformNode;
class UInterchangeSceneNode;
class UInterchangeStaticMeshFactoryNode;
class UInterchangeStaticMeshLodDataNode;
class UInterchangeSkeletalMeshLodDataNode;
enum class EInterchangeForceMeshType : uint8;

namespace UE::Interchange::CollisionHelper
{
	TTuple<EInterchangeMeshCollision, FString> GetCollisionMeshType(
		TObjectPtr<UInterchangePipelineMeshesUtilities> PipelineMeshesUtilities,
		const UInterchangeBaseNodeContainer& NodeContainer,
		const FString& NodeUid,
		const TArray<FString>& AllNodeUids,
		bool bImportCollisionAccordingToMeshName
	);
}

//Helper struct that processes an array of NodeUids into LODContainers.
//Template to handle StaticMesh and SkeletalMeshes in one go.
//Difference between SKM and SM is the Collision and SkeletonUID setting for the LODDataNode.
template <class TMeshFactoryType>
struct FInterchangeMeshLODDataParser
{
private:
	using TLODDataNodeType = std::conditional_t<
		std::is_same_v<TMeshFactoryType, UInterchangeStaticMeshFactoryNode>,
		UInterchangeStaticMeshLodDataNode,
		UInterchangeSkeletalMeshLodDataNode
	>;

	TMeshFactoryType* MeshFactoryNode; //The one we are setting up
	const FString MeshFactoryNodeUid;

	UInterchangeBaseNodeContainer& BaseNodeContainer;
	const bool bBakeMeshes;
	const bool bBakePivotMeshes;
	TObjectPtr<UInterchangePipelineMeshesUtilities> PipelineMeshesUtilities;
	UInterchangeGenericMeshPipeline* GenericMeshPipeline;
	FString SourceAssetFileName; //Used for warnings
	const FString SkeletonFactoryNodeUid; //To Set for UInterchangeSkeletalMeshLodDataNode
	bool bConvertStaticsInBoneHierarchyToSkeletals;
	EInterchangeForceMeshType ForceMeshType;

	//
	FTransform GlobalOffsetTransform;
	TMap<int32, TLODDataNodeType*> LODIndexToLodDataNodeMap;
	TMap<int32, TMap<FString, FString>> ExistingLodSlotMaterialDependenciesPerLODIndices;
	TSet<FString> UniqueMeshUids; /*All MeshUids processed (including all LODs).*/
	TMap<int32, int32> OriginalToCompactLODIndexMap;

	bool bCreatingSkeletalMesh = !std::is_same_v<TMeshFactoryType, UInterchangeStaticMeshFactoryNode>;

	TArray<FString> AllNodeUids; //Used for collission processing, combination of NodeUids and CollisionNodeUids

public:

	explicit FInterchangeMeshLODDataParser(UInterchangeBaseNodeContainer& InBaseNodeContainer,
		TMeshFactoryType* InStaticMeshFactoryNode,
		TObjectPtr<UInterchangePipelineMeshesUtilities> InPipelineMeshesUtilities,
		UInterchangeGenericMeshPipeline* InGenericMeshPipeline,
		const FString& InSourceAssetFileName,
		const FString& InSkeletonFactoryNodeUid = TEXT(""));

	/*
	* Note Regarding CollisionMeshUids:
	*			-If bImportCollision:=false	=> we ignore the CollisionMeshUids array
	*			-If bImportCollision:=true:
	*					--If bImportCollisionAccordingToMeshName:=true	=> we add the CollisionMeshUids as Collisions
	*					--If bImportCollisionAccordingToMeshName:=false	=> we add the CollisionMeshUids as RenderMeshes
	*/
	void ProcessNodeUids(const TArray<FString>& RenderNodeUids, const TArray<FString>& CollisionMeshUids = {});

	TSet<FString> GetUniqueMeshUids() const { return UniqueMeshUids; }

private:

	void CreateMeshLodDataNode(const int32 LODIndex);
	TLODDataNodeType* GetMeshLodDataNode(const int32 MappedLODIndex); //Mapped via OriginalToCompactLODIndexMap.
	void LogWarning(const FText& Text);

	void ProcessCollision(const FString& NodeUid, UInterchangeStaticMeshLodDataNode* LodDataNode, const FTransform& Transform);

	/*
	* bProcessAsSubMesh:= such as Mesh of a MeshLODContainerNode/MeshBundle/ISMComponentNode
	*						we track these, as the ones flagged as sub mesh do not need to be configured via TargetNodes and the AssemblyParts do not need to be set either.
	*/
	struct FMeshTransformTracker
	{
		FMeshTransformTracker()
		{
		}

		FMeshTransformTracker(const FTransform& InMeshTransform)
			: MeshTransform(InMeshTransform)
		{
		}

		FMeshTransformTracker(const FTransform& InMeshTransform, const FString& InSceneNodeName,
		                      const FTransform& InGeometricTransform, const FTransform& InPivotTransform)
			: MeshTransform(InMeshTransform)
			, SceneNodeName(InSceneNodeName)
			, GeometricTransform(InGeometricTransform)
			, PivotTransform(InPivotTransform)
		{
			bAdditionalDataSet = true;
		}

		FTransform MeshTransform;
		bool bAdditionalDataSet = false;

		//Additional Data: (received from LODMeshData instead of SceneNode)
		FString SceneNodeName;
		FTransform GeometricTransform;
		FTransform PivotTransform;
	};
	void ProcessNode(const UInterchangeBaseNode* BaseNode, FMeshTransformTracker MeshTransformTracker, const UInterchangeSceneNode* CurrentSceneNode, const int32 LODIndex, const bool bProcessAsSubMesh, const bool bProcessAsCollision);

	//Parses All nodes to identify used LODIndices, sets up OriginalToCompactLODIndexMap, and creates all MeshLodDataNodes.
	void PreProcess(const TArray<FString>& NodeUids);
	void FindAllAvailableLODIndices(const UInterchangeBaseNode* BaseNode, TSet<int32>& AvailableLODIndices);

	/*
	* Determines whether a single FInterchangeLODMeshData entry from a skeletal LODContainerNode
	* should be processed by this parser instance.
	*
	* When ForceAllMeshAsType suppresses the other pipeline, ALL entries must go to the active
	* parser (there is no redirect target). In the normal case (IFMT_None), skinned entries
	* are routed to the skeletal parser and rigid entries are routed according to bConvertStaticsInBoneHierarchyToSkeletals.
	*
	* Only meaningful for skeletal LODContainerNodes (IsSkinned()==true on the container).
	* For plain LOD groups all entries are always included.
	*/
	bool ShouldIncludeLODContainerEntry(bool bEntryIsSkinned) const;
};