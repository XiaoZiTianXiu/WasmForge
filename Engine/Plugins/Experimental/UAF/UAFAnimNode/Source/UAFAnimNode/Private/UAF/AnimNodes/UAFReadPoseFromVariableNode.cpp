// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFReadPoseFromVariableNode.h"

#include "Graph/AnimNext_LODPose.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/ValueRuntime/IVirtualValueBundle.h"
#include "UAFAssetInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFReadPoseFromVariableNode)

namespace UE::UAF
{
	FUAFAnimNodePtr FUAFReadPoseFromVariableNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFReadPoseFromVariableNode>(Context, *this);
	}

	FUAFReadPoseFromVariableNode::FUAFReadPoseFromVariableNode(FUAFAnimGraphUpdateContext& Context, const FUAFReadPoseFromVariableNodeDesc& InDesc)
	: FUAFAnimNode(Context)
	, NodeDesc(InDesc)
	{
		InitializeAs<FUAFReadPoseFromVariableNode>(Context);
		
		ReadPoseAnimOp.SetDebugOwner(this);
		SetPostAnimOp(&ReadPoseAnimOp);
	}

	void FUAFReadPoseFromVariableNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		// Released each update, the op only ever holds a non-owning pointer into this value
		ReadPoseAnimOp.ClearCachedPose();
		CachedVariableValue.SetAsRefPose();
		
		if (NodeDesc.PoseVariable.IsNone())
		{
			return;
		}

		FUAFAssetInstance* VariablesOwner = Context.GetVariablesOwner();
		if (VariablesOwner == nullptr)
		{
			return;
		}
		
		if (VariablesOwner->GetVariable<FUAFValueBundle>(NodeDesc.PoseVariable, CachedVariableValue) == EPropertyBagResult::Success)
		{
			if (const IVirtualValueBundle* Impl = CachedVariableValue.GetImpl())
			{
				// Prefer grabbing a pose snapshot that can be used to validate the schema at eval time.
				if (const FPoseValueBundleSnapshot* PoseSnapshot = Impl->GetValueBundleSnapshot())
				{
					ReadPoseAnimOp.SetCachedPoseSnapshot(PoseSnapshot);
				}
				else if (const FAnimNextGraphLODPose* LODPose = Impl->GetLODPose())
				{
					// Fallback to LOD pose for providers without a value bundle that still use the legacy LOD pose path
					if (LODPose->LODPose.IsValid())
					{
						ReadPoseAnimOp.SetCachedLODPose(LODPose);
					}
				}
			}
		}
	}

#if UAF_TRACE_ENABLED
	FString FUAFReadPoseFromVariableNode::GetDebugName() const
	{
		return FString::Printf(TEXT("Read Pose From Variable: %s"), *NodeDesc.PoseVariable.GetName().ToString());
	}

	UStruct* FUAFReadPoseFromVariableNode::GetDebugStruct() const
	{
		return FUAFReadPoseFromVariableNodeDesc::StaticStruct();
	}
#endif
}
