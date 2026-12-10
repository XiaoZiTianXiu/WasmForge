// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFSequenceSamplerNode.h"

#include "UAF/AnimNodeCore/UAFAnimNodeDescContainer.h"
#include "UAF/AnimNodeCore/UAFAnimNodeSerialization.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFNetArchive.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UAF/AnimOps/UAFNullAnimOp.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFSequenceSamplerNode)

UAF_IMPLEMENT_ANIMNODE_CLONE(UE::UAF::FUAFSequenceSamplerNode);

// Nodes built from code wrap the sampler with its desc, and that is a node type of its own
UAF_IMPLEMENT_ANIMNODE_CLONE(UE::UAF::TUAFAnimNodeDescContainer<UE::UAF::FUAFSequenceSamplerNode>);

namespace UE::UAF
{
	namespace Private
	{
		// The time to advance by to move from one sample point to another. Like the Animation Blueprint
		// Evaluate Sequence node, a looping sequence takes the shorter way around.
		static float GetSamplerDeltaTime(float TargetTime, float PreviousTime, float Duration, bool bIsLooping)
		{
			float DeltaTime = TargetTime - PreviousTime;

			if (bIsLooping && FMath::Abs(DeltaTime) > Duration * 0.5f)
			{
				DeltaTime += DeltaTime > 0.0f ? -Duration : Duration;
			}

			return DeltaTime;
		}
	}

	FUAFSequenceSamplerNode::FUAFSequenceSamplerNode(FUAFAnimGraphUpdateContext& Context, const FUAFSequenceSamplerNodeDesc& InDesc)
		: FUAFAnimNode(Context)
		, Desc(&InDesc)
	{
		InitializeAs<FUAFSequenceSamplerNode>(Context);

		// The op lives as long as the node, and changing the sequence does not reset its owner
		DecompressAnimOp.SetDebugOwner(this);

		SetSequence(Desc->Sequence.GetValue<UAnimSequence>(Context.GetVariablesOwner()), Context);
	}

	float FUAFSequenceSamplerNode::ResolveSampleTime(const UAnimSequence& Sequence, EUAFSequenceSampleMode SampleMode, float SampleTime, int32 KeyframeIndex)
	{
		if (SampleMode == EUAFSequenceSampleMode::Keyframe)
		{
			// Clamps to the sequence length, which also clamps the index
			return Sequence.GetTimeAtFrame(KeyframeIndex);
		}

		return FMath::Clamp(SampleTime, 0.0f, Sequence.GetPlayLength());
	}

	float FUAFSequenceSamplerNode::ReadSampleTime(FUAFAnimGraphUpdateContext& Context) const
	{
		const UAnimSequence* Sequence = DecompressAnimOp.GetAnimSequence();
		if (Sequence == nullptr)
		{
			return 0.0f;
		}

		FUAFAssetInstance* VariablesOwner = Context.GetVariablesOwner();
		if (Desc->SampleMode == EUAFSequenceSampleMode::Keyframe)
		{
			return ResolveSampleTime(*Sequence, EUAFSequenceSampleMode::Keyframe, 0.0f, Desc->KeyframeIndex.GetValue(VariablesOwner));
		}

		return ResolveSampleTime(*Sequence, EUAFSequenceSampleMode::Time, Desc->SampleTime.GetValue(VariablesOwner), 0);
	}

	void FUAFSequenceSamplerNode::SetSequence(const UAnimSequence* NewSequence, FUAFAnimGraphUpdateContext& Context)
	{
		const bool bIsLooping = ShouldLoopSequence(NewSequence, Desc->LoopMode);

		constexpr bool bInterpolate = true;
		constexpr bool bExtractTrajectory = true;
		DecompressAnimOp.Initialize(NewSequence, 0.0f, bIsLooping, bInterpolate, bExtractTrajectory);

		if (NewSequence)
		{
			SetPostAnimOp(&DecompressAnimOp);

			// A new sequence has no previous sample point to play from
			TeleportTo(ReadSampleTime(Context));
		}
		else
		{
			SetPostAnimOp(FUAFNullAnimOp::Get());
		}
	}

	void FUAFSequenceSamplerNode::TeleportTo(float Time)
	{
		// A zero delta extracts no root motion
		FDeltaTimeRecord DeltaTimeRecord;
		DeltaTimeRecord.Set(Time, 0.0f);
		DecompressAnimOp.SetSampleState(Time, DeltaTimeRecord);
		DecompressAnimOp.SetExtractNotifies(false);
	}

	void FUAFSequenceSamplerNode::NetSerialize(FUAFNetArchive& NetAr)
	{
		FUAFAnimNode::NetSerialize(NetAr);

		NetAr.SerializeDescriptor(Desc);

		FUAFMemoryArchive& Ar = NetAr;

		// Carries the sequence, so a clone does not see a sequence change on its first update and teleport.
		// It also carries the sample point the next update moves from.
		DecompressAnimOp.NetSerialize(Ar);
	}

	void FUAFSequenceSamplerNode::NetCollectDescriptors(FUAFNetArchive& NetAr) const
	{
		FUAFAnimNode::NetCollectDescriptors(NetAr);

		if (Desc.IsInitialized())
		{
			NetAr.CollectDescriptor(*Desc);
		}
	}

	void FUAFSequenceSamplerNode::PostNetSerialize(FUAFAnimGraphUpdateContext& Context)
	{
		FUAFAnimNode::PostNetSerialize(Context);

		InitializeAs<FUAFSequenceSamplerNode>(Context);

		// A clone is a new node, the owner the op was captured with is not
		DecompressAnimOp.SetDebugOwner(this);

		if (DecompressAnimOp.GetAnimSequence())
		{
			SetPostAnimOp(&DecompressAnimOp);
		}
		else
		{
			SetPostAnimOp(FUAFNullAnimOp::Get());
		}
	}

	void FUAFSequenceSamplerNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		SCOPED_NAMED_EVENT(AnimNode_Update_SequenceSampler, FColor::Green);

		FUAFAssetInstance* VariablesOwner = Context.GetVariablesOwner();

		const UAnimSequence* NewSequence = Desc->Sequence.GetValue<UAnimSequence>(VariablesOwner);
		if (NewSequence != DecompressAnimOp.GetAnimSequence())
		{
			SetSequence(NewSequence, Context);
		}
		else if (NewSequence)
		{
			const float TargetTime = ReadSampleTime(Context);

			if (Desc->bTeleportToSamplePoint.GetValue(VariablesOwner))
			{
				TeleportTo(TargetTime);
			}
			else
			{
				// The update's delta time and play rate are ignored, the sample point alone decides how far the sequence moves
				const float DeltaTime = Private::GetSamplerDeltaTime(TargetTime, DecompressAnimOp.GetCurrentTime(), DecompressAnimOp.GetDuration(), DecompressAnimOp.IsLooping());
				DecompressAnimOp.AdvanceTime(DeltaTime);

				// Land on the sample point exactly. Advancing can stop at the other end of a looping sequence, at the same pose.
				DecompressAnimOp.SetCurrentTime(TargetTime);
				DecompressAnimOp.SetExtractNotifies(true);
			}
		}

		DecompressAnimOp.SetCapturedNotifyState(Context.GetTotalWeight(), Context.IsBlendingOut());
		DecompressAnimOp.SetPoseAttributeRequestsView(GetPoseAttributeRequestsView(*this));

		UAF_TRACE_ANIM_VALUE(Context.GetDebugContext(), GetDebugInstanceId(), "Asset", FConstStructView::Make(FUAFSequenceTraceInfo(DecompressAnimOp.GetAnimSequence(), DecompressAnimOp.GetCurrentTime())));
		UAF_TRACE_ASSETINFO(Context, GetDebugInstanceId(), DecompressAnimOp.GetAnimSequence(), Context.GetTotalWeight(), "Asset");
	}

	void FUAFSequenceSamplerNode::AddReferencedObjects(FUAFAnimNode* This, FReferenceCollector& Collector)
	{
		// The sequence may come from a binding, so the desc does not necessarily reference it
		FUAFSequenceSamplerNode* That = static_cast<FUAFSequenceSamplerNode*>(This);
		Collector.AddPropertyReferencesWithStructARO(FUAFDecompressAnimSequenceAnimOp::StaticStruct(), &That->DecompressAnimOp);
	}

#if UAF_TRACE_ENABLED
	FString FUAFSequenceSamplerNode::GetDebugName() const
	{
		if (const UAnimSequence* Sequence = DecompressAnimOp.GetAnimSequence())
		{
			// Names the node type too, so a sampler and a player of the same sequence can be told apart
			return FString::Printf(TEXT("Sequence Sampler \"%s\""), *Sequence->GetName());
		}

		return TEXT("Sequence Sampler");
	}

	UStruct* FUAFSequenceSamplerNode::GetDebugStruct() const
	{
		return FUAFSequenceSamplerNodeDesc::StaticStruct();
	}
#endif

	FUAFAnimNodePtr FUAFSequenceSamplerNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		return MakeAnimNode<FUAFSequenceSamplerNode>(Context, *this);
	}

	void* FUAFSequenceSamplerNodeDesc::GetInterface(FUAFAnimNodeDescInterfaceId Id, FUAFAnimNodeDescVisitorStack& VisitorStack)
	{
		if (Id == IUAFAnimNodeDescHasAsset::InterfaceId)
		{
			return static_cast<IUAFAnimNodeDescHasAsset*>(this);
		}

		return nullptr;
	}

	UObject* FUAFSequenceSamplerNodeDesc::GetAsset() const
	{
		return Sequence.GetConstantValue();
	}

	FName FUAFSequenceSamplerNodeDesc::GetAssetPropertyName() const
	{
		return GET_MEMBER_NAME_CHECKED(FUAFSequenceSamplerNodeDesc, Sequence);
	}
}
