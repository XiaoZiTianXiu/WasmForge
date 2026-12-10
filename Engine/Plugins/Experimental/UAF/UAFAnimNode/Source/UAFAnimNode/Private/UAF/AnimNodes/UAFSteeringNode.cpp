// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFSteeringNode.h"

#include "Module/UAFMeshTransformComponent.h"
#include "UAF/AnimNodes/IUAFRootMotionProvider.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimNodes/UAFRootTransform.h"

namespace UE::UAF
{
FUAFAnimNodePtr FUAFSteeringNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
{
	return MakeAnimNode<FUAFSteeringNode>(Context, *this);
}

FUAFSteeringNode::FUAFSteeringNode(FUAFAnimGraphUpdateContext& Context, const FUAFSteeringNodeDesc& InData, const FUAFAnimNodePtr& Child)
	: FUAFModifierAnimNode(Context)
	, Data(InData)
{
	InitializeAs<FUAFSteeringNode>(Context);
	InitializeModifier(Context, InData, Child);

	OverlayWeight.Initialize(Context, InData);

	if (OverlayWeight.IsWeightEvaluationOnly())
	{
		// The AnimOp reads the alpha off the pose during evaluation, so hand it the resolved name.
		// Initialize reports a name nobody set, and the AnimOp treats one it cannot find as zero weight
		SteeringAnimOp.bUseAlphaAttribute = true;
		SteeringAnimOp.AlphaAttributeName = OverlayWeight.GetAlphaAttributeName();
	}

	const FUAFAnimNodePtr& ChildNode = GetChild();
	SteeringAnimOp.RootMotionProvider = ChildNode->FindInterface<IUAFRootMotionProvider>();
	SteeringAnimOp.Timeline = ChildNode->FindInterface<IUAFAnimNodeTimeline>();

	SetPostAnimOp(&SteeringAnimOp);

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
	RegisterInterfaceCache(CachedRootMotionProviderInterface);
	RegisterInterfaceCache(CachedTimelineInterface);
#endif
}

#if UAF_TRACE_ENABLED
FString FUAFSteeringNode::GetDebugName() const
{
	static FString SteeringNodeName("Steering");
	return SteeringNodeName;
}

UStruct* FUAFSteeringNode::GetDebugStruct() const
{
	return FUAFSteeringNodeDesc::StaticStruct();
}
#endif // UAF_TRACE_ENABLED

void FUAFSteeringNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
{
	// Update Op with bindable values
	SteeringAnimOp.Alpha = OverlayWeight.Update(Context, Data);
	SteeringAnimOp.AnimatedTargetTime = Data.AnimatedTargetTime.GetValue(Context.GetVariablesOwner());
	SteeringAnimOp.DisableAdditiveBelowSpeed = Data.DisableAdditiveBelowSpeed.GetValue(Context.GetVariablesOwner());
	SteeringAnimOp.DisableSteeringBelowSpeed = Data.DisableSteeringBelowSpeed.GetValue(Context.GetVariablesOwner());
	SteeringAnimOp.TargetOrientation = Data.TargetOrientation.GetValue(Context.GetVariablesOwner());
	SteeringAnimOp.RootBoneTransform = GetRootTransformWorld(Context, GetCachedComponent<FUAFMeshTransformComponent>());
	SteeringAnimOp.ProceduralTargetTime = Data.ProceduralTargetTime.GetValue(Context.GetVariablesOwner());
	SteeringAnimOp.RootMotionAngleThresholdDegrees = Data.RootMotionAngleThresholdDegrees.GetValue(Context.GetVariablesOwner());
	SteeringAnimOp.MinScaleRatio = Data.MinScaleRatio.GetValue(Context.GetVariablesOwner());
	SteeringAnimOp.MaxScaleRatio = Data.MaxScaleRatio.GetValue(Context.GetVariablesOwner());

	if (!OverlayWeight.IsWeightEvaluationOnly())
	{
		// Skip the trace in Curve mode. Alpha holds the full weight that mode reports, which would read
		// as steering at full strength. The AnimOp traces EffectiveAlpha once it reads the attribute
		UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "OverlayWeight", SteeringAnimOp.Alpha);
	}

	FUAFAnimNode::PreUpdate(Context);
}

void FUAFSteeringNode::PostUpdate(FUAFAnimGraphUpdateContext& Context)
{
	SCOPED_NAMED_EVENT(AnimNode_Steering_PostUpdate, FColor::Red);

	FUAFAnimNode::PostUpdate(Context);

	SteeringAnimOp.DeltaTime = Context.GetDeltaTime();

	// Update interfaces: they can change in PreUpdate for e.g. transitions
	const FUAFAnimNodePtr& ChildNode = GetChild();

#if UE_UAF_ENABLE_ANIM_NODE_INTERFACE_CACHING
	SteeringAnimOp.RootMotionProvider = ChildNode->FindInterface<IUAFRootMotionProvider>(CachedRootMotionProviderInterface);
	SteeringAnimOp.Timeline = ChildNode->FindInterface<IUAFAnimNodeTimeline>(CachedTimelineInterface);
#else
	SteeringAnimOp.RootMotionProvider = ChildNode->FindInterface<IUAFRootMotionProvider>();
	SteeringAnimOp.Timeline = ChildNode->FindInterface<IUAFAnimNodeTimeline>();
#endif
}
}
