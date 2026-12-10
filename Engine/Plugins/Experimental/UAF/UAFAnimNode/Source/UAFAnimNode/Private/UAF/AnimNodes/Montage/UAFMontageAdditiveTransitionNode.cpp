// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/Montage/UAFMontageAdditiveTransitionNode.h"

#include "UAF/AnimNodes/Montage/UAFMontageSlotNode.h"

namespace UE::UAF
{
	FUAFMontageAdditiveTransitionNode::FUAFMontageAdditiveTransitionNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr InSource, FUAFAnimNodePtr InTarget, const int32 InMontageInstanceID)
		: FUAFMontageTransitionNodeBase(Context, InSource, InTarget, InMontageInstanceID)
	{
		InitializeAs<FUAFMontageAdditiveTransitionNode>(Context);
		
		SetPostAnimOp(&ApplyAdditiveAnimOp);
	}

	void FUAFMontageAdditiveTransitionNode::AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector)
	{
		FUAFMontageAdditiveTransitionNode* That = static_cast<FUAFMontageAdditiveTransitionNode*>(This);
		Collector.AddPropertyReferencesWithStructARO(FUAFApplyAdditiveAnimOp::StaticStruct(), &That->ApplyAdditiveAnimOp);
		Collector.AddPropertyReferencesWithStructARO(FUAFPerBoneApplyAdditiveAnimOp::StaticStruct(), &That->PerBoneApplyAdditiveAnimOp);
	}

	void FUAFMontageAdditiveTransitionNode::UpdateBlendOp(const FMontageBlendData& InBlendData)
	{
		if (InBlendData.NormalizedBoneWeights.Num() > 0)
		{
			PerBoneApplyAdditiveAnimOp.SetSkeleton(InBlendData.GetSkeleton());
			PerBoneApplyAdditiveAnimOp.SetBoneWeights(InBlendData.NormalizedBoneWeights);
			PerBoneApplyAdditiveAnimOp.SetUniformWeight(InBlendData.NormalizedMontageWeight);
			if (GetPostAnimOp() != &PerBoneApplyAdditiveAnimOp)
			{
				SetPostAnimOp(&PerBoneApplyAdditiveAnimOp);
			}
		}
		else
		{
			ApplyAdditiveAnimOp.SetAdditiveWeight(InBlendData.NormalizedMontageWeight);
			if (GetPostAnimOp() != &ApplyAdditiveAnimOp)
			{
				SetPostAnimOp(&ApplyAdditiveAnimOp);
			}
		}
	}

	void FUAFMontageAdditiveTransitionNode::ResetBlendOp()
	{
		if (GetPostAnimOp() == &PerBoneApplyAdditiveAnimOp)
		{
			PerBoneApplyAdditiveAnimOp.SetUniformWeight(0.0f);
		}
		else
		{
			ApplyAdditiveAnimOp.SetAdditiveWeight(0.0f);
		}
	}

	bool FUAFMontageAdditiveTransitionNode::CanCompleteTransitionToTarget(const FMontageBlendData& BlendData) const
	{
		// Additives layer on top of the source and never resolve to the target when full weight is reached.
		return false;
	}
}
