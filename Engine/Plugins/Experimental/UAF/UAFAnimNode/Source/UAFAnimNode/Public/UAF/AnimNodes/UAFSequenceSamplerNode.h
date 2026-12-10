// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimSequence.h"
#include "BindableValue/UAFBindableTypes.h"
#include "Factory/AnimAssetParams.h" // for EAnimAssetLoopMode
#include "Templates/NonNullPointer.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescHasAsset.h"
#include "UAF/AnimOps/UAFDecompressAnimSequenceAnimOp.h"
#include "UAF/PoseAttribute/IUAFPoseAttributeProvider.h"
#include "UAF/PoseAttribute/UAFPoseAttributeRequestComponent.h"

#include "UAFSequenceSamplerNode.generated.h"

#define UE_API UAFANIMNODE_API

// Selects which input picks the point of the sequence to sample
UENUM()
enum class EUAFSequenceSampleMode : uint8
{
	// Sample at a time in seconds
	Time,

	// Sample a keyframe by its index, at the sequence's sampling frame rate
	Keyframe,
};

namespace UE::UAF
{
	// Anim node shared data for sampling an AnimSequence at an explicit point instead of playing it.
	// This is the equivalent of the Animation Blueprint Evaluate Sequence node. The sample point usually
	// represents something other than time, such as a distance or a jump height, and it ignores the play rate.
	USTRUCT(DisplayName = "Sequence Sampler")
	struct FUAFSequenceSamplerNodeDesc : public FUAFAnimNodeDesc
#if CPP
	, public IUAFAnimNodeDescHasAsset
#endif
	{
		GENERATED_BODY()

		// Sequence to sample. Read every update, a new sequence is sampled right away without a transition.
		UPROPERTY(EditAnywhere, Category = Properties)
		FBindableObject Sequence = FBindableObject(UAnimSequence::StaticClass());

		// Whether the sample point is a time or a keyframe index
		UPROPERTY(EditAnywhere, Category = Properties)
		EUAFSequenceSampleMode SampleMode = EUAFSequenceSampleMode::Time;

		// Time to sample, clamped to the sequence length
		UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode, Units = "s", EditCondition = "SampleMode == EUAFSequenceSampleMode::Time", EditConditionHides))
		FBindableFloat SampleTime = 0.0f;

		// Keyframe to sample, clamped to the sequence's keyframes
		UPROPERTY(EditAnywhere, Category = Properties, meta = (ShowOnNode, EditCondition = "SampleMode == EUAFSequenceSampleMode::Keyframe", EditConditionHides))
		FBindableInt32 KeyframeIndex = 0;

		// When true, the sample point jumps without emitting notifies or root motion.
		// When false, a moving sample point plays the sequence between the previous and the new point, emitting
		// the notifies and root motion in between. Looping sequences take the shorter way around.
		// Creating the node, or changing the sequence, always jumps to the sample point read at that moment.
		UPROPERTY(EditAnywhere, Category = Properties)
		FBindableBool bTeleportToSamplePoint = true;

		// Whether to use the asset's default looping behavior or force an override. Looping decides which way
		// a sample point that moves without teleporting travels, and whether pose attribute requests at a time
		// offset wrap around or clamp.
		UPROPERTY(EditAnywhere, Category = Properties)
		EAnimAssetLoopMode LoopMode = EAnimAssetLoopMode::Auto;

		// FUAFAnimNodeDesc impl
		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;
		UE_API virtual void* GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack) override;

		// IUAFAnimNodeDescHasAsset impl. The FUAFAnimNodeDescEx asset selector edits Sequence and hides it in-place.
		UE_API virtual UObject* GetAsset() const override;
		UE_API virtual FName GetAssetPropertyName() const override;
	};

	// Anim node instance for sampling an AnimSequence at an explicit point
	struct FUAFSequenceSamplerNode
		: public FUAFAnimNode
		, public IUAFPoseAttributeProvider
		, public IUAFNodeComponentCaches<FUAFPoseAttributeRequestComponent>
	{
		UAF_DECLARE_ANIMNODE(FUAFSequenceSamplerNode)

		typedef FUAFSequenceSamplerNodeDesc DescType;

		explicit FUAFSequenceSamplerNode(EForceInit);
		UE_API explicit FUAFSequenceSamplerNode(FUAFAnimGraphUpdateContext& Context, const FUAFSequenceSamplerNodeDesc& InDesc);

		// Returns the sequence being sampled, if any
		const UAnimSequence* GetSequence() const;

		// Returns the time currently sampled, in seconds
		float GetCurrentTime() const;

		// Returns the sample time for a sample point, clamped to the sequence
		UE_API static float ResolveSampleTime(const UAnimSequence& Sequence, EUAFSequenceSampleMode SampleMode, float SampleTime, int32 KeyframeIndex);

		// FUAFAnimNode impl
		UE_API virtual void NetSerialize(FUAFNetArchive& NetAr) override;
		UE_API virtual void NetCollectDescriptors(FUAFNetArchive& NetAr) const override;
		UE_API virtual void PostNetSerialize(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API static void AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector);

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif

	protected:
		// Required by TUAFAnimNodeDescContainer, which points a clone at the desc it read back
		void SetDesc(const FUAFSequenceSamplerNodeDesc& InDesc);

	private:
		// Starts sampling a sequence at the current sample point, or outputs nothing when it is null
		void SetSequence(const UAnimSequence* NewSequence, FUAFAnimGraphUpdateContext& Context);

		// Reads the sample point from the desc and resolves it against the current sequence
		float ReadSampleTime(FUAFAnimGraphUpdateContext& Context) const;

		// Moves the sample point without emitting notifies or root motion
		void TeleportTo(float Time);

		// A pointer rather than a reference so the EForceInit constructor can leave it uninitialized; a snapshot
		// restores it through the desc table (FUAFNetArchive::SerializeDescriptor)
		TNonNullPtr<const FUAFSequenceSamplerNodeDesc> Desc { EDefaultConstructNonNullPtr::UnsafeDoNotUse };

		FUAFDecompressAnimSequenceAnimOp DecompressAnimOp;
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline FUAFSequenceSamplerNode::FUAFSequenceSamplerNode(EForceInit)
		: FUAFAnimNode(ForceInit)
	{
	}

	inline const UAnimSequence* FUAFSequenceSamplerNode::GetSequence() const
	{
		return DecompressAnimOp.GetAnimSequence();
	}

	inline float FUAFSequenceSamplerNode::GetCurrentTime() const
	{
		return DecompressAnimOp.GetCurrentTime();
	}

	inline void FUAFSequenceSamplerNode::SetDesc(const FUAFSequenceSamplerNodeDesc& InDesc)
	{
		Desc = &InDesc;
	}
}

#undef UE_API
