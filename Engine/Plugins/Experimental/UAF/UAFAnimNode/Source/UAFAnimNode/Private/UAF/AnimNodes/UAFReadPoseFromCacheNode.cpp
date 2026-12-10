// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFReadPoseFromCacheNode.h"

namespace UE::UAF
{
	FUAFAnimNodePtr FUAFReadPoseFromCacheNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFReadPoseFromCacheNode>(Context, *this);
	}

	FUAFReadPoseFromCacheNode::FUAFReadPoseFromCacheNode(FUAFAnimGraphUpdateContext& Context, const FUAFReadPoseFromCacheNodeDesc& InDesc)
	: FUAFAnimNode(Context)
	{
		InitializeAs<FUAFReadPoseFromCacheNode>(Context);

		PushCachedPoseAnimOp.SetCachedPoseKey(FUAFCachedPoseKey::FromName(InDesc.CachedPoseName.GetValue(Context.GetVariablesOwner())));
		SetPostAnimOp(&PushCachedPoseAnimOp);
	}

#if UAF_TRACE_ENABLED
	FString FUAFReadPoseFromCacheNode::GetDebugName() const
	{
		static const FString Name("Read Pose From Cache");
		return Name;
	}

	UStruct* FUAFReadPoseFromCacheNode::GetDebugStruct() const
	{
		return FUAFReadPoseFromCacheNodeDesc::StaticStruct();
	}
#endif
}
