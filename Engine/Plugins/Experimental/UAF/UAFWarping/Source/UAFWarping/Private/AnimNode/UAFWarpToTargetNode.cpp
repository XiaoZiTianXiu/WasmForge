// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFWarpToTargetNode.h"
#include "Animation/AnimRootMotionProvider.h"
#include "AnimNextWarpingLog.h"
#include "Module/UAFMeshTransformComponent.h"
#include "TwoBoneIK.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodes/UAFRootTransform.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/ValueRuntime/Transformers/BoneSpace.h"
#include "VisualLogger/VisualLogger.h"

namespace UE::UAF
{

FUAFWarpToTargetPostAnimOp::FUAFWarpToTargetPostAnimOp()
	: FUAFAnimOp(1, 1)
{
	InitializeAs<FUAFWarpToTargetPostAnimOp>();
}

void FUAFWarpToTargetPostAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
{
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "RootBoneTransform", FStructView::Make(RootBoneTransform));
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "TargetRootBoneTransform", FStructView::Make(TargetRootBoneTransform));

	const FUAFAnimOpValueEvaluationContext& AnimOpEvaluationContext = Evaluator.GetActiveEvaluationContext();

	const USkeleton* Skeleton = AnimOpEvaluationContext.GetSkeleton();
	FPoseValueBundleCoWRef* InputRef = Evaluator.GetEvaluationStack().PeekMutable();
	FPoseValueBundle& ValueBundle = InputRef->GetMutable();

	if (ValueBundle.IsEmpty())
	{
		return;
	}

	const FTypedSetSchema* AttributeTypedSet = ValueBundle.GetNamedSet().FindTypedSet<FTransformAnimationAttribute>();
	if (AttributeTypedSet == nullptr)
	{
		UE_LOGF(LogAnimNextWarping, Error, "FUAFWarpToTargetPostAnimOp::EvaluateValues, AttributeTypedSet not found");
		return;
	}

	const FAttributeSetIndex SetIndex = AttributeTypedSet->FindIndex(UE::Anim::IAnimRootMotionProvider::AttributeName);
	if (!SetIndex)
	{
		UE_LOGF(LogAnimNextWarping, Error, "FUAFWarpToTargetPostAnimOp::EvaluateValues, SetIndex for IAnimRootMotionProvider not found");
		return;
	}

	// This attribute is present within the current named set
	const FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<FTransformAnimationAttribute>();
	TBoundValueMap<FTransformAnimationAttribute>* Map = ValueBundle.GetBoundValueMaps().Find<FTransformAnimationAttribute>(MappingKey);

	if (!Map)
	{
		UE_LOGF(LogAnimNextWarping, Error, "FUAFWarpToTargetPostAnimOp::EvaluateValues, This attribute exists within our named set but isn't present in the output value bundle");
		return;
	}

	const FTransform RootMotionTransform = TargetRootBoneTransform.GetRelativeTransform(RootBoneTransform);
	Map->SetValue(SetIndex, FTransformAnimationAttribute{ RootMotionTransform });
	
#if ENABLE_VISUAL_LOG && ENABLE_ANIM_DEBUG
	if (FVisualLogger::IsRecording())
	{
		if (const UObject* VLogObject = Evaluator.GetHostObject())
		{
			UE_VLOG_COORDINATESYSTEM(VLogObject, "WarpToTarget", Display, RootBoneTransform.GetLocation(), RootBoneTransform.GetRotation().Rotator(), 10.f, FColor::Red, 1, TEXT(""));
			UE_VLOG_COORDINATESYSTEM(VLogObject, "WarpToTarget", Display, TargetRootBoneTransform.GetLocation(), TargetRootBoneTransform.GetRotation().Rotator(), 50.f, FColor::Green, 1, TEXT(""));
		}
	}
#endif // ENABLE_VISUAL_LOG && ENABLE_ANIM_DEBUG
}

///////////////////////////////////////////////////////////
// FUAFWarpToTargetNode
FUAFWarpToTargetNode::FUAFWarpToTargetNode(FUAFAnimGraphUpdateContext& Context, const FUAFWarpToTargetNodeDesc& InData)
	: FUAFModifierAnimNode(Context)
	, Data(InData)
{
	InitializeAs<FUAFWarpToTargetNode>(Context);
	InitializeModifier(Context, InData);

	PostAnimOp.SetDebugOwner(this);

	SetPostAnimOp(&PostAnimOp);
}

void FUAFWarpToTargetNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
{
	PostAnimOp.RootBoneTransform = GetRootTransformWorld(Context, GetCachedComponent<FUAFMeshTransformComponent>());
	PostAnimOp.TargetRootBoneTransform = Data.TargetRootBoneTransform.GetValue(Context.GetVariablesOwner());
}

#if UAF_TRACE_ENABLED
FString FUAFWarpToTargetNode::GetDebugName() const
{
	static FString Name("Warp To Target");
	return Name;
}

UStruct* FUAFWarpToTargetNode::GetDebugStruct() const
{
	return FUAFWarpToTargetNodeDesc::StaticStruct();
}
#endif

FUAFAnimNodePtr FUAFWarpToTargetNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
{
	return MakeAnimNode<FUAFWarpToTargetNode>(Context, *this);
}

} // namespace UE::UAF
