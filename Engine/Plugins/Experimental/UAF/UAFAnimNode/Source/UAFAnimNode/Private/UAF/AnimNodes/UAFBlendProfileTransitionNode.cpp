// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFBlendProfileTransitionNode.h"

namespace UE::UAF
{
	FUAFAnimNodePtr FUAFBlendProfileTransitionDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr Source, FUAFAnimNodePtr Target) const
	{
		FUAFAssetInstance* VariablesOwner = Context.GetVariablesOwner();
		float ResolvedDuration = Duration.GetValue(VariablesOwner);
		if (ResolvedDuration <= 0.0f)
		{
			return Target;
		}

		const EAlphaBlendOption ResolvedBlendOption = static_cast<EAlphaBlendOption>(BlendOption.GetValue(VariablesOwner));

		// Sub-property and function bindings resolve through a plain UObject property, so they don't check the object's class.
		// A checked Cast, unlike GetValue<UUAFBlendProfile>, sends any other object to the simple transition.
		// A profile with no skeleton, such as one made at runtime, can't map its bone weights, so it takes the simple transition too.
		UUAFBlendProfile* ResolvedBlendProfile = Cast<UUAFBlendProfile>(BlendProfile.GetValue(VariablesOwner));
		if (!ResolvedBlendProfile || !ResolvedBlendProfile->GetSkeleton())
		{
			return MakeAnimNode<FUAFSimpleTransitionNode>(Context, Source, Target, ResolvedDuration, ResolvedBlendOption);
		}

		return MakeAnimNode<FUAFBlendProfileTransitionNode>(Context, Source, Target, ResolvedBlendProfile, ResolvedDuration, ResolvedBlendOption);
	}

	FUAFBlendProfileTransitionNode::FUAFBlendProfileTransitionNode(
		FUAFAnimGraphUpdateContext& Context,
		FUAFAnimNodePtr InSource,
		FUAFAnimNodePtr InTarget,
		TNonNullPtr<UUAFBlendProfile> InBlendProfile,
		float InBaseDuration,
		EAlphaBlendOption InBlendOption)
		: FUAFTimedTransitionNode(Context, InSource, InTarget, InBaseDuration, InBlendOption)
		, BlendAnimOp(InBlendProfile, InBlendOption)
	{
		checkf(InSource || InTarget, TEXT("Must have a source and/or target to generate a transition"));
		checkf(InSource != InTarget, TEXT("Cannot transition to/from the same nodes"));
		checkf(InBaseDuration > 0.0f, TEXT("Profile transition must have a positive duration"));
		InitializeAs<FUAFBlendProfileTransitionNode>(Context);

		BlendAnimOp.SetDebugOwner(this);

		SetPostAnimOp(&BlendAnimOp);
	}

	void FUAFBlendProfileTransitionNode::AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector)
	{
		FUAFBlendProfileTransitionNode* That = static_cast<FUAFBlendProfileTransitionNode*>(This);
		Collector.AddPropertyReferencesWithStructARO(FUAFBlendTwoPerValueAnimOp::StaticStruct(), &That->BlendAnimOp);
	}

	void FUAFBlendProfileTransitionNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		SCOPED_NAMED_EVENT(AnimNode_Update_UAFProfileTransitionNode, FColor::Blue);

		FUAFTimedTransitionNode::PreUpdate(Context);
		
		if (!IsComplete())
		{
			BlendAnimOp.SetLinearWeightB(GetTargetWeight());
		}
	}

#if UAF_TRACE_ENABLED
	FString FUAFBlendProfileTransitionNode::GetDebugName() const
	{
		static FString BlendProfileTransitionName("Blend Profile Transition");
		return BlendProfileTransitionName;
	}

	UStruct* FUAFBlendProfileTransitionNode::GetDebugStruct() const
	{
		return FUAFBlendProfileTransitionDesc::StaticStruct();
	}
#endif
}
