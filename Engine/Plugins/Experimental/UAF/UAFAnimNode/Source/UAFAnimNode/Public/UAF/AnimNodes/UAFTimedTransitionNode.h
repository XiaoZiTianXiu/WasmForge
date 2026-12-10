// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AlphaBlend.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFBlendOutModifierNode.h"
#include "UAF/AnimNodeCore/IUAFTransitionNode.h"
#include "UAF/AnimNodeCore/IUAFTransitionContainerNode.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"

#include "UAFTimedTransitionNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	UENUM()
	// Phase Synchronization mode for transitions
	enum class EUAFTimedTransitionPhaseSync : uint8
	{
		// No Synchronization
		None,
		// Target animation will start in sync with source animation, then animations will be kept in sync through the transition
		Continuous,
		// Target animation will start in sync with source animation, then source and target will update independently during the transition 
		OnStart
	};
	
	/**
	 * FUAFTimedTransitionNode
	 */
	class FUAFTimedTransitionNode : public FUAFAnimNode, public IUAFTransitionNode, public IUAFTransitionContainerNode, public IUAFAnimNodeTimeline 
	{
	public:
		// Deliberately no id of its own: a derived transition that does not declare one would inherit it and
		// clone as this type
		explicit FUAFTimedTransitionNode(EForceInit) : FUAFAnimNode(ForceInit) {}

		UE_API FUAFTimedTransitionNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr InSource, FUAFAnimNodePtr InTarget, float InDuration, EAlphaBlendOption InBlendOption,
									EUAFTimedTransitionPhaseSync InPhaseSync = EUAFTimedTransitionPhaseSync::None);

		// ITransitionInstance impl

		// Final because SetSource and SetTarget are not virtual. An override would read a different
		// child slot than the setters write, and the pair would desynchronize.
		virtual const FUAFAnimNodePtr& GetSource() const override final;
		virtual const FUAFAnimNodePtr& GetTarget() const override final;
		UE_API virtual FUAFAnimNodePtr ReleaseSource() override;
		UE_API virtual FUAFAnimNodePtr ReleaseTarget() override;
		virtual bool IsComplete() const override;

		// ITransitionContainer impl
		UE_API virtual void NotifyTransitionComplete(const IUAFTransitionNode& TransitionNode) override;
		
		//IUAFAnimNodeTimeline implementation
				
		// Update current state
		UE_API virtual FPhaseValue ComputePhaseVelocity(float DeltaTime) override;
		
		// Get current state
		UE_API virtual void GetTimelineState(FUAFAnimNodeTimelineState& OutTimelineState) const override;
		
		// FUAFAnimNode impl
		UE_API virtual void NetSerialize(FUAFNetArchive& NetAr) override;
		UE_API virtual void PostNetSerialize(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual float GetChildBlendWeight(int32 ChildIndex) const override;

		void GetChildTimelines(IUAFAnimNodeTimeline*& TimelineA, IUAFAnimNodeTimeline*& TimelineB);
		UE_API virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override;

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif

	protected:
		static constexpr int32 SourceChildIndex = 0;
		static constexpr int32 TargetChildIndex = 1;

		UE_API float GetSourceWeight() const;
		UE_API float GetTargetWeight() const;

		// Returns how far the transition advances this update
		// A negative play rate plays the source and target backwards, but the transition always moves towards its
		// target or it would never complete. A play rate of zero freezes it along with its source and target.
		static float GetTransitionDeltaTime(const FUAFAnimGraphUpdateContext& Context);

		// Sets the pose we transition away from, an invalid pointer clears it
		UE_API void SetSource(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodePtr& NewSource);

		// Clears the pose we transition away from
		void ClearSource();

		// Sets the pose we transition towards, an invalid pointer clears it
		void SetTarget(const FUAFAnimNodePtr& NewTarget);

		// Sets whether or not the source is blending out, its sub-hierarchy reads the flag from the update context
		// The source of a plain transition always blends out, a montage transition blends its source back in
		void SetSourceIsBlendingOut(bool bIsBlendingOut);

		// Duration of the blend in Seconds
		float Duration = 0.25;
		EAlphaBlendOption BlendOption = UE::Anim::DefaultBlendOption;
		EUAFTimedTransitionPhaseSync PhaseSync = EUAFTimedTransitionPhaseSync::None;
		FUAFAnimNodeTimelineState TimelineState;

		float TimeRemaining = 0.0f;
		bool bNestedTransitionComplete = false;
		bool bPushedTargetPhase = false;

	private:
		// Returns the modifier that wraps our source, or null if we have no source
		FUAFBlendOutModifierNode* GetSourceModifier() const;

		// The source slot holds a modifier only while we have a source, so we keep the flag for the next one
		bool bSourceIsBlendingOut = true;
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline const FUAFAnimNodePtr& FUAFTimedTransitionNode::GetSource() const
	{
		// The source slot holds a modifier that wraps the source, or an invalid pointer when we have none
		const FUAFAnimNodePtr& SourceSlot = GetChildAt(SourceChildIndex);
		return SourceSlot ? static_cast<const FUAFBlendOutModifierNode*>(SourceSlot.GetReference())->GetChild() : SourceSlot;
	}

	inline void FUAFTimedTransitionNode::ClearSource()
	{
		// Releasing the modifier also releases the source it wraps
		if (FUAFBlendOutModifierNode* SourceModifier = GetSourceModifier())
		{
			// The modifier is queued for destruction and keeps the source as its child until then.
			// Unwrap it first so if anything tries to re-parent the source it can do so.
			SourceModifier->SetWrappedNode(nullptr);
			SetChildAt(SourceChildIndex, nullptr);
		}
	}

	inline const FUAFAnimNodePtr& FUAFTimedTransitionNode::GetTarget() const
	{
		return GetChildAt(TargetChildIndex);
	}

	inline void FUAFTimedTransitionNode::SetTarget(const FUAFAnimNodePtr& NewTarget)
	{
		SetChildAt(TargetChildIndex, NewTarget);
	}

	inline void FUAFTimedTransitionNode::SetSourceIsBlendingOut(bool bIsBlendingOut)
	{
		bSourceIsBlendingOut = bIsBlendingOut;

		if (FUAFBlendOutModifierNode* SourceModifier = GetSourceModifier())
		{
			SourceModifier->SetIsBlendingOut(bIsBlendingOut);
		}
	}

	inline FUAFBlendOutModifierNode* FUAFTimedTransitionNode::GetSourceModifier() const
	{
		return static_cast<FUAFBlendOutModifierNode*>(GetChildAt(SourceChildIndex).GetReference());
	}

	inline bool FUAFTimedTransitionNode::IsComplete() const
	{
		return TimeRemaining <= 0.0f;
	}

	inline float FUAFTimedTransitionNode::GetTransitionDeltaTime(const FUAFAnimGraphUpdateContext& Context)
	{
		return FMath::Abs(Context.GetDeltaTime());
	}
}

#undef UE_API
