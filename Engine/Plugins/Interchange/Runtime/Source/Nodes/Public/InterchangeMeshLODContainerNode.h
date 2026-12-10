// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "InterchangeMeshBaseNode.h"

#include "InterchangeMeshLODContainerNode.generated.h"

#define UE_API INTERCHANGENODES_API

DECLARE_LOG_CATEGORY_EXTERN(LogInterchangeMeshLODContainerNode, Log, All)

class UInterchangeBaseNodeContainer;

UCLASS(MinimalAPI, BlueprintType)
class UInterchangeMeshLODContainerNode : public UInterchangeMeshBaseNode
{
	GENERATED_BODY()

public:

	inline static const FString MeshLODPrefix = TEXT("\\MeshLOD\\");

	UE_API UInterchangeMeshLODContainerNode();

	UE_API virtual FString GetTypeName() const override;

	UE_API virtual FName GetIconName() const override;

	virtual void Serialize(FArchive& Ar) override
	{
		Super::Serialize(Ar);

		if (Ar.IsLoading() && bIsInitialized)
		{
			LODMeshDataPerLODIndices.RebuildCache();
		}
	}

	/*Deprecated functions*/
	UE_DEPRECATED(5.8, "Deprecated. Use AddMeshForLODIndex instead.")
	UFUNCTION(BlueprintCallable, Category = "Interchange | Scene | Component | LODContainer")
	UE_API bool AddMeshLODNodeUid(const FString& MeshLODNodeUid);

	UE_DEPRECATED(5.8, "Deprecated. Use GetLODMeshDataPerLODIndices or GetAllReferencedMeshUids instead.")
	UFUNCTION(BlueprintCallable, Category = "Interchange | Scene | Component | LODContainer")
	UE_API void GetMeshLODNodeUids(TArray<FString>& OutMeshLODNodeUid) const;
	/*End if deorecated functions*/

	UFUNCTION(BlueprintCallable, Category = "Interchange | Scene | Component | LODContainer")
	UE_API bool RemoveMeshLODNodeUid(const FString& MeshLODNodeUid);

	UFUNCTION(BlueprintCallable, Category = "Interchange | Scene | Component | LODContainer")
	UE_API bool ResetMeshLODNodeUids();

	UFUNCTION(BlueprintCallable, Category = "Interchange | Scene | Component | LODContainer")
	UE_API bool AddMeshForLODIndex(const int32 LODIndex, const FString& MeshUid, const FTransform& Transform);

	// C++ only functions as the signature is not valid for a UFUNCTION
	UE_API bool AddMeshesWithTransformsForLODIndex(const int32 LODIndex, const TMap<FString, TArray<FTransform>>& InMeshesWithTransforms);

	UFUNCTION(BlueprintCallable, Category = "Interchange | Scene | Component | LODContainer")
	UE_API bool AddLODMeshDataForLODIndex(const int32 LODIndex, const FInterchangeLODMeshData& LodMeshData);

	/**
	* Gets all LOD Meshes (MeshUID+Transform) per LOD Indices.
	*	We only use the MeshUid and Transform attributes from FInterchangeLODMeshData.
	*/
	UE_API void GetLODMeshDataPerLODIndices(TMap<int32, TArray<FInterchangeLODMeshData>>& OutLODMeshesPerLODIndices) const;

	UFUNCTION(BlueprintCallable, Category = "Interchange | Scene | Component | LODContainer")
	UE_API void GetAllReferencedMeshUids(TSet<FString>& OutMeshUids) const;

	/**
	* Validates that all MorphTargets used by LOD Index X are present and used by LOD Index X-1.
	* In case the validation failed we report warning.
	*/
	UE_API void ValidateMorphTargets(UInterchangeBaseNodeContainer* NodeContainer, const TMap<int32, TArray<FInterchangeLODMeshData>>& LODMeshesPerLODIndices) const;


	/**
	* Supported LOD Pattern: "LODx_Name", where xx is a number and the Name is the LOD Container/Group's name.
	*/
	UE_API static bool CheckForLODPattern(const FString& Candidate, int32& LODIndex, FString& LODContainerName, FString& ErrorString);

	UE_API static FString MakeMeshLODContainerUid(const FString& OriginalUid);


	/** 
	* Sets the LODContainer's SkeletonDependencyUid based on the mesh LOD's Skeleton Dependencies. 
	* Warns if there is a mismatch. In case of mismatch, defaults to static (non-skinned).
	*/
	UE_API void SetSkeletonDependencyUidFromContent(const UInterchangeBaseNodeContainer* NodeContainer);

	/**********************************
	* Virtual functions overrides Begin
	*/

	/** Returns true if this node represents a morph target. */
	UE_API virtual bool IsMorphTarget() const override;

	/** Returns true if this node has morph target dependencies. */
	UE_API virtual bool HasMorphTargetDependencies(const UInterchangeBaseNodeContainer* BaseNodeContainer) const override;

	/** Returns true if this node has Assembly Part dependencies. */
	UE_API virtual bool HasAssemblyPartDependencies(const UInterchangeBaseNodeContainer* BaseNodeContainer) const override;

	/** Returns the collection of Assembly Part Dependencies referenced by this Node. */
	UE_API virtual TArray<FString> GetAssemblyPartDependencies(const UInterchangeBaseNodeContainer* BaseNodeContainer) const override;

	/** Returns the Skin Composition of this Node. */
	UE_API virtual EInterchangeMeshSkinCompositionType GetMeshSkinComposition(const UInterchangeBaseNodeContainer* BaseNodeContainer) const override;

	/*
	* Virtual functions overrides End
	*********************************/

protected:
	/*
	* Attribute to store FInterchangeLODMeshData per LODIndex.
	*/
	UE::Interchange::TMapAttributeHelper<int32, TArray<FInterchangeLODMeshData>> LODMeshDataPerLODIndices;
};


#undef UE_API
