// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AlphaBlend.h"
#include "UAFAnimNodeMontageTypes.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodes/UAFTimedTransitionNode.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	struct FMontageBlendData;
	
	// Shared base for weight-driven montage transitions.
	// Handles common transition related logic while subclasses implement the concrete blend ops.
	// Montage transitions can be bidirectional and resolve either to the source or the target.
	// This avoids extra creation and teardown of transitions if a montage blends out before having fully blended in.
	class FUAFMontageTransitionNodeBase : public FUAFTimedTransitionNode, public IUAFMontageTransitionNode, public IUAFMontageDataNode
	{
	public:
		FUAFMontageTransitionNodeBase() = delete;

		// FUAFAnimNode impl
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override;
		UE_API virtual float GetChildBlendWeight(int32 ChildIndex) const override;

		// IUAFTransitionNode impl
		virtual bool IsComplete() const override;

		// IUAFMontageTransitionNode impl
		virtual bool IsAdditive() const override;
		virtual FUAFAnimNodePtr SetSourceNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr NewSource) override;
		virtual EUAFMontageTransitionState GetMontageTransitionState() const override;
		virtual IUAFTransitionNode* AsTransition() override { return static_cast<IUAFTransitionNode*>(this); }
		
		// IUAFMontageDataNode impl
		virtual int32 GetMontageInstanceID() const override;

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif

	protected:
		UE_API FUAFMontageTransitionNodeBase(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr InSource, FUAFAnimNodePtr InTarget, const int32 InMontageInstanceID);
		
		// Returns true when the montage has fully blended in.
		virtual bool CanCompleteTransitionToTarget(const FMontageBlendData& BlendData) const;

		// Returns true when the montage has fully blended out.
		virtual bool CanCompleteTransitionToSource(const FMontageBlendData& BlendData) const;
		
		// Update the relevant blend op with the supplied blend data
		virtual void UpdateBlendOp(const FMontageBlendData& InBlendData) = 0;
		
		// Called when there is active montage tracked for this transition.
		virtual void ResetBlendOp() = 0;
		
	private:
		void CompleteToTarget();
		void CompleteToSource();

		// Notifies the owning container that this transition can be pruned next update
		void NotifyParentComplete() const;

		// Tracks whether the source fades away this update
		// A montage transition is bidirectional, so a montage that blends out lets its source blend back in
		void UpdateSourceIsBlendingOut();

	protected:
		bool bIsMontageBlendingOut = false;
		int32 MontageInstanceID = INDEX_NONE;
		float MontageWeight = 0.0f;
		EUAFMontageTransitionState TransitionState = EUAFMontageTransitionState::BlendActive;
	};
}

#undef UE_API
