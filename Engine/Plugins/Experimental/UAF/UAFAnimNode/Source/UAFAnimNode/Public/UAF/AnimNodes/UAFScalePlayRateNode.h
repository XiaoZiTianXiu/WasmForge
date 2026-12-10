// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IUAFAnimNodeScalePlayRate.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "BindableValue/UAFBindableTypes.h"

#include "UAFScalePlayRateNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	// Anim node shared data for scaling the play rate of a child
	USTRUCT(DisplayName = "Scale Play Rate")
	struct FUAFScalePlayRateNodeDesc : public FUAFModifierAnimNodeDesc
	{
		GENERATED_BODY()

		UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode))
		FBindableFloat PlayRateMultiplier = 1.0f;

		// FUAFAnimNodeData impl
		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
	};

	// Anim node instance for scaling the play rate of a child
	struct FUAFScalePlayRateNode : public FUAFModifierAnimNode, public IUAFAnimNodeTimeline, public IUAFAnimNodeScalePlayRate
	{
		typedef FUAFScalePlayRateNodeDesc DescType;
		
		UE_API FUAFScalePlayRateNode(FUAFAnimGraphUpdateContext& Context, const FUAFScalePlayRateNodeDesc& InData, const FUAFAnimNodePtr& Child = nullptr);

		// Sets the play rate
		// This clears any existing bindings
		UE_API virtual void SetPlayRate(float PlayRate) override;

		// FUAFAnimNode impl
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override;
		
		// IUAFAnimNodeTimeline impl
		UE_API virtual void GetTimelineState(FUAFAnimNodeTimelineState& OutTimelineState) const override;
		UE_API virtual FPhaseValue ComputePhaseVelocity(float DeltaTime) override;
		UE_API virtual void SetTimelineInitParams(const FUAFAnimNodeTimelineInitParams& InitParams) override;

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif
	private:
		FBindableFloat PlayRateMultiplier = 1.0f;
		
		float Multiplier = 1.0f;
		FUAFAnimNodeTimelineState TimelineState;
		
		float RestoreTargetPhase = 0;
		bool bSetTargetPhase = false;
	};
}

#undef UE_API
