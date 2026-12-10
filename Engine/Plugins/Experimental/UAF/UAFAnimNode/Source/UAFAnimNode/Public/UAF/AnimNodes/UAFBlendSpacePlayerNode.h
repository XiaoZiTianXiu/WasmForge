// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Animation/BlendSpace.h"
#include "BindableValue/UAFBindableTypes.h"
#include "Factory/AnimAssetParams.h" // for EAnimAssetLoopMode
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodes/IUAFAnimNodeBlendSpacePlayer.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasAsset.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimOpCore/UAFAnimOpArrayView.h"
#include "UAF/AnimOps/UAFBlendAccumulateAnimOp.h"
#include "UAF/AnimOps/UAFBlendOverwriteAnimOp.h"
#include "UAF/AnimOps/UAFNormalizeAnimOp.h"

#include "UAFBlendSpacePlayerNode.generated.h"

#define UE_API UAFANIMNODE_API

// Traced state of a blend space playing node for a single frame: the position it was asked to sample, and
// the position it actually sampled after input filtering. Its details customization draws both on a
// preview of the blend space.
USTRUCT()
struct FUAFBlendSpaceTraceInfo
{
	GENERATED_BODY()

	FUAFBlendSpaceTraceInfo() = default;
	FUAFBlendSpaceTraceInfo(const UBlendSpace* InAsset, const FVector& InInput, const FVector& InFiltered)
		: Asset(InAsset)
		, InputX(static_cast<float>(InInput.X))
		, InputY(static_cast<float>(InInput.Y))
		, FilteredX(static_cast<float>(InFiltered.X))
		, FilteredY(static_cast<float>(InFiltered.Y))
	{
	}

	UPROPERTY(VisibleAnywhere, Category = Properties)
	TWeakObjectPtr<const UBlendSpace> Asset;

	UPROPERTY(VisibleAnywhere, Category = Properties)
	float InputX = 0.0f;

	UPROPERTY(VisibleAnywhere, Category = Properties)
	float InputY = 0.0f;

	UPROPERTY(VisibleAnywhere, Category = Properties)
	float FilteredX = 0.0f;

	UPROPERTY(VisibleAnywhere, Category = Properties)
	float FilteredY = 0.0f;
};

namespace UE::UAF
{
	USTRUCT(DisplayName = "Blend Space Player")
	struct FUAFBlendSpacePlayerNodeDesc : public FUAFAnimNodeDesc
#if CPP
		, public IUAFAnimNodeDescHasAsset
#endif
	{
		GENERATED_BODY()

		/** The blend space to play. Edited via the FUAFAnimNodeDescEx asset selector, which hides this property
		 * in-place (see GetAssetPropertyName). */
		UPROPERTY(EditAnywhere, Category = Properties)
		FBindableObject BlendSpace = FBindableObject(UBlendSpace::StaticClass());

		/** The location on the x-axis to sample. */
		UPROPERTY(EditAnywhere, Category = Properties, DisplayName = "X", meta = (ShowOnNode))
		FBindableFloat XAxisSamplePoint = 0.0f;

		/** The location on the y-axis to sample. */
		UPROPERTY(EditAnywhere, Category = Properties, DisplayName = "Y", meta = (ShowOnNode))
		FBindableFloat YAxisSamplePoint = 0.0f;

		/** The time at which we should start playing this blend space. This is normalized in the [0,1] range. */
		UPROPERTY(EditAnywhere, Category = Properties)
		FBindableFloat StartPosition = 0.0f;

		/** Whether to use the asset's default looping behavior or force an override. */
		UPROPERTY(EditAnywhere, Category = Properties)
		FBindableEnum LoopMode = FBindableEnum(EAnimAssetLoopMode::Auto);

		// FUAFAnimNodeDesc impl
		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
		UE_API virtual void* GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack) override;

		// IAnimNodeDataHasAsset impl
		UE_API virtual UObject* GetAsset() const override;
		UE_API virtual FName GetAssetPropertyName() const override;
	};

	class FUAFBlendSpacePlayerNode : public FUAFAnimNode, public IUAFAnimNodeTimeline, public IUAFAnimNodeBlendSpacePlayer
	{
	public:
		typedef FUAFBlendSpacePlayerNodeDesc DescType;

		UE_API FUAFBlendSpacePlayerNode(FUAFAnimGraphUpdateContext& Context, const FUAFBlendSpacePlayerNodeDesc& Data);

		// FUAFAnimNode impl
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override;
		UE_API static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector);
		UE_API virtual float GetChildBlendWeight(int32 ChildIndex) const override;

		// IUAFAnimNodeTimeline
		UE_API virtual void GetTimelineState(FUAFAnimNodeTimelineState& OutTimelineState) const override;

		// IUAFAnimNodeBlendSpacePlayer
		UE_API virtual const UBlendSpace* GetBlendSpace() const override;
		UE_API virtual const IUAFAnimNodeTimeline& GetTimeline() const override;
		UE_API virtual void SetBlendParameters(const FVector& BlendParameters) override;
		UE_API virtual void AddSampleModifier(FUAFAnimGraphUpdateContext& Context, TFunctionRef<FUAFAnimNodePtr(FUAFAnimGraphUpdateContext&, const FUAFAnimNodePtr&)> MakeModifier) override;

		// Called by MakeAnimNode. Adds this node to the node bundle it is made in, so that a modifier made over it can find it.
		UE_API static void PostMakeAnimNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr& InOutNode);

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif

	protected:
		// FUAFAnimNode impl
		UE_API virtual void BeginDestroy(FUAFAnimGraphUpdateContext& Context) override;

		int32 FindHighestWeightedChildIndex() const;

		// The phase the highest weighted sample is at, so a sample that joins can start there. None without one
		FUAFAnimNodeTimelineInitParams GetLeadingSamplePhase() const;

		// The position to sample at: the nearest Blend Space Parameter Override above us, else our own inputs
		FVector GetBlendParameters(FUAFAnimGraphUpdateContext& Context) const;

		struct FSampleState
		{
			// The sub-graph root node data for this sample
			TInstancedStruct<FUAFAnimNodeDesc> RootNodeData;

			// Sub-graph root node for this sample
			FUAFAnimNodePtr RootNode;

			// The play rate node of the sample. It is the root until a modifier is added over the sample.
			struct FUAFScalePlayRateNode* PlayRateNode = nullptr;

			// The node bundle the sample was made in, kept for a modifier that is added over the sample later
			FUAFNodeBundleScope NodeBundle;

			// Whether the sample contributed to the last update, so one that joins can be told apart
			bool bIsActive = false;
		};

		const FUAFBlendSpacePlayerNodeDesc& Data;

		// Copied from the desc so SetBlendParameters can override them without touching the shared desc
		FBindableFloat XAxisSamplePoint = 0.0f;
		FBindableFloat YAxisSamplePoint = 0.0f;

		// Cached value of the blend space we are playing
		TObjectPtr<const UBlendSpace> BlendSpace;

		// List of sub-graphs that represent each sample in the blend space
		TArray<FSampleState> SampleStates;

		// Cached blend samples updated by task and used to interpolate between points over time
		TArray<FBlendSampleData> BlendSamplesData;

		// Previous position in the triangulation/segmentation
		int32 CachedTriangulationIndex = INDEX_NONE;

		// Filter used to dampen coordinate changes
		FBlendFilter BlendFilter;

		// Our AnimOps
		FUAFAnimOpArrayView BlendAnimOpsView;
		TArray<FUAFAnimOp*> BlendAnimOps;
		FUAFBlendOverwriteAnimOp BlendOverwriteAnimOp;
		TArray<FUAFBlendAccumulateAnimOp> BlendAccumulateAnimOps;
		FUAFNormalizeAnimOp NormalizeAnimOp;
	};
}

#undef UE_API
