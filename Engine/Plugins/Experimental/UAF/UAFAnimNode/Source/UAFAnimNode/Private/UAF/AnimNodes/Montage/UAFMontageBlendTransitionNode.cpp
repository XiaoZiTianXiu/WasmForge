// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/Montage/UAFMontageBlendTransitionNode.h"

#include "UAF/AnimNodes/Montage/UAFMontageSlotNode.h"

namespace UE::UAF
{
	FUAFMontageBlendTransitionNode::FUAFMontageBlendTransitionNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr InSource, FUAFAnimNodePtr InTarget, const int32 InMontageInstanceID)
		: FUAFMontageTransitionNodeBase(Context, InSource, InTarget, InMontageInstanceID)
	{
		InitializeAs<FUAFMontageBlendTransitionNode>(Context);
		
		BlendAnimOp.SetBlendOption(EAlphaBlendOption::Linear);
		SetPostAnimOp(&BlendAnimOp);
	}

	void FUAFMontageBlendTransitionNode::AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector)
	{
		FUAFMontageBlendTransitionNode* That = static_cast<FUAFMontageBlendTransitionNode*>(This);
		Collector.AddPropertyReferencesWithStructARO(FUAFBlendTwoAnimOp::StaticStruct(), &That->BlendAnimOp);
		Collector.AddPropertyReferencesWithStructARO(FUAFPerBoneBlendAnimOp::StaticStruct(), &That->PerBoneBlendAnimOp);
	}

	void FUAFMontageBlendTransitionNode::UpdateBlendOp(const FMontageBlendData& InBlendData)
	{
		if (InBlendData.NormalizedBoneWeights.Num() > 0)
		{
			PerBoneBlendAnimOp.SetSkeleton(InBlendData.GetSkeleton());
			PerBoneBlendAnimOp.SetBoneWeights(InBlendData.NormalizedBoneWeights);
			PerBoneBlendAnimOp.SetUniformWeight(InBlendData.NormalizedMontageWeight);
			if (GetPostAnimOp() != &PerBoneBlendAnimOp)
			{
				SetPostAnimOp(&PerBoneBlendAnimOp);
			}
		}
		else
		{
			BlendAnimOp.SetInterpolationAlpha(InBlendData.NormalizedMontageWeight);
			if (GetPostAnimOp() != &BlendAnimOp)
			{
				SetPostAnimOp(&BlendAnimOp);
			}
		}
	}
	
	void FUAFMontageBlendTransitionNode::ResetBlendOp()
	{
		if (GetPostAnimOp() == &PerBoneBlendAnimOp)
		{
			PerBoneBlendAnimOp.SetUniformWeight(0.0f);
		}
		else
		{
			BlendAnimOp.SetInterpolationAlpha(0.0f);
		}
	}
}
