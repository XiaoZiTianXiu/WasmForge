// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodes/Montage/UAFMontageTransitionNode.h"
#include "UAF/AnimOps/UAFApplyAdditiveAnimOp.h"
#include "UAF/AnimOps/Montage/UAFPerBoneApplyAdditiveAnimOp.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	struct FMontageBlendData;
	
	// Montage transition for additive montages.
	// Other than the blend transition, this one will never resolve and be pruned when fully blended in since additives will need to be continuously applied.
	class FUAFMontageAdditiveTransitionNode : public FUAFMontageTransitionNodeBase
	{
	public:
		UE_API FUAFMontageAdditiveTransitionNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr InSource, FUAFAnimNodePtr InTarget, const int32 InMontageInstanceID);
		UE_API static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector);
		
	protected:
		// IUAFMontageTransitionNode impl
		virtual bool IsAdditive() const override { return true; }

		// FUAFMontageTransitionNodeBase impl
		virtual void UpdateBlendOp(const FMontageBlendData& InBlendData) override;
		virtual void ResetBlendOp() override;
		virtual bool CanCompleteTransitionToTarget(const FMontageBlendData& BlendData) const override;

	private:
		// Anim Op used when the montage has no blend profile
		FUAFApplyAdditiveAnimOp ApplyAdditiveAnimOp;

		// Per-bone Anim Op used when the montage has a UBlendProfile
		FUAFPerBoneApplyAdditiveAnimOp PerBoneApplyAdditiveAnimOp;
	};
}

#undef UE_API
