// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFWritePoseToCacheNode.h"

namespace UE::UAF
{
	FUAFAnimNodePtr FUAFWritePoseToCacheNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFWritePoseToCacheNode>(Context, *this);
	}

	FUAFWritePoseToCacheNode::FUAFWritePoseToCacheNode(FUAFAnimGraphUpdateContext& Context, const FUAFWritePoseToCacheNodeDesc& InDesc)
	: FUAFModifierAnimNode(Context)
	{
		InitializeAs<FUAFWritePoseToCacheNode>(Context);
		InitializeModifier(Context, InDesc);

		const FUAFCachedPoseKey CachedPoseKey = FUAFCachedPoseKey::FromName(InDesc.CachedPoseName.GetValue(Context.GetVariablesOwner()));
		CachePoseAnimOp.SetCachedPoseKey(CachedPoseKey);
		PushCachedPoseAnimOp.SetCachedPoseKey(CachedPoseKey);

		CachePoseOps.Add(&CachePoseAnimOp);
		if (InDesc.bAutoPushCachedPoseReference)
		{
			CachePoseOps.Add(&PushCachedPoseAnimOp);
		}

		CachePoseAnimOpsView = FUAFAnimOpArrayView::Make(CachePoseOps);
		SetPostAnimOp(&CachePoseAnimOpsView);
	}

#if UAF_TRACE_ENABLED
	FString FUAFWritePoseToCacheNode::GetDebugName() const
	{
		static const FString Name("Write Pose To Cache");
		return Name;
	}

	UStruct* FUAFWritePoseToCacheNode::GetDebugStruct() const
	{
		return FUAFWritePoseToCacheNodeDesc::StaticStruct();
	}
#endif
}
