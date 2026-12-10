// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "InterchangeTransformNode.h"
#include "InterchangeNodeLog.h"
#include "Nodes/InterchangeBaseNodeContainer.h"
#include "InterchangeAnimationTrackSetNode.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(InterchangeTransformNode)

//Interchange namespace
namespace UE
{
	namespace Interchange
	{
		const FString& FTransformNodeStaticData::GetCurveAnimationTypesKey()
		{
			static const FString CurveAnimationTypesKey(TEXT("__CurveAnimationTypes__Key"));
			return CurveAnimationTypesKey;
		}
	}//ns Interchange
}//ns UE


UInterchangeTransformNode::UInterchangeTransformNode()
{
	CurveAnimationTypes.Initialize(Attributes.ToSharedRef(), UE::Interchange::FTransformNodeStaticData::GetCurveAnimationTypesKey());

	// The handling of the global and local transforms of a transform node should be revisited.
	// Currently if a translator does not set a local transform on a transform node some logic will fail.
	// See UE-351819 as an example.
	// No logic should fail if the local transform was not explicitly set because it should implicitly be the identity. 
	InterchangePrivateNodeBase::SetCustomAttribute<FTransform>(*Attributes, Macro_CustomLocalTransformKey, TEXT("SceneNode.SetLocalTransform"), FTransform::Identity);
}

FString UInterchangeTransformNode::GetTypeName() const
{
	static const FString TypeName = TEXT("TransformNode");
	return TypeName;
}

bool UInterchangeTransformNode::GetCustomLocalTransform(FTransform& AttributeValue) const
{
	IMPLEMENT_NODE_ATTRIBUTE_GETTER(LocalTransform, FTransform);
}

bool UInterchangeTransformNode::SetCustomLocalTransform(const UInterchangeBaseNodeContainer* BaseNodeContainer, const FTransform& AttributeValue)
{
	// Modifying the LocalTransform can affect all cached global hierarchies.
	// Both BindPoseGlobalTransform and TimeZeroGlobalTransform chains may fall back to LocalTransform when no BindPose or TimeZero attribute is set.
	if (!GlobalTransformCache.IsEmpty())
	{
		// Clear ALL global transforms
		ResetGlobalTransformCachesOfNodeAndAllChildren(BaseNodeContainer, this);
	}
	IMPLEMENT_NODE_ATTRIBUTE_SETTER_NODELEGATE(LocalTransform, FTransform);
}

bool UInterchangeTransformNode::GetCustomGlobalTransform(const UInterchangeBaseNodeContainer* BaseNodeContainer, const FTransform& GlobalOffsetTransform, FTransform& AttributeValue) const
{
	return GetGlobalTransformWithOffsetInternal(Macro_CustomLocalTransformKey, BaseNodeContainer, GlobalOffsetTransform, AttributeValue);
}


bool UInterchangeTransformNode::SetAnimationCurveTypeForCurveName(const FString& CurveName, const EInterchangeAnimationPayLoadType& AnimationCurveType)
{
	return CurveAnimationTypes.SetKeyValue(CurveName, AnimationCurveType);
}

bool UInterchangeTransformNode::GetAnimationCurveTypeForCurveName(const FString& CurveName, EInterchangeAnimationPayLoadType& OutCurveAnimationType) const
{
	return CurveAnimationTypes.GetValue(CurveName, OutCurveAnimationType);
}


void UInterchangeTransformNode::ResetAllGlobalTransformCaches(const UInterchangeBaseNodeContainer* BaseNodeContainer)
{
	BaseNodeContainer->IterateNodesOfType<UInterchangeTransformNode>([](const FString& NodeUid, UInterchangeTransformNode* Node)
		{
			Node->GlobalTransformCache.Reset();
		});
}

void UInterchangeTransformNode::ResetGlobalTransformCachesOfNodeAndAllChildren(const UInterchangeBaseNodeContainer* BaseNodeContainer, const UInterchangeBaseNode* ParentNode)
{
	check(ParentNode);
	if (const UInterchangeTransformNode* Node = Cast<UInterchangeTransformNode>(ParentNode))
	{
		Node->GlobalTransformCache.Reset();
	}
	TArray<FString> ChildrenUids = BaseNodeContainer->GetNodeChildrenUids(ParentNode->GetUniqueID());
	for (const FString& ChildUid : ChildrenUids)
	{
		if (const UInterchangeBaseNode* ChildNode = BaseNodeContainer->GetNode(ChildUid))
		{
			ResetGlobalTransformCachesOfNodeAndAllChildren(BaseNodeContainer, ChildNode);
		}
	}
}

bool UInterchangeTransformNode::GetGlobalTransformWithOffsetInternal(const UE::Interchange::FAttributeKey LocalTransformKey
	, const UInterchangeBaseNodeContainer* BaseNodeContainer
	, const FTransform& GlobalOffsetTransform
	, FTransform& OutAttributeValue) const
{
	if (GetGlobalTransformInternal(LocalTransformKey, BaseNodeContainer, OutAttributeValue))
	{
		OutAttributeValue *= GlobalOffsetTransform;
		return true;
	}

	return false;
}

/* This function will first check for the desired attribute (either Local, TimeZero or BindPose).
   If the attribute does not exist for this node, fallback to Local, but keep using desired attribute for parents.
   If this node does not have a Local transform either, return false and stop the global computation. */
bool UInterchangeTransformNode::GetGlobalTransformInternal(const UE::Interchange::FAttributeKey LocalTransformKey
	, const UInterchangeBaseNodeContainer* BaseNodeContainer
	, FTransform& OutAttributeValue) const
{
	if (GlobalTransformCache.Contains(LocalTransformKey))
	{
		OutAttributeValue = GlobalTransformCache.FindRef(LocalTransformKey);
	}
	else
	{
		UE::Interchange::FAttributeKey TransformKey = LocalTransformKey;
		if (!Attributes->ContainAttribute(TransformKey))
		{
			//Fallback to LocalTransform:
			if (TransformKey != Macro_CustomLocalTransformKey && Attributes->ContainAttribute(Macro_CustomLocalTransformKey))
			{
				TransformKey = Macro_CustomLocalTransformKey;
			}
			else
			{
				return false;
			}
		}

		OutAttributeValue = FTransform::Identity;

		UE::Interchange::FAttributeStorage::TAttributeHandle<FTransform> AttributeHandle;
		if (Attributes->ContainAttribute(TransformKey))
		{
			AttributeHandle = GetAttributeHandle<FTransform>(TransformKey);
		}

		if ((AttributeHandle.IsValid() && IsAttributeStorageResultSuccess(AttributeHandle.Get(OutAttributeValue))))
		{
			//Compute the Global
			FString ParentUid = GetParentUid();
			if (!ParentUid.IsEmpty())
			{
				FTransform GlobalParent = FTransform::Identity;
				if (const UInterchangeTransformNode* ParentSceneNode = Cast<UInterchangeTransformNode>(BaseNodeContainer->GetNode(ParentUid)))
				{
					ParentSceneNode->GetGlobalTransformInternal(LocalTransformKey, BaseNodeContainer, GlobalParent);
				}
				OutAttributeValue *= GlobalParent;
			}
		}

		GlobalTransformCache.Add(LocalTransformKey, OutAttributeValue);
	}

	return true;
}

void UInterchangeTransformNode::ResetGlobalTransformCacheInternal(const UInterchangeBaseNodeContainer* BaseNodeContainer
	, const UE::Interchange::FAttributeKey LocalTransformKey) const
{
	GlobalTransformCache.Remove(LocalTransformKey);

	TArray<FString> ChildrenUids = BaseNodeContainer->GetNodeChildrenUids(GetUniqueID());
	for (const FString& ChildUid : ChildrenUids)
	{
		if (const UInterchangeTransformNode* ChildNode = Cast<UInterchangeTransformNode>(BaseNodeContainer->GetNode(ChildUid)))
		{
			ChildNode->ResetGlobalTransformCacheInternal(BaseNodeContainer, LocalTransformKey);
		}
	}
}

// Deprecated
bool UInterchangeTransformNode::SetCustomLocalTransform(const UInterchangeBaseNodeContainer* BaseNodeContainer, const FTransform& AttributeValue, bool bResetCache)
{
	return SetCustomLocalTransform(BaseNodeContainer, AttributeValue);
}

// Deprecated
bool UInterchangeTransformNode::GetCustomGlobalTransform(const UInterchangeBaseNodeContainer* BaseNodeContainer, const FTransform& GlobalOffsetTransform, FTransform& AttributeValue, bool BForceRecache) const
{
	return GetCustomGlobalTransform(BaseNodeContainer, GlobalOffsetTransform, AttributeValue);
}
