// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFPoseSearchInteractionAlignNode.h"

#include "Animation/AnimRootMotionProvider.h"
#include "Notify/UAFNotifyPayload.h"
#include "PoseSearch/MultiAnimAsset.h"
#include "PoseSearch/PoseSearchContext.h"
#include "PoseSearch/PoseSearchDefines.h"
#include "PoseSearch/PoseSearchInteractionSubsystem.h"
#include "PoseSearch/PoseSearchInteractionUtils.h"
#include "PoseSearch/PoseSearchResult.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/Attributes/EngineAttributes.h"
#include "VisualLogger/VisualLogger.h"

namespace UE::UAF
{

FUAFPoseSearchInteractionAlignPostAnimOp::FUAFPoseSearchInteractionAlignPostAnimOp()
	: FUAFAnimOp(1, 1)
{
	InitializeAs<FUAFPoseSearchInteractionAlignPostAnimOp>();
}

void FUAFPoseSearchInteractionAlignPostAnimOp::EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator)
{
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "Enabled", bEnabled);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "Alpha", Alpha);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "WarpRotation", bWarpRotation);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "WarpTranslation", bWarpTranslation);
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "ContextTransform", FStructView::Make(ContextTransform));
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "WarpStart", FStructView::Make(WarpStart));
	UAF_TRACE_ANIM_VALUE(Evaluator.DebugContext, GetDebugInstanceId(), "WarpEnd", FStructView::Make(WarpEnd));

	if (!bEnabled)
	{
		return;
	}

	FPoseValueBundleCoWRef* InputRef = Evaluator.GetEvaluationStack().PeekMutable();
	if (!InputRef)
	{
		return;
	}

	FPoseValueBundle& ValueBundle = InputRef->GetMutable();
	if (ValueBundle.IsEmpty())
	{
		return;
	}

	const FTypedSetSchema* AttributeTypedSet = ValueBundle.GetNamedSet().FindTypedSet<FTransformAnimationAttribute>();
	if (!AttributeTypedSet)
	{
		return;
	}

	const FAttributeSetIndex RootMotionSetIndex = AttributeTypedSet->FindIndex(UE::Anim::IAnimRootMotionProvider::AttributeName);
	if (!RootMotionSetIndex.IsValid())
	{
		return;
	}

	const FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo<FTransformAnimationAttribute>();
	TBoundValueMap<FTransformAnimationAttribute>* Map = ValueBundle.GetBoundValueMaps().Find<FTransformAnimationAttribute>(MappingKey);
	if (!Map)
	{
		return;
	}

	FTransform WarpCurrent;
	WarpCurrent.Blend(WarpStart, WarpEnd, Alpha);

	// The authored root motion is replaced outright: the delta from where the character is to where the warp wants it this frame.
	FTransform RootMotion = WarpCurrent.GetRelativeTransform(ContextTransform);
	if (!bWarpRotation || !bWarpTranslation)
	{
		// Preserve this frame's authored deltas for the disabled components, not identity or the character's world transform.
		const FTransform IncomingRootMotion = Map->GetValue(RootMotionSetIndex).Value;
		if (!bWarpRotation)
		{
			RootMotion.SetRotation(IncomingRootMotion.GetRotation());
		}
		if (!bWarpTranslation)
		{
			RootMotion.SetTranslation(IncomingRootMotion.GetTranslation());
		}
		RootMotion.SetScale3D(IncomingRootMotion.GetScale3D());
	}
	RootMotion.NormalizeRotation();
	Map->SetValue(RootMotionSetIndex, FTransformAnimationAttribute{ RootMotion });

#if ENABLE_VISUAL_LOG && ENABLE_ANIM_DEBUG
	if (FVisualLogger::IsRecording())
	{
		if (const UObject* VLogObject = Evaluator.GetHostObject())
		{
			UE_VLOG_SEGMENT(VLogObject, "MMIAlignment", Display, WarpStart.GetLocation(), WarpStart.GetLocation() + WarpStart.GetRotation().GetForwardVector() * 30.f, FColor::Red, TEXT(""));
			UE_VLOG_SEGMENT(VLogObject, "MMIAlignment", Display, WarpCurrent.GetLocation(), WarpCurrent.GetLocation() + WarpCurrent.GetRotation().GetForwardVector() * 30.f, FColor::Green, TEXT(""));
			UE_VLOG_SEGMENT(VLogObject, "MMIAlignment", Display, WarpEnd.GetLocation(), WarpEnd.GetLocation() + WarpEnd.GetRotation().GetForwardVector() * 30.f, FColor::Blue, TEXT(""));
		}
	}
#endif // ENABLE_VISUAL_LOG && ENABLE_ANIM_DEBUG
}

///////////////////////////////////////////////////////////
// FUAFPoseSearchInteractionAlignNode
FUAFPoseSearchInteractionAlignNode::FUAFPoseSearchInteractionAlignNode(FUAFAnimGraphUpdateContext& Context, const FUAFPoseSearchInteractionAlignNodeDesc& InData, const FUAFAnimNodePtr& Child)
	: FUAFModifierAnimNode(Context)
	, Data(InData)
{
	InitializeAs<FUAFPoseSearchInteractionAlignNode>(Context);
	InitializeModifier(Context, InData, Child);

	PostAnimOp.SetDebugOwner(this);
	SetPostAnimOp(&PostAnimOp);
}

void FUAFPoseSearchInteractionAlignNode::PostUpdate(FUAFAnimGraphUpdateContext& Context)
{
	using namespace UE::PoseSearch;

	PostAnimOp.bEnabled = false;

	// Time comes from our child subtree's timeline (the injection chain nests us above the
	// site's Base); no fallback exists.
	const IUAFAnimNodeTimeline* Timeline = nullptr;
	if (const FUAFAnimNodePtr& Child = GetChild())
	{
		Timeline = Child->FindInterface<IUAFAnimNodeTimeline>();
	}
	if (!ensureMsgf(Timeline != nullptr, TEXT("MMI Alignment injected above a subtree that exposes no timeline; warping requires one.")))
	{
		return;
	}

	FUAFAnimNodeTimelineState TimelineState;
	Timeline->GetTimelineState(TimelineState);
	const float CurrentTime = TimelineState.CurrentTime;
	if (CurrentTime < Data.SpanStartTime || CurrentTime > Data.SpanEndTime)
	{
		return;
	}

	const UObject* AnimContext = Context.GetHostObject();
	if (AnimContext == nullptr)
	{
		return;
	}

	// thread safety note: because multi character motion matching adds a tick dependency between character and UAF,
	// using GetContextTransform(AnimContext, false) is thread safe
	const FTransform ContextTransform = GetContextTransform(AnimContext, false);

	if (!bWarpTargetValid)
	{
		UPoseSearchInteractionSubsystem* InteractionSubsystem = UPoseSearchInteractionSubsystem::GetSubsystem_AnyThread(AnimContext);
		if (InteractionSubsystem == nullptr)
		{
			return;
		}

		FPoseSearchBlueprintResult Result;
		InteractionSubsystem->GetResult_AnyThread(AnimContext, Result);

		// No interaction selected for this character yet: keep the pose unwarped and try again next frame, while the span lasts.
		const UMultiAnimAsset* MultiAnimAsset = Cast<UMultiAnimAsset>(Result.SelectedAnim);
		if (MultiAnimAsset == nullptr)
		{
			return;
		}

		const int32 NumRoles = MultiAnimAsset->GetNumRoles();
		if (Result.RoleIndex < 0 || Result.RoleIndex >= NumRoles ||
			Result.AnimContexts.Num() != NumRoles ||
			Result.ActorRootTransforms.Num() != NumRoles ||
			Result.ActorRootBoneTransforms.Num() != NumRoles)
		{
			return;
		}

		// The result's actor transforms were sampled at SelectedTime; offsetting by the time left from there to the
		// span end yields where every role must stand when the window closes.
		const float TimeOffset = Data.SpanEndTime - Result.SelectedTime;

		// @todo: warping with the root bone (CalculateFullAlignedTransforms bWarpUsingRootBone) needs the warp start expressed
		//        in the same frame; until then the actor root transform is used for both ends.
		TArray<FTransform, TInlineAllocator<PreallocatedRolesNum>> FullAlignedTransforms;
		FullAlignedTransforms.SetNum(NumRoles);
		CalculateFullAlignedTransforms(Result, Result.SelectedTime, TimeOffset, false, FullAlignedTransforms);

		PostAnimOp.WarpStart = ContextTransform;
		PostAnimOp.WarpEnd = FullAlignedTransforms[Result.RoleIndex];
		WarpStartAnimTime = CurrentTime;
		bWarpTargetValid = true;
	}

	float Alpha = 1.f;
	const float WarpDuration = Data.SpanEndTime - WarpStartAnimTime;
	if (WarpDuration > UE_KINDA_SMALL_NUMBER)
	{
		Alpha = FMath::Clamp((CurrentTime - WarpStartAnimTime) / WarpDuration, 0.f, 1.f);
	}

	PostAnimOp.Alpha = FAlphaBlend::AlphaToBlendOption(Alpha, Data.EasingFunc, Data.EasingCurve);
	PostAnimOp.ContextTransform = ContextTransform;
	PostAnimOp.bWarpRotation = Data.bWarpRotation;
	PostAnimOp.bWarpTranslation = Data.bWarpTranslation;
	PostAnimOp.bEnabled = true;
}

#if UAF_TRACE_ENABLED
FString FUAFPoseSearchInteractionAlignNode::GetDebugName() const
{
	static FString Name("Pose Search Interaction Align");
	return Name;
}

UStruct* FUAFPoseSearchInteractionAlignNode::GetDebugStruct() const
{
	return FUAFPoseSearchInteractionAlignNodeDesc::StaticStruct();
}
#endif

FUAFAnimNodePtr FUAFPoseSearchInteractionAlignNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
{
	return MakeAnimNode<FUAFPoseSearchInteractionAlignNode>(Context, *this);
}

FUAFAnimNodePtr FUAFPoseSearchInteractionAlignInjectedModifierDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodePtr& Child) const
{
	return MakeAnimNode<FUAFPoseSearchInteractionAlignNode>(Context, Desc, Child);
}

UUAFPoseSearchInteractionAlignNotifyState::UUAFPoseSearchInteractionAlignNotifyState(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

TInstancedStruct<FUAFNotifyInjectedModifierDesc> UUAFPoseSearchInteractionAlignNotifyState::MakeModifierNodeDesc(const FUAFNotifyPayload& InPayload) const
{
	TInstancedStruct<FUAFNotifyInjectedModifierDesc> Desc;
	Desc.InitializeAs<FUAFPoseSearchInteractionAlignInjectedModifierDesc>();
	FUAFPoseSearchInteractionAlignNodeDesc& AlignDesc = Desc.GetMutable<FUAFPoseSearchInteractionAlignInjectedModifierDesc>().Desc;
	AlignDesc.SpanStartTime = InPayload.GetNotifyStartTime();
	AlignDesc.SpanEndTime = InPayload.GetNotifyStartTime() + InPayload.GetNotifyTotalDuration();
	AlignDesc.bWarpRotation = bWarpRotation;
	AlignDesc.bWarpTranslation = bWarpTranslation;
	AlignDesc.EasingFunc = EasingFunc;
	AlignDesc.EasingCurve = EasingCurve;
	return Desc;
}

} // namespace UE::UAF
