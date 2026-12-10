// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimOps/UAFBlendRotationSpace.h"
#include "UAF/AnimOps/UAFBlendTwoAnimOp.h"
#include "BindableValue/UAFBindableTypes.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"

#include "UAFTwoWayBlendNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	// TwoWayBlend Anim Node blends between two anim nodes continuously based on a float
	USTRUCT(DisplayName = "Two Way Blend")
	struct FUAFTwoWayBlendDesc : public FUAFAnimNodeDesc
	{
		GENERATED_BODY()

		// Child Node to play when Alpha is 0.0
		UPROPERTY(EditAnywhere, Category = Properties)
		FUAFAnimNodeDescEx InputA;
		
		// Child Node to play when Alpha is 1.0
		UPROPERTY(EditAnywhere, Category = Properties)
		FUAFAnimNodeDescEx InputB;

		// Weight to use to blend between A and B (0: A 1: B)
		UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode))
		FBindableFloat Alpha;
		
		UPROPERTY(EditAnywhere, Category = "Node")
		bool bUpdateAlphaOnBlendOut = false;
		
		// Should keep children in sync with Phase Synchronization
		UPROPERTY(EditAnywhere, Category = Properties)
		bool bSyncPhase = true;

		// Space to blend rotations in. Auto uses B's space, Local, Mesh and Root blend relative to the parent bone, component or root bone.
		// The result is converted back to A's space.
		UPROPERTY(EditAnywhere, Category = Properties)
		FBindableEnum BlendRotationSpace = FBindableEnum(EUAFBlendRotationSpace::Auto);

		// FUAFAnimNodeDesc impl
		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
	};


	// TwoWayBlend Instance
	class FUAFTwoWayBlendNode : public FUAFAnimNode, public IUAFAnimNodeTimeline
	{
	public:
		UE_API FUAFTwoWayBlendNode(FUAFAnimGraphUpdateContext& Context, const FUAFTwoWayBlendDesc& InData);

		UE_API virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override;
		
#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif
		
		//IUAFAnimNodeTimeline implementation
				
		// Update current state
		UE_API virtual FPhaseValue ComputePhaseVelocity(float DeltaTime) override;
		
		// Get current state
		UE_API virtual void GetTimelineState(FUAFAnimNodeTimelineState& OutTimelineState) const override;
		
		// Set initial state after creation (to potentially be moved to a more generic initialization params system)
		UE_API virtual void SetTimelineInitParams(const FUAFAnimNodeTimelineInitParams& InitParams) override;
	
	protected:
		// FUAFAnimNode implementation
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual float GetChildBlendWeight(int32 ChildIndex) const override;

	private:
		static constexpr int32 ChildAIndex = 0;
		static constexpr int32 ChildBIndex = 1;
		
		void CreateChildren(FUAFAnimGraphUpdateContext& Context);
		FUAFAnimNodePtr CreateChild(FUAFAnimGraphUpdateContext& Context, const FUAFAnimNodeDesc* ChildData) const;
		void GetChildTimelines(IUAFAnimNodeTimeline*& TimelineA, IUAFAnimNodeTimeline*& TimelineB);

		FUAFBlendTwoAnimOp BlendAnimOp;
		FUAFAnimNodeTimelineState TimelineState;
		const FUAFTwoWayBlendDesc& Desc;
		
		float AlphaValue = 0.0f;
		bool bPushedTargetPhase = false;
	};
}

#undef UE_API
