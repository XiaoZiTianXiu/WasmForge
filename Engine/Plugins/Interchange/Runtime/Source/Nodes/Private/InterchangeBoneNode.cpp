// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InterchangeBoneNode.h"
#include "Nodes/InterchangeBaseNodeContainer.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(InterchangeBoneNode)

//Interchange namespace
namespace UE
{
	namespace Interchange
	{
		const FString& FBoneNodeStaticData::GetMeshToGlobalBindPoseReferencesString()
		{
			static const FString MeshToGlobalBindPoseReferncesString(TEXT("__MeshToGlobalBindPoseReferences__"));
			return MeshToGlobalBindPoseReferncesString;
		}
	}
}

UInterchangeBoneNode::UInterchangeBoneNode()
{
	MeshToGlobalBindPoseReferences.Initialize(Attributes.ToSharedRef(), UE::Interchange::FBoneNodeStaticData::GetMeshToGlobalBindPoseReferencesString());
}

#if WITH_EDITOR

FString UInterchangeBoneNode::GetAttributeCategory(const UE::Interchange::FAttributeKey& NodeAttributeKey) const
{
	const FString NodeAttributeKeyString = NodeAttributeKey.ToString();

	if (NodeAttributeKey == Macro_CustomBindPoseLocalTransformKey || NodeAttributeKey == Macro_CustomTimeZeroLocalTransformKey ||
		NodeAttributeKey == Macro_CustomHasInvalidBindPoseKey || NodeAttributeKey == Macro_CustomGlobalMatrixForT0RebindingKey)
	{
		return FString(TEXT("Joint"));
	}

	return Super::GetAttributeCategory(NodeAttributeKey);
}

#endif //WITH_EDITOR

FName UInterchangeBoneNode::GetIconName() const
{
	static const FString SpecializedType = TEXT("SceneGraphIcon.Joint");
	return FName(*SpecializedType);
}

bool UInterchangeBoneNode::GetBindPoseLocalTransform(FTransform& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_GETTER(BindPoseLocalTransform, FTransform);
}

bool UInterchangeBoneNode::SetBindPoseLocalTransform(const UInterchangeBaseNodeContainer* BaseNodeContainer, const FTransform& AttributeValue)
{
	// Modifying a Local BindPose only affects the BindPose hierarchy.
	// No need to invalidate GlobalTransform or TimeZeroGlobalTransform
	if (GlobalTransformCache.Contains(Macro_CustomBindPoseLocalTransformKey))
	{
		// Only clear the BindPose globals
		ResetGlobalTransformCacheInternal(BaseNodeContainer, Macro_CustomBindPoseLocalTransformKey);
	}
	IMPLEMENT_NODE_ATTRIBUTE_SETTER_NODELEGATE(BindPoseLocalTransform, FTransform);
}

bool UInterchangeBoneNode::GetBindPoseGlobalTransform(const UInterchangeBaseNodeContainer* BaseNodeContainer, const FTransform& GlobalOffsetTransform, FTransform& AttributeValue) const
{
	return GetGlobalTransformWithOffsetInternal(Macro_CustomBindPoseLocalTransformKey, BaseNodeContainer, GlobalOffsetTransform, AttributeValue);
}

bool UInterchangeBoneNode::GetTimeZeroLocalTransform(FTransform& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_GETTER(TimeZeroLocalTransform, FTransform);
}

bool UInterchangeBoneNode::SetTimeZeroLocalTransform(const UInterchangeBaseNodeContainer* BaseNodeContainer, const FTransform& AttributeValue)
{
	// Modifying a Local TimeZero only affects the TimeZero hierarchy.
	// No need to invalidate GlobalTransform or BindPoseGlobalTransform
	if (GlobalTransformCache.Contains(Macro_CustomTimeZeroLocalTransformKey))
	{
		// Only clear the TimeZero globals
		ResetGlobalTransformCacheInternal(BaseNodeContainer, Macro_CustomTimeZeroLocalTransformKey);
	}
	IMPLEMENT_NODE_ATTRIBUTE_SETTER_NODELEGATE(TimeZeroLocalTransform, FTransform);
}

bool UInterchangeBoneNode::GetTimeZeroGlobalTransform(const UInterchangeBaseNodeContainer* BaseNodeContainer, const FTransform& GlobalOffsetTransform, FTransform& AttributeValue) const
{
	return GetGlobalTransformWithOffsetInternal(Macro_CustomTimeZeroLocalTransformKey, BaseNodeContainer, GlobalOffsetTransform, AttributeValue);
}

bool UInterchangeBoneNode::GetGlobalBindPoseReferenceFromMeshUID(const FString& MeshUID, FMatrix& GlobalBindPoseReference) const
{
	return MeshToGlobalBindPoseReferences.GetValue(MeshUID, GlobalBindPoseReference);
}

void UInterchangeBoneNode::SetMeshUIDToGlobalBindPoseReferenceMap(const TMap<FString, FMatrix>& InMeshToGlobalBindPoseReferences)
{
	for (const TPair<FString, FMatrix>& Entry : InMeshToGlobalBindPoseReferences)
	{
		MeshToGlobalBindPoseReferences.SetKeyValue(Entry.Key, Entry.Value);
	}
}

bool UInterchangeBoneNode::SetHasInvalidBindPose(const bool& AttributeValue)
{
	IMPLEMENT_NODE_ATTRIBUTE_SETTER_NODELEGATE(HasInvalidBindPose, bool);
}

bool UInterchangeBoneNode::GetHasInvalidBindPose(bool& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_GETTER(HasInvalidBindPose, bool);
}

bool UInterchangeBoneNode::SetGlobalMatrixForT0Rebinding(const FMatrix& AttributeValue)
{
	IMPLEMENT_NODE_ATTRIBUTE_SETTER_NODELEGATE(GlobalMatrixForT0Rebinding, FMatrix);
}

bool UInterchangeBoneNode::GetGlobalMatrixForT0Rebinding(FMatrix& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_GETTER(GlobalMatrixForT0Rebinding, FMatrix);
}

FString UInterchangeBoneNode::GetSkeletonRootBoneUid(const UInterchangeBaseNodeContainer* BaseNodeContainer, const FString& BoneNodeUid)
{
	if (!BaseNodeContainer || BoneNodeUid.IsEmpty())
	{
		return FString();
	}

	// Walk up while the parent is still a bone; the topmost UInterchangeBoneNode is the skeleton root.
	FString RootBoneUid = BoneNodeUid;
	TSet<FString> VisitedUids;
	const UInterchangeBaseNode* Node = BaseNodeContainer->GetNode(RootBoneUid);
	while (Node && !VisitedUids.Contains(RootBoneUid))
	{
		VisitedUids.Add(RootBoneUid);

		const UInterchangeBaseNode* ParentNode = BaseNodeContainer->GetNode(Node->GetParentUid());
		if (!ParentNode || !ParentNode->IsA(UInterchangeBoneNode::StaticClass()))
		{
			break;
		}

		RootBoneUid = ParentNode->GetUniqueID();
		Node = ParentNode;
	}

	return RootBoneUid;
}
