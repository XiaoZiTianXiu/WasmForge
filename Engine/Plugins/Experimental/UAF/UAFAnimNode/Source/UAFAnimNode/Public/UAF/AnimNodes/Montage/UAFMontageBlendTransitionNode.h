// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodes/Montage/UAFMontageTransitionNode.h"
#include "UAF/AnimOps/UAFBlendTwoAnimOp.h"
#include "UAF/AnimOps/Montage/UAFPerBoneBlendAnimOp.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	struct FMontageBlendData;
	
	// Montage transition for non-additive montages.
	// Blends the montage (target) over the existing pose (source) with a standard two-way blend driven by the montage weight.
	// Resolves to either source or target based on the weight.
	class FUAFMontageBlendTransitionNode : public FUAFMontageTransitionNodeBase
	{
	public:
		UE_API FUAFMontageBlendTransitionNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr InSource, FUAFAnimNodePtr InTarget, const int32 InMontageInstanceID);
		UE_API static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector);
		
	protected:
		// FUAFMontageTransitionNodeBase impl
		virtual void ResetBlendOp() override;
		virtual void UpdateBlendOp(const FMontageBlendData& InBlendData) override;
	
	private:
		// Default two-way blend if no blend profile is set
		FUAFBlendTwoAnimOp BlendAnimOp;

		// Per-bone blend used when the montage carries a UBlendProfile
		FUAFPerBoneBlendAnimOp PerBoneBlendAnimOp;
	};
}

#undef UE_API
