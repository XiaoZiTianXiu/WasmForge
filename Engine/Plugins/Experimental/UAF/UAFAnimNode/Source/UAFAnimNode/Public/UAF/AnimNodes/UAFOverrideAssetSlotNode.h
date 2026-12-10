// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BindableValue/UAFBindableTypes.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodes/IUAFNodeContentState.h"
#include "UAF/AnimNodes/UAFBlendStackNode.h"
#include "UAF/AnimNodes/UAFOverrideAssetRequest.h"

#include "UAFOverrideAssetSlotNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	// This node plays the Fallback input pose while there is no request. When gameplay writes an override
	// request to the bound variable, the node makes a node for the asset in the request and blends to it.
	// If the request permits it, the node then blends back to the fallback pose. That blend stops at the
	// last frame of the asset.
	//
	// A change of asset starts each override, and thus gameplay usually writes only the asset. To play the
	// same asset a second time, increase the serial number in the request as well.
	//
	// A new request can replace an override that plays now. The fallback pose does not become visible
	// between the two overrides.
	USTRUCT(DisplayName = "Override Asset Slot")
	struct FUAFOverrideAssetSlotNodeDesc : public FUAFAnimNodeDesc
	{
		GENERATED_BODY()

		// The pose that the node plays while there is no override. If you do not connect this pin, the node
		// gives a T-pose.
		UPROPERTY(EditAnywhere, Category = Properties)
		FUAFAnimNodeDescEx Fallback;

		// The source of the override requests. Bind this to a FUAFOverrideAssetRequest variable that
		// gameplay writes. The constant value is useful only for one override that you play one time.
		UPROPERTY(EditAnywhere, Category = Properties)
		FBindableStruct Request = FBindableStruct(FUAFOverrideAssetRequest::StaticStruct());

		// The node uses this blend if a request has no BlendInOverride.
		UPROPERTY(EditAnywhere, NoClear, Category = Properties)
		TInstancedStruct<FUAFTransitionDesc> DefaultBlendIn = MakeDefaultTransitionDesc();

		// The node uses this blend if a request has no BlendOutOverride.
		UPROPERTY(EditAnywhere, NoClear, Category = Properties)
		TInstancedStruct<FUAFTransitionDesc> DefaultBlendOut = MakeDefaultTransitionDesc();

		// Set this flag when a parent fades the node in and out through IUAFNodeContentState.
		// The node never uses the fallback pose; instead it is empty while there is no request, and the first request starts without a blend.
		// When a request ends, the node keeps playing its asset until the parent has faded it out and releases it.
		// A request ends when its asset reaches the automatic blend out, or when a request without a playable asset replaces it.
		UPROPERTY()
		bool bParentControlsFade = false;

		// FUAFAnimNodeDesc impl
		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
	};

	// Content state of FUAFOverrideAssetSlotNode, which can hold its last content for IUAFNodeContentState
	enum class EUAFNodeContentState : uint8
	{
		// No content to play, the node plays its empty or fallback pose
		Inactive,
		// The node plays valid content
		Active,
		// The content became invalid, the node keeps playing the last valid content until ReleaseHeldContent
		Holding,
		// ReleaseHeldContent was called, the node drops the held content in its next PreUpdate
		Releasing,
	};

	// Override Asset Slot instance
	struct FUAFOverrideAssetSlotNode : public FUAFBlendStackNode, public IUAFNodeContentState
	{
		UE_API explicit FUAFOverrideAssetSlotNode(FUAFAnimGraphUpdateContext& Context, const FUAFOverrideAssetSlotNodeDesc& InDesc);

		// FUAFAnimNode impl
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override;
		UE_API static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector);

		// IUAFNodeContentState impl
		UE_API virtual bool IsActive() const override;
		UE_API virtual TOptional<float> GetChildFadeDurationOverride() const override;
		UE_API virtual void SetParentFadeOutDurationBinding(const FBindableFloat& Duration) override;
		UE_API virtual void ReleaseHeldContent() override;

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif

	protected:
		// FUAFAnimNode impl
		UE_API virtual void BeginDestroy(FUAFAnimGraphUpdateContext& Context) override;

	private:
		// Starts the given request. If the request is a stop, this stops the current override.
		void HandleRequestChanged(FUAFAnimGraphUpdateContext& Context, const FUAFOverrideAssetRequest& NewRequest);

		// Starts the blend back to the fallback pose. It starts the blend on the update after which the
		// blend would continue past the end of the asset.
		void UpdateAutoBlendOut(FUAFAnimGraphUpdateContext& Context);

		// Blends to a new fallback branch and forgets the active override.
		// With bParentControlsFade the node keeps holding onto the override instead.
		void BlendToFallback(FUAFAnimGraphUpdateContext& Context, const FUAFTransitionDesc* BlendOut);

		// Makes the fallback pose branch. This function always gives a valid node.
		// It makes a new branch for each blend out, because the blend in transition destroys the previous
		// branch when the transition prunes.
		FUAFAnimNodePtr CreateFallbackNode(FUAFAnimGraphUpdateContext& Context) const;

		// Cache the duration of the given blend that the request sets, for GetChildFadeDurationOverride
		void CacheChildFadeDurationOverride(FUAFAnimGraphUpdateContext& Context, const TInstancedStruct<FUAFTransitionDesc>& RequestedBlend);

		// How long before the end of the asset the automatic blend out starts.
		// Uses the parent's fade out duration if a parent controls the fade and the request has no BlendOutOverride.
		// Otherwise, uses the duration of BlendOut, the blend that ends the override.
		float GetAutoBlendOutDuration(FUAFAnimGraphUpdateContext& Context, const FUAFTransitionDesc& BlendOut) const;

		const FUAFOverrideAssetSlotNodeDesc& Desc;

		// The last request that this node started. The node compares the asset and the serial number in this
		// request to find a new request. It keeps a complete copy, because it needs the blend out data much
		// later. Gameplay can write over the source variable before then.
		FUAFOverrideAssetRequest ActiveRequest;

		// The override that blends in now, or that has full weight. This is null while the fallback pose
		// controls the slot, and also while the node blends back to the fallback pose.
		//
		// The node holds this pointer and does not search its child for the timeline. Thus the automatic
		// blend out reads the timeline of the override itself. FUAFTimedTransitionNode::GetInterface gives
		// only its target if the phase synchronization is not Continuous. A search would therefore change
		// the result in the middle of a blend.
		FUAFAnimNodePtr ActiveOverrideNode;

		// The duration of the blend override that the last started or ended request sets.
		// It is unset if the request sets no blend, and the parent then uses its own duration.
		TOptional<float> FadeDurationOverride;

		// Set by a parent that drives the content state, and owned by the parent's desc, which outlives this node.
		// Replaces DefaultBlendOut when the node times the automatic blend out, see GetAutoBlendOutDuration.
		const FBindableFloat* ParentFadeOutDurationBinding = nullptr;

		// The state of the content this node plays.
		// Only reaches Holding and Releasing with bParentControlsFade, where an ended override keeps playing until the parent releases it.
		EUAFNodeContentState ContentState = EUAFNodeContentState::Inactive;
	};
}

#undef UE_API
