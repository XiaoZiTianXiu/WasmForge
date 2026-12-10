// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "InterchangeGenericAssetsPipelineSharedSettings.h"

#include "Animation/Skeleton.h"
#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "InterchangePipelineLog.h"
#include "InterchangeSceneNode.h"
#include "InterchangeSkeletonFactoryNode.h"
#include "InterchangeSkeletonHelper.h"
#include "Nodes/InterchangeBaseNode.h"
#include "Nodes/InterchangeBaseNodeContainer.h"
#include "Nodes/InterchangeFactoryBaseNode.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"

UInterchangeSkeletonFactoryNode* UInterchangeGenericCommonSkeletalMeshesAndAnimationsProperties::CreateSkeletonFactoryNode(UInterchangeBaseNodeContainer* BaseNodeContainer, 
	const FString& RootJointUid, const FString& SourceFileName/*Used for Warning generation*/,
	const FString& InstancingNodeUid, const bool bIsFirstInstance)
{
	const UInterchangeBaseNode* RootJointNode = BaseNodeContainer->GetNode(RootJointUid);
	if (!RootJointNode)
	{
		return nullptr;
	}

	FString DisplayLabel = RootJointNode->GetDisplayLabel();

	//Note: In case the RootJoint is pointing to non-bone (Aka SceneNode) then we prepend the UID to differentiate between SceneNode (ActorNode) and SkeletonNode FactoryNodes.
	//		This is needed so that LevelImport the SceneNode->Factory_SceneNode does not become occupied already by this function. (hence so that StaticToSkinned SkeletonNode does not collide with ActorFactoryNode)
	FString SkeletonUid = (RootJointNode->IsA<UInterchangeSceneNode>() ? TEXT("\\StaticToSkinned\\") : TEXT("")) + RootJointNode->GetUniqueID();

	TOptional<FTransform> SkeletonTransformOptional;
	if (!InstancingNodeUid.IsEmpty())
	{
		if (const UInterchangeSceneNode* InstancingSceneNode = Cast<UInterchangeSceneNode>(BaseNodeContainer->GetNode(InstancingNodeUid)))
		{
			FTransform SkeletonTransform;
			//SkeletonTransform is stored offset-free: it is purely the instancing scene node's placement, WITHOUT the GlobalOffsetTransform.
			//Consumers (RecursiveAddBones, SkinVertexPositionToTimeZero, AnimSequenceFactory) apply the GlobalOffsetTransform themselves,
			//which is why this function neither takes nor bakes in the offset (we request the global transform with an Identity offset).
			if (InstancingSceneNode->GetCustomGlobalTransform(BaseNodeContainer, FTransform::Identity, SkeletonTransform))
			{
				SkeletonTransformOptional = SkeletonTransform;
			}

			if (!bIsFirstInstance)
			{
				DisplayLabel += InstancingSceneNode->GetDisplayLabel();
				SkeletonUid += TEXT("_") + InstancingNodeUid;
			}
		}
	}

	DisplayLabel += TEXT("_Skeleton");
	SkeletonUid = UInterchangeFactoryBaseNode::BuildFactoryNodeUid(SkeletonUid);

	UInterchangeSkeletonFactoryNode* SkeletonFactoryNode = nullptr;
	if (BaseNodeContainer->IsNodeUidValid(SkeletonUid))
	{
		//The node already exist, just return it
		SkeletonFactoryNode = Cast<UInterchangeSkeletonFactoryNode>(BaseNodeContainer->GetFactoryNode(SkeletonUid));
		if (!ensure(SkeletonFactoryNode))
		{
			//Log an error
			return nullptr;
		}
		FString ExistingSkeletonRootJointUid;
		SkeletonFactoryNode->GetCustomRootJointUid(ExistingSkeletonRootJointUid);
		if (!ensure(ExistingSkeletonRootJointUid.Equals(RootJointUid)))
		{
			//Log an error
			return nullptr;
		}
	}
	else
	{
		SkeletonFactoryNode = NewObject<UInterchangeSkeletonFactoryNode>(BaseNodeContainer, NAME_None);
		if (!ensure(SkeletonFactoryNode))
		{
			return nullptr;
		}
		SkeletonFactoryNode->InitializeSkeletonNode(SkeletonUid, DisplayLabel, USkeleton::StaticClass()->GetName(), BaseNodeContainer);
		SkeletonFactoryNode->SetCustomRootJointUid(RootJointNode->GetUniqueID());

		if (SkeletonTransformOptional.IsSet())
		{
			SkeletonFactoryNode->SetCustomSkeletonTransform(SkeletonTransformOptional.GetValue());
		}
		
		bool bUseTimeZeroAsBindPose = bUseT0AsRefPose;

#if WITH_EDITOR
		if (!bUseTimeZeroAsBindPose)
		{
			bool bHasBoneWithoutBindPose = false;
			UE::Interchange::Private::FSkeletonHelper::RecursiveBoneHasBindPose(BaseNodeContainer, RootJointUid, bHasBoneWithoutBindPose);
			if (bHasBoneWithoutBindPose)
			{
				if (!GIsAutomationTesting && Results)
				{
					UInterchangeResultWarning_Generic* Message = AddMessage<UInterchangeResultWarning_Generic>();
					Message->Text = NSLOCTEXT("InterchangeSkeletalMeshFactory", "CreatePayloadTasks_ForceRebindOfSkinWithTimeZeroPose", "Imported skeleton has some invalid bind poses. Skeletal mesh skinning has been rebind using the time zero pose.");
					Message->SourceAssetName = SourceFileName;
					Message->AssetFriendlyName = DisplayLabel;
					Message->AssetType = USkeleton::StaticClass();
				}
				bUseTimeZeroAsBindPose = true;
			}
		}
#endif

		SkeletonFactoryNode->SetCustomUseTimeZeroForBindPose(bUseTimeZeroAsBindPose);
	}

	//If we have a specified skeleton
	if (IsSkeletonValid())
	{
		if (USkeleton* LoadedSkeleton = Skeleton.LoadSynchronous())
		{
			SkeletonFactoryNode->SetEnabled(false);
			SkeletonFactoryNode->SetCustomReferenceObject(Skeleton.ToSoftObjectPath());
		}
	}
#if WITH_EDITOR
	//Iterate all joints to set the meta data value in the skeleton node
	
	//Note: We shouldn't be able to get to this point without the ChildrenCache already set, so there is no need to call ComputeChildrenCache.
	// (Also trying to avoid recreating the ChildrenCache for every SkeletonFactoryNode creation call.)

	UE::Interchange::Private::FSkeletonHelper::RecursiveAddSkeletonMetaDataValues(BaseNodeContainer, SkeletonFactoryNode, RootJointUid);
#endif //WITH_EDITOR

	return SkeletonFactoryNode;
}

bool UInterchangeGenericCommonSkeletalMeshesAndAnimationsProperties::IsSkeletonValid() const
{
	if (Skeleton.IsNull())
	{
		return false;
	}

	return Skeleton.LoadSynchronous() != nullptr;
}