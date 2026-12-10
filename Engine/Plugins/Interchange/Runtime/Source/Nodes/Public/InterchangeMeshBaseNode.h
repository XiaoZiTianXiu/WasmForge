// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Nodes/InterchangeBaseNode.h"

#include "InterchangeMeshBaseNode.generated.h"

#define UE_API INTERCHANGENODES_API

class UInterchangeBaseNodeContainer;

/*
* Things we need to track if the bImportMeshesInBoneHierarchy is turned off:
* NotSkinned
* Skinned, but has Rigid meshes Only.
* Skinned, and has Rigged Meshes Only.
* Skinned, with Mixed Meshes. (Rigid and Rigged)
* 
* If bImportMeshesInBoneHierarchy is false then Mesh Utilities only really care about Skinned or Not Skinned (aka SkinnedRiggedOnly),
* but we will let the Mesh Utilities handle that, we won't handle that internally.
*/
UENUM(BlueprintType)
enum class EInterchangeMeshSkinCompositionType : uint8
{
	NotSkinned = 0,			//=> IsSkinned() == false
	SkinnedRigidOnly = 1,	//=> IsSkinned() == true and only contains Rigid Meshes (Sub Meshes are all IsSkinned() == false)
	SkinnedRiggedOnly = 2,	//=> IsSkinned() == true and only contains Rigged Meshes (Sub Meshes are all IsSkinned() == true). NOTE: MeshBundles if Skinned are reported as RiggedOnly.
	SkinnedMixed = 4		//=> IsSkinned() == true and contains Rigid Meshes and Rigged Meshes (have Sub Meshes with IsSkinned() == true and false)
};


UCLASS(MinimalAPI, BlueprintType, Abstract)
class UInterchangeMeshBaseNode : public UInterchangeBaseNode
{
	GENERATED_BODY()
public:
#if WITH_EDITOR
	UE_API virtual FString GetKeyDisplayName(const UE::Interchange::FAttributeKey& NodeAttributeKey) const override;

	UE_API virtual FString GetAttributeCategory(const UE::Interchange::FAttributeKey& NodeAttributeKey) const override;
#endif //WITH_EDITOR

	/**
	 * Return the node type name of the class. This is used when reporting errors.
	 */
	UE_API virtual FString GetTypeName() const override;

	/**
	 * Icon names are created by adding "InterchangeIcon_" in front of the specialized type. If there is no special type, the function will return NAME_None, which will use the default icon.
	 */
	UE_API virtual FName GetIconName() const override;

	/** Get the skeleton dependency's RootBone UID. Returns empty string if SkeletonDependencyUid is not set. */
	UFUNCTION(BlueprintCallable, Category = "Interchange | Node | Mesh")
	UE_API FString GetSkeletonRootBoneUid(const UInterchangeBaseNodeContainer* BaseNodeContainer) const;

	/** Get the skeleton dependency UID (an arbitrary Bone's UID on the desired Skeleton). Returns false if not set. */
	UFUNCTION(BlueprintCallable, Category = "Interchange | Node | Mesh")
	UE_API bool GetSkeletonDependencyUid(FString& AttributeValue) const;

	/** Set the skeleton dependency UID (an arbitrary Bone's UID on the desired Skeleton). */
	UFUNCTION(BlueprintCallable, Category = "Interchange | Node | Mesh")
	UE_API bool SetSkeletonDependencyUid(const FString& AttributeValue);

//Virtuals:
	/** Returns true if node has a valid skeleton dependency, meaning it represents skinned mesh. */
	UFUNCTION(BlueprintCallable, Category = "Interchange | Node | Mesh")
	UE_API virtual bool IsSkinned() const;

	/** Returns true if this node represents a morph target. */
	UFUNCTION(BlueprintCallable, Category = "Interchange | Node | Mesh")
	UE_API virtual bool IsMorphTarget() const;

	/** Returns true if this node has morph target dependencies. */
	UFUNCTION(BlueprintCallable, Category = "Interchange | Node | Mesh")
	UE_API virtual bool HasMorphTargetDependencies(const UInterchangeBaseNodeContainer* BaseNodeContainer) const;

	/** Returns true if this node has Assembly Part dependencies. */
	UFUNCTION(BlueprintCallable, Category = "Interchange | Node | Mesh")
	UE_API virtual bool HasAssemblyPartDependencies(const UInterchangeBaseNodeContainer* BaseNodeContainer) const;

	/** Returns the collection of Assembly Part Dependencies referenced by this Node. */
	UFUNCTION(BlueprintCallable, Category = "Interchange | Node | Mesh")
	UE_API virtual TArray<FString> GetAssemblyPartDependencies(const UInterchangeBaseNodeContainer* BaseNodeContainer) const;

	/** Returns the Skin Composition of this Node. */
	UFUNCTION(BlueprintCallable, Category = "Interchange | Node | Mesh")
	UE_API virtual EInterchangeMeshSkinCompositionType GetMeshSkinComposition(const UInterchangeBaseNodeContainer* BaseNodeContainer) const;

private:
	IMPLEMENT_NODE_ATTRIBUTE_KEY(SkeletonDependencyUid);
};

#undef UE_API