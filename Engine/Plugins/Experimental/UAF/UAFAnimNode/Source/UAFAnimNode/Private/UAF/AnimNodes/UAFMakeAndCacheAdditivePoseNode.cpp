// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFMakeAndCacheAdditivePoseNode.h"

namespace UE::UAF
{
	FUAFAnimNodePtr FUAFMakeAndCacheAdditivePoseNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFMakeAndCacheAdditivePoseNode>(Context, *this);
	}

#if WITH_EDITORONLY_DATA
	TInstancedStruct<FUAFAnimNodeDesc> FUAFMakeAndCacheAdditivePoseNodeDesc::Upgrade(TConstArrayView<FName> ConnectedInputNames) const
	{
		// Unset means local space, which is what AdditiveSpace already defaults to.
		if (!bCreateMeshSpaceAdditive_DEPRECATED)
		{
			return TInstancedStruct<FUAFAnimNodeDesc>();
		}

		FUAFMakeAndCacheAdditivePoseNodeDesc Upgraded = *this;
		Upgraded.AdditiveSpace = EUAFAdditiveSpace::Mesh;
		Upgraded.bCreateMeshSpaceAdditive_DEPRECATED = false;
		return TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFMakeAndCacheAdditivePoseNodeDesc>(MoveTemp(Upgraded));
	}
#endif

	FUAFMakeAndCacheAdditivePoseNode::FUAFMakeAndCacheAdditivePoseNode(FUAFAnimGraphUpdateContext& Context, const FUAFMakeAndCacheAdditivePoseNodeDesc& InDesc)
	: FUAFModifierAnimNode(Context)
	{
		InitializeAs<FUAFMakeAndCacheAdditivePoseNode>(Context);
		InitializeModifier(Context, InDesc);

		PushCachedPoseAnimOp.SetCachedPoseKey(FUAFCachedPoseKey::FromName(InDesc.CachedPoseName.GetValue(Context.GetVariablesOwner())));
		CacheAdditivePoseAnimOp.SetCachedPoseKey(FUAFCachedPoseKey::FromName(InDesc.AdditiveCachedPoseName.GetValue(Context.GetVariablesOwner())));

		MakeDynamicAdditiveAnimOp.SetAdditiveSpace(InDesc.AdditiveSpace);

		if (InDesc.bKeepPoseOnStack)
		{
			MakeAndCacheAnimOps.Add(&DuplicateSourceAnimOp);
		}
		MakeAndCacheAnimOps.Add(&PushCachedPoseAnimOp);
		if (InDesc.CachedPoseMakeAdditiveRole == EUAFMakeDynamicAdditivePoseRole::Base)
		{
			MakeAndCacheAnimOps.Add(&SwapBaseAndSourceAnimOp);
		}
		MakeAndCacheAnimOps.Add(&MakeDynamicAdditiveAnimOp);
		MakeAndCacheAnimOps.Add(&CacheAdditivePoseAnimOp);

		MakeAndCacheAdditiveAnimOpsView = FUAFAnimOpArrayView::Make(MakeAndCacheAnimOps);
		SetPostAnimOp(&MakeAndCacheAdditiveAnimOpsView);
	}

#if UAF_TRACE_ENABLED
	FString FUAFMakeAndCacheAdditivePoseNode::GetDebugName() const
	{
		static const FString Name("Make And Cache Additive Pose");
		return Name;
	}

	UStruct* FUAFMakeAndCacheAdditivePoseNode::GetDebugStruct() const
	{
		return FUAFMakeAndCacheAdditivePoseNodeDesc::StaticStruct();
	}
#endif
}
