// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IUAFRootMotionProvider.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasAsset.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimOps/UAFDecompressAnimSequenceAnimOp.h"
#include "UAF/PoseAttribute/IUAFPoseAttributeProvider.h"
#include "UAF/PoseAttribute/UAFPoseAttributeRequestComponent.h"
#include "UAF/Synchronization/UAFSynchronizationData.h"
#include "Animation/AnimSequence.h"
#include "Factory/AnimAssetParams.h" // for EAnimAssetLoopMode

#include "UAFSequencePlayerNode.generated.h"

#define UE_API UAFANIMNODE_API

class UAnimSequence;

USTRUCT()
struct FUAFSequenceTraceInfo
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = Properties)
	TWeakObjectPtr<const UAnimSequence> AnimSequence;

	UPROPERTY(VisibleAnywhere, Category = Properties)
	float CurrentTimeSeconds = 0.0f;
};


namespace UE::UAF
{
	// Returns whether a player loops, from the asset's own bLoop setting and the LoopMode override.
	// Takes the base class so the sequence and composite players share it.
	UE_API bool ShouldLoopSequence(const UAnimSequenceBase* Sequence, EAnimAssetLoopMode LoopMode);

	// Anim node shared data for playing an AnimSequence
	USTRUCT(DisplayName = "Sequence Player")
	struct FUAFSequencePlayerNodeDesc : public FUAFAnimNodeDesc
#if CPP
	, public IUAFAnimNodeDescHasAsset
#endif
	{
		GENERATED_BODY()

		// Sequence to play. Edited via the FUAFAnimNodeDescEx asset selector, which hides this property in-place
		// (see GetAssetPropertyName).
		UPROPERTY(EditAnywhere, Category = Properties)
		TObjectPtr<UAnimSequence> Sequence;

		// Whether to use the asset's default looping behavior or force an override.
		UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode))
		EAnimAssetLoopMode LoopMode = EAnimAssetLoopMode::Auto;
		
		// Start offset in Seconds (this property could perhaps be replaced by a modifier that sets init data, or a "Trim" modifier that also allows modifying the end time)
		UPROPERTY(EditAnywhere, Category = Properties)
		float StartTime = 0.0f;

		// FUAFAnimNodeDesc impl
		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
		UE_API virtual void* GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack) override;

		// IAnimNodeDataHasAsset impl
		virtual UObject* GetAsset() const override { return Sequence; }
		virtual FName GetAssetPropertyName() const override { return GET_MEMBER_NAME_CHECKED(FUAFSequencePlayerNodeDesc, Sequence); }
	};

	// Anim node instance for playing an AnimSequence
	struct FUAFSequencePlayerNode
		: public FUAFAnimNode
		, public IUAFAnimNodeTimeline
		, public IUAFRootMotionProvider
		, public IUAFPoseAttributeProvider
		, public IUAFNodeComponentCaches<FUAFPoseAttributeRequestComponent>
	{
		UAF_DECLARE_ANIMNODE(FUAFSequencePlayerNode)

		typedef FUAFSequencePlayerNodeDesc DescType;

		explicit FUAFSequencePlayerNode(EForceInit);
		UE_API explicit FUAFSequencePlayerNode(FUAFAnimGraphUpdateContext& Context, const FUAFSequencePlayerNodeDesc& InData);
		UE_API explicit FUAFSequencePlayerNode(FUAFAnimGraphUpdateContext& Context, const UAnimSequence* Sequence, EAnimAssetLoopMode LoopMode = EAnimAssetLoopMode::Auto);

		// FUAFAnimNode impl
		UE_API virtual void NetSerialize(FUAFNetArchive& NetAr) override;
		UE_API virtual void PostNetSerialize(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void* GetInterface(FUAFAnimNodeInterfaceId Id, FUAFAnimNodeVisitorStack& VisitorStack) override;
		UE_API static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector);

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif
		
		// Called by MakeAnimNode. Puts an implicit notify injection site around the node when its sequence asks for one.
		UE_API static void PostMakeAnimNode(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr& InOutNode);

		// IUAFAnimNodeTimeline
		UE_API virtual FPhaseValue ComputePhaseVelocity(float DeltaTime) override;
		UE_API virtual void GetTimelineState(FUAFAnimNodeTimelineState& OutTimelineState) const override;
		UE_API virtual void SetTimelineInitParams(const FUAFAnimNodeTimelineInitParams& InitParams) override;
		
		// IUAFRootMotionProvider
		UE_API virtual FTransform ExtractRootMotion(float StartTime, float DeltaTime, bool AllowLooping) const override;
		
	protected:
		// Required by TUAFAnimNodeDescContainer. Empty because the node keeps nothing from its desc: the
		// sequence and playback configuration live in the decompress op and travel with it.
		void SetDesc(const FUAFSequencePlayerNodeDesc& InDesc) {}

	private:
		const UUAFSynchronizationData* SyncData = nullptr;
		FUAFPhaseTrackCache SyncCache;
		
		FUAFDecompressAnimSequenceAnimOp DecompressAnimOp;
		FPhaseValue CurrentPhase;
		FPhaseValue PhaseVelocity;
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline FUAFSequencePlayerNode::FUAFSequencePlayerNode(EForceInit)
		: FUAFAnimNode(ForceInit)
	{
	}
}

#undef UE_API
