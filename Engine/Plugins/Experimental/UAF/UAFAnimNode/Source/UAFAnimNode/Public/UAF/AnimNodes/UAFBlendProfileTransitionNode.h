// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BindableValue/UAFBindableTypes.h"
#include "UAFSimpleTransitionNode.h"
#include "UAF/AnimOps/UAFBlendTwoPerValueAnimOp.h"
#include "UAF/BlendProfile/UAFBlendProfile.h"

#include "UAFBlendProfileTransitionNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	/**
	 * FUAFBlendProfileTransitionDesc
	 *
	 * Shared data for a blend profile transition.
	 *
	 * Represents a simple cross-fade blend between a source and target input where the blend times can be adjusted on a per-bone basis.
	 */
	USTRUCT(DisplayName = "Blend Profile Transition")
	struct FUAFBlendProfileTransitionDesc : public FUAFSimpleTransitionDesc
	{
		GENERATED_BODY()

		/** Blend profile that scales the blend time per bone. A value that does not resolve to a blend profile gives a simple transition. */
		UPROPERTY(EditAnywhere, Category = Properties)
		FBindableObject BlendProfile = FBindableObject(UUAFBlendProfile::StaticClass());

		// FUAFTransitionNodeData impl
		virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr Source, FUAFAnimNodePtr Target) const override;
	};

	class FUAFBlendProfileTransitionNode : public FUAFTimedTransitionNode
	{
	public:
		FUAFBlendProfileTransitionNode() = delete;
		UE_API FUAFBlendProfileTransitionNode(
			FUAFAnimGraphUpdateContext& Context,
			FUAFAnimNodePtr InSource,
			FUAFAnimNodePtr InTarget,
			TNonNullPtr<UUAFBlendProfile> InBlendProfile,
			float InBaseDuration,
			EAlphaBlendOption InBlendOption);

		/** Reports the blend profile to GC, because a variable binding can supply it and then no asset keeps it alive. */
		UE_API static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector);

		// FUAFAnimNode impl
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif
		
	protected:
		FUAFBlendTwoPerValueAnimOp BlendAnimOp;
	};
}

#undef UE_API