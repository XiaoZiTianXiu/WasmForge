// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFAlignWarpAnimNode.h"

#include "Animation/AnimRootMotionProvider.h"
#include "AnimNextWarpingLog.h"
#include "Module/AnimNextModuleInstance.h"
#include "Module/UAFMeshTransformComponent.h"
#include "Notify/UAFNotifyPayload.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimNodes/UAFRootTransform.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "VisualLogger/VisualLogger.h"

namespace UE::UAF
{

namespace AlignWarpPrivate
{
	// Namespaced names this node's requests publish under and the op reads back. Fixed per node
	// (only one align node is active at a time; the requests' Add mode ensures if that is violated).
	static const FName FinalTargetPoseName(TEXT("UAF::Warping::FinalTargetPose"));
	static const FName RemainingRootMotionName(TEXT("UAF::Warping::RemainingRootMotionDelta"));
}

FUAFAlignWarpPostAnimOp::FUAFAlignWarpPostAnimOp()
	: FUAFAnimOp(1, 1)
{
	InitializeAs<FUAFAlignWarpPostAnimOp>();
}

void FUAFAlignWarpPostAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
{
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "AccumulatedTime", AccumulatedTime);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "StartTime", StartTime);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "EndTime", EndTime);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "WarpRotation", bWarpRotation);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "WarpTranslation", bWarpTranslation);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "RootBoneTransform", FStructView::Make(RootBoneTransform));
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "AlignBoneTransform", FStructView::Make(AlignBoneTransform));

	if (AccumulatedTime < StartTime || AccumulatedTime > EndTime)
	{
		return;
	}

	FPoseValueBundleCoWRef* InputRef = Evaluator.GetEvaluationStack().PeekMutable();
	FPoseValueBundle& ValueBundle = InputRef->GetMutable();

	if (ValueBundle.IsEmpty())
	{
		return;
	}

	const FTypedSetSchema* AttributeTypedSet = ValueBundle.GetNamedSet().FindTypedSet<FTransformAnimationAttribute>();
	if (!AttributeTypedSet)
	{
		UE_LOGF(LogAnimNextWarping, Error, "FUAFAlignWarpPostAnimOp::EvaluateValues, AttributeTypedSet not found");
		return;
	}

	const FAttributeSetIndex SetIndex = AttributeTypedSet->FindIndex(UE::Anim::IAnimRootMotionProvider::AttributeName);
	if (!SetIndex)
	{
		UE_LOGF(LogAnimNextWarping, Error, "FUAFAlignWarpPostAnimOp::EvaluateValues, SetIndex for IAnimRootMotionProvider not found");
		return;
	}

	// This attribute is present within the current named set
	const FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<FTransformAnimationAttribute>();
	TBoundValueMap<FTransformAnimationAttribute>* Map = ValueBundle.GetBoundValueMaps().Find<FTransformAnimationAttribute>(MappingKey);

	if (!Map)
	{
		UE_LOGF(LogAnimNextWarping, Error, "FUAFAlignWarpPostAnimOp::EvaluateValues, This attribute exists within our named set but isn't present in the output value bundle");
		return;
	}

	// Warp target: walk the authored align transform back by where the requested value will be
	// at the window end, relative to the source's current root-motion frame - the align bone
	// when its request was fulfilled, otherwise the root via the remaining root-motion delta.
	// Neither available = sources could not fulfill this frame - leave the pose unwarped (ops
	// fall back safely, never crash).
	FTransform WantedRootBoneTransform;
	bool bHasWarpTarget = false;

	if (!TargetPoseName.IsNone())
	{
		const TUnboundValueMap<FTransformAnimationAttribute>* BoneResultMap = ValueBundle.GetUnboundValueMaps().Find<FTransformAnimationAttribute>();
		const FTransformAnimationAttribute* WindowEndAlignBone = BoneResultMap != nullptr ? BoneResultMap->Find(TargetPoseName) : nullptr;
		if (WindowEndAlignBone != nullptr)
		{
			WantedRootBoneTransform = WindowEndAlignBone->Value.Inverse() * AlignBoneTransform;
			bHasWarpTarget = true;
		}
	}

	if (!bHasWarpTarget)
	{
		const TUnboundValueMap<FTransformAnimationAttribute>* RemainingMap = ValueBundle.GetUnboundValueMaps().Find<FTransformAnimationAttribute>();
		const FTransformAnimationAttribute* RemainingRootMotion = RemainingMap != nullptr ? RemainingMap->Find(RemainingRootMotionName) : nullptr;
		if (RemainingRootMotion == nullptr)
		{
			return;
		}

		WantedRootBoneTransform = RemainingRootMotion->Value.Inverse() * AlignBoneTransform;
	}

	if (!bWarpAlignErrorValid)
	{
		// @todo: fix WarpAlignErrorTransform capture timing. The error is snapshotted on the first frame the window is active and the pose request is fulfilled. If fulfillment lags a frame or two,   
		//        Alpha is already > 0 at capture, so the ease-out is compressed into the remaining window and can pop. Fine for experimental, but worth a comment noting the assumption that fulfillment lands
		//        at/near window start — or capture relative to the current Alpha

		// now that we have valid bone transform we can calculate the initial warp alignment error
		WarpAlignErrorTransform = RootBoneTransform.GetRelativeTransform(WantedRootBoneTransform);
		bWarpAlignErrorValid = true;
	}

	float Alpha = 0.f;
	const float TotalTime = EndTime - StartTime;
	if (TotalTime > 0.f)
	{
		const float DeltaTime = AccumulatedTime - StartTime;
		Alpha = FMath::Clamp(DeltaTime / TotalTime, 0.f, 1.f);
	}

	Alpha = FAlphaBlend::AlphaToBlendOption(Alpha, AddTranslationEasingFunc, AddTranslationEasingCurve);

	FTransform BlendedWarpAlignErrorTransform;
	BlendedWarpAlignErrorTransform.Blend(WarpAlignErrorTransform, FTransform::Identity, Alpha);

	const FTransform CurrentRootBoneTransform = BlendedWarpAlignErrorTransform * WantedRootBoneTransform;

	FTransform RootMotionTransform = CurrentRootBoneTransform.GetRelativeTransform(RootBoneTransform);
	if (!bWarpRotation || !bWarpTranslation)
	{
		// Preserve this frame's authored deltas for the disabled components, not identity or the character's world transform.
		const FTransform IncomingRootMotion = Map->GetValue(SetIndex).Value;
		if (!bWarpRotation)
		{
			RootMotionTransform.SetRotation(IncomingRootMotion.GetRotation());
		}
		if (!bWarpTranslation)
		{
			RootMotionTransform.SetTranslation(IncomingRootMotion.GetTranslation());
		}
		RootMotionTransform.SetScale3D(IncomingRootMotion.GetScale3D());
	}
	Map->SetValue(SetIndex, FTransformAnimationAttribute{ RootMotionTransform });

#if ENABLE_VISUAL_LOG && ENABLE_ANIM_DEBUG
	if (FVisualLogger::IsRecording())
	{
		if (const UObject* VLogObject = Evaluator.GetHostObject())
		{
			UE_VLOG_COORDINATESYSTEM(VLogObject, "AlignWarp", Display, RootBoneTransform.GetLocation(), RootBoneTransform.GetRotation().Rotator(), 20.f, FColor::Orange, 1, TEXT(""));
			UE_VLOG_SPHERE(VLogObject, "AlignWarp", Display, RootBoneTransform.GetLocation(), 3.f, FColor::Orange, TEXT(""));

			UE_VLOG_COORDINATESYSTEM(VLogObject, "AlignWarp", Display, CurrentRootBoneTransform.GetLocation(), CurrentRootBoneTransform.GetRotation().Rotator(), 20.f, FColor::Red, 1, TEXT(""));
			UE_VLOG_SPHERE(VLogObject, "AlignWarp", Display, CurrentRootBoneTransform.GetLocation(), 3.f, FColor::Red, TEXT(""));

			UE_VLOG_COORDINATESYSTEM(VLogObject, "AlignWarp", Display, AlignBoneTransform.GetLocation(), AlignBoneTransform.GetRotation().Rotator(), 20.f, FColor::Green, 1, TEXT(""));
			UE_VLOG_SPHERE(VLogObject, "AlignWarp", Display, AlignBoneTransform.GetLocation(), 3.f, FColor::Green, TEXT(""));

			UE_VLOG_COORDINATESYSTEM(VLogObject, "AlignWarp", Display, WantedRootBoneTransform.GetLocation(), WantedRootBoneTransform.GetRotation().Rotator(), 20.f, FColor::Blue, 1, TEXT(""));
			UE_VLOG_SPHERE(VLogObject, "AlignWarp", Display, WantedRootBoneTransform.GetLocation(), 3.f, FColor::Blue, TEXT(""));
		}
	}
#endif // ENABLE_VISUAL_LOG && ENABLE_ANIM_DEBUG
}

///////////////////////////////////////////////////////////
// FUAFAlignWarpAnimNode
FUAFAlignWarpAnimNode::FUAFAlignWarpAnimNode(FUAFAnimGraphUpdateContext& Context, const FUAFAlignWarpAnimNodeDesc& InData, const FUAFAnimNodePtr& Child)
	: FUAFModifierAnimNode(Context)
	, Data(InData)
{
	InitializeAs<FUAFAlignWarpAnimNode>(Context);
	InitializeModifier(Context, InData, Child);

	PostAnimOp.SetDebugOwner(this);
	SetPostAnimOp(&PostAnimOp);

	if (FUAFPoseAttributeRequestComponent* RequestComponent = GetCachedComponent<FUAFPoseAttributeRequestComponent>())
	{
		// setting up the requests with a non zero SampleOffsetTime, that'll be updated to the correct value from the timeline during PostUpdate
		if (Data.AlignBoneLabel.LabelReference.LabelCollection != nullptr)
		{
			FInstancedStruct Request;
			Request.InitializeAs<FUAFBoneAttributeRequest>(AlignWarpPrivate::FinalTargetPoseName);
			FUAFBoneAttributeRequest& BoneRequest = Request.GetMutable<FUAFBoneAttributeRequest>();
			BoneRequest.SampleOffsetTime = UE_KINDA_SMALL_NUMBER;
			BoneRequest.Mode = EUAFPoseAttributeRequestMode::Add;
			BoneRequest.BoneLabel = Data.AlignBoneLabel;
			BoneRequestHandle = RequestOwner.AddRequest(*RequestComponent, this, MoveTemp(Request));
		}

		FInstancedStruct Request;
		Request.InitializeAs<FUAFRootMotionDeltaRequest>(AlignWarpPrivate::RemainingRootMotionName);
		FUAFRootMotionDeltaRequest& RootMotionRequest = Request.GetMutable<FUAFRootMotionDeltaRequest>();
		RootMotionRequest.SampleOffsetTime = UE_KINDA_SMALL_NUMBER;
		RootMotionRequest.Mode = EUAFPoseAttributeRequestMode::Add;
		RootMotionRequestHandle = RequestOwner.AddRequest(*RequestComponent, this, MoveTemp(Request));
	}
}

void FUAFAlignWarpAnimNode::PostUpdate(FUAFAnimGraphUpdateContext& Context)
{
	// Time comes from our child subtree's timeline (the injection chain nests us above the
	// site's Base); no fallback exists.
	const IUAFAnimNodeTimeline* Timeline = nullptr;
	if (const FUAFAnimNodePtr& Child = GetChild())
	{
		Timeline = Child->FindInterface<IUAFAnimNodeTimeline>();
	}
	if (!ensureMsgf(Timeline != nullptr, TEXT("Align Warp injected above a subtree that exposes no timeline; warping requires one.")))
	{
		PostAnimOp.bWarpAlignErrorValid = false;
		PostAnimOp.AccumulatedTime = -1.f;
		PostAnimOp.StartTime = UE_KINDA_SMALL_NUMBER;
		PostAnimOp.EndTime = UE_KINDA_SMALL_NUMBER;
		return;
	}

	FUAFAnimNodeTimelineState TimelineState;
	Timeline->GetTimelineState(TimelineState);

	PostAnimOp.AccumulatedTime = TimelineState.CurrentTime;
	PostAnimOp.StartTime = Data.SpanStartTime;
	PostAnimOp.EndTime = Data.SpanEndTime;
	PostAnimOp.TargetPoseName = AlignWarpPrivate::FinalTargetPoseName;
	PostAnimOp.RemainingRootMotionName = AlignWarpPrivate::RemainingRootMotionName;

	PostAnimOp.bWarpRotation = Data.bWarpRotation;
	PostAnimOp.bWarpTranslation = Data.bWarpTranslation;
	PostAnimOp.AddTranslationEasingFunc = Data.AddTranslationEasingFunc;
	PostAnimOp.AddTranslationEasingCurve = Data.AddTranslationEasingCurve;

	PostAnimOp.RootBoneTransform = GetRootTransformWorld(Context, GetCachedComponent<FUAFMeshTransformComponent>());
	const FTransform AlignBoneTransformValue = Data.AlignBoneTransform.GetValue(Context.GetVariablesOwner());
	const FTransform AlignBoneTransformOffsetValue = Data.AlignBoneTransformOffset.GetValue(Context.GetVariablesOwner());
	PostAnimOp.AlignBoneTransform = AlignBoneTransformOffsetValue * AlignBoneTransformValue;

	// Consumed by the request reconcile that follows in PreUpdate.
	const float RequestSecondsToWindowEnd = Data.SpanEndTime - TimelineState.CurrentTime;

	FUAFPoseAttributeRequestComponent* RequestComponent = GetCachedComponent<FUAFPoseAttributeRequestComponent>();
	if (RequestSecondsToWindowEnd <= 0.f || RequestComponent == nullptr || !RequestOwner.HasRequests())
	{
		return;
	}

	// Write-through: the shared payload updates in place, no revision bump, so the bound fulfiller
	// reads the fresh offset at eval this frame. Stale/invalid handles no-op.
	RequestComponent->UpdateRequestSampleOffset(BoneRequestHandle, RequestSecondsToWindowEnd);
	RequestComponent->UpdateRequestSampleOffset(RootMotionRequestHandle, RequestSecondsToWindowEnd);
}

#if UAF_TRACE_ENABLED
FString FUAFAlignWarpAnimNode::GetDebugName() const
{
	static FString Name("Align Warp");
	return Name;
}

UStruct* FUAFAlignWarpAnimNode::GetDebugStruct() const
{
	return FUAFAlignWarpAnimNodeDesc::StaticStruct();
}
#endif

FUAFAnimNodePtr FUAFAlignWarpAnimNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
{
	return MakeAnimNode<FUAFAlignWarpAnimNode>(Context, *this);
}

FUAFAnimNodePtr FUAFAlignWarpInjectedModifierDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodePtr& Child) const
{
	return MakeAnimNode<FUAFAlignWarpAnimNode>(Context, Desc, Child);
}

UUAFAlignWarpNotifyState::UUAFAlignWarpNotifyState(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

TInstancedStruct<FUAFNotifyInjectedModifierDesc> UUAFAlignWarpNotifyState::MakeModifierNodeDesc(const FUAFNotifyPayload& InPayload) const
{
	TInstancedStruct<FUAFNotifyInjectedModifierDesc> Desc;
	Desc.InitializeAs<FUAFAlignWarpInjectedModifierDesc>();
	FUAFAlignWarpAnimNodeDesc& AlignDesc = Desc.GetMutable<FUAFAlignWarpInjectedModifierDesc>().Desc;
	AlignDesc.SpanStartTime = InPayload.GetNotifyStartTime();
	AlignDesc.SpanEndTime = InPayload.GetNotifyStartTime() + InPayload.GetNotifyTotalDuration();
	AlignDesc.AlignBoneLabel = AlignBoneLabel;
	AlignDesc.AlignBoneTransform = AlignBoneTransform;
	AlignDesc.AlignBoneTransformOffset = AlignBoneTransformOffset;
	AlignDesc.bWarpRotation = bWarpRotation;
	AlignDesc.bWarpTranslation = bWarpTranslation;
	AlignDesc.AddTranslationEasingFunc = AddTranslationEasingFunc;
	AlignDesc.AddTranslationEasingCurve = AddTranslationEasingCurve;
	return Desc;
}

} // namespace UE::UAF
