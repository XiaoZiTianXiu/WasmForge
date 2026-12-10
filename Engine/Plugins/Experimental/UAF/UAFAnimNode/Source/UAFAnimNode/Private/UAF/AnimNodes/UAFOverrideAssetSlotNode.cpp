// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFOverrideAssetSlotNode.h"

#include "Logging/StructuredLog.h"
#include "UAF/AnimNodeCore/UAFAnimNodeFactory.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimNodes/UAFNullPoseNode.h"
#include "UAF/AnimNodes/UAFScalePlayRateNode.h"
#include "UAFAssetInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFOverrideAssetSlotNode)

namespace UE::UAF
{
	namespace Private
	{
		// Gives the override blend from the request if the request has one, or the default blend of the node.
		// The result is never null. The default blend of the node is required, but data saved before that
		// rule can hold none. The result is then the default transition, which TransitionTo also uses.
		static const FUAFTransitionDesc* PickTransition(
			const TInstancedStruct<FUAFTransitionDesc>& RequestedBlend,
			const TInstancedStruct<FUAFTransitionDesc>& DefaultBlend)
		{
			if (RequestedBlend.IsValid())
			{
				return RequestedBlend.GetPtr();
			}
			return DefaultBlend.IsValid() ? DefaultBlend.GetPtr() : &GetDefaultTransitionDesc();
		}
	}

	FUAFAnimNodePtr FUAFOverrideAssetSlotNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFOverrideAssetSlotNode>(Context, *this);
	}

	FUAFOverrideAssetSlotNode::FUAFOverrideAssetSlotNode(FUAFAnimGraphUpdateContext& Context, const FUAFOverrideAssetSlotNodeDesc& InDesc)
		: FUAFBlendStackNode(Context)
		, Desc(InDesc)
	{
		InitializeAs<FUAFOverrideAssetSlotNode>(Context);

		// The fallback branch is the first child. Thus each override is one call to TransitionTo, and the
		// blend back to the fallback pose is one more call. The constructor of the base class reserved the
		// child slot, and therefore the ensure in SetChild is satisfied.
		//
		// A node whose parent controls its fade starts empty. The parent hides it while it has no
		// request, and the first request then starts without a blend from the fallback pose.
		if (!Desc.bParentControlsFade)
		{
			SetChild(CreateFallbackNode(Context));
		}
	}

	FUAFAnimNodePtr FUAFOverrideAssetSlotNode::CreateFallbackNode(FUAFAnimGraphUpdateContext& Context) const
	{
		if (Desc.Fallback.IsValid())
		{
			// CreateInstance always gives a valid node. See FUAFAnimNodeDesc::CreateInstance.
			return Desc.Fallback.Get()->CreateInstance(Context);
		}

		// The graph has no branch on the fallback pin, and thus this node gives an empty pose
		return MakeAnimNode<FUAFNullPoseNode>(Context);
	}

	void FUAFOverrideAssetSlotNode::BeginDestroy(FUAFAnimGraphUpdateContext& Context)
	{
		FUAFBlendStackNode::BeginDestroy(Context);

		// The override is part of our sub-graph, release it so it is destroyed before we are
		ActiveOverrideNode = nullptr;
	}

	void FUAFOverrideAssetSlotNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		SCOPED_NAMED_EVENT(AnimNode_OverrideAssetSlot_PreUpdate, FColor::Red);

		// Call the base class first. It prunes a transition that is complete, and it examines the child
		// again. Thus the code below uses the correct child and not a transition that is already complete.
		FUAFBlendStackNode::PreUpdate(Context);

		// A held override keeps playing only so the parent can fade it out. Once the parent reports through
		// ReleaseHeldContent that it no longer shows it, drop it.
		// The slot stays empty until the next override, which then starts without a blend.
		if (ContentState == EUAFNodeContentState::Releasing)
		{
			ReleaseChild();
			ContentState = EUAFNodeContentState::Inactive;
		}

		// The node needs the complete request only on the update that starts an override. ActiveRequest keeps
		// the copy that lives longer, and thus this read goes to the stack.
		FUAFOverrideAssetRequest PendingRequest;
		Desc.Request.GetValue(Context.GetVariablesOwner(), PendingRequest);

		// All of these values come from the same copy of the request. Thus one trace row is consistent.
		UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "RequestId", PendingRequest.RequestId);
		UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "OverrideAsset", PendingRequest.Asset.Get());
		UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "IsOverriding", ActiveOverrideNode.IsValid());

		// A change of asset starts a new override, and thus a caller sets Asset alone for most requests. The
		// serial number covers the one condition that the asset cannot: the caller wants the same asset to
		// start again with the requested timing.
		//
		// Both fields are compared, and not the complete structure. Timing and blend settings describe a new
		// override; changing them alone must not restart or reconfigure the active override.
		const bool bIsNewRequest = PendingRequest.Asset != ActiveRequest.Asset
			|| PendingRequest.RequestId != ActiveRequest.RequestId;

		if (bIsNewRequest)
		{
			HandleRequestChanged(Context, PendingRequest);
		}
		else if (ActiveOverrideNode.IsValid() && ActiveRequest.bAutoBlendOut)
		{
			UpdateAutoBlendOut(Context);
		}

		// You must keep this call. It is not only a safety measure.
		//
		// The base class sets a null AnimOp as the post operation of this node if the child is null. If the
		// code above then sets a valid child, this node gives two poses at the end of the update. That
		// result fails ValidateAnimOps. It also puts the empty result of the null operation at the top of
		// the evaluation stack, and thus the complete graph gives the bind pose.
		ValidateSingleChild();
	}

	void FUAFOverrideAssetSlotNode::HandleRequestChanged(FUAFAnimGraphUpdateContext& Context, const FUAFOverrideAssetRequest& NewRequest)
	{
		UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "Request", FConstStructView::Make(NewRequest));

		UObject* NewAsset = NewRequest.Asset;

		// Examine the asset here, and do not let the factory fail its own ensure. An asset that has no
		// factory is an error in the content, and gameplay can send such an asset while the game runs.
		// This node can continue correctly after the error.
		const bool bIsUnsupportedAsset = NewAsset != nullptr && !FUAFAnimNodeFactory::IsAssetRegistered(NewAsset->GetClass());
		if (bIsUnsupportedAsset)
		{
			UE_LOGFMT(LogAnimation, Warning,
				"FUAFOverrideAssetSlotNode: no anim node factory is registered for '{Asset}', ignoring override request {RequestId}. Host: '{Host}'",
				("Asset", GetNameSafe(NewAsset)),
				("RequestId", NewRequest.RequestId),
				("Host", GetNameSafe(Context.GetHostObject())));
		}

		const bool bIsInvalidTiming = !FMath::IsFinite(NewRequest.StartTime) || !FMath::IsFinite(NewRequest.PlayRate);
		if (NewAsset != nullptr && bIsInvalidTiming)
		{
			UE_LOGFMT(LogAnimation, Warning,
				"FUAFOverrideAssetSlotNode: non-finite start time or play rate for '{Asset}', ignoring override request {RequestId}. Host: '{Host}'",
				("Asset", GetNameSafe(NewAsset)),
				("RequestId", NewRequest.RequestId),
				("Host", GetNameSafe(Context.GetHostObject())));
		}

		FUAFAnimNodePtr OverrideNode;
		if (NewAsset != nullptr && !bIsUnsupportedAsset && !bIsInvalidTiming)
		{
			OverrideNode = FUAFAnimNodeFactory::CreateUAFAnimNodeFromObject(NewAsset, Context);
		}

		if (!OverrideNode.IsValid())
		{
			// A null asset, an unsupported asset, invalid timing, or a factory that gives no node all
			// mean that no override must play.
			//
			// Blend to the fallback pose and not to a null pose. The slot has a correct base pose below it.
			// A T-pose in that slot is a much worse result than a request that the node ignores.
			if (ActiveOverrideNode.IsValid())
			{
				// Use the blend out of the override that stops, and not the blend out of the new request.
				// The blend that ends an override belongs to that override. The new request has not played,
				// and its own blend out applies only to the end of the asset that it names.
				//
				// UpdateAutoBlendOut selects the blend out in the same way. Therefore an override always
				// ends with the same blend, whether it reaches its last frame or a new request stops it.
				BlendToFallback(Context, Private::PickTransition(ActiveRequest.BlendOutOverride, Desc.DefaultBlendOut));
			}

			// Keep the request even if the node ignores it. If the node does not keep it, the node examines
			// the same incorrect request again on each update.
			ActiveRequest = NewRequest;
			return;
		}

		// Initialize before adding our rate modifier: StartTime is in the asset node's timeline seconds,
		// not the scaled time reported by Scale Play Rate. Leave factory defaults intact when it is zero.
		if (NewRequest.StartTime != 0.0f)
		{
			if (IUAFAnimNodeTimeline* Timeline = OverrideNode->FindInterface<IUAFAnimNodeTimeline>())
			{
				Timeline->SetTimelineInitParams({EUAFAnimNodeTimelineInitType::Time, NewRequest.StartTime});
			}
		}

		if (NewRequest.PlayRate != 1.0f)
		{
			FUAFScalePlayRateNodeDesc PlayRateDesc;
			PlayRateDesc.PlayRateMultiplier = NewRequest.PlayRate;
			OverrideNode = MakeAnimNode<FUAFScalePlayRateNode>(Context, PlayRateDesc, OverrideNode);
		}

		ActiveRequest = NewRequest;
		ActiveOverrideNode = OverrideNode;
		CacheChildFadeDurationOverride(Context, ActiveRequest.BlendInOverride);

		// A held override no longer waits for the parent to release it.
		// It stays the child and is the source of the blend below.
		ContentState = EUAFNodeContentState::Active;

		// The node that controls the slot now becomes the source of the blend. That node is the fallback
		// pose, an override that plays now, or a transition that is not complete. Thus a new override can
		// replace an override directly, and the fallback pose does not become visible between them.
		TransitionTo(Context, OverrideNode, Private::PickTransition(ActiveRequest.BlendInOverride, Desc.DefaultBlendIn));
	}

	void FUAFOverrideAssetSlotNode::UpdateAutoBlendOut(FUAFAnimGraphUpdateContext& Context)
	{
		IUAFAnimNodeTimeline* Timeline = ActiveOverrideNode->FindInterface<IUAFAnimNodeTimeline>();
		if (Timeline == nullptr)
		{
			// There is no timeline, and thus the node cannot calculate a start time. The override continues
			// until a new request stops it.
			return;
		}

		FUAFAnimNodeTimelineState TimelineState;
		Timeline->GetTimelineState(TimelineState);

		// An override that loops has no end. Thus there is no correct time to start the blend out.
		if (TimelineState.bIsLooping)
		{
			return;
		}

		const FUAFTransitionDesc* BlendOut = Private::PickTransition(ActiveRequest.BlendOutOverride, Desc.DefaultBlendOut);
		const float BlendOutDuration = GetAutoBlendOutDuration(Context, *BlendOut);
		const float TimeRemaining = TimelineState.Duration - TimelineState.CurrentTime;
		const bool bIsTimedBlendOut = TimelineState.Duration > 0.0f && BlendOutDuration > 0.0f;

		UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "OverrideTimeRemaining", TimeRemaining);

		// This calculation needs no value for the play rate. A scale play rate node changes the timeline that
		// it gives to the time base of its parent. It also converts a negative rate, and thus the time
		// always increases towards Duration. TimeRemaining therefore uses the same clock as the transition.
		//
		// A play rate of zero holds TimeRemaining at one value. An override that you pause thus never starts
		// to blend out, unless it was already near enough to the end.
		//
		// This function runs before the update of the override. CurrentTime is therefore the value from the
		// previous update. Add the time of this update to it. The blend then stops up to one frame before
		// the end of the asset, and not one frame after the end.
		const bool bShouldBlendOut = TimelineState.bHasFinished || (bIsTimedBlendOut && TimeRemaining <= (BlendOutDuration + Context.GetDeltaTime()));

		if (bShouldBlendOut)
		{
			BlendToFallback(Context, BlendOut);
		}
	}

	void FUAFOverrideAssetSlotNode::BlendToFallback(FUAFAnimGraphUpdateContext& Context, const FUAFTransitionDesc* BlendOut)
	{
		// Release the override before you make the transition. The transition becomes the owner of the
		// override. A second reference would keep the override after the transition prunes it.
		ActiveOverrideNode = nullptr;

		// ActiveRequest is still the request of the override that ends here
		CacheChildFadeDurationOverride(Context, ActiveRequest.BlendOutOverride);

		// The parent fades the held override out, and then releases it through ReleaseHeldContent
		if (Desc.bParentControlsFade)
		{
			ContentState = EUAFNodeContentState::Holding;
			return;
		}

		ContentState = EUAFNodeContentState::Inactive;
		const FUAFAnimNodePtr FallbackNode = CreateFallbackNode(Context);
		TransitionTo(Context, FallbackNode, BlendOut);
	}

	void FUAFOverrideAssetSlotNode::CacheChildFadeDurationOverride(FUAFAnimGraphUpdateContext& Context, const TInstancedStruct<FUAFTransitionDesc>& RequestedBlend)
	{
		if (RequestedBlend.IsValid())
		{
			FadeDurationOverride = RequestedBlend.Get().GetDuration(Context);
		}
		else
		{
			FadeDurationOverride.Reset();
		}
	}

	float FUAFOverrideAssetSlotNode::GetAutoBlendOutDuration(FUAFAnimGraphUpdateContext& Context, const FUAFTransitionDesc& BlendOut) const
	{
		if (!ActiveRequest.BlendOutOverride.IsValid() && ParentFadeOutDurationBinding != nullptr)
		{
			return ParentFadeOutDurationBinding->GetValue(Context.GetVariablesOwner());
		}

		return BlendOut.GetDuration(Context);
	}

	void* FUAFOverrideAssetSlotNode::GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack)
	{
		// Only exposed when opted in. A parent that finds it drives its own visibility with it.
		if (Id == IUAFNodeContentState::InterfaceId && Desc.bParentControlsFade)
		{
			return static_cast<IUAFNodeContentState*>(this);
		}

		return FUAFBlendStackNode::GetInterface(Id, VisitorStack);
	}

	bool FUAFOverrideAssetSlotNode::IsActive() const
	{
		return ContentState == EUAFNodeContentState::Active;
	}

	TOptional<float> FUAFOverrideAssetSlotNode::GetChildFadeDurationOverride() const
	{
		return FadeDurationOverride;
	}

	void FUAFOverrideAssetSlotNode::SetParentFadeOutDurationBinding(const FBindableFloat& Duration)
	{
		ParentFadeOutDurationBinding = &Duration;
	}

	void FUAFOverrideAssetSlotNode::ReleaseHeldContent()
	{
		if (ContentState == EUAFNodeContentState::Holding)
		{
			ContentState = EUAFNodeContentState::Releasing;
		}
	}

	void FUAFOverrideAssetSlotNode::AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector)
	{
		FUAFOverrideAssetSlotNode* That = static_cast<FUAFOverrideAssetSlotNode*>(This);

		// The children do not keep these references. A child keeps the asset only while the child lives, and
		// ActiveRequest continues to compare that asset after the blend out prunes the child. No child holds
		// the blend out at all, and a blend description can hold an object. FUAFBlendProfileTransitionDesc
		// holds a blend profile. Gameplay can write over the source variable before the blend out runs.
		Collector.AddPropertyReferencesWithStructARO(FUAFOverrideAssetRequest::StaticStruct(), &That->ActiveRequest);
	}

#if UAF_TRACE_ENABLED
	FString FUAFOverrideAssetSlotNode::GetDebugName() const
	{
		static FString OverrideAssetSlotName("Override Asset Slot");
		return OverrideAssetSlotName;
	}

	UStruct* FUAFOverrideAssetSlotNode::GetDebugStruct() const
	{
		return FUAFOverrideAssetSlotNodeDesc::StaticStruct();
	}
#endif
}
