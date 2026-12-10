// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFAssetPlayerNode.h"
#include "Logging/StructuredLog.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAFAssetInstance.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimNodes/UAFNullPoseNode.h"
#include <UAF/AnimNodeCore/UAFAnimNodeFactory.h>

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFAssetPlayerNode)

namespace UE::UAF
{
namespace Private
{
	// Creates the node for Asset at the desc's start time, or the null pose if the asset has no node or the start time is invalid
	static FUAFAnimNodePtr CreateAssetNode(FUAFAnimGraphUpdateContext& Context, const FUAFAssetPlayerNodeDesc& Desc, UObject* Asset)
	{
		if (Asset == nullptr)
		{
			return MakeAnimNode<FUAFNullPoseNode>(Context);
		}

		const float StartTime = Desc.StartTime.GetValue(Context.GetVariablesOwner());
		if (!FMath::IsFinite(StartTime))
		{
			UE_LOGFMT(LogAnimation, Warning,
				"FUAFAssetPlayerNode: non-finite start time for '{Asset}', playing the null pose. Host: '{Host}'",
				("Asset", GetNameSafe(Asset)),
				("Host", GetNameSafe(Context.GetHostObject())));
			return MakeAnimNode<FUAFNullPoseNode>(Context);
		}

		FUAFAnimNodePtr AssetNode = FUAFAnimNodeFactory::CreateUAFAnimNodeFromObject(Asset, Context);
		if (!AssetNode.IsValid())
		{
			return MakeAnimNode<FUAFNullPoseNode>(Context);
		}

		if (StartTime != 0.0f)
		{
			if (IUAFAnimNodeTimeline* Timeline = AssetNode->FindInterface<IUAFAnimNodeTimeline>())
			{
				Timeline->SetTimelineInitParams({EUAFAnimNodeTimelineInitType::Time, StartTime});
			}
		}

		return AssetNode;
	}
}

FUAFAssetPlayerNode::FUAFAssetPlayerNode(FUAFAnimGraphUpdateContext& Context, const FUAFAssetPlayerNodeDesc& InDesc)
	: FUAFBlendStackNode(Context)
	, Desc(InDesc)
{
	InitializeAs<FUAFAssetPlayerNode>(Context);

	UpdateChildNode(Context);
}

void FUAFAssetPlayerNode::UpdateChildNode(FUAFAnimGraphUpdateContext& Context)
{
	UObject* NewAsset = Desc.Asset.GetValue(Context.GetVariablesOwner());

	UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "Asset", NewAsset);

	if (!HasValidChild() || NewAsset != CurrentAsset)
	{
		CurrentAsset = NewAsset;

		TransitionTo(Context, Private::CreateAssetNode(Context, Desc, NewAsset), Desc.Transition.GetPtr());
	}
}

void FUAFAssetPlayerNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
{
	FUAFBlendStackNode::PreUpdate(Context);

	UpdateChildNode(Context);
}

#if UAF_TRACE_ENABLED

FString FUAFAssetPlayerNode::GetDebugName() const
{
	static FString AssetPlayerName("Asset Player");
	return AssetPlayerName;
}

UStruct* FUAFAssetPlayerNode::GetDebugStruct() const
{
	return FUAFAssetPlayerNodeDesc::StaticStruct();
}

#endif


FUAFAnimNodePtr FUAFAssetPlayerNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
{
	if (EvaluationFrequency == EBlendStackEvaluationFrequency::OnCreate || !Asset.HasBinding())
	{
		return Private::CreateAssetNode(Context, *this, Asset.GetValue(Context.GetVariablesOwner()));
	}

	return MakeAnimNode<FUAFAssetPlayerNode>(Context, *this);
}
}
