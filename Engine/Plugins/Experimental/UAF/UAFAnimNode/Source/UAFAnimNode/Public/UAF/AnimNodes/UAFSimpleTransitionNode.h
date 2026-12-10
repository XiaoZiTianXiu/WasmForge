// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AlphaBlend.h"
#include "UAFTimedTransitionNode.h"
#include "BindableValue/UAFBindableTypes.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/IUAFTransitionNode.h"
#include "UAF/AnimNodeCore/IUAFTransitionContainerNode.h"
#include "UAF/AnimNodeCore/UAFTransitionDesc.h"
#include "UAF/AnimOps/UAFBlendTwoAnimOp.h"

#include "UAFSimpleTransitionNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	/**
	 * FUAFSimpleTransitionDesc
	 *
	 * Shared data for a simple blend transition.
	 * 
	 * Represents a simple cross-fade blend between a source and target.
	 */
	USTRUCT(DisplayName = "Simple Transition")
	struct FUAFSimpleTransitionDesc : public FUAFTransitionDesc
	{
		GENERATED_BODY()

		// Duration of the transition in Seconds
		UPROPERTY(EditAnywhere, Category = Properties)
		FBindableFloat Duration = DefaultTransitionDuration;

		UPROPERTY(EditAnywhere, Category = Properties)
		FBindableEnum BlendOption = FBindableEnum(DefaultTransitionBlendOption);
		
		UPROPERTY(EditAnywhere, Category = Properties)
		FBindableEnum PhaseSync = FBindableEnum(EUAFTimedTransitionPhaseSync::None);

		// FUAFTransitionDesc impl
		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr Source, FUAFAnimNodePtr Target) const override;

		// Some subclasses scale the blend for each bone. FUAFBlendProfileTransitionDesc is an example.
		// Those subclasses also give this length, because the transition completes at this time. The blend
		// profile does not change that time.
		virtual float GetDuration(FUAFAnimGraphUpdateContext& Context) const override { return Duration.GetValue(Context.GetVariablesOwner()); }
	};

	/**
	 * FUAFSimpleTransitionNode
	 *
	 * Instance data for a simple blend transition
	 */
	class FUAFSimpleTransitionNode : public FUAFTimedTransitionNode
	{
	public:
		UAF_DECLARE_ANIMNODE(FUAFSimpleTransitionNode)

		explicit FUAFSimpleTransitionNode(EForceInit) : FUAFTimedTransitionNode(ForceInit) {}
		UE_API FUAFSimpleTransitionNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr InSource, FUAFAnimNodePtr InTarget, float InDuration, EAlphaBlendOption InBlendOption,
			EUAFTimedTransitionPhaseSync PhaseSync = EUAFTimedTransitionPhaseSync::None);

		// FUAFAnimNode impl
		UE_API virtual void NetSerialize(FUAFNetArchive& NetAr) override;
		UE_API virtual void PostNetSerialize(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		
#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif
		FUAFBlendTwoAnimOp BlendAnimOp;
	};
}

#undef UE_API
