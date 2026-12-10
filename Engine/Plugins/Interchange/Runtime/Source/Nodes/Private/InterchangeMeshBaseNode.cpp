// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InterchangeMeshBaseNode.h"
#include "InterchangeBoneNode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(InterchangeMeshBaseNode)

#if WITH_EDITOR

FString UInterchangeMeshBaseNode::GetKeyDisplayName(const UE::Interchange::FAttributeKey& NodeAttributeKey) const
{
	return Super::GetKeyDisplayName(NodeAttributeKey);
}

FString UInterchangeMeshBaseNode::GetAttributeCategory(const UE::Interchange::FAttributeKey& NodeAttributeKey) const
{
	const FString NodeAttributeKeyString = NodeAttributeKey.ToString();;
	if (NodeAttributeKey == Macro_CustomSkeletonDependencyUidKey)
	{
		return FString(TEXT("SkeletonDependency"));
	}
	return Super::GetAttributeCategory(NodeAttributeKey);
}

#endif //WITH_EDITOR

FString UInterchangeMeshBaseNode::GetTypeName() const
{
	const FString TypeName = TEXT("MeshBaseNode");
	return TypeName;
}

FName UInterchangeMeshBaseNode::GetIconName() const
{
	FString MeshIconName = TEXT("MeshIcon.");
	if (IsSkinned())
	{
		MeshIconName += TEXT("Skinned");
	}
	else
	{
		MeshIconName += TEXT("Static");
	}
	return FName(*MeshIconName);
}

FString UInterchangeMeshBaseNode::GetSkeletonRootBoneUid(const UInterchangeBaseNodeContainer* BaseNodeContainer) const
{
	if (!BaseNodeContainer)
	{
		return TEXT("");
	}

	FString SkeletonDependencyUid;
	if (GetSkeletonDependencyUid(SkeletonDependencyUid) && !SkeletonDependencyUid.IsEmpty())
	{
		FString SkeletonRootBoneUid = UInterchangeBoneNode::GetSkeletonRootBoneUid(BaseNodeContainer, SkeletonDependencyUid);
		if (!SkeletonRootBoneUid.IsEmpty()) 
		{
			return SkeletonRootBoneUid;
		}
	}

	return TEXT("");
}

bool UInterchangeMeshBaseNode::GetSkeletonDependencyUid(FString& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_GETTER(SkeletonDependencyUid, FString);
}

bool UInterchangeMeshBaseNode::SetSkeletonDependencyUid(const FString& AttributeValue)
{
	IMPLEMENT_NODE_ATTRIBUTE_SETTER_NODELEGATE(SkeletonDependencyUid, FString);
}

bool UInterchangeMeshBaseNode::IsSkinned() const
{
	FString SkeletonUid;
	return GetSkeletonDependencyUid(SkeletonUid) && !SkeletonUid.IsEmpty();
}

bool UInterchangeMeshBaseNode::IsMorphTarget() const
{ 
	return false; 
}

bool UInterchangeMeshBaseNode::HasMorphTargetDependencies(const UInterchangeBaseNodeContainer* BaseNodeContainer) const 
{
	return false; 
}

bool UInterchangeMeshBaseNode::HasAssemblyPartDependencies(const UInterchangeBaseNodeContainer* BaseNodeContainer) const 
{
	return false; 
}

TArray<FString> UInterchangeMeshBaseNode::GetAssemblyPartDependencies(const UInterchangeBaseNodeContainer* BaseNodeContainer) const 
{
	return {}; 
}

EInterchangeMeshSkinCompositionType UInterchangeMeshBaseNode::GetMeshSkinComposition(const UInterchangeBaseNodeContainer* BaseNodeContainer) const 
{ 
	return EInterchangeMeshSkinCompositionType::NotSkinned; 
}